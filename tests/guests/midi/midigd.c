/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 *
 * midigd.c - the MIDI rig's guest program. It opens this project's MIDI
 * ports through WinMM, sends a note and reads it back, times a STOP while
 * the device holds an OUT transfer, and reads a stream through a surprise
 * removal. Every line it prints starts "G " and goes to COM1 through the
 * guest batch file's redirection; tests/guests/midi/midicheck.py reads
 * them. The INF's staging and the by-hand install are midiinst.c's, a
 * separate program because Windows 98 SE lacks SetupCopyOEMInf and must
 * still load this one (see there).
 *
 * This program is built for x86 only, on XP x64 under WOW64 too; the
 * native amd64 program is midiinst64.exe. The three WinMM callback
 * handles are therefore DWORD-sized, as x86 WinMM defines them; the
 * amd64 installer has no callback.
 *
 *   midigd list                    the MIDI input and output ports
 *   midigd show <hwid>             the device's driver, status and problem
 *   midigd wait <hwid> <seconds>   poll until that device's driver runs
 *   midigd ump <hwid>              set and read back RdcUsbMidiUmp=1
 *   midigd svc <service>           a service's state and image (NT only)
 *   midigd loop                    a note out and a note in, byte for byte
 *   midigd stop                    a SysEx the device holds, then a STOP
 *   midigd power                   streams open, a system standby and a
 *                                  note on the same streams after it,
 *                                  when the base has ACPI; else the
 *                                  capability is printed
 *   midigd hold [secs [id]]        streams open, a surprise removal, the
 *                                  streams closed after it
 *   midigd off                     switches the guest off
 *
 * The device is this driver's when the devnode is started and either the
 * NT service is rdcumidi or rdcuaud (2000 and later) or, on Windows 98 SE and ME
 * where the INF's Loader9x section registers no service, the devnode's
 * own driver key (the INF's HKR) holds the corresponding NTMPDriver. The show
 * line carries both (service= and ntmp=); midicheck.py reads the one the
 * system has.
 *
 * A 1 KiB input buffer in the loop and the hold; the 258-byte SysEx of the
 * loop is not the stop's marker. The stop's SysEx starts F0 7D 52 44, which
 * tests/guests/midi/mididev.py holds, so the STOP meets a transfer the
 * device keeps; the engine gives it 2 s and cancels it.
 */

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <mmsystem.h>
#include <setupapi.h>
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MARKER0 0xf0
#define MARKER1 0x7d
#define MARKER2 0x52
#define MARKER3 0x44
#define POWER3 0x50     /* the power leg's boundary, "RDCP" */
#define STOP3 0x53      /* after the STOP's close, "RDCS" */

#ifndef DN_STARTED
#define DN_STARTED 0x00000008
#endif

typedef DWORD (WINAPI *PFN_CM_GET_DEVNODE_STATUS)(PULONG, PULONG, DWORD, ULONG);
typedef BOOL (WINAPI *PFN_SET_SUSPEND_STATE)(BOOLEAN, BOOLEAN, BOOLEAN);
typedef BOOLEAN (WINAPI *PFN_GET_PWR_CAPABILITIES)(PVOID);
typedef DWORD (WINAPI *PFN_SET_SYSTEM_POWER_STATE)(DWORD, DWORD, DWORD);

static CRITICAL_SECTION Lock;
static unsigned char Received[8192];
static unsigned Count, Errors, Shorts, Longs;

static void CALLBACK InCallback(HMIDIIN in, UINT message, DWORD context,
                                DWORD a, DWORD b)
{
    unsigned char bytes[3];
    unsigned int n;
    (void)in; (void)context; (void)b;
    EnterCriticalSection(&Lock);
    if (message == MIM_DATA) {
        bytes[0] = (unsigned char)a;
        bytes[1] = (unsigned char)(a >> 8);
        bytes[2] = (unsigned char)(a >> 16);
        if (bytes[0] < 0x80) {
            Errors++;
        } else {
            if (bytes[0] < 0xf0)
                n = (bytes[0] < 0xc0 || bytes[0] >= 0xe0) ? 3 : 2;
            else if (bytes[0] == 0xf1 || bytes[0] == 0xf3)
                n = 2;
            else if (bytes[0] == 0xf2)
                n = 3;
            else
                n = 1;
            if (Count + n <= sizeof(Received)) {
                memcpy(Received + Count, bytes, n);
                Count += n;
            } else {
                Errors++;
            }
            Shorts++;
        }
    } else if (message == MIM_LONGDATA) {
        MIDIHDR *h = (MIDIHDR *)a;
        if (h != NULL && h->dwBytesRecorded <= h->dwBufferLength && h->lpData != NULL) {
            if (Count + h->dwBytesRecorded <= sizeof(Received)) {
                memcpy(Received + Count, h->lpData, h->dwBytesRecorded);
                Count += h->dwBytesRecorded;
            } else {
                Errors++;
            }
            Longs++;
        } else {
            Errors++;
        }
    } else if (message == MIM_ERROR || message == MIM_LONGERROR) {
        Errors++;
    }
    LeaveCriticalSection(&Lock);
}

static int HasMidi(const char *name)
{
    char low[128];
    size_t i;
    for (i = 0; name[i] != 0 && i + 1 < sizeof(low); i++)
        low[i] = (char)tolower((unsigned char)name[i]);
    low[i] = 0;
    return strstr(low, "midi") != NULL && strstr(low, "wavetable") == NULL;
}

/* This driver's port: the name carries the RDC mark (a real device's
   name, "UM-ONE (RDC)", need not say MIDI), or is the simulated loopback;
   the system's MIDI Mapper is a MIDI port but not ours. */
static int OursPort(const char *name)
{
    char low[128];
    size_t i;
    for (i = 0; name[i] != 0 && i + 1 < sizeof(low); i++)
        low[i] = (char)tolower((unsigned char)name[i]);
    low[i] = 0;
    return (strstr(low, "(rdc)") != NULL && strstr(low, "wavetable") == NULL) ||
           (HasMidi(name) && (strstr(low, "loopback") != NULL ||
                              strstr(low, "usb midi") != NULL));
}

static int PortName(int input, UINT i, char *name, size_t size)
{
    name[0] = 0;
    if (input) {
        MIDIINCAPS caps;
        if (midiInGetDevCaps(i, &caps, sizeof(caps)) != MMSYSERR_NOERROR)
            return -1;
        strncpy(name, caps.szPname, size - 1);
    } else {
        MIDIOUTCAPS caps;
        if (midiOutGetDevCaps(i, &caps, sizeof(caps)) != MMSYSERR_NOERROR)
            return -1;
        strncpy(name, caps.szPname, size - 1);
    }
    name[size - 1] = 0;
    return 0;
}

/* The first port whose name is this driver's, else the first MIDI port
   that is not the software synth; -1 when there is none. shown gets it. */
static int PickPort(int input, char *shown, size_t size)
{
    UINT i, n = input ? midiInGetNumDevs() : midiOutGetNumDevs();
    int pass, found = -1;
    char name[128];
    for (pass = 0; pass < 2 && found < 0; pass++) {
        for (i = 0; i < n; i++) {
            if (PortName(input, i, name, sizeof(name)) != 0)
                continue;
            if (pass ? HasMidi(name) : OursPort(name)) {
                found = (int)i;
                break;
            }
        }
    }
    if (found >= 0 && shown != NULL) {
        PortName(input, (UINT)found, shown, size);
    }
    return found;
}

static int CmdList(void)
{
    UINT i;
    for (i = 0; i < midiInGetNumDevs(); i++) {
        MIDIINCAPS caps;
        if (midiInGetDevCaps(i, &caps, sizeof(caps)) == MMSYSERR_NOERROR)
            printf("G PORT IN %u: %s\n", i, caps.szPname);
    }
    for (i = 0; i < midiOutGetNumDevs(); i++) {
        MIDIOUTCAPS caps;
        if (midiOutGetDevCaps(i, &caps, sizeof(caps)) == MMSYSERR_NOERROR)
            printf("G PORT OUT %u: %s\n", i, caps.szPname);
    }
    printf("G PORTS in=%u out=%u\n", midiInGetNumDevs(), midiOutGetNumDevs());
    return 0;
}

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
                                           sizeof(list), &size))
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

typedef struct {
    char instance[512];
    char service[128];
    char ntmp[128];
    char desc[128];
    ULONG status, problem;
    DWORD cr;
    int started;
} DEVINFOSTATE;

/* A string value of the devnode's own driver key, the key the INF writes
   with HKR: on 9x the Loader9x section puts NTMPDriver there and there is
   no service. Empty when the key or the value is absent. */
static void DriverKeyValue(HDEVINFO set, SP_DEVINFO_DATA *dev, const char *name,
                           char *out, size_t size)
{
    HKEY key;
    DWORD type = 0, n;
    out[0] = 0;
    key = SetupDiOpenDevRegKey(set, dev, DICS_FLAG_GLOBAL, 0, DIREG_DRV,
                               KEY_QUERY_VALUE);
    if (key == INVALID_HANDLE_VALUE)
        return;
    n = (DWORD)size;
    if (RegQueryValueExA(key, name, NULL, &type, (PBYTE)out, &n) != ERROR_SUCCESS ||
        type != REG_SZ)
        out[0] = 0;
    out[size - 1] = 0;
    RegCloseKey(key);
}

/* The device's state; 0 when no present device has the id. */
static int DeviceState(const char *hwid, DEVINFOSTATE *st)
{
    SP_DEVINFO_DATA dev;
    HDEVINFO set;
    DWORD type, size;
    HMODULE cm;
    PFN_CM_GET_DEVNODE_STATUS get;

    memset(st, 0, sizeof(*st));
    st->cr = 1;
    set = FindDevice(hwid, &dev, st->instance, sizeof(st->instance));
    if (set == INVALID_HANDLE_VALUE)
        return 0;
    size = sizeof(st->service) - 1;
    if (SetupDiGetDeviceRegistryPropertyA(set, &dev, SPDRP_SERVICE, &type,
                                          (PBYTE)st->service, sizeof(st->service), &size))
        st->service[sizeof(st->service) - 1] = 0;
    size = sizeof(st->desc) - 1;
    if (SetupDiGetDeviceRegistryPropertyA(set, &dev, SPDRP_DEVICEDESC, &type,
                                          (PBYTE)st->desc, sizeof(st->desc), &size))
        st->desc[sizeof(st->desc) - 1] = 0;
    DriverKeyValue(set, &dev, "NTMPDriver", st->ntmp, sizeof(st->ntmp));
    cm = LoadLibraryA("cfgmgr32.dll");
    get = cm ? (PFN_CM_GET_DEVNODE_STATUS)GetProcAddress(cm, "CM_Get_DevNode_Status") : NULL;
    if (get != NULL)
        st->cr = get(&st->status, &st->problem, dev.DevInst, 0);
    if (cm != NULL)
        FreeLibrary(cm);
    SetupDiDestroyDeviceInfoList(set);
    st->started = (st->cr == 0 && (st->status & DN_STARTED) && st->problem == 0) ? 1 : 0;
    return 1;
}

/* Whether the present devices hold the device of this instance id: 1
   yes, 0 no, -1 not known (the list not opened or not walked to its end,
   or an instance id not read). */
static int DevicePresent(const char *instance)
{
    SP_DEVINFO_DATA dev;
    char id[512];
    int found = 0, unknown = 0;
    DWORD i;
    HDEVINFO set = SetupDiGetClassDevsA(NULL, NULL, NULL, DIGCF_ALLCLASSES | DIGCF_PRESENT);
    if (set == INVALID_HANDLE_VALUE)
        return -1;
    for (i = 0; !found; i++) {
        dev.cbSize = sizeof(dev);
        if (!SetupDiEnumDeviceInfo(set, i, &dev)) {
            if (GetLastError() != ERROR_NO_MORE_ITEMS)
                unknown = 1;
            break;
        }
        if (!SetupDiGetDeviceInstanceIdA(set, &dev, id, sizeof(id), NULL))
            unknown = 1;
        else if (_stricmp(id, instance) == 0)
            found = 1;
    }
    SetupDiDestroyDeviceInfoList(set);
    return found ? 1 : unknown ? -1 : 0;
}

static int CmdShow(const char *hwid)
{
    DEVINFOSTATE st;
    if (!DeviceState(hwid, &st)) {
        printf("G DEVICE absent hwid=%s\n", hwid);
        return 1;
    }
    printf("G DEVICE service=%s ntmp=%s problem=%lu status=%08lx started=%d cr=%lu desc=%s id=%s\n",
           st.service, st.ntmp, st.problem, st.status, st.started, st.cr, st.desc,
           st.instance);
    return 0;
}

/* Read the device's software key to verify the INF selected by SetupAPI.
   Both the class and manufacturer INFs can leave the same service name. */
static int CmdBinding(const char *hwid)
{
    SP_DEVINFO_DATA dev;
    HDEVINFO set;
    char instance[512], inf[MAX_PATH], match[512];

    set = FindDevice(hwid, &dev, instance, sizeof(instance));
    if (set == INVALID_HANDLE_VALUE) {
        printf("G BIND absent hwid=%s\n", hwid);
        return 1;
    }
    DriverKeyValue(set, &dev, "InfPath", inf, sizeof(inf));
    DriverKeyValue(set, &dev, "MatchingDeviceId", match, sizeof(match));
    SetupDiDestroyDeviceInfoList(set);
    printf("G BIND inf=%s match=%s\n", inf, match);
    return inf[0] && match[0] ? 0 : 1;
}

/* 2000 and later register a service; Windows 98 SE and ME, whose INF
   section writes no service, load the WDM driver through Loader9x and
   leave NTMPDriver=rdcumidi.sys in the devnode's driver key. */
static int IsOurs(const DEVINFOSTATE *st)
{
    if (!st->started)
        return 0;
    if (_stricmp(st->service, "rdcumidi") == 0 ||
        _stricmp(st->service, "rdcuaud") == 0)
        return 1;
    return _stricmp(st->ntmp, "rdcumidi.sys") == 0 ||
           _stricmp(st->ntmp, "rdcuaud.sys") == 0;
}

static int CmdWait(const char *hwid, int seconds)
{
    DEVINFOSTATE st;
    DWORD t0 = GetTickCount();
    unsigned long ms;
    int tries = 0;
    for (;;) {
        if (DeviceState(hwid, &st) && IsOurs(&st)) {
            ms = GetTickCount() - t0;
            CmdShow(hwid);
            printf("G WAIT installed=1 seconds=%lu tries=%d\n", ms / 1000, tries);
            return 0;
        }
        ms = GetTickCount() - t0;
        if (ms >= (DWORD)seconds * 1000)
            break;
        Sleep(2000);
        tries++;
    }
    CmdShow(hwid);
    printf("G WAIT installed=0 seconds=%lu tries=%d\n", ms / 1000, tries);
    return 1;
}

/* Provisioning only: the first plug creates HKR. Read back the DWORD,
   then cold-start before the reading plug; never change the class INF. */
static int CmdUmp(const char *hwid)
{
    HDEVINFO set;
    SP_DEVINFO_DATA dev;
    HKEY key;
    char instance[512];
    DWORD value = 1, got = 0, type = 0, size = sizeof(got);
    LONG err = ERROR_FILE_NOT_FOUND;
    set = FindDevice(hwid, &dev, instance, sizeof(instance));
    if (set != INVALID_HANDLE_VALUE) {
        key = SetupDiOpenDevRegKey(set, &dev, DICS_FLAG_GLOBAL, 0,
                                  DIREG_DRV, KEY_SET_VALUE | KEY_QUERY_VALUE);
        if (key != INVALID_HANDLE_VALUE) {
            err = RegSetValueExA(key, "RdcUsbMidiUmp", 0, REG_DWORD,
                                 (const BYTE *)&value, sizeof(value));
            if (err == ERROR_SUCCESS)
                err = RegQueryValueExA(key, "RdcUsbMidiUmp", NULL, &type,
                                       (BYTE *)&got, &size);
            RegCloseKey(key);
        } else {
            err = GetLastError();
        }
        SetupDiDestroyDeviceInfoList(set);
    }
    if (err == ERROR_SUCCESS && (type != REG_DWORD || size != sizeof(got) || got != 1))
        err = ERROR_INVALID_DATA;
    printf("G UMP setting=%lu ok=%d err=%lu\n", (unsigned long)got,
           err == ERROR_SUCCESS, (unsigned long)err);
    return err == ERROR_SUCCESS ? 0 : 1;
}

static int CmdSvc(const char *name)
{
    SC_HANDLE scm, svc;
    SERVICE_STATUS st;
    char image[512], path[256];
    DWORD size = sizeof(image);
    HKEY key;
    image[0] = 0;
    if (strlen(name) > 128)
        return 1;
    sprintf(path, "SYSTEM\\CurrentControlSet\\Services\\%s", name);
    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, path, 0,
                      KEY_QUERY_VALUE, &key) == ERROR_SUCCESS) {
        RegQueryValueExA(key, "ImagePath", NULL, NULL, (PBYTE)image, &size);
        RegCloseKey(key);
        image[sizeof(image) - 1] = 0;
    }
    scm = OpenSCManagerA(NULL, NULL, SC_MANAGER_CONNECT);
    if (scm == NULL) {
        printf("G SVC name=%s state=0 type=0 start=0 image=%s\n", name, image);
        return 1;
    }
    svc = OpenServiceA(scm, name, SERVICE_QUERY_STATUS | SERVICE_QUERY_CONFIG);
    if (svc == NULL) {
        printf("G SVC name=%s state=0 type=0 start=0 image=%s err=%lu\n", name, image, GetLastError());
        CloseServiceHandle(scm);
        return 1;
    }
    memset(&st, 0, sizeof(st));
    QueryServiceStatus(svc, &st);
    printf("G SVC name=%s state=%lu type=%lu start=%lu image=%s\n",
           name, st.dwCurrentState, st.dwServiceType, 0ul, image);
    CloseServiceHandle(svc);
    CloseServiceHandle(scm);
    return 0;
}

static int CmdLoop(void)
{
    HMIDIIN in = NULL;
    HMIDIOUT out = NULL;
    static MIDIHDR ih[2], oh;
    static unsigned char ib[2][1024], ob[258], expected[512];
    unsigned int i, n = 0, got, bad, shorts, longs, done, ok;
    MMRESULT mm = 0;
    int started = 0, prein = 0, preout = 0, clean = 1;
    DWORD t0;
    char name_in[128], name_out[128];
    int i_in, i_out;

    i_in = PickPort(1, name_in, sizeof(name_in));
    i_out = PickPort(0, name_out, sizeof(name_out));
    printf("G LOOP ports in=%d out=%d in_name=%s out_name=%s\n", i_in, i_out,
           i_in >= 0 ? name_in : "-", i_out >= 0 ? name_out : "-");
    if (i_in < 0 || i_out < 0) {
        printf("G LOOP received=0 expected=0 short=0 long=0 errors=0 outputDone=0\n");
        printf("G LOOP final=0 errors=0 cleanup=failed\n");
        printf("G LOOP FAIL\n");
        return 1;
    }
    InitializeCriticalSection(&Lock);
    Count = Errors = Shorts = Longs = 0;
    for (i = 0; i < 32; i++) {
        expected[n++] = 0x90;
        expected[n++] = (unsigned char)i;
        expected[n++] = (unsigned char)(i + 1);
    }
    ob[0] = 0xf0;
    ob[1] = 0x7d;
    for (i = 0; i < 255; i++)
        ob[i + 2] = (unsigned char)(i & 0x7f);
    ob[257] = 0xf7;
    memcpy(expected + n, ob, sizeof(ob));
    n += sizeof(ob);

    memset(ih, 0, sizeof(ih));
    memset(&oh, 0, sizeof(oh));
    mm = midiInOpen(&in, (UINT)i_in, (DWORD)(UINT_PTR)InCallback, 0, CALLBACK_FUNCTION);
    if (mm != MMSYSERR_NOERROR)
        goto done;
    mm = midiOutOpen(&out, (UINT)i_out, 0, 0, CALLBACK_NULL);
    if (mm != MMSYSERR_NOERROR)
        goto done;
    for (i = 0; i < 2; i++) {
        ih[i].lpData = (LPSTR)ib[i];
        ih[i].dwBufferLength = sizeof(ib[i]);
        mm = midiInPrepareHeader(in, &ih[i], sizeof(ih[i]));
        if (mm != MMSYSERR_NOERROR)
            goto done;
        prein++;
        mm = midiInAddBuffer(in, &ih[i], sizeof(ih[i]));
        if (mm != MMSYSERR_NOERROR)
            goto done;
    }
    oh.lpData = (LPSTR)ob;
    oh.dwBufferLength = sizeof(ob);
    mm = midiOutPrepareHeader(out, &oh, sizeof(oh));
    if (mm != MMSYSERR_NOERROR)
        goto done;
    preout = 1;
    mm = midiInStart(in);
    if (mm != MMSYSERR_NOERROR)
        goto done;
    started = 1;
    for (i = 0; i < 32; i++) {
        DWORD ev = 0x90 | (i << 8) | ((i + 1) << 16);
        mm = midiOutShortMsg(out, ev);
        if (mm != MMSYSERR_NOERROR)
            goto done;
    }
    mm = midiOutLongMsg(out, &oh, sizeof(oh));
    if (mm != MMSYSERR_NOERROR)
        goto done;
    t0 = GetTickCount();
    for (;;) {
        EnterCriticalSection(&Lock);
        got = Count;
        bad = Errors;
        shorts = Shorts;
        longs = Longs;
        ok = (got == n && bad == 0 && memcmp(Received, expected, n) == 0);
        LeaveCriticalSection(&Lock);
        done = (oh.dwFlags & MHDR_DONE) ? 1 : 0;
        if (bad != 0 || got > n || (ok && done))
            break;
        if (GetTickCount() - t0 > 5000)
            break;
        Sleep(10);
    }
    EnterCriticalSection(&Lock);
    got = Count;
    bad = Errors;
    shorts = Shorts;
    longs = Longs;
    LeaveCriticalSection(&Lock);
    done = (oh.dwFlags & MHDR_DONE) ? 1 : 0;
    printf("G LOOP received=%u expected=%u short=%u long=%u errors=%u outputDone=%u\n",
           got, n, shorts, longs, bad, done);
done:
    if (mm != MMSYSERR_NOERROR) {
        printf("G LOOP winmm=%u\n", mm);
        clean = 0;
    }
    if (in != NULL) {
        if (started && midiInStop(in) != MMSYSERR_NOERROR)
            clean = 0;
        if (midiInReset(in) != MMSYSERR_NOERROR)
            clean = 0;
        for (i = 0; i < (unsigned int)prein; i++)
            if (midiInUnprepareHeader(in, &ih[i], sizeof(ih[i])) != MMSYSERR_NOERROR)
                clean = 0;
        if (midiInClose(in) != MMSYSERR_NOERROR)
            clean = 0;
    }
    if (out != NULL) {
        if (midiOutReset(out) != MMSYSERR_NOERROR)
            clean = 0;
        if (preout && midiOutUnprepareHeader(out, &oh, sizeof(oh)) != MMSYSERR_NOERROR)
            clean = 0;
        if (midiOutClose(out) != MMSYSERR_NOERROR)
            clean = 0;
    }
    EnterCriticalSection(&Lock);
    got = Count;
    bad = Errors;
    LeaveCriticalSection(&Lock);
    ok = (got == n && bad == 0 && memcmp(Received, expected, n) == 0 && shorts == 32 && longs >= 1 && done);
    printf("G LOOP final=%u errors=%u cleanup=%s\n", got, bad, clean ? "complete" : "failed");
    printf("G LOOP %s\n", (ok && clean) ? "PASS" : "FAIL");
    DeleteCriticalSection(&Lock);
    return (ok && clean) ? 0 : 1;
}

static int CmdStop(void)
{
    HMIDIOUT out = NULL;
    static MIDIHDR oh;
    /* longer than the driver's ring of 4096 bytes, so that the device's
       held transfer has bytes behind it whatever the system buffers */
    static unsigned char ob[12290];
    MMRESULT reset = 0, close = 0;
    DWORD ms = 0, closems = 0, t0;
    unsigned k;
    int held = 0, ok, marked = 0;
    char name[128];
    int i_out = PickPort(0, name, sizeof(name));

    if (i_out < 0) {
        printf("G STOP reset=1 ms=0 close=1 closems=0 held=0 no output port\n");
        printf("G STOP FAIL\n");
        return 1;
    }
    ob[0] = MARKER0;
    ob[1] = MARKER1;
    ob[2] = MARKER2;
    ob[3] = MARKER3;
    for (k = 4; k < sizeof(ob) - 1; k++)
        ob[k] = (unsigned char)(k & 0x7f);
    ob[sizeof(ob) - 1] = 0xf7;
    memset(&oh, 0, sizeof(oh));
    if (midiOutOpen(&out, (UINT)i_out, 0, 0, CALLBACK_NULL) != MMSYSERR_NOERROR) {
        printf("G STOP reset=1 ms=0 close=1 closems=0 held=0 open failed\n");
        printf("G STOP FAIL\n");
        return 1;
    }
    oh.lpData = (LPSTR)ob;
    oh.dwBufferLength = sizeof(ob);
    if (midiOutPrepareHeader(out, &oh, sizeof(oh)) != MMSYSERR_NOERROR ||
        midiOutLongMsg(out, &oh, sizeof(oh)) != MMSYSERR_NOERROR) {
        printf("G STOP reset=1 ms=0 close=1 closems=0 held=0 send failed\n");
        printf("G STOP FAIL\n");
        midiOutClose(out);
        return 1;
    }
    /* The device holds the marker: the header stays not done. */
    Sleep(500);
    held = (oh.dwFlags & MHDR_DONE) ? 0 : 1;
    t0 = GetTickCount();
    reset = midiOutReset(out);
    ms = GetTickCount() - t0;
    if (!(oh.dwFlags & MHDR_DONE)) {
        /* The reset did not stop it: the close's STOP is the one timed. */
        t0 = GetTickCount();
        close = midiOutClose(out);
        closems = GetTickCount() - t0;
        out = NULL;
    }
    if (out != NULL) {
        /* the system took the whole SysEx into its own buffers (2000's
           MIDI path completes the header before the device has it): the
           close is the STOP the device's held transfer meets, and is timed */
        midiOutUnprepareHeader(out, &oh, sizeof(oh));
        t0 = GetTickCount();
        close = midiOutClose(out);
        closems = GetTickCount() - t0;
    }
    /* the boundary after the close: the model logs it as stop_mark, and a
       cancel of the held transfer counts only before it */
    {
        static MIDIHDR sh;
        static unsigned char sb[5];
        sb[0] = MARKER0;
        sb[1] = MARKER1;
        sb[2] = MARKER2;
        sb[3] = STOP3;
        sb[4] = 0xf7;
        memset(&sh, 0, sizeof(sh));
        sh.lpData = (LPSTR)sb;
        sh.dwBufferLength = sizeof(sb);
        out = NULL;
        if (midiOutOpen(&out, (UINT)i_out, 0, 0, CALLBACK_NULL) == MMSYSERR_NOERROR) {
            if (midiOutPrepareHeader(out, &sh, sizeof(sh)) == MMSYSERR_NOERROR) {
                if (midiOutLongMsg(out, &sh, sizeof(sh)) == MMSYSERR_NOERROR) {
                    t0 = GetTickCount();
                    while (!(sh.dwFlags & MHDR_DONE) && GetTickCount() - t0 < 5000)
                        Sleep(10);
                    marked = (sh.dwFlags & MHDR_DONE) != 0;
                    Sleep(500);
                }
                if (sh.dwFlags & MHDR_DONE)
                    midiOutUnprepareHeader(out, &sh, sizeof(sh));
            }
            midiOutClose(out);
        }
    }
    printf("G STOP marked=%d\n", marked);
    printf("G STOP reset=%u ms=%lu close=%u closems=%lu held=%d\n",
           reset, ms, close, closems, held);
    /* the STOP the held transfer meets returns once the transfer has had
       its time: the reset's while the header is held, else the close's */
    ok = reset == 0 && ((ms >= 1000 && ms <= 3000) ||
                        (close == 0 && closems >= 1000 && closems <= 3000));
    printf("G STOP %s\n", ok ? "PASS" : "FAIL");
    return ok ? 0 : 1;
}

static int AcpiService(void)
{
    HKEY key;
    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, "SYSTEM\\CurrentControlSet\\Services\\ACPI",
                      0, KEY_QUERY_VALUE, &key) != ERROR_SUCCESS)
        return 0;
    RegCloseKey(key);
    return 1;
}

/* An input stream is open and RUN when the system suspends: with nothing
   written to the output, the device holds the IN request, so the driver
   must end that request as the device leaves D0. After the resume a note
   goes out on the same open streams and its echo is read back on a fresh
   buffer (the suspend returned the one it held). midicheck.py binds the
   cancellation to the request the device held before the suspend. */
/* The shutdown privilege enabled in this process's token: 1 done, or on a
   system with no security (OpenProcessToken not implemented, 9x); 0 when
   it could not be enabled, GetLastError's value kept. */
static int ShutdownPrivilege(void)
{
    HANDLE token;
    TOKEN_PRIVILEGES tp;
    DWORD e;

    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &token))
        return GetLastError() == ERROR_CALL_NOT_IMPLEMENTED;
    tp.PrivilegeCount = 1;
    tp.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
    if (!LookupPrivilegeValueA(NULL, SE_SHUTDOWN_NAME, &tp.Privileges[0].Luid) ||
        !AdjustTokenPrivileges(token, FALSE, &tp, 0, NULL, NULL)) {
        e = GetLastError();
        CloseHandle(token);
        SetLastError(e);
        return 0;
    }
    e = GetLastError();
    CloseHandle(token);
    SetLastError(e);
    return e != ERROR_NOT_ALL_ASSIGNED;
}

static int CmdPower(void)
{
    int acpi = AcpiService();
    int sleeps = acpi;
    HMODULE pp;
    PFN_SET_SUSPEND_STATE suspend;
    PFN_SET_SYSTEM_POWER_STATE system;
    HMIDIIN in = NULL;
    HMIDIOUT out = NULL;
    static MIDIHDR ih[2];
    static unsigned char ib[2][256];
    char name_in[128], name_out[128];
    MMRESULT mm = MMSYSERR_NOERROR;
    DWORD t0;
    unsigned got = 0, bad = 0, i;
    int i_in, i_out, prein = 0, started = 0, ok = 0, marked = 0;
    static MIDIHDR ph;
    static unsigned char pb[5];

    /* a standby the system has: a system may offer none of S1 to S3
       (2000 in the emulator offers S4 alone), and then none is read */
    pp = LoadLibraryA("powrprof.dll");
    {
        /* the sleeping states the system says it has (SYSTEM_POWER_CAPABILITIES:
           SystemS1 to SystemS4 are its bytes 3 to 6) */
        static unsigned char caps[256];
        PFN_GET_PWR_CAPABILITIES getcaps =
            pp ? (PFN_GET_PWR_CAPABILITIES)GetProcAddress(pp, "GetPwrCapabilities") : NULL;
        memset(caps, 0, sizeof(caps));
        if (getcaps != NULL && getcaps(caps)) {
            sleeps = acpi && (caps[3] || caps[4] || caps[5]);
            printf("G PWRCAPS s1=%d s2=%d s3=%d s4=%d\n", caps[3], caps[4], caps[5], caps[6]);
        } else
            printf("G PWRCAPS none\n");
    }
    printf("G POWER acpi=%d s3=%d\n", acpi, sleeps);
    if (!sleeps)
        return 0;
    i_in = PickPort(1, name_in, sizeof(name_in));
    i_out = PickPort(0, name_out, sizeof(name_out));
    if (i_in < 0 || i_out < 0) {
        printf("G POWER FAIL no port before the suspend\n");
        return 1;
    }
    InitializeCriticalSection(&Lock);
    Count = Errors = Shorts = Longs = 0;
    memset(ih, 0, sizeof(ih));
    mm = midiInOpen(&in, (UINT)i_in, (DWORD)(UINT_PTR)InCallback, 0, CALLBACK_FUNCTION);
    if (mm == MMSYSERR_NOERROR)
        mm = midiOutOpen(&out, (UINT)i_out, 0, 0, CALLBACK_NULL);
    if (mm == MMSYSERR_NOERROR) {
        ih[0].lpData = (LPSTR)ib[0];
        ih[0].dwBufferLength = sizeof(ib[0]);
        mm = midiInPrepareHeader(in, &ih[0], sizeof(ih[0]));
        if (mm == MMSYSERR_NOERROR) {
            prein = 1;
            mm = midiInAddBuffer(in, &ih[0], sizeof(ih[0]));
        }
        if (mm == MMSYSERR_NOERROR)
            mm = midiInStart(in);
        if (mm == MMSYSERR_NOERROR)
            started = 1;
    }
    if (mm != MMSYSERR_NOERROR) {
        printf("G POWER FAIL open error=%u\n", mm);
        goto cleanup;
    }
    /* Nothing is written yet: the request the driver submitted is the
       device's to hold, and no note can have answered it. */
    Sleep(2000);
    EnterCriticalSection(&Lock);
    got = Count;
    LeaveCriticalSection(&Lock);
    printf("G POWER armed=%d\n", got == 0 ? 1 : 0);
    if (got != 0) {
        printf("G POWER FAIL data before the suspend\n");
        goto cleanup;
    }
    /* The boundary in the device's own trace: the power SysEx, which the
       model answers, neither echoes nor holds, and logs as power_mark,
       done before the wake is asked; the checker binds the cancellation to
       the request held before it in the order the device saw them, however
       late the host reads the request line. */
    memset(&ph, 0, sizeof(ph));
    pb[0] = MARKER0;
    pb[1] = MARKER1;
    pb[2] = MARKER2;
    pb[3] = POWER3;
    pb[4] = 0xf7;
    ph.lpData = (LPSTR)pb;
    ph.dwBufferLength = 5;
    marked = 0;
    if (midiOutPrepareHeader(out, &ph, sizeof(ph)) == MMSYSERR_NOERROR) {
        if (midiOutLongMsg(out, &ph, sizeof(ph)) == MMSYSERR_NOERROR) {
            t0 = GetTickCount();
            while (!(ph.dwFlags & MHDR_DONE) && GetTickCount() - t0 < 5000)
                Sleep(10);
            marked = (ph.dwFlags & MHDR_DONE) != 0;
        }
        if (ph.dwFlags & MHDR_DONE)
            midiOutUnprepareHeader(out, &ph, sizeof(ph));
    }
    printf("G POWER marked=%d\n", marked);
    if (!marked) {
        printf("G POWER FAIL the boundary not sent\n");
        goto cleanup;
    }
    EnterCriticalSection(&Lock);
    got = Count;
    LeaveCriticalSection(&Lock);
    if (got != 0) {
        printf("G POWER FAIL data after the boundary\n");
        goto cleanup;
    }
    /* SetSuspendState needs the shutdown privilege enabled in this
       process's own token; the batch runs each command as a process of
       its own, so nothing CmdOff does carries here. */
    if (!ShutdownPrivilege()) {
        printf("G POWER FAIL the shutdown privilege not enabled error=%lu\n", GetLastError());
        goto cleanup;
    }
    printf("G WANT wake\n");
    printf("E0 WANT wake\n");
    printf("G SUSPEND\n");
    fflush(stdout);
    suspend = pp ? (PFN_SET_SUSPEND_STATE)GetProcAddress(pp, "SetSuspendState") : NULL;
    system = pp ? (PFN_SET_SYSTEM_POWER_STATE)GetProcAddress(pp, "SetSystemPowerState") : NULL;
    if (suspend != NULL) {
        if (!suspend(FALSE, FALSE, FALSE)) {
            printf("G POWER FAIL suspend error=%lu\n", GetLastError());
            goto cleanup;
        }
    } else if (system != NULL) {
        if (system(0, 0, 0) != ERROR_SUCCESS) {
            printf("G POWER FAIL suspend error=%lu\n", GetLastError());
            goto cleanup;
        }
    } else {
        printf("G POWER FAIL suspend not exported\n");
        goto cleanup;
    }
    printf("G RESUMED\n");
    Sleep(5000);
    /* The buffer the driver held came back as the suspend's: that return
       is not an error, and a fresh buffer takes the resumed note. */
    EnterCriticalSection(&Lock);
    Count = Errors = Shorts = Longs = 0;
    LeaveCriticalSection(&Lock);
    ih[1].lpData = (LPSTR)ib[1];
    ih[1].dwBufferLength = sizeof(ib[1]);
    mm = midiInPrepareHeader(in, &ih[1], sizeof(ih[1]));
    if (mm == MMSYSERR_NOERROR) {
        prein = 2;
        mm = midiInAddBuffer(in, &ih[1], sizeof(ih[1]));
    }
    if (mm == MMSYSERR_NOERROR)
        mm = midiOutShortMsg(out, 0x90 | (60 << 8) | (100 << 16));
    t0 = GetTickCount();
    while (mm == MMSYSERR_NOERROR && GetTickCount() - t0 < 3000) {
        EnterCriticalSection(&Lock);
        got = Count;
        bad = Errors;
        LeaveCriticalSection(&Lock);
        if (got >= 3)
            break;
        Sleep(10);
    }
    EnterCriticalSection(&Lock);
    got = Count;
    bad = Errors;
    LeaveCriticalSection(&Lock);
    printf("G POWER resumed received=%u errors=%u\n", got, bad);
    ok = (mm == MMSYSERR_NOERROR && got >= 3 && bad == 0 && started);
cleanup:
    if (in != NULL) {
        if (started)
            midiInStop(in);
        midiInReset(in);
        for (i = 0; i < (unsigned)prein; i++)
            (void)midiInUnprepareHeader(in, &ih[i], sizeof(ih[i]));
        midiInClose(in);
    }
    if (out != NULL) {
        midiOutReset(out);
        midiOutClose(out);
    }
    DeleteCriticalSection(&Lock);
    printf("G POWER %s\n", ok ? "PASS" : "FAIL");
    return ok ? 0 : 1;
}

/* The removal with both streams open. The device is gone when the
   system's MIDI count falls to 0 (98 SE, XP), or, given its id, when the
   device is no longer present and started: on 2000 PortCls is not told of
   a surprise removal (design record 0020, question 779), so its ports stay
   listed until the REMOVE that follows the last close. The streams are
   then closed, and the count must fall to 0 within 30 s of the close. */
static int CmdHold(int seconds, const char *hwid)
{
    HMIDIIN in = NULL;
    HMIDIOUT out = NULL;
    static MIDIHDR ih;
    static unsigned char ib[1024];
    char name[128];
    int i_in = PickPort(1, name, sizeof(name));
    int i_out = PickPort(0, name, sizeof(name));
    MMRESULT inclose, outclose;
    DWORD t0, t1, tc;
    char instance[512];
    int gone = 0, mm = 0, after = 0, absent = 0, p, ok;
    const char *how = "none";
    DEVINFOSTATE st;

    if (i_in < 0 || i_out < 0) {
        printf("G HOLD opened=0\n");
        printf("G HOLD gone=0 inclose=1 outclose=1 ms=0 how=none after=0\n");
        printf("G HOLD FAIL\n");
        return 1;
    }
    InitializeCriticalSection(&Lock);
    Count = Errors = Shorts = Longs = 0;
    memset(&ih, 0, sizeof(ih));
    mm = midiInOpen(&in, (UINT)i_in, (DWORD)(UINT_PTR)InCallback, 0, CALLBACK_FUNCTION);
    if (mm == MMSYSERR_NOERROR)
        mm = midiOutOpen(&out, (UINT)i_out, 0, 0, CALLBACK_NULL);
    if (mm == MMSYSERR_NOERROR) {
        ih.lpData = (LPSTR)ib;
        ih.dwBufferLength = sizeof(ib);
        mm = midiInPrepareHeader(in, &ih, sizeof(ih));
        if (mm == MMSYSERR_NOERROR)
            mm = midiInAddBuffer(in, &ih, sizeof(ih));
        if (mm == MMSYSERR_NOERROR)
            mm = midiInStart(in);
    }
    printf("G HOLD opened=%d\n", mm == MMSYSERR_NOERROR ? 1 : 0);
    if (mm != MMSYSERR_NOERROR) {
        if (in != NULL) midiInClose(in);
        if (out != NULL) midiOutClose(out);
        DeleteCriticalSection(&Lock);
        printf("G HOLD gone=0 inclose=1 outclose=1 ms=0 how=none after=0\n");
        printf("G HOLD FAIL\n");
        return 1;
    }
    /* the id is used only when it names this driver's started device now:
       a wrong id, or one not yet started, must not read as the leaving */
    if (hwid != NULL && !(DeviceState(hwid, &st) && IsOurs(&st) && st.instance[0] != 0))
        hwid = NULL;
    if (hwid != NULL)
        strcpy(instance, st.instance);
    printf("G HOLD byid=%d\n", hwid != NULL ? 1 : 0);
    printf("G WANT remove\n");
    printf("E0 WANT unplug midi\n");
    fflush(stdout);
    t0 = GetTickCount();
    while (GetTickCount() - t0 < (DWORD)seconds * 1000) {
        if (midiInGetNumDevs() == 0) {
            gone = 1;
            how = "count";
            break;
        }
        /* the device left: absent from the present devices on two reads
           in a row; a list that could not be read is neither */
        if (hwid != NULL) {
            p = DevicePresent(instance);
            absent = p == 0 ? absent + 1 : 0;
            if (absent >= 2) {
                gone = 1;
                how = "left";
                break;
            }
        }
        Sleep(250);
    }
    t1 = GetTickCount() - t0;
    tc = GetTickCount();
    /* every step tried: a step the system answers MMSYSERR_NODRIVER for a
       departed device does not stop the close from being asked; the
       first failure that is not that one is the stream's answer, else
       the close's own */
    {
        MMRESULT r[4];
        int k;
        r[0] = midiInStop(in);
        r[1] = midiInReset(in);
        r[2] = midiInUnprepareHeader(in, &ih, sizeof(ih));
        r[3] = midiInClose(in);
        inclose = r[3];
        for (k = 0; k < 3; k++)
            if (r[k] != MMSYSERR_NOERROR && r[k] != MMSYSERR_NODRIVER) {
                inclose = r[k];
                break;
            }
        r[0] = midiOutReset(out);
        r[1] = midiOutClose(out);
        outclose = (r[0] != MMSYSERR_NOERROR && r[0] != MMSYSERR_NODRIVER) ? r[0] : r[1];
    }
    DeleteCriticalSection(&Lock);
    tc = GetTickCount() - tc;
    if (gone) {
        DWORD t2 = GetTickCount();
        for (;;) {
            if (midiInGetNumDevs() == 0) {
                after = 1;
                break;
            }
            if (GetTickCount() - t2 >= 30000)
                break;
            Sleep(250);
        }
    }
    printf("G HOLD gone=%d inclose=%u outclose=%u ms=%lu how=%s after=%d closems=%lu\n",
           gone, inclose, outclose, t1, how, after, tc);
    /* a stream the system closed with the departed device answers
       MMSYSERR_NODRIVER (XP): the close returned, the handle was the system's */
    ok = gone == 1 && (inclose == 0 || inclose == MMSYSERR_NODRIVER) &&
         (outclose == 0 || outclose == MMSYSERR_NODRIVER) && after == 1 && tc < 30000;
    printf("G HOLD %s\n", ok ? "PASS" : "FAIL");
    return ok ? 0 : 1;
}

static int CmdOff(void)
{
    HANDLE token;
    TOKEN_PRIVILEGES tp;
    BOOL ok;
    printf("G POWEROFF\n");
    fflush(stdout);
    if (OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &token)) {
        tp.PrivilegeCount = 1;
        tp.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
        if (LookupPrivilegeValueA(NULL, SE_SHUTDOWN_NAME, &tp.Privileges[0].Luid))
            AdjustTokenPrivileges(token, FALSE, &tp, 0, NULL, NULL);
        CloseHandle(token);
    }
    ok = ExitWindowsEx(EWX_POWEROFF | EWX_FORCE, 0);
    if (!ok)
        printf("G POWEROFF error=%lu\n", GetLastError());
    return ok ? 0 : 1;
}

int main(int argc, char **argv)
{
    setvbuf(stdout, NULL, _IONBF, 0);
    if (argc < 2) {
        printf("usage: midigd list | show <hwid> | binding <hwid> | wait <hwid> <seconds> | ump <hwid> | svc <name> |"
               " loop | stop | power | hold [seconds [hwid]] | off\n");
        return 2;
    }
    if (_stricmp(argv[1], "list") == 0)
        return CmdList();
    if (_stricmp(argv[1], "loop") == 0)
        return CmdLoop();
    if (_stricmp(argv[1], "stop") == 0)
        return CmdStop();
    if (_stricmp(argv[1], "power") == 0)
        return CmdPower();
    if (_stricmp(argv[1], "off") == 0)
        return CmdOff();
    if (_stricmp(argv[1], "hold") == 0)
        return CmdHold(argc > 2 ? atoi(argv[2]) : 120, argc > 3 ? argv[3] : NULL);
    if (argc >= 3 && _stricmp(argv[1], "show") == 0)
        return CmdShow(argv[2]);
    if (argc >= 3 && _stricmp(argv[1], "binding") == 0)
        return CmdBinding(argv[2]);
    if (argc >= 4 && _stricmp(argv[1], "wait") == 0)
        return CmdWait(argv[2], atoi(argv[3]));
    if (argc >= 3 && _stricmp(argv[1], "ump") == 0)
        return CmdUmp(argv[2]);
    if (argc >= 3 && _stricmp(argv[1], "svc") == 0)
        return CmdSvc(argv[2]);
    printf("G UNKNOWN %s\n", argv[1]);
    return 2;
}
