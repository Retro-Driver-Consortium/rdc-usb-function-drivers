/*
 * rdcuspt.c - the pass-through probe of the class guest rig's UAS leg
 * (tests/guests/winwdm/README.md, case uasf2). Test code only. A Win32
 * console program for Windows 2000 and XP (32-bit), built with MSVC 6.0 with
 * no C run time (build-rdcuspt.cmd). Every line it writes goes to its
 * standard output, which the guest's leg sends to COM1; each line starts
 * "PT ".
 *
 *   rdcuspt X:   the drive letter of the UAS unit's volume (the letter the
 *                leg found TESTDATA.BIN on)
 *
 * The steps, each one line:
 *   PT open X: ok | fail ERR
 *   PT scsi-inquiry-buffered  IOCTL_SCSI_PASS_THROUGH, an INQUIRY (12h)
 *   PT scsi-inquiry-direct    IOCTL_SCSI_PASS_THROUGH_DIRECT, the same
 *   PT ata-identify           IOCTL_ATA_PASS_THROUGH, IDENTIFY DEVICE (ECh)
 *   PT ata-identify-direct    IOCTL_ATA_PASS_THROUGH_DIRECT, the same
 *   PT smart-status           IOCTL_ATA_PASS_THROUGH, SMART RETURN STATUS
 *                             (B0h, feature DAh, 4Fh/C2h)
 *   PT smart-version          SMART_GET_VERSION on \\.\PhysicalDriveN, N from
 *                             IOCTL_STORAGE_GET_DEVICE_NUMBER
 * Each line: "ioctl=1|0 err=<win32 error> ..." and, for the SCSI steps,
 * "scsi=<status hex> type=<hex> vendor=<8> product=<16>", for the ATA steps
 * "error=<hex> status=<hex> count=<hex>" (the task file the driver gave
 * back) and "id=<hex word 0> <hex word 60>" of IDENTIFY's data when it came.
 * The probe decides nothing: the rig's checks (stochecks.py, uasf2_checks)
 * read these lines.
 *
 * The exit code: 0 every step ran (whether its result is a pass is the
 * rig's), 1 the volume could not be opened, 2 a usage error.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

/* ---- the structures and codes of ntddscsi.h and winioctl.h, here because
   MSVC 6.0's headers do not have the ATA forms; 32-bit layouts ---------------- */

#define PT_IOCTL_SCSI_PASS_THROUGH          0x0004D004UL
#define PT_IOCTL_SCSI_PASS_THROUGH_DIRECT   0x0004D014UL
#define PT_IOCTL_ATA_PASS_THROUGH           0x0004D02CUL
#define PT_IOCTL_ATA_PASS_THROUGH_DIRECT    0x0004D030UL
#define PT_IOCTL_STORAGE_GET_DEVICE_NUMBER  0x002D1080UL
#define PT_SMART_GET_VERSION                0x00074080UL

#define PT_ATA_DRDY_REQUIRED 0x01
#define PT_ATA_DATA_IN       0x02

typedef struct {
    USHORT Length;
    UCHAR  ScsiStatus, PathId, TargetId, Lun, CdbLength, SenseInfoLength, DataIn;
    ULONG  DataTransferLength, TimeOutValue;
    ULONG  DataBufferOffset;
    ULONG  SenseInfoOffset;
    UCHAR  Cdb[16];
} PT_SPT;

typedef struct {
    USHORT Length;
    UCHAR  ScsiStatus, PathId, TargetId, Lun, CdbLength, SenseInfoLength, DataIn;
    ULONG  DataTransferLength, TimeOutValue;
    PVOID  DataBuffer;
    ULONG  SenseInfoOffset;
    UCHAR  Cdb[16];
} PT_SPTD;

typedef struct {
    PT_SPT Spt;
    ULONG  Filler;
    UCHAR  Sense[32];
    UCHAR  Data[512];
} PT_SPT_BUF;

typedef struct {
    PT_SPTD Spt;
    ULONG   Filler;
    UCHAR   Sense[32];
} PT_SPTD_BUF;

typedef struct {
    USHORT Length;
    USHORT AtaFlags;
    UCHAR  PathId, TargetId, Lun, ReservedAsUchar;
    ULONG  DataTransferLength, TimeOutValue, ReservedAsUlong;
    ULONG  DataBufferOffset;
    UCHAR  PreviousTaskFile[8];
    UCHAR  CurrentTaskFile[8];
} PT_ATA;

typedef struct {
    PT_ATA Ata;
    UCHAR  Data[512];
} PT_ATA_BUF;

typedef struct {
    PT_ATA Ata;
    ULONG  Filler;
} PT_ATAD_HEAD;

typedef struct { ULONG DeviceType, DeviceNumber, PartitionNumber; } PT_DEVNUM;

/* ---- output -------------------------------------------------------------- */

static HANDLE g_Out;

static void Put(const char *s)
{
    DWORD n = 0, w;
    while (s[n]) n++;
    WriteFile(g_Out, s, n, &w, NULL);
}

static void PutDec(DWORD v)
{
    char b[12];
    int i = 11;
    b[i] = 0;
    if (v == 0) { b[--i] = '0'; }
    while (v) { b[--i] = (char)('0' + v % 10); v /= 10; }
    Put(b + i);
}

static void PutHex(DWORD v, int digits)
{
    char b[9];
    int i;
    for (i = digits - 1; i >= 0; i--) { b[i] = "0123456789abcdef"[v & 15]; v >>= 4; }
    b[digits] = 0;
    Put(b);
}

static void PutText(const UCHAR *s, int n)
{
    char b[40];
    int i;
    for (i = 0; i < n && i < 39; i++) { b[i] = (s[i] >= 32 && s[i] < 127) ? (char)s[i] : '.'; }
    b[i] = 0;
    Put(b);
}

static void Head(const char *step, BOOL ok, DWORD err)
{
    Put("PT "); Put(step);
    Put(" ioctl="); Put(ok ? "1" : "0");
    Put(" err="); PutDec(ok ? 0 : err);
}

/* ---- the steps -------------------------------------------------------------- */

static void Inquiry(const char *step, HANDLE h, BOOL direct)
{
    static PT_SPT_BUF b;
    static PT_SPTD_BUF d;
    static UCHAR data[96];
    DWORD got = 0, err;
    BOOL ok;
    UCHAR *inq;
    UCHAR scsi;

    if (!direct) {
        ZeroMemory(&b, sizeof(b));
        b.Spt.Length = sizeof(PT_SPT);
        b.Spt.CdbLength = 6;
        b.Spt.SenseInfoLength = 32;
        b.Spt.DataIn = 1;
        b.Spt.DataTransferLength = 96;
        b.Spt.TimeOutValue = 10;
        b.Spt.DataBufferOffset = (ULONG)((UCHAR *)&b.Data - (UCHAR *)&b);
        b.Spt.SenseInfoOffset = (ULONG)((UCHAR *)&b.Sense - (UCHAR *)&b);
        b.Spt.Cdb[0] = 0x12;
        b.Spt.Cdb[4] = 96;
        ok = DeviceIoControl(h, PT_IOCTL_SCSI_PASS_THROUGH, &b, sizeof(b), &b, sizeof(b), &got, NULL);
        err = GetLastError();
        inq = b.Data;
        scsi = b.Spt.ScsiStatus;
    } else {
        ZeroMemory(&d, sizeof(d));
        ZeroMemory(data, sizeof(data));
        d.Spt.Length = sizeof(PT_SPTD);
        d.Spt.CdbLength = 6;
        d.Spt.SenseInfoLength = 32;
        d.Spt.DataIn = 1;
        d.Spt.DataTransferLength = 96;
        d.Spt.TimeOutValue = 10;
        d.Spt.DataBuffer = data;
        d.Spt.SenseInfoOffset = (ULONG)((UCHAR *)&d.Sense - (UCHAR *)&d);
        d.Spt.Cdb[0] = 0x12;
        d.Spt.Cdb[4] = 96;
        ok = DeviceIoControl(h, PT_IOCTL_SCSI_PASS_THROUGH_DIRECT, &d, sizeof(d), &d, sizeof(d), &got, NULL);
        err = GetLastError();
        inq = data;
        scsi = d.Spt.ScsiStatus;
    }
    Head(step, ok, err);
    Put(" scsi="); PutHex(scsi, 2);
    Put(" type="); PutHex(inq[0] & 0x1f, 2);
    Put(" vendor="); PutText(inq + 8, 8);
    Put(" product="); PutText(inq + 16, 16);
    Put("\r\n");
}

/* An ATA command by IOCTL_ATA_PASS_THROUGH (direct = 0) or _DIRECT: the task
   file in, the one the driver gives back printed. */
static void AtaCommand(const char *step, HANDLE h, BOOL direct, UCHAR feature, UCHAR count, UCHAR lbalo,
                       UCHAR cyllo, UCHAR cylhi, UCHAR command, BOOL dataIn)
{
    static PT_ATA_BUF b;
    static PT_ATAD_HEAD dh;
    static UCHAR ddata[512];
    DWORD got = 0, err;
    BOOL ok;
    PT_ATA *a;
    UCHAR *data;

    if (!direct) {
        ZeroMemory(&b, sizeof(b));
        a = &b.Ata;
        data = b.Data;
        a->DataBufferOffset = (ULONG)((UCHAR *)&b.Data - (UCHAR *)&b);
    } else {
        ZeroMemory(&dh, sizeof(dh));
        ZeroMemory(ddata, sizeof(ddata));
        a = &dh.Ata;
        data = ddata;
        a->DataBufferOffset = (ULONG)(DWORD)ddata;
    }
    a->Length = sizeof(PT_ATA);
    a->AtaFlags = (USHORT)(PT_ATA_DRDY_REQUIRED | (dataIn ? PT_ATA_DATA_IN : 0));
    a->DataTransferLength = dataIn ? 512 : 0;
    a->TimeOutValue = 10;
    a->CurrentTaskFile[0] = feature;
    a->CurrentTaskFile[1] = count;
    a->CurrentTaskFile[2] = lbalo;
    a->CurrentTaskFile[3] = cyllo;
    a->CurrentTaskFile[4] = cylhi;
    a->CurrentTaskFile[6] = command;
    if (!direct) {
        ok = DeviceIoControl(h, PT_IOCTL_ATA_PASS_THROUGH, &b, sizeof(b), &b, sizeof(b), &got, NULL);
    } else {
        ok = DeviceIoControl(h, PT_IOCTL_ATA_PASS_THROUGH_DIRECT, &dh, sizeof(dh), &dh, sizeof(dh), &got, NULL);
    }
    err = GetLastError();
    Head(step, ok, err);
    Put(" error="); PutHex(a->CurrentTaskFile[0], 2);
    Put(" status="); PutHex(a->CurrentTaskFile[6], 2);
    Put(" count="); PutHex(a->CurrentTaskFile[1], 2);
    Put(" returned="); PutDec(got);
    if (dataIn && ok && a->CurrentTaskFile[6] == 0x50) {
        Put(" id="); PutHex(data[0] | (data[1] << 8), 4);
        Put(" "); PutHex(data[120] | (data[121] << 8), 4);
    }
    Put("\r\n");
}

static void SmartVersion(HANDLE vol)
{
    PT_DEVNUM dn;
    static UCHAR ver[64];
    char name[32];
    HANDLE h;
    DWORD got = 0, err;
    BOOL ok;
    int i = 0;
    const char *p = "\\\\.\\PhysicalDrive";
    char d[12];
    int k = 11;
    DWORD v;

    ZeroMemory(&dn, sizeof(dn));
    ok = DeviceIoControl(vol, PT_IOCTL_STORAGE_GET_DEVICE_NUMBER, NULL, 0, &dn, sizeof(dn), &got, NULL);
    if (!ok) {
        err = GetLastError();
        Head("smart-version", FALSE, err);
        Put(" note=no-device-number\r\n");
        return;
    }
    while (p[i]) { name[i] = p[i]; i++; }
    v = dn.DeviceNumber;
    d[k] = 0;
    if (v == 0) { d[--k] = '0'; }
    while (v) { d[--k] = (char)('0' + v % 10); v /= 10; }
    while (d[k]) { name[i++] = d[k++]; }
    name[i] = 0;
    h = CreateFileA(name, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (h == INVALID_HANDLE_VALUE) {
        err = GetLastError();
        Head("smart-version", FALSE, err);
        Put(" note=open-physical-drive\r\n");
        return;
    }
    ZeroMemory(ver, sizeof(ver));
    ok = DeviceIoControl(h, PT_SMART_GET_VERSION, NULL, 0, ver, 24, &got, NULL);
    err = GetLastError();
    Head("smart-version", ok, err);
    Put(" drive="); PutDec(dn.DeviceNumber);
    Put(" returned="); PutDec(got);
    if (ok) { Put(" version="); PutDec(ver[0]); Put("."); PutDec(ver[1]); }
    Put("\r\n");
    CloseHandle(h);
}

/* ---- the program -------------------------------------------------------------- */

void __cdecl mainCRTStartup(void)
{
    char *cmd = GetCommandLineA();
    char path[16];
    HANDLE h;
    int i = 0;
    DWORD err;

    g_Out = GetStdHandle(STD_OUTPUT_HANDLE);
    /* skip the program name (quoted or not), then spaces */
    if (*cmd == '"') { cmd++; while (*cmd && *cmd != '"') cmd++; if (*cmd) cmd++; }
    else { while (*cmd && *cmd != ' ') cmd++; }
    while (*cmd == ' ') cmd++;
    if (cmd[0] == 0 || cmd[1] != ':') {
        Put("PT usage: rdcuspt X:\r\n");
        ExitProcess(2);
    }
    path[i++] = '\\'; path[i++] = '\\'; path[i++] = '.'; path[i++] = '\\';
    path[i++] = cmd[0]; path[i++] = ':'; path[i] = 0;
    h = CreateFileA(path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (h == INVALID_HANDLE_VALUE) {
        err = GetLastError();
        Put("PT open "); PutText((const UCHAR *)path + 4, 2); Put(" fail "); PutDec(err); Put("\r\n");
        ExitProcess(1);
    }
    Put("PT open "); PutText((const UCHAR *)path + 4, 2); Put(" ok\r\n");
    Inquiry("scsi-inquiry-buffered", h, FALSE);
    Inquiry("scsi-inquiry-direct", h, TRUE);
    AtaCommand("ata-identify", h, FALSE, 0, 0, 0, 0, 0, 0xEC, TRUE);
    AtaCommand("ata-identify-direct", h, TRUE, 0, 0, 0, 0, 0, 0xEC, TRUE);
    AtaCommand("smart-status", h, FALSE, 0xDA, 0, 0, 0x4F, 0xC2, 0xB0, FALSE);
    SmartVersion(h);
    CloseHandle(h);
    ExitProcess(0);
}
