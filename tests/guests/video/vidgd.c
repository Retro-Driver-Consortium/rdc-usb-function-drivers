/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 *
 * vidgd.c - the webcam rig's guest program. It finds the devnode this
 * project's webcam driver rdcuvdu.sys runs on, opens its capture filter
 * through the KS interfaces, lists pin 0's data ranges, connects a raw video pin
 * of the size asked for, and reads a few frames, reporting each one's size
 * and what its bytes look like. Every line it prints starts "G " and goes
 * to COM1 through the guest batch file's redirection; vidcheck.py reads
 * them. The KS part (the filter opened from KSCATEGORY_CAPTURE, the pin
 * properties, the data intersection, KsCreatePin with priority subclass 1,
 * the state changes and IOCTL_KS_READ_STREAM) follows usb-wdm-free's
 * src/video/uvc98/m1cap.c (same licence and author), rewritten as a
 * console program whose filter is chosen by its driver, not by a hardware
 * id, so that another capture driver (usbaudio.sys's microphone) is never
 * opened.
 *
 *   vidgd show                  every present devnode of the camera
 *                               (VID_046D&PID_094C) and the one run by
 *                               rdcuvdu: driver, status and problem
 *   vidgd find <name> <seconds> poll until a started devnode's NT service
 *                               is <name> or, on 98 SE and ME, its driver
 *                               key's NTMPDriver is <name>.sys
 *   vidgd find-id <name> <seconds> <id-prefix>
 *                               same poll, limited to that instance ID prefix
 *   vidgd finish-fnh           finish XP Found New Hardware before capture
 *   vidgd install              9x dependency files and camera binding
 *   vidgd ksprobe              open and close the RDC KS capture filter
 *   vidgd vfw                   the Video for Windows drivers listed
 *                               (capGetDriverDescription; none is opened)
 *   vidgd ks <w> <h> <frames> [fourcc]   the capture: ranges, intersection, pin,
 *                               the frames read, STOP and the closes
 *
 * At most 10 frames; each read is given 30 s (an isochronous stream passed
 * through an emulator is slow), and a read that does not end is cancelled.
 */

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <setupapi.h>
#include <winioctl.h>
#include <vfw.h>
#include "vidluma.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ks.h>
#include <ksmedia.h>

#ifndef DN_STARTED
#define DN_STARTED 0x00000008
#endif
#define READ_MS 30000
#define MAX_FRAMES 10
#define CAMERA_ID "VID_046D&PID_094C"

typedef DWORD (WINAPI *PFN_CM_GET_DEVNODE_STATUS)(PULONG, PULONG, DWORD, ULONG);
typedef DWORD (WINAPI *CREATEPIN)(HANDLE, PKSPIN_CONNECT, ACCESS_MASK, PHANDLE);

static GUID captureCategory = {STATIC_KSCATEGORY_CAPTURE};
static const GUID connectionSet = {STATIC_KSPROPSETID_Connection};
static const GUID pinSet = {STATIC_KSPROPSETID_Pin};
static const GUID streamInterface = {STATIC_KSINTERFACESETID_Standard};
static const GUID mediumSet = {STATIC_KSMEDIUMSETID_Standard};
static ULONG pinBuffer[16384];

typedef struct {
    char instance[512];
    char service[128];
    char ntmp[128];
    char desc[128];
    ULONG status, problem;
    DWORD cr;
    int started;
} DEVSTATE;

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

/* The devnode runs the named driver: its NT service, or on 9x the
   NTMPDriver its INF's HKR wrote (no service is registered there). */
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

/* Counts started devnodes for the driver, optionally limited to one instance ID prefix. */
static int FindDriver(const char *name, int print, const char *prefix)
{
    HDEVINFO set = SetupDiGetClassDevsA(NULL, NULL, NULL, DIGCF_ALLCLASSES | DIGCF_PRESENT);
    SP_DEVINFO_DATA d;
    DEVSTATE st;
    DWORD i;
    int n = 0;
    size_t prefixLen = prefix ? strlen(prefix) : 0;
    if (set == INVALID_HANDLE_VALUE)
        return 0;
    for (i = 0;; i++) {
        d.cbSize = sizeof(d);
        if (!SetupDiEnumDeviceInfo(set, i, &d))
            break;
        State(set, &d, &st);
        if (!RunsDriver(&st, name) || (prefixLen && _strnicmp(st.instance, prefix, prefixLen) != 0))
            continue;
        if (print)
            PrintState("DRIVER", &st);
        if (st.started)
            n++;
    }
    SetupDiDestroyDeviceInfoList(set);
    return n;
}

static void PrintBinding(HDEVINFO set, SP_DEVINFO_DATA *d, const DEVSTATE *st)
{
    char key[128], loader[128], inf[256], section[128];
    Prop(set, d, SPDRP_DRIVER, key, sizeof(key));
    DriverKeyValue(set, d, "DevLoader", loader, sizeof(loader));
    DriverKeyValue(set, d, "InfPath", inf, sizeof(inf));
    DriverKeyValue(set, d, "InfSection", section, sizeof(section));
    printf("G BIND id=%s|Driver=%s|DevLoader=%s|NTMPDriver=%s|InfPath=%s|InfSection=%s\n",
           st->instance, key, loader, st->ntmp, inf, section);
}

static int CmdShow(int binding)
{
    HDEVINFO set = SetupDiGetClassDevsA(NULL, NULL, NULL, DIGCF_ALLCLASSES | DIGCF_PRESENT);
    SP_DEVINFO_DATA d;
    DEVSTATE st;
    DWORD i, error;
    int cam = 0;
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
        if (strstr(up, CAMERA_ID) != NULL || (binding && RunsDriver(&st, "rdcuvdu"))) {
            PrintState("CAMNODE", &st);
            if (binding)
                PrintBinding(set, &d, &st);
            cam++;
        }
    }
    error = GetLastError();
    SetupDiDestroyDeviceInfoList(set);
    if (binding && error != ERROR_NO_MORE_ITEMS) {
        printf("G SHOW error=%lu\n", error);
        return 1;
    }
    printf("G SHOW camera_nodes=%d rdcuvdu_started=%d\n", cam, FindDriver("rdcuvdu", 1, NULL));
    return 0;
}

static void PrintSystemFile(const char *windows, const char *relative)
{
    char path[MAX_PATH];
    WIN32_FIND_DATAA file;
    HANDLE found;
    DWORD unused, size, error;
    LPVOID data;
    VS_FIXEDFILEINFO *version;
    UINT length;
    _snprintf(path, sizeof(path), "%s\\%s", windows, relative);
    path[sizeof(path) - 1] = 0;
    found = FindFirstFileA(path, &file);
    if (found == INVALID_HANDLE_VALUE) {
        error = GetLastError();
        printf("G FILE %s %s error=%lu\n", relative,
               error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND ? "absent" : "unread",
               error);
        return;
    }
    FindClose(found);
    if (file.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
        printf("G FILE %s unread directory\n", relative);
        return;
    }
    printf("G FILE %s present bytes=%I64u version=", relative,
           ((unsigned __int64)file.nFileSizeHigh << 32) | file.nFileSizeLow);
    size = GetFileVersionInfoSizeA(path, &unused);
    data = size ? malloc(size) : NULL;
    if (data && GetFileVersionInfoA(path, 0, size, data) &&
        VerQueryValueA(data, "\\", (LPVOID *)&version, &length) &&
        length >= sizeof(*version) && version->dwSignature == 0xfeef04bd) {
        printf("%u.%u.%u.%u\n", HIWORD(version->dwFileVersionMS), LOWORD(version->dwFileVersionMS),
               HIWORD(version->dwFileVersionLS), LOWORD(version->dwFileVersionLS));
    } else {
        printf("unread\n");
    }
    free(data);
}

static int CmdInstall(void)
{
    static const char *files[] = {
        "SYSTEM32\\DRIVERS\\STREAM.SYS", "SYSTEM32\\DRIVERS\\KS.SYS", "SYSTEM\\KSUSER.DLL",
        "SYSTEM\\VFWWDM32.DLL", "SYSTEM\\VFWWDM.DRV"
    };
    char windows[MAX_PATH];
    UINT i, n;
    n = GetWindowsDirectoryA(windows, sizeof(windows));
    if (!n || n >= sizeof(windows) - sizeof("SYSTEM32\\DRIVERS\\STREAM.SYS")) {
        printf("G FILE Windows directory unavailable\n");
    } else {
        for (i = 0; i < sizeof(files) / sizeof(files[0]); i++)
            PrintSystemFile(windows, files[i]);
    }
    return CmdShow(1);
}

static int CmdFind(const char *name, int seconds, const char *prefix)
{
    DWORD t0 = GetTickCount(), ms;
    int n;
    for (;;) {
        n = FindDriver(name, 0, prefix);
        ms = GetTickCount() - t0;
        if (n > 0 || ms >= (DWORD)seconds * 1000) {
            n = FindDriver(name, 1, prefix);
            if (n > 0 || ms >= (DWORD)seconds * 1000)
                break;
        }
        Sleep(3000);
    }
    printf("G FIND name=%s started=%d seconds=%lu", name, n, ms / 1000);
    if (prefix)
        printf(" id_prefix=%s", prefix);
    putchar('\n');
    return n > 0 ? 0 : 1;
}

static int CmdVfw(void)
{
    char name[128], ver[128];
    WORD i;
    int n = 0;
    for (i = 0; i < 10; i++) {
        name[0] = ver[0] = 0;
        if (capGetDriverDescriptionA(i, name, sizeof(name), ver, sizeof(ver))) {
            printf("G VFW %u name=%s version=%s\n", i, name, ver);
            n++;
        }
    }
    printf("G VFW drivers=%d\n", n);
    return 0;
}

/* ------------------------------------------------------------ KS */

static int Io(HANDLE h, DWORD code, PVOID in, DWORD ins, PVOID out, DWORD outs, DWORD *done, DWORD ms)
{
    OVERLAPPED ov;
    DWORD error, wait;
    BOOL ok;
    ZeroMemory(&ov, sizeof(ov));
    ov.hEvent = CreateEvent(NULL, TRUE, FALSE, NULL);
    if (!ov.hEvent)
        return 0;
    *done = 0;
    ok = DeviceIoControl(h, code, in, ins, out, outs, done, &ov);
    error = ok ? 0 : GetLastError();
    if (!ok && error == ERROR_IO_PENDING) {
        wait = WaitForSingleObject(ov.hEvent, ms);
        if (wait != WAIT_OBJECT_0) {
            printf("G KS IO deadline %lu ms: cancelled\n", ms);
            CancelIo(h);
            wait = WaitForSingleObject(ov.hEvent, 5000);
            if (wait != WAIT_OBJECT_0) {
                /* The request still holds the buffers: they are never
                   freed; the process's end retires it. */
                printf("G KS IO cancel did not retire\n");
                printf("G KS FAIL a request did not end\n");
                ExitProcess(3);
            }
            GetOverlappedResult(h, &ov, done, FALSE);
            CloseHandle(ov.hEvent);
            SetLastError(ERROR_TIMEOUT);
            return 0;
        }
        ok = GetOverlappedResult(h, &ov, done, FALSE);
        error = ok ? 0 : GetLastError();
    }
    CloseHandle(ov.hEvent);
    SetLastError(error);
    return ok != FALSE;
}

static int SetState(HANDLE pin, KSSTATE state)
{
    KSPROPERTY p;
    DWORD done = 0;
    int ok;
    ZeroMemory(&p, sizeof(p));
    p.Set = connectionSet;
    p.Id = KSPROPERTY_CONNECTION_STATE;
    p.Flags = KSPROPERTY_TYPE_SET;
    ok = Io(pin, IOCTL_KS_PROPERTY, &p, sizeof(p), &state, sizeof(state), &done, 10000);
    printf("G KS STATE %u ok=%d error=%lu\n", (unsigned)state, ok, ok ? 0 : GetLastError());
    return ok;
}

/* The capture filter whose devnode runs rdcuvdu: never another driver's. */
static HANDLE OpenOurFilter(void)
{
    HDEVINFO set = SetupDiGetClassDevsA(&captureCategory, NULL, NULL, DIGCF_DEVICEINTERFACE | DIGCF_PRESENT);
    SP_DEVICE_INTERFACE_DATA i;
    SP_DEVINFO_DATA d;
    BYTE space[4096];
    PSP_DEVICE_INTERFACE_DETAIL_DATA_A detail = (PSP_DEVICE_INTERFACE_DETAIL_DATA_A)space;
    DWORD index, needed;
    DEVSTATE st;
    HANDLE h = INVALID_HANDLE_VALUE;
    int seen = 0, ours = 0;
    if (set == INVALID_HANDLE_VALUE) {
        printf("G KS filter=0 interfaces=0 error=%lu\n", GetLastError());
        return h;
    }
    for (index = 0; index < 64; ++index) {
        ZeroMemory(&i, sizeof(i));
        i.cbSize = sizeof(i);
        if (!SetupDiEnumDeviceInterfaces(set, NULL, &captureCategory, index, &i))
            break;
        seen++;
        ZeroMemory(&d, sizeof(d));
        d.cbSize = sizeof(d);
        detail->cbSize = sizeof(*detail);
        if (!SetupDiGetDeviceInterfaceDetailA(set, &i, detail, sizeof(space), &needed, &d))
            continue;
        State(set, &d, &st);
        printf("G KS interface %lu service=%s ntmp=%s started=%d\n", index, st.service, st.ntmp, st.started);
        if (!RunsDriver(&st, "rdcuvdu"))
            continue;
        ours = 1;
        h = CreateFileA(detail->DevicePath, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                        NULL, OPEN_EXISTING, FILE_FLAG_OVERLAPPED, NULL);
        printf("G KS filter=%d interfaces=%d ours=1 open_error=%lu\n", h != INVALID_HANDLE_VALUE ? 1 : 0,
               seen, h != INVALID_HANDLE_VALUE ? 0 : GetLastError());
        break;
    }
    if (!ours)
        printf("G KS filter=0 interfaces=%d ours=0\n", seen);
    SetupDiDestroyDeviceInfoList(set);
    return h;
}

static void FourCC(DWORD v, char *out)
{
    int k;
    for (k = 0; k < 4; k++) {
        char c = (char)((v >> (8 * k)) & 0xff);
        out[k] = (c >= 0x20 && c < 0x7f) ? c : '?';
    }
    out[4] = 0;
}

/* List pin 0's ranges and copy the requested format and size to *pick. */
static int Ranges(HANDLE filter, DWORD w, DWORD h, DWORD fourcc, KS_DATARANGE_VIDEO *pick)
{
    KSP_PIN p;
    DWORD done = 0, k;
    KSMULTIPLE_ITEM *m = (KSMULTIPLE_ITEM *)pinBuffer;
    KSDATARANGE *it;
    int found = 0, yuy2 = 0, mjpg = 0, other = 0, ok;
    char cc[5];
    ZeroMemory(&p, sizeof(p));
    p.Property.Set = pinSet;
    p.Property.Id = KSPROPERTY_PIN_DATARANGES;
    p.Property.Flags = KSPROPERTY_TYPE_GET;
    p.PinId = 0;
    ZeroMemory(pinBuffer, sizeof(pinBuffer));
    ok = Io(filter, IOCTL_KS_PROPERTY, &p, sizeof(p), pinBuffer, sizeof(pinBuffer), &done, 10000);
    if (!ok || done < sizeof(*m) || m->Size > done || !m->Count) {
        printf("G KS ranges=0 ok=%d bytes=%lu error=%lu\n", ok, done, ok ? 0 : GetLastError());
        return 0;
    }
    it = (KSDATARANGE *)(m + 1);
    for (k = 0; k < m->Count; ++k) {
        if (it->FormatSize < sizeof(KSDATARANGE) || (BYTE *)it + it->FormatSize > (BYTE *)pinBuffer + done)
            break;
        FourCC(it->SubFormat.Data1, cc);
        if (it->SubFormat.Data1 == 0x32595559)
            yuy2++;
        else if (it->SubFormat.Data1 == 0x47504A4D)
            mjpg++;
        else
            other++;
        if (it->FormatSize >= sizeof(KS_DATARANGE_VIDEO)) {
            KS_DATARANGE_VIDEO *v = (KS_DATARANGE_VIDEO *)it;
            printf("G RANGE %lu %s %ldx%ld sample=%lu interval=%lu\n", k, cc,
                   v->VideoInfoHeader.bmiHeader.biWidth, v->VideoInfoHeader.bmiHeader.biHeight,
                   it->SampleSize, (DWORD)v->VideoInfoHeader.AvgTimePerFrame);
            if (!found && it->SubFormat.Data1 == fourcc &&
                (DWORD)v->VideoInfoHeader.bmiHeader.biWidth == w &&
                (DWORD)v->VideoInfoHeader.bmiHeader.biHeight == h) {
                CopyMemory(pick, v, sizeof(*pick));
                found = 1;
            }
        } else {
            printf("G RANGE %lu %s size=%lu\n", k, cc, it->FormatSize);
        }
        it = (KSDATARANGE *)((BYTE *)it + ((it->FormatSize + 7) & ~7UL));
    }
    printf("G KS ranges=%lu yuy2=%d mjpg=%d other=%d asked=%lux%lu advertised=%d\n",
           m->Count, yuy2, mjpg, other, w, h, found);
    return found;
}

/* All supported formats carry one luma value per pixel. */
static int CmdKs(DWORD w, DWORD h, int frames, DWORD fourcc)
{
    struct { KSPIN_CONNECT Pin; KS_DATAFORMAT_VIDEOINFOHEADER Format; } c;
    struct { KSP_PIN Pin; KSMULTIPLE_ITEM Ranges; KS_DATARANGE_VIDEO Range; } x;
    struct { KSSTREAM_HEADER h; KS_FRAME_INFO f; } rx;
    KS_DATARANGE_VIDEO range;
    KS_DATAFORMAT_VIDEOINFOHEADER got;
    HMODULE lib;
    CREATEPIN create;
    HANDLE filter, pin = NULL;
    DWORD done, result, bytes, n, j, pixels, prev = 0;
    PUCHAR data = NULL;
    int ok, good = 0, plausible = 0, changed = 0, closed = 1;

    if (frames < 1)
        frames = 1;
    if (frames > MAX_FRAMES)
        frames = MAX_FRAMES;
    filter = OpenOurFilter();
    if (filter == INVALID_HANDLE_VALUE) {
        printf("G KS FAIL no filter of rdcuvdu\n");
        return 1;
    }
    if (!Ranges(filter, w, h, fourcc, &range)) {
        printf("G KS FAIL the size asked for is not advertised in the requested format\n");
        CloseHandle(filter);
        return 1;
    }
    ZeroMemory(&x, sizeof(x));
    x.Pin.Property.Set = pinSet;
    x.Pin.Property.Id = KSPROPERTY_PIN_DATAINTERSECTION;
    x.Pin.Property.Flags = KSPROPERTY_TYPE_GET;
    x.Pin.PinId = 0;
    x.Ranges.Size = sizeof(x.Ranges) + sizeof(x.Range);
    x.Ranges.Count = 1;
    CopyMemory(&x.Range, &range, sizeof(x.Range));
    ZeroMemory(&got, sizeof(got));
    ok = Io(filter, IOCTL_KS_PROPERTY, &x, sizeof(x), &got, sizeof(got), &done, 10000);
    printf("G KS INTERSECT ok=%d bytes=%lu error=%lu format=%ldx%ld bits=%u compression=%08lx sample=%lu interval=%lu\n",
           ok, done, ok ? 0 : GetLastError(), got.VideoInfoHeader.bmiHeader.biWidth,
           got.VideoInfoHeader.bmiHeader.biHeight, (unsigned)got.VideoInfoHeader.bmiHeader.biBitCount,
           got.VideoInfoHeader.bmiHeader.biCompression, got.DataFormat.SampleSize,
           (DWORD)got.VideoInfoHeader.AvgTimePerFrame);
    pixels = w * h;
    if (!ok || done != sizeof(got) || !pixels || pixels / w != h ||
        got.VideoInfoHeader.bmiHeader.biCompression != fourcc ||
        (DWORD)got.VideoInfoHeader.bmiHeader.biWidth != w ||
        (DWORD)got.VideoInfoHeader.bmiHeader.biHeight != h ||
        pixels > got.DataFormat.SampleSize ||
        LumaOffset(pixels - 1, w, fourcc) >= got.DataFormat.SampleSize) {
        printf("G KS FAIL no intersection\n");
        CloseHandle(filter);
        return 1;
    }
    lib = LoadLibraryA("ksuser.dll");
    create = lib ? (CREATEPIN)GetProcAddress(lib, "KsCreatePin") : NULL;
    if (!create) {
        printf("G KS FAIL no KsCreatePin\n");
        CloseHandle(filter);
        if (lib)
            FreeLibrary(lib);
        return 1;
    }
    ZeroMemory(&c, sizeof(c));
    c.Pin.Interface.Set = streamInterface;
    c.Pin.Interface.Id = KSINTERFACE_STANDARD_STREAMING;
    c.Pin.Medium.Set = mediumSet;
    c.Pin.Medium.Id = KSMEDIUM_STANDARD_DEVIO;
    c.Pin.PinId = 0;
    c.Pin.Priority.PriorityClass = KSPRIORITY_NORMAL;
    /* Windows 2000 refused a zero subclass before any SRB (m1cap.c). */
    c.Pin.Priority.PrioritySubClass = 1;
    CopyMemory(&c.Format, &got, sizeof(got));
    bytes = got.DataFormat.SampleSize;
    result = create(filter, &c.Pin, GENERIC_READ, &pin);
    printf("G KS PIN result=%lu bytes=%lu\n", result, bytes);
    if (result || !pin) {
        printf("G KS FAIL no pin\n");
        CloseHandle(filter);
        FreeLibrary(lib);
        return 1;
    }
    data = (PUCHAR)HeapAlloc(GetProcessHeap(), 0, bytes);
    ok = data != NULL && SetState(pin, KSSTATE_ACQUIRE) && SetState(pin, KSSTATE_PAUSE) &&
         SetState(pin, KSSTATE_RUN);
    for (n = 0; ok && n < (DWORD)frames; ++n) {
        DWORD t0, ms, fnv = 2166136261UL, zero = 0, ymin = 255, ymax = 0, ysum = 0, distinct = 0;
        BYTE seen[256];
        int rok;
        ZeroMemory(&rx, sizeof(rx));
        ZeroMemory(data, bytes);
        ZeroMemory(seen, sizeof(seen));
        rx.h.Size = sizeof(rx);
        rx.h.FrameExtent = bytes;
        rx.h.Data = data;
        rx.h.PresentationTime.Numerator = rx.h.PresentationTime.Denominator = 1;
        t0 = GetTickCount();
        rok = Io(pin, IOCTL_KS_READ_STREAM, &rx, sizeof(rx), &rx, sizeof(rx), &done, READ_MS);
        ms = GetTickCount() - t0;
        if (rok && rx.h.DataUsed > 0 && rx.h.DataUsed <= bytes) {
            for (j = 0; j < rx.h.DataUsed; ++j) {
                fnv = (fnv ^ data[j]) * 16777619UL;
                if (!data[j])
                    zero++;
            }
            if (rx.h.DataUsed == bytes) {
                for (j = 0; j < pixels; ++j) {
                    BYTE y = data[LumaOffset(j, w, fourcc)];
                    if (y < ymin) ymin = y;
                    if (y > ymax) ymax = y;
                    ysum += y;
                    if (!seen[y]) { seen[y] = 1; distinct++; }
                }
            }
        }
        printf("G FRAME %lu ok=%d data=%lu expected=%lu ms=%lu fnv=%08lx zero=%lu ymin=%lu ymax=%lu ymean=%lu ydistinct=%lu luma=%s picture=%lu drops=%lu error=%lu\n",
               n + 1, rok, rx.h.DataUsed, bytes, ms, fnv, zero, ymin, ymax,
               ysum / pixels, distinct, rx.h.DataUsed == bytes && rok ? "scanned" : "skipped",
               (DWORD)rx.f.PictureNumber, (DWORD)rx.f.DropCount, rok ? 0 : GetLastError());
        if (!rok) {
            ok = 0;
            break;
        }
        if (rx.h.DataUsed == bytes) {
            good++;
            if (zero < bytes && ymax > ymin && distinct >= 8)
                plausible++;
            if (n > 0 && fnv != prev)
                changed++;
            prev = fnv;
        }
        /* The first frame's luma, 40 x 30 samples, for a picture on the host. */
        if (n == 0 && rx.h.DataUsed == bytes && w >= 40 && h >= 30) {
            DWORD r, col;
            char line[96];
            for (r = 0; r < 30; r++) {
                for (col = 0; col < 40; col++) {
                    DWORD y = r * h / 30, xx = col * w / 40;
                    sprintf(line + col * 2, "%02x", data[LumaOffset(y * w + xx, w, fourcc)]);
                }
                printf("G YROW %lu %s\n", r, line);
            }
        }
    }
    if (!SetState(pin, KSSTATE_STOP))
        closed = 0;
    if (!CloseHandle(pin))
        closed = 0;
    if (data)
        HeapFree(GetProcessHeap(), 0, data);
    if (!CloseHandle(filter))
        closed = 0;
    FreeLibrary(lib);
    printf("G KS frames=%lu good=%d plausible=%d changed=%d closed=%d\n", (DWORD)frames, good, plausible,
           changed, closed);
    ok = good == frames && plausible == frames && closed;
    printf("G KS %s\n", ok ? "PASS" : "FAIL");
    return ok ? 0 : 1;
}

static BOOL CALLBACK FindFinishButton(HWND button, LPARAM result)
{
    char cls[16], caption[32];
    DWORD copied;

    if (!IsWindowVisible(button) || !IsWindowEnabled(button) ||
        !GetClassNameA(button, cls, sizeof(cls)) || _stricmp(cls, "Button") != 0)
        return TRUE;
    /* GetWindowText cannot read controls owned by another process. */
    if (!SendMessageTimeoutA(button, WM_GETTEXT, sizeof(caption), (LPARAM)caption,
                             SMTO_ABORTIFHUNG, 250, &copied) || !copied)
        return TRUE;
    if (_stricmp(caption, "Finish") != 0 && _stricmp(caption, "&Finish") != 0)
        return TRUE;
    *(HWND *)result = button;
    return FALSE;
}

typedef struct {
    int open, clicks;
} FNH_STATE;

static BOOL CALLBACK FinishFnhWindow(HWND window, LPARAM context)
{
    FNH_STATE *state = (FNH_STATE *)context;
    HWND button = NULL, parent;
    char caption[64];

    if (!IsWindowVisible(window) || !GetWindowTextA(window, caption, sizeof(caption)) ||
        (_stricmp(caption, "Found New Hardware Wizard") != 0 &&
         _stricmp(caption, "Found New Hardware") != 0 &&
         _stricmp(caption, "Completing the Found New Hardware Wizard") != 0))
        return TRUE;
    ++state->open;
    if (!IsWindowEnabled(window))
        return TRUE;
    EnumChildWindows(window, FindFinishButton, (LPARAM)&button);
    /* Target Finish even when the wizard has lost keyboard focus. */
    if (button && (parent = GetParent(button)) != NULL &&
        PostMessageA(parent, WM_COMMAND, MAKEWPARAM(GetDlgCtrlID(button), BN_CLICKED),
                     (LPARAM)button))
        ++state->clicks;
    return TRUE;
}

static int CmdFinishFnh(void)
{
    FNH_STATE state = {0, 0};
    DWORD start = GetTickCount();
    int clear = 0;

    do {
        state.open = 0;
        if (!EnumWindows(FinishFnhWindow, (LPARAM)&state))
            break;
        /* Leave earlier pages for the E0 watcher and allow late pages to open. */
        clear = state.open ? 0 : clear + 1;
        if (clear == 2) {
            printf("G VIEW wizard=closed finish-clicks=%d\n", state.clicks);
            return 0;
        }
        Sleep(1000);
    } while (GetTickCount() - start < 90000);
    printf("G VIEW wizard=failed finish-clicks=%d\n", state.clicks);
    return 1;
}

int main(int argc, char **argv)
{
    setvbuf(stdout, NULL, _IONBF, 0);
    if (argc >= 2 && _stricmp(argv[1], "show") == 0)
        return CmdShow(0);
    if (argc >= 2 && _stricmp(argv[1], "install") == 0)
        return CmdInstall();
    if (argc >= 2 && _stricmp(argv[1], "ksprobe") == 0) {
        HANDLE filter = OpenOurFilter();
        if (filter == INVALID_HANDLE_VALUE)
            return 1;
        CloseHandle(filter);
        return 0;
    }
    if (argc == 4 && _stricmp(argv[1], "find") == 0)
        return CmdFind(argv[2], atoi(argv[3]), NULL);
    if (argc == 5 && argv[4][0] && _stricmp(argv[1], "find-id") == 0)
        return CmdFind(argv[2], atoi(argv[3]), argv[4]);
    if (argc == 2 && _stricmp(argv[1], "finish-fnh") == 0)
        return CmdFinishFnh();
    if (argc >= 2 && _stricmp(argv[1], "vfw") == 0)
        return CmdVfw();
    if ((argc == 5 || argc == 6) && _stricmp(argv[1], "ks") == 0) {
        DWORD fourcc = 0x32595559;
        if (argc == 6) {
            if (strlen(argv[5]) != 4)
                return 2;
            fourcc = mmioFOURCC(argv[5][0], argv[5][1], argv[5][2], argv[5][3]);
        }
        if (fourcc == 0x32595559 || fourcc == 0x59565955 || fourcc == 0x3231564E ||
            fourcc == 0x30323449 || fourcc == 0x3032344D || fourcc == 0x30303859)
            return CmdKs((DWORD)atol(argv[2]), (DWORD)atol(argv[3]), atoi(argv[4]), fourcc);
    }
    printf("usage: vidgd show | install | ksprobe | find <driver> <seconds> | "
           "find-id <driver> <seconds> <id-prefix> | finish-fnh | vfw | ks <w> <h> <frames> [fourcc]\n");
    return 2;
}
