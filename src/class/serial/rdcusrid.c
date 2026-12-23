/* Shared serial port identity (record 0038, sections 11.4, 11.10 and 12).
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#include <wdm.h>
#include "rdcusrid.h"
#include "rdcuclaw.h"
#include "rdcuclut.h"
#include "rdcusrvp.h"
#include "rdcusrwd.h"

#define ID_TAG 0x77767253UL
#define VW_SESSION_BITS 12
#define VW_SESSION_MASK ((1UL << VW_SESSION_BITS) - 1)

static PKEVENT IdNumberLock;
static ULONGLONG VwSession;

void RdcuSrIdInit(PKEVENT numberLock)
{
    /* Skip the current interval, which an earlier load could have used. */
    VwSession = (KeQueryInterruptTime() & ~(ULONGLONG)VW_SESSION_MASK) | VW_SESSION_MASK;
    IdNumberLock = numberLock;
}

/* USB 2.0 sections 9.3 and 9.6.7: GET_DESCRIPTOR(String), with the
   first supported LANGID from string zero. Hash the UTF-16 bytes. */
static ULONG IdString(RDCUCL_DEV *dev, ULONG index, UCHAR *data)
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

static ULONG IdReadSerial(RDCUCL_DEV *dev, ULONG index, UCHAR *data)
{
    ULONG bytes = IdString(dev, index, data);

    if (!bytes)
        bytes = IdString(dev, index, data);
    return bytes;
}

static NTSTATUS IdDone(PDEVICE_OBJECT device, PIRP irp, PVOID context)
{
    (void)device;
    (void)irp;
    (void)KeSetEvent((PKEVENT)context, IO_NO_INCREMENT, FALSE);
    return STATUS_MORE_PROCESSING_REQUIRED;
}

static WCHAR *IdParentId(PDEVICE_OBJECT lower, BUS_QUERY_ID_TYPE type)
{
    KEVENT done;
    PIO_STACK_LOCATION next;
    NTSTATUS status;
    WCHAR *text = NULL;
    USHORT size = IoSizeOfIrp(lower->StackSize);
    PIRP irp = (PIRP)ExAllocatePoolWithTag(NonPagedPool, size, ID_TAG);

    if (!irp)
        return NULL;
    KeInitializeEvent(&done, NotificationEvent, FALSE);
    IoInitializeIrp(irp, size, lower->StackSize);
    irp->IoStatus.Status = STATUS_NOT_SUPPORTED;
    next = IoGetNextIrpStackLocation(irp);
    next->MajorFunction = IRP_MJ_PNP;
    next->MinorFunction = IRP_MN_QUERY_ID;
    next->Parameters.QueryId.IdType = type;
    IoSetCompletionRoutine(irp, IdDone, &done, TRUE, TRUE, TRUE);
    status = IoCallDriver(lower, irp);
    if (status == STATUS_PENDING)
        RdcuClAwWaitSignal(&done);
    if (NT_SUCCESS(irp->IoStatus.Status))
        text = (WCHAR *)irp->IoStatus.Information;
    ExFreePool(irp);
    return text;
}

/* The characters of an instance id's route and controller location when
   the bus qualified it itself, a form no known loader makes: route, "-",
   a controller location with a colon, "-" and an arrival sequence. The
   sequence is left out. 0 for any other form. */
static ULONG IdQualifiedRoute(const WCHAR *instance, ULONG chars)
{
    ULONG tail = chars, route, i;

    while (tail && instance[tail - 1] >= L'0' && instance[tail - 1] <= L'9')
        tail--;
    if (tail < 2 || tail == chars || instance[tail - 1] != L'-')
        return 0;
    for (route = 0; route < tail - 1 && instance[route] != L'-'; route++) {
    }
    if (route == 0 || route == tail - 1)
        return 0;
    for (i = route + 1; i < tail - 1; i++)
        if (instance[i] == L':')
            return tail - 1;
    return 0;
}

static void IdHash(ULONG *first, ULONG *second, const void *data, ULONG bytes)
{
    const UCHAR *p = (const UCHAR *)data;

    while (bytes--) {
        *first = (*first ^ *p) * 16777619UL;
        *second = *second * 33UL ^ *p++;
    }
}

static void IdAscii(char *ascii, const WCHAR *wide, ULONG chars)
{
    ULONG i;

    for (i = 0; i < chars && i < RDCUSR_ID_TEXT - 1 && wide[i]; i++)
        ascii[i] = (char)(wide[i] >= 32 && wide[i] <= 126 ? wide[i] : '?');
    ascii[i] = 0;
}

static BOOLEAN IdNt(PDEVICE_OBJECT parent, PDEVICE_OBJECT lower, RDCUCL_DEV *dev,
                    const RDCUSR_PORT_INFO *info, ULONG *first, ULONG *second,
                    RDCUSR_ID_TRACE *trace)
{
    union {
        WCHAR Text[RDCUSR_ID_TEXT];
        UCHAR String[256];
    } data;
    WCHAR *instance;
    ULONG bytes, n = 0, qualified = 0;
    ULONG locationTag = 3, instanceTag = 4;
    ULONG model = ((ULONG)info->Vendor << 16) | info->Product;
    BOOLEAN located;

    trace->Source = "none";
    trace->Location[0] = trace->Instance[0] = trace->Route[0] = trace->Serial[0] = 0;
    located = (BOOLEAN)(NT_SUCCESS(IoGetDeviceProperty(parent, DevicePropertyLocationInformation,
                                              sizeof(data.Text), data.Text, &bytes)) &&
              bytes > sizeof(WCHAR) && bytes <= sizeof(data.Text) &&
              bytes % sizeof(WCHAR) == 0 && data.Text[0] &&
              data.Text[bytes / sizeof(WCHAR) - 1] == 0);
    if (located)
        IdAscii(trace->Location, data.Text, bytes / sizeof(WCHAR) - 1);

    instance = IdParentId(lower, BusQueryInstanceID);
    if (instance) {
        for (n = 0; n < RDCUSR_ID_TEXT && instance[n]; n++) {
        }
        IdAscii(trace->Instance, instance, n);
        if (n < RDCUSR_ID_TEXT)
            qualified = IdQualifiedRoute(instance, n);
    }

    if (info->SerialIndex) {
        n = IdReadSerial(dev, info->SerialIndex, data.String);
        if (n) {
            IdAscii(trace->Serial, data.Text + 1, n / sizeof(WCHAR));
            IdHash(first, second, &model, sizeof(model));
            IdHash(first, second, data.String + 2, n);
            trace->Source = "serial";
        }
    } else {
        *first ^= model;
        if (located && !qualified) {
            IdHash(first, second, &locationTag, sizeof(locationTag));
            IdHash(first, second, data.Text, bytes);
            trace->Source = "location";
        }
        if (qualified) {
            IdHash(first, second, &instanceTag, sizeof(instanceTag));
            IdHash(first, second, instance, qualified * sizeof(WCHAR));
            IdAscii(trace->Route, instance, qualified);
            trace->Source = "route";
        }
    }
    if (instance)
        ExFreePool(instance);
    return (BOOLEAN)(info->SerialIndex ? n != 0 : qualified != 0 || located);
}

static ULONGLONG VwNextSession(void)
{
    ULONGLONG base, session;

    for (;;) {
        RdcuClAwWaitSignal(IdNumberLock);
        base = KeQueryInterruptTime() & ~(ULONGLONG)VW_SESSION_MASK;
        if (base > VwSession) {
            session = VwSession = base;
            (void)KeSetEvent(IdNumberLock, IO_NO_INCREMENT, FALSE);
            return session;
        }
        if ((VwSession & VW_SESSION_MASK) != VW_SESSION_MASK) {
            session = ++VwSession;
            (void)KeSetEvent(IdNumberLock, IO_NO_INCREMENT, FALSE);
            return session;
        }
        (void)KeSetEvent(IdNumberLock, IO_NO_INCREMENT, FALSE);
        RdcuSrVwSleep(1);
    }
}

static int IdUpper(int ch)
{
    return ch >= 'a' && ch <= 'z' ? ch - ('a' - 'A') : ch;
}

#define ID_INSTANCE_CHARS 256
#define ID_ENUM_CHARS     512
/* The most keys the devnode search reads. A key whose entries never end,
   or always overflow, would otherwise hold the arrival for good; a device
   id gets one instance for each socket it has met, far fewer than this. */
#define ID_DEVNODE_SEARCH 4096

typedef struct ID_DEVNODE {
    WCHAR Driver[128];
    WCHAR Path[ID_ENUM_CHARS];
    union {
        KEY_BASIC_INFORMATION Key;
        KEY_VALUE_PARTIAL_INFORMATION Value;
        ULONG Room[(sizeof(KEY_BASIC_INFORMATION) + ID_INSTANCE_CHARS * sizeof(WCHAR)) / sizeof(ULONG)];
    } Data;
} ID_DEVNODE;

static NTSTATUS IdOpenPath(HANDLE *key, const WCHAR *path)
{
    UNICODE_STRING name;
    OBJECT_ATTRIBUTES attrs;

    RtlInitUnicodeString(&name, path);
    InitializeObjectAttributes(&attrs, &name, OBJ_CASE_INSENSITIVE, NULL, NULL);
    return ZwOpenKey(key, KEY_READ, &attrs);
}

/* Whether the devnode at w->Path has w->Driver as its driver key. */
static BOOLEAN IdOwnDevnode(ID_DEVNODE *w)
{
    UNICODE_STRING name;
    HANDLE key;
    NTSTATUS status;
    const WCHAR *text = (const WCHAR *)w->Data.Value.Data;
    ULONG got, i, chars;

    if (!NT_SUCCESS(IdOpenPath(&key, w->Path)))
        return FALSE;
    RtlInitUnicodeString(&name, L"Driver");
    status = ZwQueryValueKey(key, &name, KeyValuePartialInformation, &w->Data, sizeof(w->Data), &got);
    (void)ZwClose(key);
    if (!NT_SUCCESS(status) || w->Data.Value.Type != REG_SZ)
        return FALSE;
    chars = w->Data.Value.DataLength / sizeof(WCHAR);
    for (i = 0; i < chars && text[i] && IdUpper(text[i]) == IdUpper(w->Driver[i]); i++) {
    }
    return (BOOLEAN)(i && !w->Driver[i] && (i == chars || !text[i]));
}

/* The parent's instance as the system keys its devnode: the last part of
   its Enum path, found by the driver key that one devnode alone holds.
   When the bus does not call its instance id unique, the system has
   qualified it by the parent's path, so it names the socket. Windows' own
   hub driver on 98 and ME calls "Inst n" unique; the instance is then
   that one. The bus number is no part of it: on 98 and ME that property
   changes at every arrival. A search that reaches ID_DEVNODE_SEARCH keys
   gives up as a failed enumeration does. Returns the characters copied to
   w->Path. */
static ULONG IdDevnodeInstance(PDEVICE_OBJECT parent, PDEVICE_OBJECT lower, int nt, ID_DEVNODE *w)
{
    static const WCHAR prefixNt[] = L"\\Registry\\Machine\\System\\CurrentControlSet\\Enum\\";
    static const WCHAR prefix9x[] = L"\\Registry\\Machine\\Enum\\";
    const WCHAR *prefix = nt ? prefixNt : prefix9x;
    WCHAR *device;
    HANDLE key;
    NTSTATUS status;
    ULONG n, i, index, chars, base = 0;

    if (!NT_SUCCESS(IoGetDeviceProperty(parent, DevicePropertyDriverKeyName, sizeof(w->Driver), w->Driver, &n)) ||
        n <= sizeof(WCHAR) || n > sizeof(w->Driver) || n % sizeof(WCHAR) || !w->Driver[0] ||
        w->Driver[n / sizeof(WCHAR) - 1])
        return 0;
    device = IdParentId(lower, BusQueryDeviceID);
    if (!device)
        return 0;
    while (*prefix)
        w->Path[base++] = *prefix++;
    for (i = 0; device[i] && base < ID_ENUM_CHARS - ID_INSTANCE_CHARS - 2; i++)
        w->Path[base++] = device[i];
    n = device[i];
    ExFreePool(device);
    if (n || !i)
        return 0;
    w->Path[base] = 0;
    if (!NT_SUCCESS(IdOpenPath(&key, w->Path)))
        return 0;
    w->Path[base++] = '\\';
    for (index = 0;; index++) {
        if (index == ID_DEVNODE_SEARCH) {
            RdcuClUtLog(RDCUCL_UT_INFO, "rdcusrvw: devnode search stopped after %lu keys\n", index);
            chars = 0;
            break;
        }
        status = ZwEnumerateKey(key, index, KeyBasicInformation, &w->Data, sizeof(w->Data), &n);
        if (status == STATUS_BUFFER_OVERFLOW || status == STATUS_BUFFER_TOO_SMALL)
            continue;
        if (!NT_SUCCESS(status)) {
            chars = 0;
            break;
        }
        chars = w->Data.Key.NameLength / sizeof(WCHAR);
        if (chars > ID_INSTANCE_CHARS)
            continue;
        for (i = 0; i < chars; i++)
            w->Path[base + i] = w->Data.Key.Name[i];
        w->Path[base + chars] = 0;
        if (chars && IdOwnDevnode(w)) {
            for (i = 0; i < chars; i++)
                w->Path[i] = (WCHAR)IdUpper(w->Path[base + i]);
            break;
        }
    }
    (void)ZwClose(key);
    return chars;
}

/* The place of an adapter without a readable serial string (record 0038,
   section 11.10). One source alone, in this order, and its tag, go into
   the hash: a mixture would change whenever one part did. The tags are
   part of the released identity. The bus's id of a device with a serial
   string can be that string, which this driver failed to read, so serial
   skips the route. Returns the source's name, NULL when there is none. */
#define ID_SOURCE_ROUTE   4
#define ID_SOURCE_DEVNODE 5

static const char *IdPlace(PDEVICE_OBJECT parent, PDEVICE_OBJECT lower, int serial, int nt,
                           ULONG *first, ULONG *second)
{
    WCHAR *instance = serial ? NULL : IdParentId(lower, BusQueryInstanceID);
    ID_DEVNODE *w;
    ULONG chars = 0, source = ID_SOURCE_ROUTE;

    if (instance) {
        for (chars = 0; instance[chars]; chars++) {
        }
        chars = IdQualifiedRoute(instance, chars);
        if (chars) {
            IdHash(first, second, &source, sizeof(source));
            IdHash(first, second, instance, chars * sizeof(WCHAR));
        }
        ExFreePool(instance);
        if (chars)
            return "route";
    }
    w = (ID_DEVNODE *)ExAllocatePoolWithTag(PagedPool, sizeof(*w), ID_TAG);
    if (!w)
        return NULL;
    chars = IdDevnodeInstance(parent, lower, nt, w);
    if (chars) {
        source = ID_SOURCE_DEVNODE;
        IdHash(first, second, &source, sizeof(source));
        IdHash(first, second, w->Path, chars * sizeof(WCHAR));
    }
    ExFreePool(w);
    return chars ? "devnode" : NULL;
}

static void IdChild(PDEVICE_OBJECT parent, PDEVICE_OBJECT lower, RDCUCL_DEV *dev,
                    const RDCUSR_PORT_INFO *info, int mosChannels, int nt, WCHAR *id)
{
    static const WCHAR hex[] = L"0123456789ABCDEF";
    union {
        WCHAR Align;
        UCHAR String[256];
    } data;
    const char *source;
    ULONG n = 0, i, first = 2166136261UL, second = 5381;
    BOOLEAN locationFallback;

    id[0] = 0;
    if (info->SerialIndex)
        n = IdReadSerial(dev, info->SerialIndex, data.String);
    locationFallback = (BOOLEAN)(info->SerialIndex && !n);
    if (!n || mosChannels)
        first ^= ((ULONG)info->Vendor << 16) | info->Product;
    if (n) {
        IdHash(&first, &second, data.String + 2, n);
    } else {
        source = IdPlace(parent, lower, locationFallback, nt, &first, &second);
        if (!source) {
            ULONGLONG session = VwNextSession();
            ULONG address = (ULONG)(ULONG_PTR)parent;
            LARGE_INTEGER now;
            ULONGLONG clock;

            KeQuerySystemTime(&now);
            clock = (ULONGLONG)now.QuadPart;
            /* Keep the full clock and counter so neither can cancel the other. */
            address ^= (ULONG)clock;
            for (i = 0; i < 16; i++, clock >>= 4, session >>= 4) {
                id[16 - i] = hex[(ULONG)clock & 15];
                id[32 - i] = hex[(ULONG)session & 15];
            }
            for (i = 0; i < 8; i++, address >>= 4)
                id[40 - i] = hex[address & 15];
            id[0] = RDCUSR_WD_SESSION_ID;
            id[RDCUSR_WD_ADAPTER_ID_CHARS - 1] = 0;
            if (locationFallback)
                RdcuClUtLog(RDCUCL_UT_INFO, "rdcusrvw: USB serial unreadable, using session identity\n");
            return;
        }
        RdcuClUtLog(RDCUCL_UT_INFO, "rdcusrvw: %s, using %s identity %08lx%08lx\n",
                    locationFallback ? "USB serial unreadable" : "no USB serial", source, first, second);
    }
    for (i = 0; i < 8; i++) {
        id[7 - i] = hex[first & 15];
        id[15 - i] = hex[second & 15];
        first >>= 4;
        second >>= 4;
    }
    id[16] = 0;
}

BOOLEAN RdcuSrIdentity(PDEVICE_OBJECT parent, PDEVICE_OBJECT lower, RDCUCL_DEV *dev,
                       const RDCUSR_PORT_INFO *info, int mosChannels, int nt, WCHAR *id,
                       RDCUSR_ID_TRACE *trace)
{
    static const WCHAR hex[] = L"0123456789ABCDEF";
    ULONG i, channel, first = 2166136261UL, second = 5381;

    if (!trace) {
        IdChild(parent, lower, dev, info, mosChannels, nt, id);
        return TRUE;
    }
    id[0] = 0;
    if (!IdNt(parent, lower, dev, info, &first, &second, trace))
        return FALSE;
    for (i = 0; i < 8; i++) {
        id[7 - i] = hex[first & 15];
        id[15 - i] = hex[second & 15];
        first >>= 4;
        second >>= 4;
    }
    /* Separately bound functions keep their communication interface digits. */
    channel = mosChannels ? info->PortIndex : info->Interface;
    id[16] = hex[(channel >> 4) & 15];
    id[17] = hex[channel & 15];
    id[RDCUSR_ID_BASE] = 0;
    return TRUE;
}
