/*
 * rdcusrvw.c - the VCOMM side's WDM part (design record 0038, section 10;
 * record 0013, section 7.1; roadmap tasks 9.1 and 9.2): its side table for
 * the front end (rdcusrwd.h), the device object that keeps the image
 * loaded, and the side's wait. Child PDOs publish their names once
 * PnP has made their hardware keys.
 *
 * Begin, at DriverEntry on VMM, makes a named device object of the
 * driver's own and never deletes it (record 0013, question 183): with it
 * NTKERN kept one copy of the image and ran DriverEntry once, so the
 * PortOpen and name pointers VCOMM holds stay valid; without it NTKERN ran
 * DriverEntry again at another address after a removal and VCOMM faulted
 * at the next open (98 SE, ME; docs/testing/serial-vcomm-probe.md). A
 * second copy that runs all the same finds the name taken and fails its
 * DriverEntry, so it registers nothing. The side is pinned: DriverUnload
 * is cleared.
 *
 * x86 alone: the image's amd64 build has no VCOMM side.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#include <wdm.h>
#include "rdcusrwd.h"
#include "rdcusrvp.h"
#include "rdcuclut.h"
#include "rdcuclaw.h"

#define VW_TAG        0x77767253UL
#define VW_CHILD      0x50647253UL
#define VW_ID_BASE    18
#define VW_ID_CHARS   (VW_ID_BASE + 9)
#define VW_MAP_PREFIX "RDCUSER\\PORT\\"
#define VW_MAP_PATH   "HARDWARE\\DEVICEMAP\\SERIALCOMM"

typedef struct VwChild {
    ULONG Kind;
    struct VwChild *Next;
    PDEVICE_OBJECT Self;
    void *Parent;
    void *RestartParent;
    RDCUSR_PORT_INFO Info;
    ULONG MinPort;
    BOOLEAN Reported;
    BOOLEAN Removed;
    BOOLEAN Named;
    WCHAR Instance[VW_ID_CHARS];
    WCHAR MapName[sizeof(VW_MAP_PREFIX) - 1 + VW_ID_CHARS];
    WCHAR Friendly[48];
} VW_CHILD_DEV;

static VW_CHILD_DEV *VwChildren;
static void VwClearMap(void);

static PDEVICE_OBJECT VwKeep;
static KEVENT VwNumberLock;
static WCHAR VwKeepName[] = L"\\Device\\RdcuSerialVcomm";

void RDCUSR_VXCC RdcuVwLogRefusal(const char *stage, const RDCUSR_VX_WHY *why)
{
    RdcuClUtLog(RDCUCL_UT_ERR, "rdcusrvw: %s refused, reason %lu (%08lx %08lx %08lx)\n",
                stage, why->Reason, why->A, why->B, why->C);
}

void RDCUSR_VXCC RdcuVwLogRegistry(const char *step, AC_U32 result)
{
    RdcuClUtLog(RDCUCL_UT_ERR, "rdcusrvw: %s failed, VMM status %08lx\n", step, result);
}

NTSTATUS DriverEntry(PDRIVER_OBJECT Driver, PUNICODE_STRING Path);

static void VwLogPage(const char *role, AC_U32 page)
{
    char hex[33];

    if (RdcuVpPageHex(page, RdcuVxPagePresent, hex))
        RdcuClUtLog(RDCUCL_UT_ERR, "rdcusrvw: %s page %08lx %s\n", role, page << 12, hex);
    else
        RdcuClUtLog(RDCUCL_UT_ERR, "rdcusrvw: %s page %08lx absent\n", role, page << 12);
}

static void VwDumpFindImage(PDRIVER_OBJECT driver, AC_U32 control)
{
    AC_U32 entry = (AC_U32)DriverEntry;
    AC_U32 lowest = 0, count, page;

    RdcuClUtLog(RDCUCL_UT_ERR,
                "rdcusrvw: Flags=%08lx DriverStart=%08lx DriverSize=%08lx DriverSection=%08lx "
                "DriverInit=%08lx DriverUnload=%08lx DriverExtension=%08lx\n",
                driver->Flags, (AC_U32)driver->DriverStart, driver->DriverSize,
                (AC_U32)driver->DriverSection, (AC_U32)driver->DriverInit,
                (AC_U32)driver->DriverUnload, (AC_U32)driver->DriverExtension);
    RdcuClUtLog(RDCUCL_UT_ERR,
                "rdcusrvw: DriverEntry=%08lx RdcuVpDriverControl=%08lx identity=%08lx\n",
                entry, control, RdcuVxIdentityAddress());
    count = RdcuVpPresentRun(control, RdcuVxPagePresent, &lowest);
    RdcuClUtLog(RDCUCL_UT_ERR, "rdcusrvw: lowest=%08lx present pages=%lu\n", lowest << 12, count);
    if (count)
        VwLogPage("lowest", lowest);
    VwLogPage("DriverEntry", entry >> 12);
    VwLogPage("DriverControl", control >> 12);
    for (page = (lowest + 15UL) & ~15UL; count && page <= (control >> 12); page += 16)
        VwLogPage("64 KB aligned", page);
}

static long VwBegin(void *Driver)
{
    PDRIVER_OBJECT driver = (PDRIVER_OBJECT)Driver;
    RDCUSR_VX_ENTRY entry;
    RDCUSR_VX_WHY why;
    AC_U32 control = (AC_U32)RdcuVpDriverControl;
    AC_U32 base, length;
    UNICODE_STRING name;
    int published;
    NTSTATUS s;

    name.Buffer = VwKeepName;
    name.Length = (USHORT)(sizeof(VwKeepName) - sizeof(WCHAR));
    name.MaximumLength = (USHORT)sizeof(VwKeepName);
    s = IoCreateDevice(driver, 0, &name, FILE_DEVICE_UNKNOWN, 0, FALSE, &VwKeep);
    if (!NT_SUCCESS(s)) {
        RdcuClUtLog(RDCUCL_UT_ERR, "rdcusrvw: the device that keeps the image was not made, %08lx\n",
                    (unsigned long)s);
        return (long)s;
    }
    KeInitializeEvent(&VwNumberLock, SynchronizationEvent, TRUE);
    VwClearMap();
    RdcuVxClearEntryBackup();
    VwKeep->Flags &= ~DO_DEVICE_INITIALIZING;
    published = RdcuVpFindImage(control, (AC_U32)driver->DriverStart, driver->DriverSize,
                                RdcuVxPagePresent, &base, &length, &why);
    if (!published) {
        RdcuVwLogRefusal("FindImage", &why);
        VwDumpFindImage(driver, control);
    } else if (!RdcuVpFormatEntry(&entry, control, base, length, RdcuVxSystemTime(), &why)) {
        RdcuVwLogRefusal("FormatEntry", &why);
        published = 0;
    } else
        published = RdcuVxPublishEntry(&entry);
    if (!published)
        RdcuClUtLog(RDCUCL_UT_ERR, "rdcusrvw: VCOMM hand-over was not published\n");
    return 0;
}

typedef struct VW_PORT_SCAN {
    AC_PORT_CHOICE Choice;
    const WCHAR *Instance;
    char Name[RDCUSR_VX_KEY_BYTES];
    char Data[RDCUSR_VX_KEY_BYTES];
} VW_PORT_SCAN;

static void VwLock(void)
{
    RdcuClAwWaitSignal(&VwNumberLock);
}

static void VwUnlock(void)
{
    (void)KeSetEvent(&VwNumberLock, IO_NO_INCREMENT, FALSE);
}

static int VwUpper(int ch)
{
    return ch >= 'a' && ch <= 'z' ? ch - ('a' - 'A') : ch;
}

static int VwEqual(const char *a, const char *b)
{
    while (*a && VwUpper(*a) == VwUpper(*b)) {
        a++;
        b++;
    }
    return *a == *b;
}

static int VwSameInstance(const char *a, const WCHAR *b)
{
    while (*a && VwUpper(*a) == VwUpper(*b)) {
        a++;
        b++;
    }
    return *a == *b;
}

/* Other serial drivers share this key. Require our full value-name form
   before deleting a stale entry, even when its data no longer parses. */
static BOOLEAN VwOwnMap(const char *name)
{
    const char *prefix = VW_MAP_PREFIX;
    ULONG i;
    int ch;

    while (*prefix) {
        if (VwUpper(*name++) != *prefix++)
            return FALSE;
    }
    for (i = 0; *name && i < VW_ID_CHARS - 1; i++) {
        ch = VwUpper(*name++);
        if (!((ch >= '0' && ch <= '9') || (ch >= 'A' && ch <= 'F')))
            return FALSE;
    }
    return (BOOLEAN)(*name == 0 && (i == VW_ID_BASE || i == VW_ID_CHARS - 1));
}

static void VwClearMap(void)
{
    char name[RDCUSR_VX_KEY_BYTES];
    WCHAR wide[sizeof(VW_MAP_PREFIX) - 1 + VW_ID_CHARS];
    unsigned long key, i, n, bytes, result;

    key = RdcuVxRegOpen(RDCUSR_VX_HKLM, VW_MAP_PATH);
    if (!key)
        return;
    for (i = 0;;) {
        bytes = 0;
        result = RdcuVxRegEnumValue(key, i, name, NULL, &bytes);
        if (result != 0 && result != RDCUSR_VX_MORE_DATA)
            break;
        if (result == 0 && VwOwnMap(name)) {
            for (n = 0; name[n]; n++)
                wide[n] = (WCHAR)(UCHAR)name[n];
            wide[n] = 0;
            if (NT_SUCCESS(RtlDeleteRegistryValue(RTL_REGISTRY_DEVICEMAP, L"SERIALCOMM", wide)))
                continue;
        }
        i++;
    }
    RdcuVxRegClose(key);
}

/* Win9x devnodes are Enum\enumerator\device\instance. Only this
   child's instance can claim a number without treating it as foreign. */
static void VwEnumPorts(VW_PORT_SCAN *scan, unsigned long key, unsigned depth, int own)
{
    static const char *branch[] = { "PORT", "RDCUSER" };
    unsigned long i, child, result, bytes;
    int match;

    if (depth == 0) {
        bytes = sizeof(scan->Data);
        if (RdcuVxRegPortName(key, scan->Data, &bytes) == 0 && bytes <= sizeof(scan->Data))
            AcNotePortName(&scan->Choice, scan->Data, bytes, own);
        return;
    }
    for (i = 0;; i++) {
        result = RdcuVxRegEnumKey(key, i, scan->Name);
        if (result == RDCUSR_VX_MORE_DATA)
            continue;
        if (result != 0)
            break;
        match = own && (depth == 1 ? VwSameInstance(scan->Name, scan->Instance) :
                                      VwEqual(scan->Name, branch[depth - 2]));
        child = RdcuVxRegOpen(key, scan->Name);
        if (child) {
            VwEnumPorts(scan, child, depth - 1, match);
            RdcuVxRegClose(child);
        }
    }
}

static ULONG VwKept(HANDLE key)
{
    ULONG buf[(sizeof(KEY_VALUE_PARTIAL_INFORMATION) + AC_COM_NAME_BYTES * sizeof(WCHAR) + 3) / 4];
    PKEY_VALUE_PARTIAL_INFORMATION value = (PKEY_VALUE_PARTIAL_INFORMATION)buf;
    UNICODE_STRING name;
    WCHAR *text;
    char com[AC_COM_NAME_BYTES];
    ULONG i, got, chars;

    RtlInitUnicodeString(&name, L"PortName");
    if (!NT_SUCCESS(ZwQueryValueKey(key, &name, KeyValuePartialInformation, value, sizeof(buf), &got)) ||
        value->Type != REG_SZ || value->DataLength > sizeof(com) * sizeof(WCHAR) ||
        value->DataLength % sizeof(WCHAR) != 0)
        return 0;
    text = (WCHAR *)value->Data;
    chars = value->DataLength / sizeof(WCHAR);
    for (i = 0; i < chars; i++) {
        if (text[i] > 0x7f)
            return 0;
        com[i] = (char)text[i];
    }
    return AcParsePortName(com, chars);
}

static NTSTATUS VwWrite(HANDLE key, const WCHAR *name, WCHAR *value)
{
    UNICODE_STRING n, v;

    RtlInitUnicodeString(&n, name);
    RtlInitUnicodeString(&v, value);
    return ZwSetValueKey(key, &n, 0, REG_SZ, value, v.MaximumLength);
}

static ULONG VwFormatNames(ULONG number, WCHAR *com, WCHAR *friendly)
{
    static const WCHAR label[] = L"USB Serial Port (RDC) (";
    char ascii[AC_COM_NAME_BYTES];
    ULONG i, len = AcFormatPortName(number, ascii);
    ULONG labelLen = sizeof(label) / sizeof(label[0]) - 1;

    for (i = 0; i < labelLen; i++)
        friendly[i] = label[i];
    for (i = 0; i <= len; i++) {
        com[i] = (WCHAR)(UCHAR)ascii[i];
        friendly[labelLen + i] = com[i];
    }
    friendly[labelLen + len] = ')';
    friendly[labelLen + len + 1] = 0;
    return (len + 1) * sizeof(WCHAR);
}

static void VwScanPorts(AC_PORT_CHOICE *choice, const WCHAR *instance)
{
    VW_PORT_SCAN scan;
    unsigned long key, i, bytes, result;

    scan.Choice = *choice;
    scan.Instance = instance;
    key = RdcuVxRegOpen(RDCUSR_VX_HKLM, VW_MAP_PATH);
    if (key) {
        for (i = 0;; i++) {
            bytes = sizeof(scan.Data);
            result = RdcuVxRegEnumValue(key, i, scan.Name, scan.Data, &bytes);
            if (result == RDCUSR_VX_MORE_DATA)
                continue;
            if (result != 0)
                break;
            if (bytes <= sizeof(scan.Data))
                AcNotePortName(&scan.Choice, scan.Data, bytes,
                               VwOwnMap(scan.Name) &&
                               VwSameInstance(scan.Name + sizeof(VW_MAP_PREFIX) - 1, instance));
        }
        RdcuVxRegClose(key);
    }
    key = RdcuVxRegOpen(RDCUSR_VX_HKLM, "Enum");
    if (key) {
        VwEnumPorts(&scan, key, 3, 1);
        RdcuVxRegClose(key);
    }
    *choice = scan.Choice;
}

/* Retry at enumeration until PnP has made the hardware key. */
static NTSTATUS VwNameChild(VW_CHILD_DEV *child)
{
    AC_PORT_CHOICE choice = { { 0 }, { 0 }, 0, 0 };
    HANDLE hardware;
    WCHAR com[AC_COM_NAME_BYTES];
    unsigned long bytes, number;
    NTSTATUS status;

    if (child->Named)
        return STATUS_SUCCESS;
    status = IoOpenDeviceRegistryKey(child->Self, PLUGPLAY_REGKEY_DEVICE, KEY_READ | KEY_SET_VALUE, &hardware);
    if (!NT_SUCCESS(status))
        return status;
    choice.Minimum = child->MinPort;
    choice.Kept = VwKept(hardware);
    VwScanPorts(&choice, child->Instance);
    number = RdcuSrVpReserve(&child->Info, &choice);
    status = STATUS_INSUFFICIENT_RESOURCES;
    if (number) {
        bytes = VwFormatNames(number, com, child->Friendly);
        status = VwWrite(hardware, L"PortName", com);
        if (NT_SUCCESS(status))
            status = VwWrite(hardware, L"FriendlyName", child->Friendly);
        if (NT_SUCCESS(status))
            status = RtlWriteRegistryValue(RTL_REGISTRY_DEVICEMAP, L"SERIALCOMM",
                                           child->MapName, REG_SZ, com, bytes);
        if (NT_SUCCESS(status))
            child->Named = TRUE;
        else
            RdcuSrVpLeft(child->Info.Port);
    }
    (void)ZwClose(hardware);
    return status;
}

/* Keep the child and its number reservation across registry changes. */
void *RdcuSrVwControlChild(unsigned long devnode, RDCUSR_PORT **port)
{
    char id[RDCUSR_VX_DEVICE_ID_BYTES];
    VW_CHILD_DEV *child;

    if (KeGetCurrentIrql() != PASSIVE_LEVEL || !RdcuVxDeviceId(devnode, id))
        return NULL;
    VwLock();
    for (child = VwChildren; child; child = child->Next) {
        if (child->Parent && child->Named && VwSameInstance(id, child->MapName)) {
            *port = child->Info.Port;
            return child;
        }
    }
    VwUnlock();
    return NULL;
}

int RdcuSrVwRename(void *opaque, unsigned long number)
{
    VW_CHILD_DEV *child = (VW_CHILD_DEV *)opaque;
    AC_PORT_CHOICE choice = { { 0 }, { 0 }, 0, 0 };
    HANDLE hardware;
    WCHAR com[AC_COM_NAME_BYTES], friendly[48];
    ULONG i, bytes;
    NTSTATUS status;

    status = IoOpenDeviceRegistryKey(child->Self, PLUGPLAY_REGKEY_DEVICE,
                                     KEY_READ | KEY_SET_VALUE, &hardware);
    if (!NT_SUCCESS(status))
        return 0;
    status = STATUS_UNSUCCESSFUL;
    choice.Minimum = AC_COM_MAX + 1;
    choice.Kept = VwKept(hardware);
    VwScanPorts(&choice, child->Instance);
    if (choice.Kept == number && AcChoosePort(&choice) == number) {
        bytes = VwFormatNames(number, com, friendly);
        status = VwWrite(hardware, L"FriendlyName", friendly);
        if (NT_SUCCESS(status)) {
            status = RtlWriteRegistryValue(RTL_REGISTRY_DEVICEMAP, L"SERIALCOMM",
                                           child->MapName, REG_SZ, com, bytes);
            if (!NT_SUCCESS(status))
                (void)VwWrite(hardware, L"FriendlyName", child->Friendly);
        }
        if (NT_SUCCESS(status)) {
            for (i = 0; friendly[i]; i++)
                child->Friendly[i] = friendly[i];
            child->Friendly[i] = 0;
        }
    }
    (void)ZwClose(hardware);
    return NT_SUCCESS(status);
}

void RdcuSrVwControlDone(void)
{
    VwUnlock();
}

/* USB 2.0 sections 9.3 and 9.6.7: GET_DESCRIPTOR(String), with the
   first supported LANGID from string zero. Hash the UTF-16 bytes. */
static ULONG VwString(RDCUCL_DEV *dev, ULONG index, UCHAR *data)
{
    UCHAR setup[8] = { 0x80, 6, 0, 3, 0, 0, 255, 0 };
    ULONG got;

    if (RdcuClDevControl(dev, setup, data, 255, 1000, &got) != RDCUCL_OK ||
        got < 4 || data[0] < 4 || data[1] != 3)
        return 0;
    setup[2] = (UCHAR)index;
    setup[4] = data[2];
    setup[5] = data[3];
    if (RdcuClDevControl(dev, setup, data, 255, 1000, &got) != RDCUCL_OK ||
        got < 4 || data[0] < 4 || data[0] > got || (data[0] & 1) || data[1] != 3)
        return 0;
    return data[0] - 2;
}

static NTSTATUS VwIdDone(PDEVICE_OBJECT device, PIRP irp, PVOID context)
{
    (void)device;
    (void)irp;
    (void)KeSetEvent((PKEVENT)context, IO_NO_INCREMENT, FALSE);
    return STATUS_MORE_PROCESSING_REQUIRED;
}

/* RDC USB bus PDOs encode the root port and hub route in their instance
   id when no serial string is present. Use that identity when the bus
   supplies no location text. */
static WCHAR *VwParentInstance(PDEVICE_OBJECT lower)
{
    KEVENT done;
    PIO_STACK_LOCATION next;
    NTSTATUS status;
    WCHAR *text = NULL;
    USHORT size = IoSizeOfIrp(lower->StackSize);
    PIRP irp = (PIRP)ExAllocatePoolWithTag(NonPagedPool, size, VW_TAG);

    if (!irp)
        return NULL;
    KeInitializeEvent(&done, NotificationEvent, FALSE);
    IoInitializeIrp(irp, size, lower->StackSize);
    irp->IoStatus.Status = STATUS_NOT_SUPPORTED;
    next = IoGetNextIrpStackLocation(irp);
    next->MajorFunction = IRP_MJ_PNP;
    next->MinorFunction = IRP_MN_QUERY_ID;
    next->Parameters.QueryId.IdType = BusQueryInstanceID;
    IoSetCompletionRoutine(irp, VwIdDone, &done, TRUE, TRUE, TRUE);
    status = IoCallDriver(lower, irp);
    if (status == STATUS_PENDING)
        RdcuClAwWaitSignal(&done);
    if (NT_SUCCESS(irp->IoStatus.Status))
        text = (WCHAR *)irp->IoStatus.Information;
    ExFreePool(irp);
    return text;
}

static void VwHash(ULONG *first, ULONG *second, const void *data, ULONG bytes)
{
    const UCHAR *p = (const UCHAR *)data;

    while (bytes--) {
        *first = (*first ^ *p) * 16777619UL;
        *second = *second * 33UL ^ *p++;
    }
}

static BOOLEAN VwIdentity(PDEVICE_OBJECT parent, PDEVICE_OBJECT lower, RDCUCL_DEV *dev,
                           const RDCUSR_PORT_INFO *info, WCHAR *id)
{
    static const WCHAR hex[] = L"0123456789ABCDEF";
    static const DEVICE_REGISTRY_PROPERTY properties[] = {
        DevicePropertyBusNumber, DevicePropertyAddress,
        DevicePropertyEnumeratorName, DevicePropertyLocationInformation
    };
    union {
        WCHAR Text[128];
        UCHAR String[256];
        ULONG Number;
    } data;
    WCHAR *instance;
    ULONG n, i, first = 2166136261UL, second = 5381;
    BOOLEAN located = FALSE;

    if (info->SerialIndex) {
        n = VwString(dev, info->SerialIndex, data.String);
        if (!n)
            return FALSE;
        VwHash(&first, &second, data.String + 2, n);
    } else {
        first ^= (info->Vendor << 16) | info->Product;
        for (i = 0; i < sizeof(properties) / sizeof(properties[0]); i++) {
            if (!NT_SUCCESS(IoGetDeviceProperty(parent, properties[i], sizeof(data), &data, &n)))
                continue;
            if (i < 2) {
                if (n != sizeof(data.Number) || data.Number == (ULONG)-1)
                    continue;
            } else {
                if (n <= sizeof(WCHAR) || n > sizeof(data.Text) || n % sizeof(WCHAR) ||
                    !data.Text[0] || data.Text[n / sizeof(WCHAR) - 1] != 0)
                    continue;
            }
            VwHash(&first, &second, &i, sizeof(i));
            VwHash(&first, &second, &data, n);
            if (properties[i] == DevicePropertyLocationInformation)
                located = TRUE;
        }
        instance = VwParentInstance(lower);
        if (instance) {
            for (n = 0; n < sizeof(data.Text) / sizeof(WCHAR) && instance[n]; n++) {
            }
            if (n && n < sizeof(data.Text) / sizeof(WCHAR)) {
                VwHash(&first, &second, &i, sizeof(i));
                VwHash(&first, &second, instance, n * sizeof(WCHAR));
                located = TRUE;
            }
            ExFreePool(instance);
        }
        if (!located &&
            NT_SUCCESS(IoGetDeviceProperty(parent, DevicePropertyLegacyBusType, sizeof(data), &data, &n)) &&
            n == sizeof(data.Number) && data.Number != (ULONG)-1) {
            i++;
            VwHash(&first, &second, &i, sizeof(i));
            VwHash(&first, &second, &data.Number, n);
        }
    }
    for (i = 0; i < 8; i++) {
        id[7 - i] = hex[first & 15];
        id[15 - i] = hex[second & 15];
        first >>= 4;
        second >>= 4;
    }
    /* The core's array index restarts at zero in each USB function.
       Its communication interface identifies the port on the adapter. */
    id[16] = hex[(info->Interface >> 4) & 15];
    id[17] = hex[info->Interface & 15];
    id[VW_ID_BASE] = 0;
    return TRUE;
}

void RdcuSrVwArrived(void *Fe, PDEVICE_OBJECT Fdo, PDEVICE_OBJECT Pdo,
                     PDEVICE_OBJECT Lower, RDCUCL_DEV *Dev,
                     const RDCUSR_PORT_INFO *Info, unsigned long MinPort)
{
    static const WCHAR prefix[] = L"RDCUSER\\PORT\\";
    WCHAR instance[VW_ID_CHARS];
    static const WCHAR hex[] = L"0123456789ABCDEF";
    VW_CHILD_DEV *child, *other, **tail;
    ULONG suffix = 0;
    const WCHAR *a, *b;
    PDEVICE_OBJECT device;
    ULONG i;

    if (!VwIdentity(Pdo, Lower, Dev, Info, instance)) {
        RdcuClUtLog(RDCUCL_UT_ERR, "rdcusrvw: no stable identity for interface %lu\n", Info->Interface);
        return;
    }
    VwLock();
    for (other = VwChildren; other; other = other->Next) {
        if (other->RestartParent != Fe)
            continue;
        for (i = 0; i < VW_ID_BASE && instance[i] == other->Instance[i]; i++) {
        }
        if (i == VW_ID_BASE) {
            other->RestartParent = NULL;
            other->Parent = Fe;
            other->Info = *Info;
            other->MinPort = MinPort;
            if (other->Named) {
                other->Named = FALSE;
                (void)VwNameChild(other);
            }
            VwUnlock();
            IoInvalidateDeviceRelations(Pdo, BusRelations);
            return;
        }
    }
    if (!NT_SUCCESS(IoCreateDevice(Fdo->DriverObject, sizeof(*child), NULL, FILE_DEVICE_SERIAL_PORT,
                                  FILE_AUTOGENERATED_DEVICE_NAME, FALSE, &device))) {
        VwUnlock();
        return;
    }
    child = (VW_CHILD_DEV *)device->DeviceExtension;
    child->Kind = VW_CHILD;
    child->Self = device;
    child->Parent = Fe;
    child->Info = *Info;
    child->MinPort = MinPort;
    for (i = 0; i < sizeof(prefix) / sizeof(prefix[0]) - 1; i++)
        child->MapName[i] = prefix[i];
    other = VwChildren;
    while (other) {
        if (other->Removed || !other->Parent) {
            other = other->Next;
            continue;
        }
        for (a = instance, b = other->Instance; *a && *a == *b; a++, b++) {
        }
        if (*a == *b) {
            ULONG value = ++suffix;
            for (i = VW_ID_CHARS - 1; i > VW_ID_BASE; value >>= 4)
                instance[--i] = hex[value & 15];
            instance[VW_ID_CHARS - 1] = 0;
            other = VwChildren;
        } else {
            other = other->Next;
        }
    }
    for (i = 0; instance[i]; i++) {
        child->Instance[i] = instance[i];
        child->MapName[sizeof(prefix) / sizeof(prefix[0]) - 1 + i] = instance[i];
    }
    for (tail = &VwChildren; *tail; tail = &(*tail)->Next) {
    }
    *tail = child;
    device->Flags |= DO_POWER_PAGABLE;
    device->Flags &= ~DO_DEVICE_INITIALIZING;
    VwUnlock();
    IoInvalidateDeviceRelations(Pdo, BusRelations);
}

/* A reported PDO belongs to PnP until REMOVE. CONFIGMG can send that
   IRP first, with no later notification when the parent goes away. */
static BOOLEAN VwRetire(VW_CHILD_DEV **link, int final)
{
    VW_CHILD_DEV *child = *link;

    if (child->Parent && child->Named) {
        RdcuSrVpChildGone(child->Info.Port);
        (void)RtlDeleteRegistryValue(RTL_REGISTRY_DEVICEMAP, L"SERIALCOMM", child->MapName);
    }
    child->Parent = NULL;
    if (child->Reported && !(final && child->Removed))
        return TRUE;
    *link = child->Next;
    IoDeleteDevice(child->Self);
    return FALSE;
}

void RdcuSrVwGone(void *Fe, PDEVICE_OBJECT Pdo, int stopping)
{
    VW_CHILD_DEV **link;
    BOOLEAN changed = FALSE;

    VwLock();
    link = &VwChildren;
    while (*link) {
        if ((*link)->Parent == Fe) {
            if (VwRetire(link, !stopping)) {
                if (stopping)
                    (*link)->RestartParent = Fe;
                link = &(*link)->Next;
            }
            changed = TRUE;
        } else {
            if (!stopping && (*link)->RestartParent == Fe) {
                (*link)->RestartParent = NULL;
                if (!VwRetire(link, 1))
                    continue;
            }
            link = &(*link)->Next;
        }
    }
    VwUnlock();
    if (changed)
        IoInvalidateDeviceRelations(Pdo, BusRelations);
}

long RdcuSrVwRelations(void *Fe, PIRP Irp)
{
    PDEVICE_RELATIONS old = (PDEVICE_RELATIONS)Irp->IoStatus.Information;
    PDEVICE_RELATIONS rel;
    VW_CHILD_DEV *child;
    ULONG count = old ? old->Count : 0;
    ULONG i;

    VwLock();
    for (child = VwChildren; child; child = child->Next)
        if (child->Parent == Fe)
            count++;
    rel = (PDEVICE_RELATIONS)ExAllocatePoolWithTag(PagedPool,
          FIELD_OFFSET(DEVICE_RELATIONS, Objects) + count * sizeof(PDEVICE_OBJECT), VW_TAG);
    if (!rel) {
        VwUnlock();
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    rel->Count = 0;
    if (old) {
        for (i = 0; i < old->Count; i++)
            rel->Objects[rel->Count++] = old->Objects[i];
        ExFreePool(old);
    }
    for (child = VwChildren; child; child = child->Next) {
        if (child->Parent == Fe) {
            ObReferenceObject(child->Self);
            rel->Objects[rel->Count++] = child->Self;
            child->Reported = TRUE;
        }
    }
    VwUnlock();
    Irp->IoStatus.Information = (ULONG_PTR)rel;
    Irp->IoStatus.Status = STATUS_SUCCESS;
    return STATUS_SUCCESS;
}

static NTSTATUS VwText(PIRP irp, const WCHAR *text, ULONG extra)
{
    WCHAR *copy;
    ULONG i, count = 1;

    while (text[count - 1])
        count++;
    copy = (WCHAR *)ExAllocatePoolWithTag(PagedPool, (count + extra) * sizeof(WCHAR), VW_TAG);
    if (!copy)
        return STATUS_INSUFFICIENT_RESOURCES;
    for (i = 0; i < count; i++)
        copy[i] = text[i];
    if (extra)
        copy[count] = 0;
    irp->IoStatus.Information = (ULONG_PTR)copy;
    return STATUS_SUCCESS;
}

static NTSTATUS VwPnp(VW_CHILD_DEV *child, PIRP irp, PIO_STACK_LOCATION sl, BOOLEAN *remove)
{
    static const WCHAR deviceId[] = L"RDCUSER\\PORT";
    PDEVICE_CAPABILITIES caps;
    PDEVICE_RELATIONS rel;
    VW_CHILD_DEV **link;
    NTSTATUS named = STATUS_NO_SUCH_DEVICE, status = irp->IoStatus.Status;

    VwLock();
    if (child->Parent && (sl->MinorFunction == IRP_MN_QUERY_ID ||
                         sl->MinorFunction == IRP_MN_QUERY_DEVICE_RELATIONS ||
                         sl->MinorFunction == IRP_MN_QUERY_CAPABILITIES ||
                         sl->MinorFunction == IRP_MN_QUERY_DEVICE_TEXT ||
                         sl->MinorFunction == IRP_MN_START_DEVICE))
        named = VwNameChild(child);
    switch (sl->MinorFunction) {
    case IRP_MN_QUERY_ID:
        switch (sl->Parameters.QueryId.IdType) {
        case BusQueryDeviceID:    status = VwText(irp, deviceId, 0); break;
        case BusQueryHardwareIDs: status = VwText(irp, deviceId, 1); break;
        case BusQueryInstanceID:  status = VwText(irp, child->Instance, 0); break;
        case BusQueryCompatibleIDs:
            irp->IoStatus.Information = 0;
            status = STATUS_NOT_SUPPORTED;
            break;
        default:
            break;
        }
        break;
    case IRP_MN_QUERY_CAPABILITIES:
        caps = sl->Parameters.DeviceCapabilities.Capabilities;
        if (caps && caps->Version == 1 && caps->Size >= sizeof(*caps)) {
            caps->Removable = TRUE;
            caps->SurpriseRemovalOK = TRUE;
            caps->UniqueID = TRUE;
            caps->WakeFromD0 = caps->WakeFromD1 = caps->WakeFromD2 = caps->WakeFromD3 = FALSE;
            caps->DeviceWake = PowerDeviceUnspecified;
            caps->SystemWake = PowerSystemUnspecified;
            caps->Address = (ULONG)-1;
            caps->UINumber = (ULONG)-1;
            status = STATUS_SUCCESS;
        } else {
            status = STATUS_NOT_SUPPORTED;
        }
        break;
    case IRP_MN_QUERY_DEVICE_TEXT:
        if (sl->Parameters.QueryDeviceText.DeviceTextType == DeviceTextDescription)
            status = child->Named ? VwText(irp, child->Friendly, 0) : named;
        break;
    case IRP_MN_QUERY_DEVICE_RELATIONS:
        if (sl->Parameters.QueryDeviceRelations.Type == TargetDeviceRelation) {
            rel = (PDEVICE_RELATIONS)ExAllocatePoolWithTag(PagedPool, sizeof(*rel), VW_TAG);
            if (!rel) {
                status = STATUS_INSUFFICIENT_RESOURCES;
                break;
            }
            rel->Count = 1;
            rel->Objects[0] = child->Self;
            ObReferenceObject(child->Self);
            irp->IoStatus.Information = (ULONG_PTR)rel;
            status = STATUS_SUCCESS;
        }
        break;
    case IRP_MN_START_DEVICE:
        status = named;
        if (NT_SUCCESS(status)) {
            child->Removed = FALSE;
            RdcuSrVpChildStarted(child->Info.Port);
        }
        break;
    case IRP_MN_QUERY_REMOVE_DEVICE:
    case IRP_MN_CANCEL_REMOVE_DEVICE:
        status = !child->Parent || RdcuSrVpQueryPnp(child->Info.Port, 0,
                  sl->MinorFunction == IRP_MN_QUERY_REMOVE_DEVICE) ? STATUS_SUCCESS : STATUS_UNSUCCESSFUL;
        break;
    case IRP_MN_REMOVE_DEVICE:
        if (child->Parent) {
            child->Removed = TRUE;
            RdcuSrVpChildStopped(child->Info.Port, 1);
            status = STATUS_SUCCESS;
            break;
        }
        /* A missing child stays on the list until PnP gives up its PDO. */
        for (link = &VwChildren; *link; link = &(*link)->Next) {
            if (*link == child) {
                *link = child->Next;
                *remove = TRUE;
                break;
            }
        }
        status = STATUS_SUCCESS;
        break;
    case IRP_MN_SURPRISE_REMOVAL:
        child->RestartParent = NULL;
        for (link = &VwChildren; child->Parent && *link; link = &(*link)->Next) {
            if (*link == child) {
                child->Reported = TRUE;
                (void)VwRetire(link, 0);
                break;
            }
        }
        status = STATUS_SUCCESS;
        break;
    case IRP_MN_QUERY_STOP_DEVICE:
    case IRP_MN_CANCEL_STOP_DEVICE:
        status = !child->Parent || RdcuSrVpQueryPnp(child->Info.Port, 1,
                  sl->MinorFunction == IRP_MN_QUERY_STOP_DEVICE) ? STATUS_SUCCESS : STATUS_UNSUCCESSFUL;
        break;
    case IRP_MN_STOP_DEVICE:
        if (child->Parent)
            RdcuSrVpChildStopped(child->Info.Port, 0);
        status = STATUS_SUCCESS;
        break;
    default:
        break;
    }
    VwUnlock();
    return status;
}

static int VwRequest(void *Device, void *Request, long *Status)
{
    PDEVICE_OBJECT device = (PDEVICE_OBJECT)Device;
    PIRP irp = (PIRP)Request;
    PIO_STACK_LOCATION sl = IoGetCurrentIrpStackLocation(irp);
    VW_CHILD_DEV *child = (VW_CHILD_DEV *)device->DeviceExtension;
    NTSTATUS status = STATUS_NOT_SUPPORTED;
    BOOLEAN remove = FALSE;

    if (device != VwKeep && (!child || *(const ULONG *)child != VW_CHILD))
        return 0;
    if (sl->MajorFunction == IRP_MJ_POWER) {
        PoStartNextPowerIrp(irp);
        status = device != VwKeep && sl->MinorFunction == IRP_MN_WAIT_WAKE ?
                 STATUS_NOT_SUPPORTED : STATUS_SUCCESS;
    } else if (device != VwKeep && sl->MajorFunction == IRP_MJ_PNP) {
        status = VwPnp(child, irp, sl, &remove);
    } else {
        status = STATUS_INVALID_DEVICE_REQUEST;
    }
    irp->IoStatus.Status = status;
    IoCompleteRequest(irp, IO_NO_INCREMENT);
    if (remove)
        IoDeleteDevice(device);
    *Status = status;
    return 1;
}

static void VwLeaving(void *Fe, RDCUSR_PORT *Port)
{
    (void)Fe;
    RdcuSrVpLeaving(Port);
}

static void VwLeft(void *Fe, RDCUSR_PORT *Port)
{
    (void)Fe;
    RdcuSrVpLeft(Port);
}

/* A wait of ms at PASSIVE_LEVEL, outside interrupt time. */
void RdcuSrVwSleep(unsigned long ms)
{
    LARGE_INTEGER due;

    due.QuadPart = -(LONGLONG)ms * 10000;
    (void)KeDelayExecutionThread(KernelMode, FALSE, &due);
}

const RDCUSR_WD_SIDE RdcuSrVxSide = { "vcomm", VwBegin, VwRequest, NULL, VwLeaving, VwLeft, 1 };
