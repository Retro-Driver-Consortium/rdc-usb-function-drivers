/*
 * rdcusrvw.c - the VCOMM side's WDM part (design record 0038, section 10;
 * record 0013, section 7.1; roadmap tasks 9.1 and 9.2): its side table for
 * the front end (rdcusrwd.h), the device object that keeps the image
 * loaded, and the side's wait. Child PDOs publish their names once
 * PnP has made their hardware keys. The Ports children of the NT side on
 * Windows 2000 and later (RDCUSER\PORT, record 0038, section 3.1) are
 * made here too, in both images; the rest is the VCOMM side's, built when
 * RDCUSR_HAS_VCOMM (rdcusrwd.h; record 0038, section 13).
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
 * x86 alone: the image's amd64 build has no VCOMM side, and the parts
 * that only it calls are left out there.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#include <wdm.h>
#include "rdcusrwd.h"
#include "rdcusrch.h"
#if RDCUSR_HAS_VCOMM
#include "rdcusrvp.h"
#endif
#include "rdcusrid.h"
#include "rdcuclut.h"
#include "rdcuclaw.h"

#define VW_TAG        0x77767253UL
#define VW_CHILD      0x50647253UL
#define VW_FDO        0x46647253UL
#define VW_ID_BASE    18
#define VW_SESSION_BASE (RDCUSR_WD_ADAPTER_ID_CHARS + 1)
#define VW_COLLISION_DIGITS 8
#define VW_ID_CHARS   (VW_SESSION_BASE + VW_COLLISION_DIGITS + 1)
#define VW_MAP_PREFIX "RDCUSER\\PORT\\"
#define VW_MAP_PATH   "HARDWARE\\DEVICEMAP\\SERIALCOMM"

typedef struct VwChild {
    ULONG Kind;
    struct VwChild *Next;
    PDEVICE_OBJECT Self;
    PDEVICE_OBJECT Fdo;
    BOOLEAN Nt;
    void *Parent;
    void *RestartParent;
    RDCUSR_PORT_INFO Info;
    ULONG MinPort;
    BOOLEAN Published;
    BOOLEAN Reported;
    BOOLEAN Removed;
    BOOLEAN Named;
    BOOLEAN Stopping;
    BOOLEAN RepairNames;
    KEVENT Stopped;
    WCHAR Instance[VW_ID_CHARS];
    WCHAR MapName[sizeof(VW_MAP_PREFIX) - 1 + VW_ID_CHARS];
    WCHAR Friendly[48];
} VW_CHILD_DEV;

typedef struct VwFdo {
    ULONG Kind;
    PDEVICE_OBJECT Lower;
    WCHAR Name[32];
} VW_FDO_DEV;

static VW_CHILD_DEV *VwChildren;
static void VwStopNt(VW_CHILD_DEV *child);

/* The VCOMM side's own device; NULL in an image with no VCOMM side. */
static PDEVICE_OBJECT VwKeep;
static KEVENT VwNumberLock;

void RdcuSrVwInit(void)
{
    KeInitializeEvent(&VwNumberLock, SynchronizationEvent, TRUE);
    RdcuSrIdInit(&VwNumberLock);
}

static void VwLock(void)
{
    RdcuClAwWaitSignal(&VwNumberLock);
}

static void VwUnlock(void)
{
    (void)KeSetEvent(&VwNumberLock, IO_NO_INCREMENT, FALSE);
}

#if RDCUSR_HAS_VCOMM
static void VwClearMap(void);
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

static long VwBegin(void *Driver, const void *RegistryPath)
{
    PDRIVER_OBJECT driver = (PDRIVER_OBJECT)Driver;
    UNICODE_STRING name;
    LARGE_INTEGER now;
    NTSTATUS s;

    (void)RegistryPath;
    name.Buffer = VwKeepName;
    name.Length = (USHORT)(sizeof(VwKeepName) - sizeof(WCHAR));
    name.MaximumLength = (USHORT)sizeof(VwKeepName);
    s = IoCreateDevice(driver, 0, &name, FILE_DEVICE_UNKNOWN, 0, FALSE, &VwKeep);
    if (!NT_SUCCESS(s)) {
        RdcuClUtLog(RDCUCL_UT_ERR, "rdcusrvw: the device that keeps the image was not made, %08lx\n",
                    (unsigned long)s);
        return (long)s;
    }
    RdcuSrVwInit();
    KeQuerySystemTime(&now);
    if (!RdcuVxPublishEntry((ULONG)now.QuadPart ^ (ULONG)(now.QuadPart >> 32))) {
        IoDeleteDevice(VwKeep);
        VwKeep = NULL;
        return STATUS_UNSUCCESSFUL;
    }
    VwClearMap();
    VwKeep->Flags &= ~DO_DEVICE_INITIALIZING;
    return 0;
}

typedef struct VW_PORT_SCAN {
    AC_PORT_CHOICE Choice;
    const WCHAR *Instance;
    char Name[RDCUSR_VX_KEY_BYTES];
    char Data[RDCUSR_VX_KEY_BYTES];
} VW_PORT_SCAN;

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
    ULONG i, base;
    int ch;

    while (*prefix) {
        if (VwUpper(*name++) != *prefix++)
            return FALSE;
    }
    i = 0;
    base = VW_ID_BASE;
    if (VwUpper(*name) == RDCUSR_WD_SESSION_ID) {
        name++;
        i++;
        base = VW_SESSION_BASE;
    }
    for (; *name && i < VW_ID_CHARS - 1; i++) {
        ch = VwUpper(*name++);
        if (!((ch >= '0' && ch <= '9') || (ch >= 'A' && ch <= 'F')))
            return FALSE;
    }
    return (BOOLEAN)(*name == 0 && (i == base || i == base + VW_COLLISION_DIGITS));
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

static void VwRegistryId(char *id, const WCHAR *instance)
{
    static const char prefix[] = VW_MAP_PREFIX;
    ULONG i;

    for (i = 0; i < sizeof(prefix) - 1; i++)
        id[i] = prefix[i];
    while (*instance)
        id[i++] = (char)*instance++;
    id[i] = 0;
}

#define VW_ENUM_PREFIX "Enum\\"
#define VW_ENUM_PATH_BYTES (sizeof(VW_ENUM_PREFIX) - 1 + sizeof(VW_MAP_PREFIX) - 1 + VW_ID_CHARS)

static void VwEnumPath(char *path, const WCHAR *instance)
{
    ULONG i;

    for (i = 0; i < sizeof(VW_ENUM_PREFIX) - 1; i++)
        path[i] = VW_ENUM_PREFIX[i];
    VwRegistryId(path + i, instance);
}
#endif /* RDCUSR_HAS_VCOMM */

/* Session keys can survive a reboot even when the old COM name is gone. */
static NTSTATUS VwSessionKey(const WCHAR *instance, int nt)
{
    if (nt) {
        static const WCHAR prefix[] =
            L"\\Registry\\Machine\\System\\CurrentControlSet\\Enum\\RDCUSER\\PORT\\";
        WCHAR path[sizeof(prefix) / sizeof(prefix[0]) - 1 + VW_ID_CHARS];
        ULONG i;
        UNICODE_STRING name;
        OBJECT_ATTRIBUTES attrs;
        HANDLE key;
        NTSTATUS status;

        for (i = 0; i < sizeof(prefix) / sizeof(prefix[0]) - 1; i++)
            path[i] = prefix[i];
        while ((path[i++] = *instance++) != 0) {
        }
        RtlInitUnicodeString(&name, path);
        InitializeObjectAttributes(&attrs, &name, OBJ_CASE_INSENSITIVE, NULL, NULL);
        status = ZwOpenKey(&key, KEY_READ, &attrs);
        if (NT_SUCCESS(status)) {
            (void)ZwClose(key);
            return STATUS_OBJECT_NAME_COLLISION;
        }
        if (status == STATUS_OBJECT_NAME_NOT_FOUND || status == STATUS_OBJECT_PATH_NOT_FOUND)
            return STATUS_SUCCESS;
        return status;
    }
#if RDCUSR_HAS_VCOMM
    {
        char path[VW_ENUM_PATH_BYTES];
        int state;

        VwEnumPath(path, instance);
        state = RdcuVxRegKeyState(RDCUSR_VX_HKLM, path);
        if (state < 0)
            return STATUS_UNSUCCESSFUL;
        return state ? STATUS_OBJECT_NAME_COLLISION : STATUS_SUCCESS;
    }
#else
    return STATUS_NOT_SUPPORTED;
#endif
}

#if RDCUSR_HAS_VCOMM
static void VwForgetSessionName(const VW_CHILD_DEV *child)
{
    char path[VW_ENUM_PATH_BYTES];
    unsigned long key;

    if (child->Instance[0] != RDCUSR_WD_SESSION_ID)
        return;
    VwEnumPath(path, child->Instance);
    key = RdcuVxRegOpen(RDCUSR_VX_HKLM, path);
    if (key) {
        RdcuVxRegDeleteValue(key, "PortName");
        RdcuVxRegDeleteValue(key, "FriendlyName");
        RdcuVxRegClose(key);
    }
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
        if (RdcuVxRegString(key, "PortName", scan->Data, &bytes) == 0 && bytes <= sizeof(scan->Data))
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
        if (own && depth == 1 && VwUpper(scan->Name[0]) == RDCUSR_WD_SESSION_ID)
            continue;
        child = RdcuVxRegOpen(key, scan->Name);
        if (child) {
            VwEnumPorts(scan, child, depth - 1, match);
            RdcuVxRegClose(child);
        }
    }
}
#endif /* RDCUSR_HAS_VCOMM */

#define VW_VALUE_WORDS(chars) ((sizeof(KEY_VALUE_PARTIAL_INFORMATION) + \
                               (chars) * sizeof(WCHAR) + sizeof(ULONG) - 1) / sizeof(ULONG))
#define VW_PORT_VALUE_WORDS VW_VALUE_WORDS(AC_COM_NAME_BYTES)

static ULONG VwComNumber(const WCHAR *text, ULONG chars, int terminate)
{
    char com[AC_COM_NAME_BYTES];
    ULONG i;

    if (chars > sizeof(com))
        return 0;
    for (i = 0; i < chars; i++) {
        if (text[i] > 0x7f)
            return 0;
        com[i] = (char)text[i];
    }
    if (terminate && chars < sizeof(com) && chars && com[chars - 1] != 0)
        com[chars++] = 0;
    return AcParsePortName(com, chars);
}

static ULONG VwPortNumber(const KEY_VALUE_PARTIAL_INFORMATION *value, int terminate)
{
    if (value->Type != REG_SZ || value->DataLength % sizeof(WCHAR) != 0)
        return 0;
    return VwComNumber((const WCHAR *)value->Data, value->DataLength / sizeof(WCHAR), terminate);
}

static int VwMissingName(NTSTATUS status)
{
    return status == STATUS_OBJECT_NAME_NOT_FOUND || status == STATUS_OBJECT_PATH_NOT_FOUND;
}

static NTSTATUS VwReadPortNumber(HANDLE key, int terminate, ULONG *number)
{
    ULONG buf[VW_PORT_VALUE_WORDS], got;
    PKEY_VALUE_PARTIAL_INFORMATION value = (PKEY_VALUE_PARTIAL_INFORMATION)buf;
    UNICODE_STRING name;
    NTSTATUS status;

    RtlInitUnicodeString(&name, L"PortName");
    status = ZwQueryValueKey(key, &name, KeyValuePartialInformation, value, sizeof(buf), &got);
    *number = NT_SUCCESS(status) ? VwPortNumber(value, terminate) : 0;
    return status;
}

#if RDCUSR_HAS_VCOMM
static ULONG VwKept(HANDLE key)
{
    ULONG number;

    (void)VwReadPortNumber(key, 0, &number);
    return number;
}
#endif

static NTSTATUS VwReadFriendlyNumber(HANDLE key, ULONG *number)
{
    ULONG buf[VW_VALUE_WORDS(48)], got, chars, start;
    PKEY_VALUE_PARTIAL_INFORMATION value = (PKEY_VALUE_PARTIAL_INFORMATION)buf;
    const WCHAR *text = (const WCHAR *)value->Data;
    UNICODE_STRING name;
    NTSTATUS status;

    *number = 0;
    RtlInitUnicodeString(&name, L"FriendlyName");
    status = ZwQueryValueKey(key, &name, KeyValuePartialInformation, value, sizeof(buf), &got);
    if (!NT_SUCCESS(status) || value->Type != REG_SZ || value->DataLength % sizeof(WCHAR) != 0)
        return status;
    chars = value->DataLength / sizeof(WCHAR);
    if (chars && text[chars - 1] == 0)
        chars--;
    if (!chars || text[chars - 1] != ')')
        return STATUS_SUCCESS;
    for (start = chars - 1; start && text[start - 1] != '('; start--)
        ;
    if (start)
        *number = VwComNumber(text + start, chars - 1 - start, 1);
    return STATUS_SUCCESS;
}

/* The installer owns ComDB. Its bitmap cannot identify another port's
   claim. Read SERIALCOMM and live devnodes, including those before START. */
static NTSTATUS VwScanNtPorts(AC_PORT_CHOICE *choice, const VW_CHILD_DEV *child)
{
    const VW_CHILD_DEV *other;
    ULONG buf[VW_PORT_VALUE_WORDS], i, got, number;
    PKEY_VALUE_PARTIAL_INFORMATION value = (PKEY_VALUE_PARTIAL_INFORMATION)buf;
    UNICODE_STRING name;
    OBJECT_ATTRIBUTES attrs;
    HANDLE key;
    NTSTATUS status;

    RtlInitUnicodeString(&name, L"\\Registry\\Machine\\Hardware\\DeviceMap\\SerialComm");
    InitializeObjectAttributes(&attrs, &name, OBJ_CASE_INSENSITIVE, NULL, NULL);
    status = ZwOpenKey(&key, KEY_READ, &attrs);
    if (NT_SUCCESS(status)) {
        for (i = 0;; i++) {
            status = ZwEnumerateValueKey(key, i, KeyValuePartialInformation, value, sizeof(buf), &got);
            if (status == STATUS_BUFFER_OVERFLOW || status == STATUS_BUFFER_TOO_SMALL)
                continue;
            if (!NT_SUCCESS(status))
                break;
            AcNotePortNumber(choice, VwPortNumber(value, 1), 0);
        }
        (void)ZwClose(key);
        if (status != STATUS_NO_MORE_ENTRIES)
            return status;
    } else if (!VwMissingName(status)) {
        return status;
    }

    for (other = VwChildren; other; other = other->Next) {
        if (other == child || !other->Nt || !other->Published || other->Removed)
            continue;
        status = IoOpenDeviceRegistryKey(other->Self, PLUGPLAY_REGKEY_DEVICE, KEY_READ, &key);
        if (VwMissingName(status))
            continue;
        if (!NT_SUCCESS(status))
            return status;

        status = VwReadPortNumber(key, 1, &number);
        if (NT_SUCCESS(status) || VwMissingName(status)) {
            AcNotePortNumber(choice, number, 0);
            status = VwReadFriendlyNumber(key, &number);
            AcNotePortNumber(choice, number, 0);
        }
        (void)ZwClose(key);
        if (!NT_SUCCESS(status) && !VwMissingName(status))
            return status;
    }
    return STATUS_SUCCESS;
}

static NTSTATUS VwWrite(HANDLE key, const WCHAR *name, WCHAR *value)
{
    UNICODE_STRING n, v;

    RtlInitUnicodeString(&n, name);
    RtlInitUnicodeString(&v, value);
    return ZwSetValueKey(key, &n, 0, REG_SZ, value, v.MaximumLength);
}

#if RDCUSR_HAS_VCOMM
/* Windows 95 has no HARDWARE\\DEVICEMAP\\SERIALCOMM key: the first driver
   to publish a port makes it. The write then reports a missing key (the
   leaf, or DEVICEMAP above it): make each missing level in the registry's
   own (persistent) form, as the host's volatile keys are kept apart from the
   registry other drivers and VCOMM read, and write again. */
static NTSTATUS VwMakeMapKey(void)
{
    static const WCHAR hardware[] = L"\\Registry\\Machine\\Hardware";
    static const WCHAR deviceMap[] = L"\\Registry\\Machine\\Hardware\\DeviceMap";
    static const WCHAR serialComm[] = L"\\Registry\\Machine\\Hardware\\DeviceMap\\SerialComm";
    static const WCHAR *const path[] = { hardware, deviceMap, serialComm };
    UNICODE_STRING key;
    OBJECT_ATTRIBUTES attrs;
    HANDLE handle;
    NTSTATUS status = STATUS_SUCCESS;
    ULONG i;

    for (i = 0; i < sizeof(path) / sizeof(path[0]); i++) {
        RtlInitUnicodeString(&key, path[i]);
        InitializeObjectAttributes(&attrs, &key, OBJ_CASE_INSENSITIVE, NULL, NULL);
        status = ZwCreateKey(&handle, KEY_SET_VALUE, &attrs, 0, NULL, REG_OPTION_NON_VOLATILE, NULL);
        if (NT_SUCCESS(status))
            (void)ZwClose(handle);
        else if (status != STATUS_OBJECT_NAME_COLLISION)
            return status;
    }
    return STATUS_SUCCESS;
}

static NTSTATUS VwPublish(const WCHAR *name, WCHAR *com, ULONG bytes)
{
    NTSTATUS status = RtlWriteRegistryValue(RTL_REGISTRY_DEVICEMAP, L"SERIALCOMM",
                                            (PWSTR)name, REG_SZ, com, bytes);

    if (status != STATUS_OBJECT_NAME_NOT_FOUND && status != STATUS_OBJECT_PATH_NOT_FOUND)
        return status;
    status = VwMakeMapKey();
    if (!NT_SUCCESS(status))
        return status;
    return RtlWriteRegistryValue(RTL_REGISTRY_DEVICEMAP, L"SERIALCOMM",
                                 (PWSTR)name, REG_SZ, com, bytes);
}
#endif /* RDCUSR_HAS_VCOMM */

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

static NTSTATUS VwScanPorts(AC_PORT_CHOICE *choice, const VW_CHILD_DEV *child)
{
#if RDCUSR_HAS_VCOMM
    VW_PORT_SCAN scan;
    unsigned long key, i, bytes, result;

    if (child->Nt)
        return VwScanNtPorts(choice, child);

    scan.Choice = *choice;
    scan.Instance = child->Instance;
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
                               VwSameInstance(scan.Name + sizeof(VW_MAP_PREFIX) - 1, scan.Instance));
        }
        RdcuVxRegClose(key);
    }
    key = RdcuVxRegOpen(RDCUSR_VX_HKLM, "Enum");
    if (key) {
        VwEnumPorts(&scan, key, 3, 1);
        RdcuVxRegClose(key);
    }
    *choice = scan.Choice;
    return STATUS_SUCCESS;
#else
    return VwScanNtPorts(choice, child);
#endif
}

#if RDCUSR_HAS_VCOMM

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
    if (child->Instance[0] != RDCUSR_WD_SESSION_ID)
        choice.Kept = VwKept(hardware);
    (void)VwScanPorts(&choice, child);
    number = RdcuSrVpReserve(&child->Info, &choice);
    status = STATUS_INSUFFICIENT_RESOURCES;
    if (number) {
        bytes = VwFormatNames(number, com, child->Friendly);
        status = VwWrite(hardware, L"PortName", com);
        if (NT_SUCCESS(status))
            status = VwWrite(hardware, L"FriendlyName", child->Friendly);
        if (NT_SUCCESS(status))
            status = VwPublish(child->MapName, com, bytes);
        if (NT_SUCCESS(status)) {
            child->Named = TRUE;
        } else {
            VwForgetSessionName(child);
            RdcuSrVpLeft(child->Info.Port);
        }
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
    (void)VwScanPorts(&choice, child);
    if (choice.Kept == number && AcChoosePort(&choice) == number) {
        bytes = VwFormatNames(number, com, friendly);
        status = VwWrite(hardware, L"FriendlyName", friendly);
        if (NT_SUCCESS(status)) {
            status = VwPublish(child->MapName, com, bytes);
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
#endif /* RDCUSR_HAS_VCOMM */

void RdcuSrVwIdentity(PDEVICE_OBJECT parent, PDEVICE_OBJECT lower, RDCUCL_DEV *dev,
                      const RDCUSR_PORT_INFO *info, int mosChannels, int nt, WCHAR *id)
{
    (void)RdcuSrIdentity(parent, lower, dev, info, mosChannels, nt, id, NULL);
}

long RdcuSrVwArrived(void *Fe, PDEVICE_OBJECT Fdo, PDEVICE_OBJECT Pdo,
                     const WCHAR *AdapterId, const RDCUSR_PORT_INFO *Info, int MosChannels,
                     unsigned long MinPort, int Nt)
{
    static const WCHAR prefix[] = L"RDCUSER\\PORT\\";
    WCHAR instance[VW_ID_CHARS];
    static const WCHAR hex[] = L"0123456789ABCDEF";
    VW_CHILD_DEV *child, *other, **tail;
    ULONG suffix = 0;
    const WCHAR *a, *b;
    PDEVICE_OBJECT device = NULL;
    NTSTATUS status;
    ULONG i, channel, base;
    BOOLEAN session;

    VwLock();
    if (!AdapterId[0]) {
        RdcuClUtLog(RDCUCL_UT_ERR, "rdcusrvw: no stable identity for interface %lu\n", Info->Interface);
        VwUnlock();
        return Nt ? STATUS_IO_DEVICE_ERROR : STATUS_SUCCESS;
    }
    session = (BOOLEAN)(AdapterId[0] == RDCUSR_WD_SESSION_ID);
    for (i = 0; AdapterId[i]; i++)
        instance[i] = AdapterId[i];
    /* Separately bound functions and single-channel bridges keep their
       interface suffix. A shared MosChip interface needs channel digits. */
    channel = MosChannels ?
        Info->PortIndex : Info->Interface;
    instance[i++] = hex[(channel >> 4) & 15];
    instance[i++] = hex[channel & 15];
    base = i;
    instance[base] = 0;
    for (other = VwChildren; other; other = other->Next) {
        if (other->RestartParent != Fe)
            continue;
        for (i = 0; i < base && instance[i] == other->Instance[i]; i++) {
        }
        if (i == base) {
            other->RestartParent = NULL;
            other->Parent = Fe;
            other->Info = *Info;
            other->MinPort = MinPort;
#if RDCUSR_HAS_VCOMM
            if (other->Named) {
                other->Named = FALSE;
                (void)VwNameChild(other);
            }
#endif
            other->Published = (BOOLEAN)!Nt;
            VwUnlock();
            if (!Nt)
                IoInvalidateDeviceRelations(Pdo, BusRelations);
            return STATUS_SUCCESS;
        }
    }
    for (;;) {
        for (other = VwChildren; other; other = other->Next) {
            for (a = instance, b = other->Instance; *a && *a == *b; a++, b++) {
            }
            if (*a == *b)
                break;
        }
        status = other ? STATUS_OBJECT_NAME_COLLISION : STATUS_SUCCESS;
        if (!other && session)
            status = VwSessionKey(instance, Nt);
        if (status != STATUS_OBJECT_NAME_COLLISION)
            break;
        if (++suffix == 0) {
            status = STATUS_INSUFFICIENT_RESOURCES;
            break;
        }
        for (i = 0; i < VW_COLLISION_DIGITS; i++)
            instance[base + i] = hex[(suffix >> (28 - 4 * i)) & 15];
        instance[base + VW_COLLISION_DIGITS] = 0;
    }
    if (NT_SUCCESS(status))
        status = IoCreateDevice(Fdo->DriverObject, sizeof(*child), NULL, FILE_DEVICE_SERIAL_PORT,
                                FILE_AUTOGENERATED_DEVICE_NAME, FALSE, &device);
    if (!NT_SUCCESS(status)) {
        if (!Nt)
            RdcuClUtLog(RDCUCL_UT_ERR, "rdcusrvw: Ports child was not made, %08lx\n",
                        (unsigned long)status);
        VwUnlock();
        return Nt ? status : STATUS_SUCCESS;
    }
    child = (VW_CHILD_DEV *)device->DeviceExtension;
    child->Kind = VW_CHILD;
    child->Nt = (BOOLEAN)Nt;
    child->Published = (BOOLEAN)!Nt;
    KeInitializeEvent(&child->Stopped, NotificationEvent, TRUE);
    child->Self = device;
    child->Parent = Fe;
    child->Info = *Info;
    child->MinPort = MinPort;
    for (i = 0; i < sizeof(prefix) / sizeof(prefix[0]) - 1; i++)
        child->MapName[i] = prefix[i];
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
    if (!Nt)
        IoInvalidateDeviceRelations(Pdo, BusRelations);
    return STATUS_SUCCESS;
}

/* A parent restart alone does not bring a stopped NT child back. */
int RdcuSrVwNtChildStarted(void *Fe)
{
    VW_CHILD_DEV *child;
    int started = 0;

    VwLock();
    for (child = VwChildren; child; child = child->Next) {
        if (child->Parent == Fe && child->Nt && child->Named) {
            started = 1;
            break;
        }
    }
    VwUnlock();
    return started;
}

/* A native NT start exposes the group only after all PDOs exist. */
void RdcuSrVwPublishNt(void *Fe, PDEVICE_OBJECT Pdo)
{
    VW_CHILD_DEV *child;

    VwLock();
    for (child = VwChildren; child; child = child->Next)
        if (child->Parent == Fe)
            child->Published = TRUE;
    VwUnlock();
    IoInvalidateDeviceRelations(Pdo, BusRelations);
}

/* A reported PDO belongs to PnP until REMOVE. CONFIGMG can send that
   IRP first, with no later notification when the parent goes away. */
static BOOLEAN VwRetire(VW_CHILD_DEV **link, int final)
{
    VW_CHILD_DEV *child = *link;

#if RDCUSR_HAS_VCOMM
    if (child->Parent && !child->Nt && child->Named) {
        RdcuSrVpChildGone(child->Info.Port);
        VwForgetSessionName(child);
        (void)RtlDeleteRegistryValue(RTL_REGISTRY_DEVICEMAP, L"SERIALCOMM", child->MapName);
    }
#endif
    child->Parent = NULL;
    child->Published = FALSE;
    if (child->Reported && !(final && child->Removed))
        return TRUE;
    *link = child->Next;
    IoDeleteDevice(child->Self);
    return FALSE;
}

/* Called with the number lock held. The stopped event keeps this
   child's PnP transitions and parent detach behind its session drain. */
static void VwWaitStopped(VW_CHILD_DEV *child)
{
    while (child->Stopping) {
        VwUnlock();
        (void)KeWaitForSingleObject(&child->Stopped, Executive, KernelMode, FALSE, NULL);
        VwLock();
    }
}

static void VwStopNt(VW_CHILD_DEV *child)
{
    child->Named = FALSE;
    child->Stopping = TRUE;
    KeClearEvent(&child->Stopped);
    VwUnlock();
    RdcuSrNtChildStop(child->Info.Port);
    VwLock();
    child->Stopping = FALSE;
    (void)KeSetEvent(&child->Stopped, IO_NO_INCREMENT, FALSE);
}

void RdcuSrVwGone(void *Fe, PDEVICE_OBJECT Pdo, int stopping)
{
    VW_CHILD_DEV **link;
    BOOLEAN changed = FALSE;

    VwLock();
    link = &VwChildren;
    while (*link) {
        if ((*link)->Parent == Fe) {
            VW_CHILD_DEV *child = *link;

            if (child->Stopping) {
                PDEVICE_OBJECT device = child->Self;
                ObReferenceObject(device);
                VwWaitStopped(child);
                ObDereferenceObject(device);
                link = &VwChildren;
                continue;
            }
            if (child->Nt && child->Named) {
                VwStopNt(child);
                link = &VwChildren;
                continue;
            }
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
        if (child->Parent == Fe && child->Published)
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
        if (child->Parent == Fe && child->Published) {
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

static NTSTATUS VwStartNt(VW_CHILD_DEV *child)
{
    HANDLE key;
    AC_PORT_CHOICE choice = { { 0 }, { 0 }, 0, 0 };
    NTSTATUS status, restore;
    ULONG installed, number;
    WCHAR com[AC_COM_NAME_BYTES];
    VW_FDO_DEV *fdo;
    int session = child->Instance[0] == RDCUSR_WD_SESSION_ID;

    if (!child->Parent || !child->Published || !child->Fdo)
        return STATUS_NO_SUCH_DEVICE;
    if (child->Named) {
        (void)RdcuSrNtChildQuery(child->Info.Port, 1, 0);
        (void)RdcuSrNtChildQuery(child->Info.Port, 0, 0);
        return STATUS_SUCCESS;
    }
    key = NULL;
    status = IoOpenDeviceRegistryKey(child->Self, PLUGPLAY_REGKEY_DEVICE,
                                     session ? KEY_READ : KEY_READ | KEY_SET_VALUE, &key);
    if (!NT_SUCCESS(status)) {
        if (!session)
            return status;
        key = NULL;
    }
    installed = 0;
    if (key)
        (void)VwReadPortNumber(key, 1, &installed);
    choice.Kept = installed;
    choice.Minimum = child->MinPort;
    if (session) {
        status = VwScanPorts(&choice, child);
        if (!NT_SUCCESS(status)) {
            if (key)
                (void)ZwClose(key);
            return status;
        }
    }
    fdo = (VW_FDO_DEV *)child->Fdo->DeviceExtension;
    status = RdcuSrNtChildStart(&child->Info, &choice, child->Fdo, fdo->Name, &number);
    if (NT_SUCCESS(status)) {
        (void)VwFormatNames(number, com, child->Friendly);
        if (!session)
            status = VwWrite(key, L"PortName", com);
        else if (child->RepairNames || (installed && number != installed)) {
            if (key)
                (void)ZwClose(key);
            key = NULL;
            status = IoOpenDeviceRegistryKey(child->Self, PLUGPLAY_REGKEY_DEVICE,
                                             KEY_READ | KEY_SET_VALUE, &key);
            if (NT_SUCCESS(status))
                status = VwWrite(key, L"PortName", com);
            if (NT_SUCCESS(status)) {
                status = VwWrite(key, L"FriendlyName", child->Friendly);
                if (NT_SUCCESS(status)) {
                    child->RepairNames = FALSE;
                } else if (installed && number != installed) {
                    (void)VwFormatNames(installed, com, child->Friendly);
                    restore = VwWrite(key, L"PortName", com);
                    if (!NT_SUCCESS(restore)) {
                        child->RepairNames = TRUE;
                        status = restore;
                        RdcuClUtLog(RDCUCL_UT_ERR, "rdcusrvw: restoring PortName failed, %08lx\n",
                                    (unsigned long)restore);
                    }
                } else {
                    child->RepairNames = TRUE;
                }
            }
        }
        if (NT_SUCCESS(status)) {
            child->Named = TRUE;
            child->Removed = FALSE;
            RdcuSrNtChildCommit(child->Info.Port);
        } else {
            VwStopNt(child);
        }
    }
    if (key)
        (void)ZwClose(key);
    return status;
}

static void VwStopChild(VW_CHILD_DEV *child, int removed)
{
    if (child->Nt) {
        if (child->Named)
            VwStopNt(child);
    } else {
#if RDCUSR_HAS_VCOMM
        RdcuSrVpChildStopped(child->Info.Port, removed);
#endif
    }
    (void)removed;
}

static NTSTATUS VwPnp(VW_CHILD_DEV *child, PIRP irp, PIO_STACK_LOCATION sl, BOOLEAN *remove)
{
    static const WCHAR deviceId[] = L"RDCUSER\\PORT";
    PDEVICE_CAPABILITIES caps;
    PDEVICE_RELATIONS rel;
    VW_CHILD_DEV **link;
    NTSTATUS named = STATUS_NO_SUCH_DEVICE, status = irp->IoStatus.Status;

    VwLock();
    VwWaitStopped(child);
#if RDCUSR_HAS_VCOMM
    if (child->Parent && !child->Nt && (sl->MinorFunction == IRP_MN_QUERY_ID ||
                         sl->MinorFunction == IRP_MN_QUERY_DEVICE_RELATIONS ||
                         sl->MinorFunction == IRP_MN_QUERY_CAPABILITIES ||
                         sl->MinorFunction == IRP_MN_QUERY_DEVICE_TEXT ||
                         sl->MinorFunction == IRP_MN_START_DEVICE))
        named = VwNameChild(child);
#endif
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
            caps->SilentInstall = TRUE;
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
            status = child->Named ? VwText(irp, child->Friendly, 0) :
                     child->Nt ? VwText(irp, L"USB Serial Port (RDC)", 0) : named;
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
        if (child->Nt) {
            status = VwStartNt(child);
            break;
        }
        status = named;
#if RDCUSR_HAS_VCOMM
        if (NT_SUCCESS(status)) {
            child->Removed = FALSE;
            RdcuSrVpChildStarted(child->Info.Port);
        }
#endif
        break;
    case IRP_MN_QUERY_REMOVE_DEVICE:
    case IRP_MN_CANCEL_REMOVE_DEVICE:
        if (child->Nt) {
            status = !child->Parent || RdcuSrNtChildQuery(child->Info.Port, 0,
                     sl->MinorFunction == IRP_MN_QUERY_REMOVE_DEVICE) ? STATUS_SUCCESS : STATUS_DEVICE_BUSY;
            break;
        }
#if RDCUSR_HAS_VCOMM
        status = !child->Parent || RdcuSrVpQueryPnp(child->Info.Port, 0,
                  sl->MinorFunction == IRP_MN_QUERY_REMOVE_DEVICE) ? STATUS_SUCCESS : STATUS_UNSUCCESSFUL;
#endif
        break;
    case IRP_MN_REMOVE_DEVICE:
        child->Fdo = NULL;
        if (child->Parent) {
            child->Removed = TRUE;
            VwStopChild(child, 1);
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
        if (child->Parent && child->Nt && child->Named)
            VwStopNt(child);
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
        if (child->Nt) {
            status = !child->Parent || RdcuSrNtChildQuery(child->Info.Port, 1,
                     sl->MinorFunction == IRP_MN_QUERY_STOP_DEVICE) ? STATUS_SUCCESS : STATUS_DEVICE_BUSY;
            break;
        }
#if RDCUSR_HAS_VCOMM
        status = !child->Parent || RdcuSrVpQueryPnp(child->Info.Port, 1,
                  sl->MinorFunction == IRP_MN_QUERY_STOP_DEVICE) ? STATUS_SUCCESS : STATUS_UNSUCCESSFUL;
#endif
        break;
    case IRP_MN_STOP_DEVICE:
        if (child->Parent)
            VwStopChild(child, 0);
        status = STATUS_SUCCESS;
        break;
    default:
        break;
    }
    VwUnlock();
    return status;
}

int RdcuSrVwIsNtChild(PDEVICE_OBJECT Pdo)
{
    VW_CHILD_DEV *child;
    int found = 0;

    VwLock();
    for (child = VwChildren; child && !found; child = child->Next)
        found = child->Nt && child->Self == Pdo;
    VwUnlock();
    return found;
}

long RdcuSrVwAddChild(PDRIVER_OBJECT Driver, PDEVICE_OBJECT Pdo)
{
    static const WCHAR prefix[] = L"\\Device\\RdcuSerialPnp";
    static const WCHAR hex[] = L"0123456789ABCDEF";
    static ULONG next;
    VW_CHILD_DEV *child = (VW_CHILD_DEV *)Pdo->DeviceExtension;
    VW_FDO_DEV *ext;
    UNICODE_STRING name;
    WCHAR text[32];
    PDEVICE_OBJECT device;
    NTSTATUS status;
    ULONG i, serial;

    VwLock();
    if (!child->Parent || child->Fdo) {
        VwUnlock();
        return STATUS_NO_SUCH_DEVICE;
    }
    for (i = 0; prefix[i]; i++)
        text[i] = prefix[i];
    text[i + 8] = 0;
    do {
        serial = next++;
        for (i = 0; i < 8; i++, serial >>= 4)
            text[sizeof(prefix) / sizeof(prefix[0]) + 6 - i] = hex[serial & 15];
        RtlInitUnicodeString(&name, text);
        status = IoCreateDevice(Driver, sizeof(*ext), &name, FILE_DEVICE_SERIAL_PORT,
                                FILE_DEVICE_SECURE_OPEN, TRUE, &device);
    } while (status == STATUS_OBJECT_NAME_COLLISION);
    if (NT_SUCCESS(status)) {
        ext = (VW_FDO_DEV *)device->DeviceExtension;
        ext->Kind = VW_FDO;
        for (i = 0; i <= name.Length / sizeof(WCHAR); i++)
            ext->Name[i] = text[i];
        ext->Lower = IoAttachDeviceToDeviceStack(device, Pdo);
        if (!ext->Lower) {
            IoDeleteDevice(device);
            status = STATUS_NO_SUCH_DEVICE;
        } else {
            child->Fdo = device;
            device->Flags |= DO_BUFFERED_IO | (ext->Lower->Flags & DO_POWER_PAGABLE);
            device->Flags &= ~DO_DEVICE_INITIALIZING;
        }
    }
    VwUnlock();
    return status;
}

int RdcuSrVwRequest(void *Device, void *Request, long *Status)
{
    PDEVICE_OBJECT device = (PDEVICE_OBJECT)Device;
    PIRP irp = (PIRP)Request;
    PIO_STACK_LOCATION sl = IoGetCurrentIrpStackLocation(irp);
    VW_CHILD_DEV *child = (VW_CHILD_DEV *)device->DeviceExtension;
    NTSTATUS status = STATUS_NOT_SUPPORTED;
    BOOLEAN remove = FALSE;

    if (device != VwKeep && child && child->Kind == VW_FDO) {
        VW_FDO_DEV *fdo = (VW_FDO_DEV *)child;
        BOOLEAN removing = (BOOLEAN)(sl->MajorFunction == IRP_MJ_PNP &&
                                      sl->MinorFunction == IRP_MN_REMOVE_DEVICE);

        if (sl->MajorFunction == IRP_MJ_POWER) {
            PoStartNextPowerIrp(irp);
            IoSkipCurrentIrpStackLocation(irp);
            *Status = PoCallDriver(fdo->Lower, irp);
            return 1;
        }
        if (sl->MajorFunction != IRP_MJ_PNP && sl->MajorFunction != IRP_MJ_SYSTEM_CONTROL)
            return 0;
        IoSkipCurrentIrpStackLocation(irp);
        *Status = IoCallDriver(fdo->Lower, irp);
        if (removing) {
            IoDetachDevice(fdo->Lower);
            IoDeleteDevice(device);
        }
        return 1;
    }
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

#if RDCUSR_HAS_VCOMM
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
#endif

/* A wait of ms at PASSIVE_LEVEL, outside interrupt time. */
void RdcuSrVwSleep(unsigned long ms)
{
    LARGE_INTEGER due;

    due.QuadPart = -(LONGLONG)ms * 10000;
    (void)KeDelayExecutionThread(KernelMode, FALSE, &due);
}

#if RDCUSR_HAS_VCOMM
const RDCUSR_WD_SIDE RdcuSrVxSide = { "vcomm", VwBegin, RdcuSrVwRequest, NULL, VwLeaving, VwLeft, 1 };
#endif
