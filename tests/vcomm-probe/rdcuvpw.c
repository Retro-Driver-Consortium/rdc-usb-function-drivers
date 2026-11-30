/*
 * rdcuvpw.c - the WDM side of the VCOMM probe build of rdcuser.sys (design
 * record 0013, section 7.1, "The reading"; docs/testing/serial-vcomm-probe.md).
 * Test code only: nothing of it is shipped, and it holds no device-kind
 * logic. It registers one port with no USB device behind it, a loopback,
 * so that the unknowns of section 7.1 can be read on guests.
 *
 * What it does:
 *   - DriverEntry: logs what the loader gave it and the answers of every
 *     candidate platform check of section 7.1 (none of which executes
 *     int 20h or any other instruction or service only VMM has), decides
 *     9x or NT from them, reads RdcUsbSerialVcomm and the test-only mode,
 *     and logs the decision. On NT the VxD side is never entered, whatever
 *     the value holds.
 *   - AddDevice and IRP_MN_START_DEVICE of a root-enumerated device: the
 *     values again from the driver key; on 9x with the value 1 the VxD side
 *     (rdcuvpx.c) is entered, which registers the port with VCOMM.
 *   - With VP_MODE_CHILD, a child devnode of class Ports (RDCUSER\COMPORT),
 *     its PortName and FriendlyName written into its hardware key.
 *   - On 9x no unload routine is set, so the image stays while VCOMM holds
 *     its pointers (section 7.1, unknown 4); on NT one is set, so that the
 *     NT readings can stop the driver.
 *
 * Every line of its log goes to port 0xE9, QEMU's isa-debugcon, prefixed
 * "vp: ".
 *
 * Built with MSVC 6.0 against the Windows 98 DDK's WDM headers by
 * scripts/build-vcomm-probe.ps1; its imports are held there to what
 * Windows 98 first edition, Second Edition and ME export.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */
#include <wdm.h>
#include <stdarg.h>
#include "rdcuvp.h"

int __cdecl _outp(unsigned short port, int value);
#pragma intrinsic(_outp)

#define VP_CS_NT       0x0008      /* the NT kernel's code selector (KGDT_R0_CODE) */

/* ---- the log ------------------------------------------------------------ */

static void VpOut(char c)
{
    _outp(0xE9, c);
}

static void VpHex(ULONG v, int digits)
{
    int i;
    for (i = digits - 1; i >= 0; i--)
        VpOut("0123456789abcdef"[(v >> (i * 4)) & 15]);
}

static void VpDec(ULONG v)
{
    char b[12];
    int n = 0;
    do { b[n++] = (char)('0' + v % 10); v /= 10; } while (v && n < 11);
    while (n)
        VpOut(b[--n]);
}

/* %s char string, %w PUNICODE_STRING, %x 8 hex digits, %b 2 hex digits,
   %u decimal. */
void __cdecl VpLog(const char *fmt, ...)
{
    va_list ap;
    const char *s;
    PUNICODE_STRING u;
    USHORT i;

    va_start(ap, fmt);
    VpOut('v'); VpOut('p'); VpOut(':'); VpOut(' ');
    for (; *fmt; fmt++) {
        if (*fmt != '%') {
            VpOut(*fmt);
            continue;
        }
        switch (*++fmt) {
        case 's':
            s = va_arg(ap, const char *);
            if (s == NULL) s = "(null)";
            while (*s) VpOut(*s++);
            break;
        case 'w':
            u = va_arg(ap, PUNICODE_STRING);
            if (u == NULL || u->Buffer == NULL) {
                for (s = "(null)"; *s; s++) VpOut(*s);
                break;
            }
            for (i = 0; i < u->Length / 2; i++) {
                WCHAR c = u->Buffer[i];
                VpOut((char)(c >= 32 && c < 127 ? c : '?'));
            }
            break;
        case 'x': VpHex(va_arg(ap, ULONG), 8); break;
        case 'b': VpHex(va_arg(ap, ULONG), 2); break;
        case 'u': VpDec(va_arg(ap, ULONG)); break;
        case '%': VpOut('%'); break;
        default: VpOut('?'); break;
        }
    }
    VpOut('\n');
    va_end(ap);
}

/* ---- state -------------------------------------------------------------- */

typedef struct VP_EXT {
    ULONG          IsPdo;
    PDEVICE_OBJECT Self;
    PDEVICE_OBJECT Lower;        /* FDO: the device below */
    ULONG          NameWritten;  /* PDO: PortName written */
    ULONG          Removed;
} VP_EXT;

static ULONG g_Is9x;             /* the platform check's answer */
static ULONG g_VcommValue = 0xFFFFFFFF;    /* RdcUsbSerialVcomm, absent */
static ULONG g_Mode = VP_MODE_ADD_AT_START;
static ULONG g_VxEntered;
static volatile LONG g_Gone;
static KSPIN_LOCK g_Lock;
static PDEVICE_OBJECT g_Fdo, g_Child;

int __cdecl VpDeviceGone(void)
{
    return g_Gone != 0;
}

/* Called by the VxD side from PortOpen and from its global-event callback
   (unknown 5): the IRQL there, and a spin lock taken and released as the
   core's entries take the instance's lock. */
void __cdecl VpEventWork(unsigned long where)
{
    KIRQL before, inside, after, old;

    before = KeGetCurrentIrql();
    KeAcquireSpinLock(&g_Lock, &old);
    inside = KeGetCurrentIrql();
    KeReleaseSpinLock(&g_Lock, old);
    after = KeGetCurrentIrql();
    VpLog("irql at %u: before %u, holding the spin lock %u, after %u", where, before, inside, after);
}

/* ---- the platform check (section 7.1) ------------------------------------ */

/* The code selector this image runs under: an instruction every x86
   processor executes in every mode, with no fault and no side effect. */
static ULONG VpCodeSelector(void)
{
    USHORT s;
    _asm mov s, cs
    return s;
}

static int VpKeyExists(PCWSTR path)
{
    UNICODE_STRING name;
    OBJECT_ATTRIBUTES oa;
    HANDLE h;
    NTSTATUS st;

    RtlInitUnicodeString(&name, path);
    InitializeObjectAttributes(&oa, &name, OBJ_CASE_INSENSITIVE, NULL, NULL);
    st = ZwOpenKey(&h, KEY_READ, &oa);
    if (NT_SUCCESS(st))
        ZwClose(h);
    VpLog("key %w: %x", &name, st);
    return NT_SUCCESS(st);
}

static int VpUpper(WCHAR c)
{
    return c >= 'a' && c <= 'z' ? c - 32 : c;
}

static int VpContains(PUNICODE_STRING s, const char *what)
{
    USHORT i, j, n = s->Length / 2;
    for (i = 0; i < n; i++) {
        for (j = 0; what[j] && i + j < n; j++)
            if (VpUpper(s->Buffer[i + j]) != VpUpper((WCHAR)what[j]))
                break;
        if (what[j] == 0)
            return 1;
    }
    return 0;
}

static ULONG VpPlatformCheck(PUNICODE_STRING regPath)
{
    ULONG cs = VpCodeSelector();
    int vcommKey, ntkernKey, classPath, servicesPath;
    ULONG is9x;

    VpLog("candidate a, the code selector: %x (NT's kernel code selector is %x)", cs, VP_CS_NT);
    classPath = regPath != NULL && VpContains(regPath, "\\SERVICES\\CLASS\\");
    servicesPath = regPath != NULL && VpContains(regPath, "\\SERVICES\\");
    VpLog("candidate b, the registry path: %w (under Services\\Class %u, under Services %u)",
          regPath, classPath, servicesPath);
    vcommKey = VpKeyExists(L"\\Registry\\Machine\\System\\CurrentControlSet\\Services\\VxD\\VCOMM");
    ntkernKey = VpKeyExists(L"\\Registry\\Machine\\System\\CurrentControlSet\\Services\\VxD\\NTKERN");
    VpLog("candidate c, the VxD keys: VCOMM %u, NTKERN %u", vcommKey, ntkernKey);
    VpLog("candidate d, IoIsWdmVersionAvailable: 1.00 %u, 1.10 %u, 1.20 %u, 1.30 %u",
          IoIsWdmVersionAvailable(1, 0x00), IoIsWdmVersionAvailable(1, 0x10),
          IoIsWdmVersionAvailable(1, 0x20), IoIsWdmVersionAvailable(1, 0x30));
    /* The probe's own decision: VMM only when the selector is not NT's and
       the VCOMM key is there; each candidate is logged so that the reading
       can say which of them answers right on every system. */
    is9x = cs != VP_CS_NT && vcommKey;
    VpLog("platform check: %s (a %s, c %s)", is9x ? "VMM" : "NT",
          cs != VP_CS_NT ? "VMM" : "NT", vcommKey ? "VMM" : "NT");
    return is9x;
}

/* The decision of section 7.1, a pure function of the check's answer and
   the value (0xFFFFFFFF: absent). */
static int VpDecide(ULONG is9x, ULONG value, const char **why)
{
    if (!is9x) {
        *why = value == 0xFFFFFFFF ? "NT: the VCOMM side stays off (value absent)"
                                   : "NT: the value is ignored, the VCOMM side stays off";
        return 0;
    }
    if (value == 0xFFFFFFFF) {
        *why = "VMM: the value is absent, the VCOMM side stays off";
        return 0;
    }
    if (value != 1) {
        *why = "VMM: the value is not 1, the VCOMM side stays off";
        return 0;
    }
    *why = "VMM and the value 1: the VCOMM side is entered";
    return 1;
}

/* ---- registry values ------------------------------------------------------ */

static int VpReadDword(HANDLE key, PCWSTR name, ULONG *out)
{
    UNICODE_STRING n;
    UCHAR buf[sizeof(KEY_VALUE_PARTIAL_INFORMATION) + 8];
    PKEY_VALUE_PARTIAL_INFORMATION v = (PKEY_VALUE_PARTIAL_INFORMATION)buf;
    ULONG len;
    NTSTATUS st;

    RtlInitUnicodeString(&n, name);
    st = ZwQueryValueKey(key, &n, KeyValuePartialInformation, v, sizeof(buf), &len);
    if (!NT_SUCCESS(st)) {
        VpLog("value %w: %x", &n, st);
        return 0;
    }
    if (v->Type == REG_DWORD && v->DataLength == 4) {
        *out = *(ULONG *)v->Data;
    } else if (v->Type == REG_BINARY && v->DataLength >= 1) {
        /* A 9x INF's HKR,,name,1,01 writes REG_BINARY. */
        *out = v->Data[0];
    } else {
        VpLog("value %w: type %u length %u, not read", &n, v->Type, v->DataLength);
        return 0;
    }
    VpLog("value %w: %x (type %u)", &n, *out, v->Type);
    return 1;
}

static void VpReadValues(HANDLE key, const char *where)
{
    ULONG v;
    VpLog("values from %s", where);
    if (VpReadDword(key, L"RdcUsbSerialVcomm", &v))
        g_VcommValue = v;
    if (VpReadDword(key, L"RdcUsbSerialProbeMode", &v))
        g_Mode = v;
}

static void VpWriteSz(HANDLE key, PCWSTR name, PCWSTR text)
{
    UNICODE_STRING n;
    ULONG len = 0;
    NTSTATUS st;
    while (text[len]) len++;
    RtlInitUnicodeString(&n, name);
    st = ZwSetValueKey(key, &n, 0, REG_SZ, (PVOID)text, (len + 1) * sizeof(WCHAR));
    VpLog("write %w: %x", &n, st);
}

/* ---- IRPs ------------------------------------------------------------------ */

static NTSTATUS VpComplete(PIRP irp, NTSTATUS st, ULONG info)
{
    irp->IoStatus.Status = st;
    irp->IoStatus.Information = info;
    IoCompleteRequest(irp, IO_NO_INCREMENT);
    return st;
}

static NTSTATUS VpSyncDone(PDEVICE_OBJECT d, PIRP irp, PVOID ev)
{
    (void)d; (void)irp;
    KeSetEvent((PKEVENT)ev, IO_NO_INCREMENT, FALSE);
    return STATUS_MORE_PROCESSING_REQUIRED;
}

static NTSTATUS VpForwardSync(VP_EXT *x, PIRP irp)
{
    KEVENT ev;
    NTSTATUS st;
    KeInitializeEvent(&ev, NotificationEvent, FALSE);
    IoCopyCurrentIrpStackLocationToNext(irp);
    IoSetCompletionRoutine(irp, VpSyncDone, &ev, TRUE, TRUE, TRUE);
    st = IoCallDriver(x->Lower, irp);
    if (st == STATUS_PENDING) {
        KeWaitForSingleObject(&ev, Executive, KernelMode, FALSE, NULL);
        st = irp->IoStatus.Status;
    }
    return st;
}

static NTSTATUS VpPassDown(VP_EXT *x, PIRP irp)
{
    IoSkipCurrentIrpStackLocation(irp);
    return IoCallDriver(x->Lower, irp);
}

static PWCHAR VpPoolString(PCWSTR s, ULONG extraNul)
{
    ULONG n = 0, i;
    PWCHAR p;
    while (s[n]) n++;
    p = (PWCHAR)ExAllocatePool(PagedPool, (n + 1 + extraNul) * sizeof(WCHAR));
    if (p == NULL)
        return NULL;
    for (i = 0; i < n; i++) p[i] = s[i];
    for (i = 0; i <= extraNul; i++) p[n + i] = 0;
    return p;
}

/* The child's PortName and FriendlyName, written into its hardware key
   once the configuration manager has made its devnode (serial.md 5.1.4,
   as usbcom does: tried on each of the child's IRPs until it succeeds). */
static void VpWriteChildName(VP_EXT *x)
{
    HANDLE key;
    NTSTATUS st;
    if (x->NameWritten)
        return;
    st = IoOpenDeviceRegistryKey(x->Self, PLUGPLAY_REGKEY_DEVICE, KEY_ALL_ACCESS, &key);
    if (!NT_SUCCESS(st))
        return;
    VpLog("child: hardware key opened");
    if (g_Mode & VP_MODE_COM3) {
        VpWriteSz(key, L"PortName", L"COM3");
        VpWriteSz(key, L"FriendlyName", L"RDC VCOMM probe port (COM3)");
    } else {
        VpWriteSz(key, L"PortName", L"COM7");
        VpWriteSz(key, L"FriendlyName", L"RDC VCOMM probe port (COM7)");
    }
    ZwClose(key);
    x->NameWritten = 1;
}

static NTSTATUS VpPdoPnp(VP_EXT *x, PIRP irp)
{
    PIO_STACK_LOCATION s = IoGetCurrentIrpStackLocation(irp);
    NTSTATUS st = irp->IoStatus.Status;
    ULONG info = irp->IoStatus.Information;
    PDEVICE_RELATIONS rel;

    VpLog("child: pnp %u", s->MinorFunction);
    VpWriteChildName(x);
    switch (s->MinorFunction) {
    case IRP_MN_QUERY_ID:
        st = STATUS_SUCCESS;
        switch (s->Parameters.QueryId.IdType) {
        case BusQueryDeviceID:   info = (ULONG)VpPoolString(L"RDCUSER\\COMPORT", 0); break;
        case BusQueryHardwareIDs: info = (ULONG)VpPoolString(L"RDCUSER\\COMPORT", 1); break;
        case BusQueryInstanceID: info = (ULONG)VpPoolString(L"0000", 0); break;
        default: st = irp->IoStatus.Status; break;
        }
        if (st == STATUS_SUCCESS && info == 0)
            st = STATUS_INSUFFICIENT_RESOURCES;
        break;
    case IRP_MN_QUERY_DEVICE_TEXT:
        if (s->Parameters.QueryDeviceText.DeviceTextType == DeviceTextDescription) {
            info = (ULONG)VpPoolString(L"RDC VCOMM probe port", 0);
            st = info ? STATUS_SUCCESS : STATUS_INSUFFICIENT_RESOURCES;
        }
        break;
    case IRP_MN_QUERY_DEVICE_RELATIONS:
        if (s->Parameters.QueryDeviceRelations.Type == TargetDeviceRelation) {
            rel = (PDEVICE_RELATIONS)ExAllocatePool(PagedPool, sizeof(DEVICE_RELATIONS));
            if (rel) {
                rel->Count = 1;
                rel->Objects[0] = x->Self;
                ObReferenceObject(x->Self);
                info = (ULONG)rel;
                st = STATUS_SUCCESS;
            }
        }
        break;
    case IRP_MN_START_DEVICE:
    case IRP_MN_QUERY_REMOVE_DEVICE:
    case IRP_MN_CANCEL_REMOVE_DEVICE:
    case IRP_MN_QUERY_STOP_DEVICE:
    case IRP_MN_CANCEL_STOP_DEVICE:
    case IRP_MN_STOP_DEVICE:
    case IRP_MN_QUERY_CAPABILITIES:
        st = STATUS_SUCCESS;
        break;
    case IRP_MN_REMOVE_DEVICE:
        st = STATUS_SUCCESS;
        x->Removed = 1;
        if (g_Fdo == NULL) {
            /* The parent is gone: the child goes with this removal. */
            g_Child = NULL;
            VpComplete(irp, st, 0);
            IoDeleteDevice(x->Self);
            return st;
        }
        break;
    default:
        break;
    }
    return VpComplete(irp, st, info);
}

static NTSTATUS VpCreateChild(PDEVICE_OBJECT fdo)
{
    UNICODE_STRING name;
    PDEVICE_OBJECT pdo;
    VP_EXT *x;
    NTSTATUS st;

    RtlInitUnicodeString(&name, L"\\Device\\RdcuVcommProbe0");
    st = IoCreateDevice(fdo->DriverObject, sizeof(VP_EXT), &name, FILE_DEVICE_SERIAL_PORT, 0, FALSE, &pdo);
    VpLog("child: IoCreateDevice %x", st);
    if (!NT_SUCCESS(st))
        return st;
    x = (VP_EXT *)pdo->DeviceExtension;
    RtlZeroMemory(x, sizeof(*x));
    x->IsPdo = 1;
    x->Self = pdo;
    pdo->Flags &= ~DO_DEVICE_INITIALIZING;
    g_Child = pdo;
    return STATUS_SUCCESS;
}

static NTSTATUS VpFdoPnp(VP_EXT *x, PIRP irp)
{
    PIO_STACK_LOCATION s = IoGetCurrentIrpStackLocation(irp);
    PDEVICE_RELATIONS rel;
    NTSTATUS st;
    int r;

    VpLog("fdo: pnp %u, irql %u", s->MinorFunction, KeGetCurrentIrql());
    switch (s->MinorFunction) {
    case IRP_MN_START_DEVICE:
        st = VpForwardSync(x, irp);
        VpLog("fdo: start below %x", st);
        if (NT_SUCCESS(st) && g_VxEntered == 0) {
            const char *why;
            int enter = VpDecide(g_Is9x, g_VcommValue, &why);
            VpLog("decision at start: %s (mode %x)", why, g_Mode);
            if (enter) {
                g_VxEntered = 1;
                r = VxStart(g_Mode, (g_Mode & VP_MODE_COM3) ? "COM3" : "COM7");
                VpLog("fdo: VCOMM side started: %u", r);
            }
        }
        return VpComplete(irp, st, 0);
    case IRP_MN_QUERY_DEVICE_RELATIONS:
        if (s->Parameters.QueryDeviceRelations.Type != BusRelations || !(g_Mode & VP_MODE_CHILD))
            return VpPassDown(x, irp);
        if (g_Child == NULL && !g_Gone)
            (void)VpCreateChild(x->Self);
        rel = (PDEVICE_RELATIONS)ExAllocatePool(PagedPool, sizeof(DEVICE_RELATIONS));
        if (rel == NULL)
            return VpComplete(irp, STATUS_INSUFFICIENT_RESOURCES, 0);
        rel->Count = 0;
        if (g_Child != NULL) {
            rel->Objects[rel->Count++] = g_Child;
            ObReferenceObject(g_Child);
        }
        VpLog("fdo: bus relations, %u child", rel->Count);
        irp->IoStatus.Status = STATUS_SUCCESS;
        irp->IoStatus.Information = (ULONG)rel;
        return VpPassDown(x, irp);
    case IRP_MN_QUERY_REMOVE_DEVICE:
    case IRP_MN_QUERY_STOP_DEVICE:
    case IRP_MN_CANCEL_REMOVE_DEVICE:
    case IRP_MN_CANCEL_STOP_DEVICE:
    case IRP_MN_STOP_DEVICE:
        irp->IoStatus.Status = STATUS_SUCCESS;
        return VpPassDown(x, irp);
    case IRP_MN_REMOVE_DEVICE:
        InterlockedExchange((PLONG)&g_Gone, 1);
        VpLog("fdo: removed; VCOMM side entered %u; opens are refused from now on", g_VxEntered);
        if (g_VxEntered)
            VxStop();
        irp->IoStatus.Status = STATUS_SUCCESS;
        st = VpPassDown(x, irp);
        IoDetachDevice(x->Lower);
        g_Fdo = NULL;
        if (g_Child != NULL && ((VP_EXT *)g_Child->DeviceExtension)->Removed) {
            IoDeleteDevice(g_Child);
            g_Child = NULL;
        }
        IoDeleteDevice(x->Self);
        return st;
    default:
        return VpPassDown(x, irp);
    }
}

static NTSTATUS VpPnp(PDEVICE_OBJECT d, PIRP irp)
{
    VP_EXT *x = (VP_EXT *)d->DeviceExtension;
    return x->IsPdo ? VpPdoPnp(x, irp) : VpFdoPnp(x, irp);
}

static NTSTATUS VpPower(PDEVICE_OBJECT d, PIRP irp)
{
    VP_EXT *x = (VP_EXT *)d->DeviceExtension;
    PoStartNextPowerIrp(irp);
    if (x->IsPdo)
        return VpComplete(irp, STATUS_SUCCESS, 0);
    IoSkipCurrentIrpStackLocation(irp);
    return PoCallDriver(x->Lower, irp);
}

static NTSTATUS VpOther(PDEVICE_OBJECT d, PIRP irp)
{
    VP_EXT *x = (VP_EXT *)d->DeviceExtension;
    PIO_STACK_LOCATION s = IoGetCurrentIrpStackLocation(irp);
    if (s->MajorFunction == IRP_MJ_CREATE || s->MajorFunction == IRP_MJ_CLOSE || x->IsPdo)
        return VpComplete(irp, x->IsPdo ? irp->IoStatus.Status : STATUS_SUCCESS, 0);
    return VpPassDown(x, irp);
}

static NTSTATUS VpAddDevice(PDRIVER_OBJECT drv, PDEVICE_OBJECT pdo)
{
    PDEVICE_OBJECT fdo;
    VP_EXT *x;
    HANDLE key;
    NTSTATUS st;

    VpLog("AddDevice, irql %u", KeGetCurrentIrql());
    st = IoOpenDeviceRegistryKey(pdo, PLUGPLAY_REGKEY_DRIVER, KEY_READ, &key);
    VpLog("driver key: %x", st);
    if (NT_SUCCESS(st)) {
        VpReadValues(key, "the driver key");
        ZwClose(key);
    }
    st = IoCreateDevice(drv, sizeof(VP_EXT), NULL, FILE_DEVICE_UNKNOWN, 0, FALSE, &fdo);
    if (!NT_SUCCESS(st))
        return st;
    x = (VP_EXT *)fdo->DeviceExtension;
    RtlZeroMemory(x, sizeof(*x));
    x->Self = fdo;
    x->Lower = IoAttachDeviceToDeviceStack(fdo, pdo);
    if (x->Lower == NULL) {
        IoDeleteDevice(fdo);
        return STATUS_NO_SUCH_DEVICE;
    }
    g_Fdo = fdo;
    g_Gone = 0;
    fdo->Flags &= ~DO_DEVICE_INITIALIZING;
    return STATUS_SUCCESS;
}

static VOID VpUnload(PDRIVER_OBJECT drv)
{
    (void)drv;
    VpLog("Unload (NT only)");
}

NTSTATUS DriverEntry(PDRIVER_OBJECT drv, PUNICODE_STRING regPath)
{
    OBJECT_ATTRIBUTES oa;
    HANDLE key;
    NTSTATUS st;
    const char *why;
    ULONG i;

    VpLog("DriverEntry: the VCOMM probe build of rdcuser.sys at %x, irql %u", (ULONG)DriverEntry,
          KeGetCurrentIrql());
    KeInitializeSpinLock(&g_Lock);
    g_Is9x = VpPlatformCheck(regPath);
    InitializeObjectAttributes(&oa, regPath, OBJ_CASE_INSENSITIVE, NULL, NULL);
    st = ZwOpenKey(&key, KEY_READ, &oa);
    VpLog("registry path key: %x", st);
    if (NT_SUCCESS(st)) {
        VpReadValues(key, "the registry path key");
        ZwClose(key);
    }
    (void)VpDecide(g_Is9x, g_VcommValue, &why);
    VpLog("decision at DriverEntry: %s", why);
    if (g_Is9x) {
        /* Unknown 3: the first int 20h of the image, its six bytes logged
           before and after VMM has patched it. Made only after the check
           has said VMM, as every VxD call of the image. */
        VxDumpCallSite("before the first call");
        VpLog("VMM's version: %x", VxVmmVersion());
        VxDumpCallSite("after the first call");
    }

    for (i = 0; i <= IRP_MJ_MAXIMUM_FUNCTION; i++)
        drv->MajorFunction[i] = VpOther;
    drv->MajorFunction[IRP_MJ_PNP] = VpPnp;
    drv->MajorFunction[IRP_MJ_POWER] = VpPower;
    drv->DriverExtension->AddDevice = VpAddDevice;
    /* Unknown 4: on 9x no unload routine, so the image cannot be unloaded
       while VCOMM holds PortOpen and the name; on NT one is set. */
    drv->DriverUnload = g_Is9x ? NULL : VpUnload;
    if (g_Is9x && (g_Mode & VP_MODE_KEEP_DEVICE)) {
        /* Unknown 4, the second way: a device object no removal deletes.
           The first reading saw NTKERN run DriverEntry again, at another
           address, after the device's removal, with no unload routine. */
        UNICODE_STRING kn;
        PDEVICE_OBJECT keep;
        RtlInitUnicodeString(&kn, L"\\Device\\RdcuVcommKeep");
        st = IoCreateDevice(drv, sizeof(VP_EXT), &kn, FILE_DEVICE_UNKNOWN, 0, FALSE, &keep);
        VpLog("keep device: %x", st);
        if (!NT_SUCCESS(st)) {
            /* Without it the image could be loaded again while VCOMM holds
               its pointers (unknown 4): no registration, no load. */
            VpLog("DriverEntry fails: no keep device");
            return st;
        }
        {
            /* Marked as a PDO only so that every IRP to it is completed
               here, never passed down. */
            RtlZeroMemory(keep->DeviceExtension, sizeof(VP_EXT));
            ((VP_EXT *)keep->DeviceExtension)->IsPdo = 1;
            ((VP_EXT *)keep->DeviceExtension)->Self = keep;
            keep->Flags &= ~DO_DEVICE_INITIALIZING;
        }
    }
    VpLog("DriverEntry done: unload routine %s", g_Is9x ? "not set" : "set");
    return STATUS_SUCCESS;
}
