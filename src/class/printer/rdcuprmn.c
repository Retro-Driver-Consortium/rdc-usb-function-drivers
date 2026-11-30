/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * rdcuprmn.c - rdcuprmn.dll, the Windows 98 print spooler port monitor of
 * the printer class driver (design record 0040, section 4.2; questions 790
 * and 867). Adapted from usb-wdm-free's src/print/usbprn/usbprnmn.c, commit
 * 8f8ad83c33aa0f3f916b4b37bfa3caf1bdbee30b; the port names, the device path
 * and the status mapping are the printer core's pure part, rdcuprco.c, and
 * the monitor's part with no system header is rdcuprmp.c.
 *
 * Ports USB001, USB002, ...: one per printer rdcuprn.sys has numbered. The
 * port list comes from the PortName values rdcuprn.sys writes into its
 * devnodes (HKLM\Enum\USB\<id>\<instance>), so a printer that is unplugged
 * keeps its port. Port USB00n opens \\.\USBPRN<n> for the length of a job
 * (StartDocPort to EndDocPort) and for brief status reads.
 *
 * Written from the Windows 98 DDK printer documentation ("Port Monitors",
 * "Required Functions", the AddPort ... WritePort reference pages) and its
 * header INC_WIN98_WINSPLP.H (the MONITOR table). No C run-time: kernel32,
 * user32, advapi32 and winspool.drv only.
 *
 * Copyright (C) 2026 Yeo Kheng Meng
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */
#include <windows.h>
#include <winspool.h>
#include "winsplp.h"        /* the 98 DDK's INC_WIN98_WINSPLP.H, read by the build */
#include "rdcuprdi.h"       /* the front end's requests */
#include "rdcuprgw.h"
#include "rdcuprmp.h"       /* this monitor's part with no system header */
#include "rdcuprco.h"       /* the printer core's pure part */

#define RDCUPM_MONITOR_NAME "USB Printer Port (RDC)"
#define RDCUPM_PORT_DESC    "USB printer port"
#define RDCUPM_SETTINGS_KEY "System\\CurrentControlSet\\Control\\Print\\Monitors\\" RDCUPM_MONITOR_NAME
#define RDCUPM_RESET_VALUE  "RdcUsbPrinterResetOnCancel"
#define RDCUPM_MAGIC        0x504E4D52UL    /* 'RMNP' */

static HINSTANCE g_Inst;

typedef struct RDCUPM_PORT {
    DWORD   Magic;
    DWORD   Number;             /* n of USB00n */
    HANDLE  Dev;                /* INVALID_HANDLE_VALUE when closed */
    DWORD   JobId;
    BOOL    InJob;
    DWORD   WriteMs, ReadMs;    /* what the driver is given */
    DWORD   CtoWriteMs;         /* SetPortTimeOuts' write timeout; 0 = none given */
    DWORD   RetryMs;            /* the printer's "Transmission retry"; 0 = unknown */
    char    Printer[260];
} RDCUPM_PORT;

/* ---- trace (test flavour only: RDCUPM_TRACE appends to RDCUPMN.LOG in the
   Windows folder) ------------------------------------------------------------ */

#if defined(RDCUPM_TRACE)
static void PmTrace(const char *fmt, DWORD a, DWORD b)
{
    char path[MAX_PATH], line[256];
    DWORD n, w, len;
    HANDLE h;

    len = GetWindowsDirectoryA(path, MAX_PATH - 13);
    if (len == 0 || len > MAX_PATH - 13)
        return;
    if (path[len - 1] != '\\')
        path[len++] = '\\';
    lstrcpyA(path + len, "RDCUPMN.LOG");
    h = CreateFileA(path, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                    NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE)
        return;
    n = (DWORD)wsprintfA(line, fmt, a, b);
    line[n++] = '\r';
    line[n++] = '\n';
    SetFilePointer(h, 0, NULL, FILE_END);
    WriteFile(h, line, n, &w, NULL);
    CloseHandle(h);
}
#define PMT(f, a, b) PmTrace(f, (DWORD)(a), (DWORD)(b))
#else
#define PMT(f, a, b) ((void)0)
#endif

/* ---- small helpers -------------------------------------------------------- */

static void PmZero(void *p, DWORD n)
{
    BYTE *b = (BYTE *)p;
    while (n--)
        *b++ = 0;
}

static RDCUPM_PORT *PmPort(HANDLE h)
{
    RDCUPM_PORT *p = (RDCUPM_PORT *)h;
    return (p && p->Magic == RDCUPM_MAGIC) ? p : NULL;
}

static HANDLE PmOpenDevice(DWORD n, BOOL write)
{
    return RdcuPrOpen(n, write);
}

static BOOL PmIoctl(HANDLE h, DWORD code, void *in, DWORD inLen, void *out, DWORD outLen, DWORD *got)
{
    DWORD dummy = 0;
    return RdcuPrControl(h, code, in, inLen, out, outLen, got ? got : &dummy);
}

static void PmSendTimeouts(RDCUPM_PORT *p)
{
    RDCUPR_TIMEOUTS t;

    t.WriteMs = p->WriteMs;
    t.ReadMs = p->ReadMs;
    if (p->Dev != INVALID_HANDLE_VALUE)
        PmIoctl(p->Dev, RDCUPR_IOCTL_SET_TIMEOUTS, &t, sizeof(t), NULL, 0, NULL);
}

static void PmClose(RDCUPM_PORT *p)
{
    if (p->Dev != INVALID_HANDLE_VALUE) {
        RdcuPrClose(p->Dev);
        p->Dev = INVALID_HANDLE_VALUE;
    }
}

static BOOL PmEnsureOpen(RDCUPM_PORT *p)
{
    if (p->Dev != INVALID_HANDLE_VALUE)
        return TRUE;
    p->Dev = PmOpenDevice(p->Number, TRUE);
    PMT("open USB%03lu: %lu", p->Number, p->Dev != INVALID_HANDLE_VALUE);
    if (p->Dev == INVALID_HANDLE_VALUE)
        return FALSE;
    PmSendTimeouts(p);
    return TRUE;
}

/* The monitor's own settings, under its Monitors key, written by the INF. */
static DWORD PmReadSetting(const char *name, DWORD def)
{
    HKEY k;
    DWORD v = def, type = 0, size = sizeof(v);

    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, RDCUPM_SETTINGS_KEY, 0, KEY_READ, &k) != ERROR_SUCCESS)
        return def;
    if (RegQueryValueExA(k, name, NULL, &type, (BYTE *)&v, &size) != ERROR_SUCCESS ||
        type != REG_DWORD || size != sizeof(v))
        v = def;
    RegCloseKey(k);
    return v;
}

static void PmWriteSetting(const char *name, DWORD v)
{
    HKEY k;
    DWORD disp;

    if (RegCreateKeyExA(HKEY_LOCAL_MACHINE, RDCUPM_SETTINGS_KEY, 0, NULL, 0, KEY_WRITE, NULL,
                        &k, &disp) != ERROR_SUCCESS)
        return;
    RegSetValueExA(k, name, 0, REG_DWORD, (const BYTE *)&v, sizeof(v));
    RegCloseKey(k);
}

/* ---- the port list (design record 0040, section 4.2) --------------------- */

/* Whether the devnode's driver (Services\Class\<Driver>) is rdcuprn.sys. */
static BOOL PmIsOurs(HKEY inst)
{
    char drv[128], path[200], mp[64];
    DWORD type, size = sizeof(drv);
    HKEY k;
    BOOL ours = FALSE;

    if (RegQueryValueExA(inst, "Driver", NULL, &type, (BYTE *)drv, &size) != ERROR_SUCCESS ||
        type != REG_SZ || size < 2 || size > sizeof(drv) - 1)
        return FALSE;
    drv[size] = 0;
    wsprintfA(path, "System\\CurrentControlSet\\Services\\Class\\%s", drv);
    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, path, 0, KEY_READ, &k) != ERROR_SUCCESS)
        return FALSE;
    size = sizeof(mp);
    if (RegQueryValueExA(k, "NTMPDriver", NULL, &type, (BYTE *)mp, &size) == ERROR_SUCCESS &&
        type == REG_SZ && size >= 2 && size < sizeof(mp)) {
        mp[size] = 0;
        ours = lstrcmpiA(mp, "RDCUPRN.SYS") == 0;
    }
    RegCloseKey(k);
    return ours;
}

/* Marks in used[] every port number an rdcuprn.sys devnode names. */
static void PmScanPorts(BYTE used[RDCUPR_PORT_MAX / 8 + 1])
{
    HKEY root, id, inst;
    char n0[260], n1[260], pn[16];
    DWORD i0, i1, size, type, budget = 2048;

    RdcuPmClear(used);
    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, "Enum\\USB", 0, KEY_READ, &root) != ERROR_SUCCESS)
        return;
    for (i0 = 0; budget && RegEnumKeyA(root, i0, n0, sizeof(n0)) == ERROR_SUCCESS; i0++) {
        if (RegOpenKeyExA(root, n0, 0, KEY_READ, &id) != ERROR_SUCCESS)
            continue;
        for (i1 = 0; budget && RegEnumKeyA(id, i1, n1, sizeof(n1)) == ERROR_SUCCESS; i1++, budget--) {
            DWORD n;
            if (RegOpenKeyExA(id, n1, 0, KEY_READ, &inst) != ERROR_SUCCESS)
                continue;
            size = sizeof(pn) - 1;
            if (RegQueryValueExA(inst, "PortName", NULL, &type, (BYTE *)pn, &size) == ERROR_SUCCESS &&
                type == REG_SZ && size >= 1) {
                pn[size] = 0;
                n = RdcuPrParsePortName(pn, (DWORD)lstrlenA(pn));
                if (n && PmIsOurs(inst))
                    RdcuPmMark(used, n);
            }
            RegCloseKey(inst);
        }
        RegCloseKey(id);
    }
    RegCloseKey(root);
}

static BOOL WINAPI PmEnumPorts(LPSTR pName, DWORD Level, LPBYTE pPorts, DWORD cbBuf,
                               LPDWORD pcbNeeded, LPDWORD pcReturned)
{
    BYTE used[RDCUPR_PORT_MAX / 8 + 1];
    DWORD n, count, need, fixed, str, i;
    LPSTR end;
    char name[8];

    UNREFERENCED_PARAMETER(pName);
    if (pcbNeeded)
        *pcbNeeded = 0;
    if (pcReturned)
        *pcReturned = 0;
    if (Level != 1 && Level != 2) {
        SetLastError(ERROR_INVALID_LEVEL);
        return FALSE;
    }
    PmScanPorts(used);
    count = RdcuPmCount(used);
    fixed = Level == 1 ? sizeof(PORT_INFO_1A) : sizeof(PORT_INFO_2A);
    str = 7 + (Level == 2 ? sizeof(RDCUPM_MONITOR_NAME) + sizeof(RDCUPM_PORT_DESC) : 0);
    need = count * (fixed + str);
    if (pcbNeeded)
        *pcbNeeded = need;
    PMT("EnumPorts level %lu: %lu ports", Level, count);
    if (cbBuf < need || (need && pPorts == NULL)) {
        SetLastError(ERROR_INSUFFICIENT_BUFFER);
        return FALSE;
    }
    end = (LPSTR)pPorts + cbBuf;
    for (n = 1, i = 0; n <= RDCUPR_PORT_MAX; n++) {
        if (!RdcuPmUsed(used, n))
            continue;
        RdcuPrPortName(n, name);
        end -= 7;
        lstrcpyA(end, name);
        if (Level == 1) {
            ((PORT_INFO_1A *)pPorts)[i].pName = end;
        } else {
            PORT_INFO_2A *p2 = &((PORT_INFO_2A *)pPorts)[i];
            p2->pPortName = end;
            end -= sizeof(RDCUPM_MONITOR_NAME);
            lstrcpyA(end, RDCUPM_MONITOR_NAME);
            p2->pMonitorName = end;
            end -= sizeof(RDCUPM_PORT_DESC);
            lstrcpyA(end, RDCUPM_PORT_DESC);
            p2->pDescription = end;
            p2->fPortType = PORT_TYPE_WRITE | PORT_TYPE_READ;
            p2->Reserved = 0;
        }
        i++;
    }
    if (pcReturned)
        *pcReturned = count;
    return TRUE;
}

/* ---- the job (design record 0040, section 4.2) --------------------------- */

static BOOL WINAPI PmOpenPort(LPSTR pName, PHANDLE pHandle)
{
    DWORD n = pName ? RdcuPrParsePortName(pName, (DWORD)lstrlenA(pName)) : 0;
    RDCUPM_PORT *p;

    PMT("OpenPort USB%03lu", n, 0);
    if (n == 0 || pHandle == NULL) {
        SetLastError(ERROR_INVALID_NAME);
        return FALSE;
    }
    p = (RDCUPM_PORT *)LocalAlloc(LPTR, sizeof(RDCUPM_PORT));
    if (p == NULL) {
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return FALSE;
    }
    p->Magic = RDCUPM_MAGIC;
    p->Number = n;
    p->Dev = INVALID_HANDLE_VALUE;
    p->WriteMs = RDCUPM_WRITE_DEFAULT_MS;
    p->ReadMs = RDCUPM_READ_DEFAULT_MS;
    *pHandle = (HANDLE)p;
    return TRUE;
}

static BOOL WINAPI PmClosePort(HANDLE hPort)
{
    RDCUPM_PORT *p = PmPort(hPort);

    if (p == NULL) {
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }
    PMT("ClosePort USB%03lu", p->Number, 0);
    PmClose(p);
    p->Magic = 0;
    LocalFree(p);
    return TRUE;
}

/*
 * Opens the device for the job. A printer that is not connected does not
 * fail the job here: WritePort fails, and the spooler's retry dialog lets
 * the user plug it in.
 */
static BOOL WINAPI PmStartDocPort(HANDLE hPort, LPSTR pPrinterName, DWORD JobId, DWORD Level,
                                  LPBYTE pDocInfo)
{
    RDCUPM_PORT *p = PmPort(hPort);

    UNREFERENCED_PARAMETER(Level);
    UNREFERENCED_PARAMETER(pDocInfo);
    if (p == NULL) {
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }
    p->JobId = JobId;
    p->InJob = TRUE;
    p->Printer[0] = 0;
    p->RetryMs = 0;
    if (pPrinterName) {
        HANDLE pr = NULL;
        lstrcpynA(p->Printer, pPrinterName, sizeof(p->Printer));
        if (OpenPrinterA(p->Printer, &pr, NULL)) {
            BYTE buf[1024];
            DWORD need = 0;
            if (GetPrinterA(pr, 5, buf, sizeof(buf), &need))
                p->RetryMs = RdcuPmRetryMs(((PRINTER_INFO_5A *)buf)->TransmissionRetryTimeout);
            ClosePrinter(pr);
        }
    }
    p->WriteMs = RdcuPmWriteMs(p->RetryMs, p->CtoWriteMs);
    PMT("StartDocPort USB%03lu job %lu", p->Number, JobId);
    PMT("write timeout %lu ms (transmission retry %lu ms)", p->WriteMs, p->RetryMs);
    PmEnsureOpen(p);
    return TRUE;
}

/*
 * One WriteFile. A write that moved some bytes returns TRUE with them (the
 * spooler sends the rest); one that moved none fails with the reason from
 * the status byte (design record 0040, section 4.2; usbprn's printing.md
 * 7.1), and the spooler shows its retry dialog. A failed WriteFile also
 * moved none: the front end completes every write that moved bytes as
 * success, short (design record 0040, section 4.2), so no accepted byte is
 * lost to a retry.
 */
static BOOL WINAPI PmWritePort(HANDLE hPort, LPBYTE pBuffer, DWORD cbBuf, LPDWORD pcbWritten)
{
    RDCUPM_PORT *p = PmPort(hPort);
    DWORD done = 0;
    RDCUPR_INFO info;
    DWORD e;

    if (pcbWritten)
        *pcbWritten = 0;
    if (p == NULL) {
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }
    if (cbBuf == 0)
        return TRUE;
    if (!PmEnsureOpen(p)) {
        PMT("WritePort USB%03lu: no device", p->Number, 0);
        SetLastError(ERROR_NOT_READY);
        return FALSE;
    }
    if (!RdcuPrData(p->Dev, TRUE, pBuffer, cbBuf, &done)) {
        /* A failed WriteFile moved no byte (the front end completes a write
           that moved bytes as success, short); nothing accepted is lost.
           The device is gone or stopped: Retry reopens the handle. */
        PMT("WritePort USB%03lu: WriteFile failed %lu", p->Number, GetLastError());
        PmClose(p);
        SetLastError(ERROR_NOT_READY);
        return FALSE;
    }
    if (pcbWritten)
        *pcbWritten = done;
    if (done > 0)
        return TRUE;
    PmZero(&info, sizeof(info));
    if (PmIoctl(p->Dev, RDCUPR_IOCTL_GET_INFO, NULL, 0, &info, sizeof(info), NULL))
        e = RdcuPmError(RdcuPrStatusError((info.Flags & RDCUPR_F_STATUS_VALID) != 0, info.LastStatus));
    else
        e = RdcuPmError(RDCUPR_ERR_TIMEOUT);
    PMT("WritePort USB%03lu: nothing moved, status %02lx", p->Number, info.LastStatus);
    SetLastError(e);
    return FALSE;
}

static BOOL WINAPI PmReadPort(HANDLE hPort, LPBYTE pBuffer, DWORD cbBuffer, LPDWORD pcbRead)
{
    RDCUPM_PORT *p = PmPort(hPort);
    RDCUPR_TIMEOUTS t;
    HANDLE h;
    DWORD got = 0;
    BOOL ok;

    if (pcbRead)
        *pcbRead = 0;
    if (p == NULL) {
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }
    /* A handle of its own: a language monitor reads from another thread
       while WritePort and EndDocPort may close the job's handle. */
    h = PmOpenDevice(p->Number, FALSE);
    if (h == INVALID_HANDLE_VALUE) {
        SetLastError(ERROR_NOT_READY);
        return FALSE;
    }
    t.WriteMs = p->WriteMs;
    t.ReadMs = p->ReadMs;
    PmIoctl(h, RDCUPR_IOCTL_SET_TIMEOUTS, &t, sizeof(t), NULL, 0, NULL);
    ok = RdcuPrData(h, FALSE, pBuffer, cbBuffer, &got);
    RdcuPrClose(h);
    PMT("ReadPort USB%03lu: %lu bytes", p->Number, ok ? got : 0);
    if (!ok || got == 0) {
        SetLastError(ok ? ERROR_TIMEOUT : ERROR_NOT_READY);
        return FALSE;
    }
    if (pcbRead)
        *pcbRead = got;
    return TRUE;
}

/*
 * Ends the job: a job deleted while printing gets SOFT_RESET when the
 * "reset on cancel" setting is on (off by default); the handle is closed and
 * the job deleted from the queue (printer_0rat: the port monitor calls
 * SetJob when the job is done).
 */
static BOOL WINAPI PmEndDocPort(HANDLE hPort)
{
    RDCUPM_PORT *p = PmPort(hPort);
    HANDLE pr = NULL;
    BOOL deleting = FALSE;

    if (p == NULL) {
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }
    if (p->Printer[0] && OpenPrinterA(p->Printer, &pr, NULL)) {
        BYTE buf[1024];
        DWORD need = 0;
        if (GetJobA(pr, p->JobId, 1, buf, sizeof(buf), &need)) {
            deleting = (((JOB_INFO_1A *)buf)->Status & JOB_STATUS_DELETING) != 0;
        } else if (need > sizeof(buf)) {
            /* long document or user names: the structure with its strings */
            BYTE *big = (BYTE *)LocalAlloc(LMEM_FIXED, need);
            if (big) {
                if (GetJobA(pr, p->JobId, 1, big, need, &need))
                    deleting = (((JOB_INFO_1A *)big)->Status & JOB_STATUS_DELETING) != 0;
                LocalFree(big);
            }
        }
    }
    if (deleting && p->Dev != INVALID_HANDLE_VALUE && PmReadSetting(RDCUPM_RESET_VALUE, 0)) {
        PMT("EndDocPort USB%03lu: job deleted, soft reset", p->Number, 0);
        PmIoctl(p->Dev, RDCUPR_IOCTL_SOFT_RESET, NULL, 0, NULL, 0, NULL);
    }
    PmClose(p);
    if (pr) {
        SetJobA(pr, p->JobId, 0, NULL, JOB_CONTROL_CANCEL);
        ClosePrinter(pr);
    }
    PMT("EndDocPort USB%03lu job %lu", p->Number, p->JobId);
    p->InJob = FALSE;
    return TRUE;
}

static BOOL WINAPI PmSetPortTimeOuts(HANDLE hPort, LPCOMMTIMEOUTS lpCTO, DWORD reserved)
{
    RDCUPM_PORT *p = PmPort(hPort);

    UNREFERENCED_PARAMETER(reserved);
    if (p == NULL || lpCTO == NULL) {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    p->CtoWriteMs = lpCTO->WriteTotalTimeoutConstant;
    p->WriteMs = RdcuPmWriteMs(p->RetryMs, p->CtoWriteMs);
    p->ReadMs = RdcuPmReadMs(lpCTO->ReadTotalTimeoutConstant);
    PMT("SetPortTimeOuts write %lu read %lu", p->WriteMs, p->ReadMs);
    PmSendTimeouts(p);
    return TRUE;
}

/* No IEEE 1284 control codes are documented: the language monitor falls
   back to ReadPort. */
static BOOL WINAPI PmGetPrinterDataFromPort(HANDLE hPort, DWORD ControlID, LPSTR pValueName,
                                            LPSTR lpInBuffer, DWORD cbInBuffer, LPSTR lpOutBuffer,
                                            DWORD cbOutBuffer, LPDWORD lpcbReturned)
{
    UNREFERENCED_PARAMETER(hPort);
    UNREFERENCED_PARAMETER(ControlID);
    UNREFERENCED_PARAMETER(pValueName);
    UNREFERENCED_PARAMETER(lpInBuffer);
    UNREFERENCED_PARAMETER(cbInBuffer);
    UNREFERENCED_PARAMETER(lpOutBuffer);
    UNREFERENCED_PARAMETER(cbOutBuffer);
    PMT("GetPrinterDataFromPort ControlID %lu", ControlID, 0);
    if (lpcbReturned)
        *lpcbReturned = 0;
    SetLastError(ERROR_INVALID_FUNCTION);
    return FALSE;
}

/* ---- port management ------------------------------------------------------ */

static BOOL WINAPI PmAddPort(LPSTR pName, HWND hWnd, LPSTR pMonitorName)
{
    UNREFERENCED_PARAMETER(pName);
    UNREFERENCED_PARAMETER(pMonitorName);
    MessageBoxA(hWnd, "USB printer ports are added by themselves when a USB printer is "
                "connected: USB001 for the first printer, USB002 for the second, and so on.",
                RDCUPM_MONITOR_NAME, MB_OK | MB_ICONINFORMATION);
    SetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

static BOOL WINAPI PmDeletePort(LPSTR pName, HWND hWnd, LPSTR pPortName)
{
    UNREFERENCED_PARAMETER(pName);
    UNREFERENCED_PARAMETER(pPortName);
    MessageBoxA(hWnd, "A USB printer port stays while Windows knows its printer. To remove it, "
                "remove the printer's USB device in Device Manager.",
                RDCUPM_MONITOR_NAME, MB_OK | MB_ICONINFORMATION);
    SetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

static BOOL WINAPI PmConfigurePort(LPSTR pName, HWND hWnd, LPSTR pPortName)
{
    DWORD n = pPortName ? RdcuPrParsePortName(pPortName, (DWORD)lstrlenA(pPortName)) : 0;
    char text[512], name[8];
    const char *state = "not connected";
    RDCUPR_INFO info;
    HANDLE h;
    DWORD reset = PmReadSetting(RDCUPM_RESET_VALUE, 0);
    BYTE st = 0;

    UNREFERENCED_PARAMETER(pName);
    if (n == 0) {
        SetLastError(ERROR_INVALID_NAME);
        return FALSE;
    }
    RdcuPrPortName(n, name);
    PmZero(&info, sizeof(info));
    h = PmOpenDevice(n, FALSE);
    if (h != INVALID_HANDLE_VALUE) {
        PmIoctl(h, RDCUPR_IOCTL_GET_INFO, NULL, 0, &info, sizeof(info), NULL);
        if (PmIoctl(h, RDCUPR_IOCTL_GET_LPT_STATUS, NULL, 0, &st, 1, NULL)) {
            switch (RdcuPrStatusError(1, st)) {
            case RDCUPR_ERR_PAPER:   state = "out of paper"; break;
            case RDCUPR_ERR_FAULT:   state = "error"; break;
            case RDCUPR_ERR_OFFLINE: state = "offline"; break;
            default:                 state = "ready"; break;
            }
        } else {
            state = "connected, no status";
        }
        RdcuPrClose(h);
    }
    info.Description[sizeof(info.Description) - 1] = 0;
    wsprintfA(text, "Port %s\r\nPrinter: %s\r\nStatus: %s\r\n\r\n"
              "Reset the printer when a job is cancelled: %s\r\n"
              "Change this setting (it applies to every USB printer port)?",
              name, info.Description[0] ? info.Description : "(not connected)", state,
              reset ? "On" : "Off");
    if (MessageBoxA(hWnd, text, RDCUPM_MONITOR_NAME, MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) == IDYES)
        PmWriteSetting(RDCUPM_RESET_VALUE, reset ? 0 : 1);
    return TRUE;
}

/* ---- entry points --------------------------------------------------------- */

static MONITOR g_Monitor = {
    PmEnumPorts,
    PmOpenPort,
    NULL,                       /* OpenPortEx: language monitors only */
    PmStartDocPort,
    PmWritePort,
    PmReadPort,
    PmEndDocPort,
    PmClosePort,
    PmAddPort,
    PmConfigurePort,
    PmDeletePort,
    PmGetPrinterDataFromPort,
    PmSetPortTimeOuts,
};

BOOL WINAPI InitializeMonitorEx(LPTSTR pRegisterRoot, LPMONITOR pMonitor)
{
    UNREFERENCED_PARAMETER(pRegisterRoot);
    PMT("InitializeMonitorEx", 0, 0);
    if (pMonitor == NULL) {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    *pMonitor = g_Monitor;
    return TRUE;
}

/*
 * RUNDLL32 RDCUPRMN.DLL,InstallMonitor - registers the monitor with the
 * running spooler (AddMonitor), so its ports appear without a restart. The
 * installer runs it once after the install; the INF writes the monitor's key
 * and the setting for the next start.
 */
void CALLBACK InstallMonitor(HWND hwnd, HINSTANCE hinst, LPSTR cmd, int show)
{
    MONITOR_INFO_2A mi;
    BOOL ok;

    UNREFERENCED_PARAMETER(hwnd);
    UNREFERENCED_PARAMETER(hinst);
    UNREFERENCED_PARAMETER(cmd);
    UNREFERENCED_PARAMETER(show);
    mi.pName = RDCUPM_MONITOR_NAME;
    mi.pEnvironment = "Windows 4.0";  /* 98: NULL is refused (ERROR_INVALID_ENVIRONMENT) */
    mi.pDLLName = "RDCUPRMN.DLL";
    ok = AddMonitorA(NULL, 2, (LPBYTE)&mi);
    PMT("AddMonitor: %lu (%lu)", ok, ok ? 0 : GetLastError());
}

BOOL WINAPI DllEntryPoint(HINSTANCE hinst, DWORD reason, LPVOID reserved)
{
    UNREFERENCED_PARAMETER(reserved);
    if (reason == DLL_PROCESS_ATTACH) {
        g_Inst = hinst;
        DisableThreadLibraryCalls(hinst);
    }
    return TRUE;
}
