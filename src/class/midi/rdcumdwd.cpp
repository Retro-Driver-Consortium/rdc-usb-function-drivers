/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 * Copyright (C) 2026 Yeo Kheng Meng
 *
 * rdcumdwd.cpp - the MIDI WDM front end (design record 0020, section 7;
 * roadmap task 7.9): a PortCls adapter with one IMiniportMidi filter for
 * each MIDI port number, output port i and input port i, over the MIDI
 * engine (rdcumden.h) through its glue (rdcumdwg.h), which runs the
 * engine on the WDM host of src/adapt. The second copyright line is of
 * usb-wdm-free's usbmidi.cpp, which this file is written after: its
 * filter descriptors, its passive destruction, its objects and its PnP
 * path, with the calls of usbmidi's transport (umusb.h) replaced by the
 * glue's, one for one, and its diagnostics left out (record 0020,
 * section 7.2; docs/legal-provenance.md). C++ as question 24 allows: the
 * file implements PortCls's interfaces; the engine and the glue are C.
 *
 * One x86 binary serves Windows 98 Second Edition, ME and 2000 to 8: its
 * imports are held to both Windows 98 lists (scripts/build-midi.ps1).
 * Where NT 5 would use an IoAllocateWorkItem, x86 queues an
 * ExQueueWorkItem whose routine ends in a tail jump to
 * ObfDereferenceObject, so no instruction of this image runs after its
 * device reference is dropped (Defer, below); that routine's assembly
 * arrived with usbmidi.cpp and is kept as it stands.
 */
#define PC_NEW_NAMES
#include <initguid.h>
#include <portcls.h>
extern "C" {
#include "rdcumdwg.h"
#include "rdcumdco.h"
}
inline void *operator new(size_t, void *p) { return p; }

#ifdef RDCUMD_SHARED_AUDIO
namespace RdcuMdShared {
#define DeferBody RdcuMdSharedDeferBody
#endif

/* The glue numbers the KS states as ks.h does. */
typedef char MdWdKsStop[KSSTATE_STOP == RDCUMD_WG_KS_STOP ? 1 : -1];
typedef char MdWdKsAcquire[KSSTATE_ACQUIRE == RDCUMD_WG_KS_ACQUIRE ? 1 : -1];
typedef char MdWdKsPause[KSSTATE_PAUSE == RDCUMD_WG_KS_PAUSE ? 1 : -1];
typedef char MdWdKsRun[KSSTATE_RUN == RDCUMD_WG_KS_RUN ? 1 : -1];

/* ---- filter descriptors: both directions, render only, capture only ---- */
static KSDATARANGE_MUSIC music = {
    {sizeof(KSDATARANGE_MUSIC), 0, 0, 0, STATICGUIDOF(KSDATAFORMAT_TYPE_MUSIC),
     STATICGUIDOF(KSDATAFORMAT_SUBTYPE_MIDI), STATICGUIDOF(KSDATAFORMAT_SPECIFIER_NONE)},
    STATICGUIDOF(KSMUSIC_TECHNOLOGY_PORT), 0, 0, 0xffff
};
static KSDATARANGE bus = {sizeof(KSDATARANGE), 0, 0, 0, STATICGUIDOF(KSDATAFORMAT_TYPE_MUSIC),
    STATICGUIDOF(KSDATAFORMAT_SUBTYPE_MIDI_BUS), STATICGUIDOF(KSDATAFORMAT_SPECIFIER_NONE)};
static PKSDATARANGE musicRange[] = {(PKSDATARANGE)&music}, busRange[] = {&bus};
#define PIN_STREAM(flow) {1,1,0,NULL,{0,NULL,0,NULL,1,musicRange,flow,KSPIN_COMMUNICATION_SINK,&KSCATEGORY_AUDIO,NULL,0}}
#define PIN_BRIDGE(flow) {0,0,0,NULL,{0,NULL,0,NULL,1,busRange,flow,KSPIN_COMMUNICATION_NONE,&KSCATEGORY_AUDIO,NULL,0}}
static PCPIN_DESCRIPTOR pinsBoth[] = {
    PIN_STREAM(KSPIN_DATAFLOW_IN), PIN_BRIDGE(KSPIN_DATAFLOW_OUT),
    PIN_BRIDGE(KSPIN_DATAFLOW_IN), PIN_STREAM(KSPIN_DATAFLOW_OUT)
};
static PCPIN_DESCRIPTOR pinsRender[] = {PIN_STREAM(KSPIN_DATAFLOW_IN), PIN_BRIDGE(KSPIN_DATAFLOW_OUT)};
static PCPIN_DESCRIPTOR pinsCapture[] = {PIN_BRIDGE(KSPIN_DATAFLOW_IN), PIN_STREAM(KSPIN_DATAFLOW_OUT)};
static PCCONNECTION_DESCRIPTOR connBoth[] = {{PCFILTER_NODE,0,PCFILTER_NODE,1},{PCFILTER_NODE,2,PCFILTER_NODE,3}};
static PCCONNECTION_DESCRIPTOR connOne[] = {{PCFILTER_NODE,0,PCFILTER_NODE,1}};
static GUID catBoth[] = {STATICGUIDOF(KSCATEGORY_AUDIO),STATICGUIDOF(KSCATEGORY_RENDER),STATICGUIDOF(KSCATEGORY_CAPTURE)};
static GUID catRender[] = {STATICGUIDOF(KSCATEGORY_AUDIO),STATICGUIDOF(KSCATEGORY_RENDER)};
static GUID catCapture[] = {STATICGUIDOF(KSCATEGORY_AUDIO),STATICGUIDOF(KSCATEGORY_CAPTURE)};
static PCFILTER_DESCRIPTOR filters[3] = {
    {0,NULL,sizeof(PCPIN_DESCRIPTOR),4,pinsBoth,sizeof(PCNODE_DESCRIPTOR),0,NULL,2,connBoth,3,catBoth},
    {0,NULL,sizeof(PCPIN_DESCRIPTOR),2,pinsRender,sizeof(PCNODE_DESCRIPTOR),0,NULL,1,connOne,2,catRender},
    {0,NULL,sizeof(PCPIN_DESCRIPTOR),2,pinsCapture,sizeof(PCNODE_DESCRIPTOR),0,NULL,1,connOne,2,catCapture}
};
static const WCHAR proxy[] = L"{17CCA71B-ECD7-11D0-B908-00A0C9223196}";

/* ---- passive destruction ----
 * Final Release at PASSIVE_LEVEL destroys inline. Above it, destruction is
 * queued to a system worker thread with a reference on the FDO, which keeps
 * the device object and hence this image (a pending-delete device's driver
 * is not unloaded) until the reference is dropped. x64 (XP x64 and later)
 * has IoQueueWorkItem for this. x86 must also load on 98 SE, which has no
 * IoAllocateWorkItem (Microsoft documents it as unavailable on Windows 98),
 * so the routine is a naked stub: it runs the destruction, then jumps to
 * ObfDereferenceObject with the worker's own return address on the stack,
 * so the final dereference returns straight to the system and no code of
 * this image executes after it. */
typedef VOID (*MD_RUN)(PVOID context);
typedef struct MD_DEFER {
#ifdef _WIN64
    PIO_WORKITEM Item;
#else
    WORK_QUEUE_ITEM Item;
#endif
    PDEVICE_OBJECT Device; MD_RUN Run; PVOID Context;
} MD_DEFER;
static NTSTATUS DeferInit(MD_DEFER *d, PDEVICE_OBJECT fdo, MD_RUN run, PVOID context)
{
#ifdef _WIN64
    d->Item = IoAllocateWorkItem(fdo);
    if (!d->Item) return STATUS_INSUFFICIENT_RESOURCES;
#endif
    ObReferenceObject(fdo);
    d->Device = fdo; d->Run = run; d->Context = context;
    return STATUS_SUCCESS;
}
#ifdef _WIN64
static VOID DeferRoutine(PDEVICE_OBJECT device, PVOID context)
{
    MD_DEFER *d = (MD_DEFER *)context; PIO_WORKITEM item = d->Item;
    PDEVICE_OBJECT held = d->Device; MD_RUN run = d->Run; PVOID object = d->Context;
    UNREFERENCED_PARAMETER(device);
    run(object);
    IoFreeWorkItem(item);
    ObDereferenceObject(held);   /* IoQueueWorkItem holds its own reference */
}
#else
static PVOID DerefTarget;   /* ObfDereferenceObject, set in DriverEntry */
extern "C" PDEVICE_OBJECT __stdcall DeferBody(PVOID context)
{
    MD_DEFER *d = (MD_DEFER *)context;
    PDEVICE_OBJECT held = d->Device; MD_RUN run = d->Run; PVOID object = d->Context;
    run(object);                 /* frees the object holding d */
    return held;
}
static __declspec(naked) VOID __stdcall DeferStub(PVOID context)
{
    __asm {
        push dword ptr [esp+4]
        call DeferBody           ; eax = device to dereference
        mov ecx, eax             ; fastcall argument
        pop edx                  ; worker's return address
        add esp, 4               ; drop our stdcall argument
        push edx
        jmp dword ptr [DerefTarget]
    }
}
#endif
static VOID DeferNow(MD_DEFER *d)
{
    if (KeGetCurrentIrql() == PASSIVE_LEVEL) {
        PDEVICE_OBJECT held = d->Device; MD_RUN run = d->Run; PVOID object = d->Context;
#ifdef _WIN64
        PIO_WORKITEM item = d->Item;
#endif
        run(object);
#ifdef _WIN64
        IoFreeWorkItem(item);
#endif
        ObDereferenceObject(held);
        return;
    }
#ifdef _WIN64
    IoQueueWorkItem(d->Item, DeferRoutine, DelayedWorkQueue, d);
#else
    ExInitializeWorkItem(&d->Item, DeferStub, d);
    ExQueueWorkItem(&d->Item, DelayedWorkQueue);
#endif
}

/* ---- the device: owns the engine through its glue; adapter power management ---- */
#ifdef RDCUMD_SHARED_AUDIO
/* The audio adapter owns the gate and the host. Filters keep it alive;
   all stop and power decisions stay with that adapter. */
class Device : public IUnknown {
    LONG refs; PUNKNOWN owner;
    static void operator delete(PVOID memory) { ExFreePool(memory); }
public:
    RDCUMD_WG &wg; PDEVICE_OBJECT fdo, pdo;
    WCHAR Names[RDCUMD_MAX_PORTS][16];
    Device(PDEVICE_OBJECT f, PDEVICE_OBJECT p, RDCUMD_WG *g, PUNKNOWN o)
        : refs(1), owner(o), wg(*g), fdo(f), pdo(p) { o->AddRef(); }
    ~Device() { owner->Release(); }
    STDMETHODIMP QueryInterface(REFIID id, PVOID *out) {
        *out = NULL;
        if (!IsEqualGUID(id, IID_IUnknown)) return STATUS_INVALID_PARAMETER;
        *out = (PUNKNOWN)this; AddRef(); return STATUS_SUCCESS;
    }
    STDMETHODIMP_(ULONG) AddRef() { return InterlockedIncrement(&refs); }
    STDMETHODIMP_(ULONG) Release() {
        LONG n = InterlockedDecrement(&refs);
        if (!n) { this->~Device(); ExFreePool(this); }
        return n;
    }
};
#else
class Device : public IAdapterPowerManagement {
    LONG refs; MD_DEFER defer; BOOLEAN dead; KMUTEX lock;
    static void operator delete(PVOID memory) { ExFreePool(memory); }
    static VOID Destroy(PVOID p) { ((Device *)p)->~Device(); ExFreePool(p); }
public:
    RDCUMD_WG wg; PDEVICE_OBJECT fdo, pdo;
    Device(PDEVICE_OBJECT f, PDEVICE_OBJECT p) : refs(1), dead(FALSE), fdo(f), pdo(p) {
        RtlZeroMemory(&defer, sizeof(defer)); RtlZeroMemory(&wg, sizeof(wg)); KeInitializeMutex(&lock, 0);
    }
    /* Shutdown has stopped the glue on every path that started it; this
       stop is then nothing (rdcumdwg.h). */
    ~Device() { RdcuMdWgStop(&wg); }
    NTSTATUS Prepare(PDEVICE_OBJECT lower, const ULONG *values) {
        NTSTATUS status = DeferInit(&defer, fdo, Destroy, this);
        if (!NT_SUCCESS(status)) return status;
        return RdcuMdWgStart(&wg, lower, values);
    }
    VOID Shutdown() {
        PAGED_CODE();
        KeWaitForSingleObject(&lock, Executive, KernelMode, FALSE, NULL);
        if (!dead) { dead = TRUE; RdcuMdWgStop(&wg); }
        KeReleaseMutex(&lock, FALSE);
    }
    STDMETHODIMP QueryInterface(REFIID id, PVOID *out) {
        *out = NULL;
        if (IsEqualGUID(id, IID_IUnknown) || IsEqualGUID(id, IID_IAdapterPowerManagment))
            *out = (IAdapterPowerManagement *)this;
        else return STATUS_INVALID_PARAMETER;
        AddRef(); return STATUS_SUCCESS;
    }
    STDMETHODIMP_(ULONG) AddRef() { return InterlockedIncrement(&refs); }
    STDMETHODIMP_(ULONG) Release() {
        LONG n = InterlockedDecrement(&refs);
        if (!n) {
            if (defer.Device) DeferNow(&defer);
            else { this->~Device(); ExFreePool(this); }
        }
        return n;
    }
    /* The engine's Suspend before the device leaves D0, its Resume once it
       is back (record 0031, section 13; question 776). */
    STDMETHODIMP_(void) PowerChangeState(POWER_STATE state) {
        PAGED_CODE();
        KeWaitForSingleObject(&lock, Executive, KernelMode, FALSE, NULL);
        if (!dead) RdcuMdWgPower(&wg, (BOOLEAN)(state.DeviceState == PowerDeviceD0));
        KeReleaseMutex(&lock, FALSE);
    }
    STDMETHODIMP QueryPowerChangeState(POWER_STATE state) {
        UNREFERENCED_PARAMETER(state); return STATUS_SUCCESS;
    }
    STDMETHODIMP QueryDeviceCapabilities(PDEVICE_CAPABILITIES caps) {
        UNREFERENCED_PARAMETER(caps); return STATUS_SUCCESS;
    }
};

#endif

static NTSTATUS Format(PKSDATAFORMAT f)
{
    if (!f || f->FormatSize < sizeof(KSDATAFORMAT) ||
        !IsEqualGUID(f->MajorFormat, KSDATAFORMAT_TYPE_MUSIC) ||
        !IsEqualGUID(f->SubFormat, KSDATAFORMAT_SUBTYPE_MIDI) ||
        !IsEqualGUID(f->Specifier, KSDATAFORMAT_SPECIFIER_NONE)) return STATUS_INVALID_PARAMETER;
    return STATUS_SUCCESS;
}

class Mini;
class Stream : public IMiniportMidiStream {
    LONG refs; Mini *owner; BOOLEAN capture; ULONG port; MD_DEFER defer;
    static void operator delete(PVOID memory) { ExFreePool(memory); }
    static VOID Destroy(PVOID p) { ((Stream *)p)->~Stream(); ExFreePool(p); }
public:
    Stream(Mini *o, BOOLEAN c, ULONG p);
    ~Stream();
    NTSTATUS Prepare(PDEVICE_OBJECT fdo) { return DeferInit(&defer, fdo, Destroy, this); }
    STDMETHODIMP QueryInterface(REFIID id, PVOID *out) {
        *out = NULL;
        if (!IsEqualGUID(id, IID_IUnknown) && !IsEqualGUID(id, IID_IMiniportMidiStream)) return STATUS_INVALID_PARAMETER;
        *out = (PMINIPORTMIDISTREAM)this; AddRef(); return STATUS_SUCCESS;
    }
    STDMETHODIMP_(ULONG) AddRef() { return InterlockedIncrement(&refs); }
    STDMETHODIMP_(ULONG) Release() {
        LONG n = InterlockedDecrement(&refs);
        if (!n) {
            if (defer.Device) DeferNow(&defer);
            else { this->~Stream(); ExFreePool(this); }
        }
        return n;
    }
    STDMETHODIMP SetFormat(PKSDATAFORMAT f) { return Format(f); }
    STDMETHODIMP SetState(KSSTATE s);
    STDMETHODIMP Read(PVOID bytes, ULONG size, PULONG used);
    STDMETHODIMP Write(PVOID bytes, ULONG size, PULONG used);
};

/* One filter: output port i and/or input port i of the device. */
class Mini : public IMiniportMidi {
    LONG refs, active[2]; PPORTMIDI port; PSERVICEGROUP group; MD_DEFER defer;
    ULONG index; ULONG kind;    /* 0 both, 1 render only, 2 capture only */
    static void operator delete(PVOID memory) { ExFreePool(memory); }
    static VOID Destroy(PVOID p) { ((Mini *)p)->~Mini(); ExFreePool(p); }
    static VOID Notify(PVOID context) {
        Mini *m = (Mini *)context;
        if (m->port && m->group) m->port->Notify(m->group);
    }
public:
    Device *device;
    Mini(Device *d, ULONG i) : refs(1), port(NULL), group(NULL), index(i), device(d) {
        active[0] = active[1] = 0; d->AddRef(); RtlZeroMemory(&defer, sizeof(defer));
        BOOLEAN out = RdcuMdWgHasPort(&d->wg, FALSE, i), in = RdcuMdWgHasPort(&d->wg, TRUE, i);
        kind = out && in ? 0 : out ? 1 : 2;
    }
    ~Mini() {
        RdcuMdWgBind(&device->wg, FALSE, index, NULL, NULL);
        RdcuMdWgBind(&device->wg, TRUE, index, NULL, NULL);
        if (group) group->Release();
        device->Release();
    }
    NTSTATUS Prepare() { return DeferInit(&defer, device->fdo, Destroy, this); }
    ULONG Index() { return index; }
    const GUID *Categories(ULONG *count) {
        *count = filters[kind].CategoryCount; return filters[kind].Categories;
    }
    ULONG RenderPin() { return kind == 2 ? ~0u : 0; }
    ULONG CapturePin() { return kind == 0 ? 3 : kind == 2 ? 1 : ~0u; }
    VOID Closed(BOOLEAN capture) { InterlockedExchange(&active[capture ? 1 : 0], 0); }
    STDMETHODIMP QueryInterface(REFIID id, PVOID *out) {
        *out = NULL;
        if (IsEqualGUID(id, IID_IUnknown) || IsEqualGUID(id, IID_IMiniport) || IsEqualGUID(id, IID_IMiniportMidi))
            *out = (PMINIPORTMIDI)this;
        else return STATUS_INVALID_PARAMETER;
        AddRef(); return STATUS_SUCCESS;
    }
    STDMETHODIMP_(ULONG) AddRef() { return InterlockedIncrement(&refs); }
    STDMETHODIMP_(ULONG) Release() {
        LONG n = InterlockedDecrement(&refs);
        if (!n) {
            if (defer.Device) DeferNow(&defer);
            else { this->~Mini(); ExFreePool(this); }
        }
        return n;
    }
    STDMETHODIMP GetDescription(PPCFILTER_DESCRIPTOR *out) {
        *out = &filters[kind]; return STATUS_SUCCESS;
    }
    STDMETHODIMP DataRangeIntersection(ULONG pin, PKSDATARANGE a, PKSDATARANGE b, ULONG size, PVOID result, PULONG needed) {
        if (!needed) return STATUS_INVALID_PARAMETER;
        *needed = 0;
        if (pin >= filters[kind].PinCount || !a || !b || a->FormatSize < sizeof(KSDATARANGE) ||
            b->FormatSize < sizeof(KSDATARANGE)) return STATUS_NO_MATCH;
        BOOLEAN stream = (BOOLEAN)(pin == RenderPin() || pin == CapturePin());
        PKSDATARANGE own = stream ? (PKSDATARANGE)&music : &bus;
        if ((!IsEqualGUID(a->MajorFormat, own->MajorFormat) && !IsEqualGUID(a->MajorFormat, KSDATAFORMAT_TYPE_WILDCARD)) ||
            (!IsEqualGUID(a->SubFormat, own->SubFormat) && !IsEqualGUID(a->SubFormat, KSDATAFORMAT_SUBTYPE_WILDCARD)) ||
            (!IsEqualGUID(a->Specifier, own->Specifier) && !IsEqualGUID(a->Specifier, KSDATAFORMAT_SPECIFIER_WILDCARD)) ||
            !IsEqualGUID(b->MajorFormat, own->MajorFormat) || !IsEqualGUID(b->SubFormat, own->SubFormat) ||
            !IsEqualGUID(b->Specifier, own->Specifier)) return STATUS_NO_MATCH;
        if (stream && a->FormatSize >= sizeof(KSDATARANGE_MUSIC)) {
            PKSDATARANGE_MUSIC client = (PKSDATARANGE_MUSIC)a;
            if (!IsEqualGUID(client->Technology, KSMUSIC_TECHNOLOGY_PORT) &&
                !IsEqualGUID(client->Technology, GUID_NULL)) return STATUS_NO_MATCH;
        }
        *needed = sizeof(KSDATAFORMAT);
        if (!size) return STATUS_BUFFER_OVERFLOW;
        if (size < *needed) return STATUS_BUFFER_TOO_SMALL;
        if (!result) return STATUS_INVALID_PARAMETER;
        RtlCopyMemory(result, own, sizeof(KSDATAFORMAT));
        ((PKSDATAFORMAT)result)->FormatSize = sizeof(KSDATAFORMAT);
        return STATUS_SUCCESS;
    }
    STDMETHODIMP Init(PUNKNOWN adapter, PRESOURCELIST resources, PPORTMIDI p, PSERVICEGROUP *out) {
        UNREFERENCED_PARAMETER(adapter); UNREFERENCED_PARAMETER(resources);
        *out = NULL;
        NTSTATUS status = PcNewServiceGroup(&group, NULL);
        if (!NT_SUCCESS(status)) return status;
        port = p;   /* borrowed: the port owns this miniport */
        port->RegisterServiceGroup(group);
        if (kind != 2) RdcuMdWgBind(&device->wg, FALSE, index, Notify, this);
        if (kind != 1) RdcuMdWgBind(&device->wg, TRUE, index, Notify, this);
        *out = group; group->AddRef();
        return STATUS_SUCCESS;
    }
    STDMETHODIMP_(void) Service() { /* the engine fills and empties the rings */ }
    STDMETHODIMP NewStream(PMINIPORTMIDISTREAM *out, PUNKNOWN outer, POOL_TYPE pool, ULONG pin,
                           BOOLEAN capture, PKSDATAFORMAT format, PSERVICEGROUP *service) {
        PAGED_CODE(); UNREFERENCED_PARAMETER(pool);
        *out = NULL; *service = NULL;
        NTSTATUS status = Format(format);
        if (outer || pin != (capture ? CapturePin() : RenderPin()) || !NT_SUCCESS(status))
            return STATUS_INVALID_PARAMETER;
        if (InterlockedCompareExchange(&active[capture ? 1 : 0], 1, 0)) return STATUS_DEVICE_BUSY;
        PVOID memory = ExAllocatePoolWithTag(NonPagedPool, sizeof(Stream), 'sDmR');
        if (!memory) { Closed(capture); return STATUS_INSUFFICIENT_RESOURCES; }
        Stream *s = new(memory) Stream(this, capture, index);
        status = s->Prepare(device->fdo);
        if (!NT_SUCCESS(status)) { s->Release(); return status; }
        *out = s; *service = group; group->AddRef();
        return STATUS_SUCCESS;
    }
};

Stream::Stream(Mini *o, BOOLEAN c, ULONG p) : refs(1), owner(o), capture(c), port(p)
{
    RtlZeroMemory(&defer, sizeof(defer)); owner->AddRef();
}
Stream::~Stream()
{
    RdcuMdWgState(&owner->device->wg, capture, port, RDCUMD_WG_KS_STOP);
    owner->Closed(capture); owner->Release();
}
STDMETHODIMP Stream::SetState(KSSTATE s)
{
    return RdcuMdWgState(&owner->device->wg, capture, port, (ULONG)s);
}
STDMETHODIMP Stream::Read(PVOID bytes, ULONG size, PULONG used)
{
    if (!used) return STATUS_INVALID_PARAMETER;
    *used = 0;
    if (!capture || (size && !bytes)) return STATUS_INVALID_DEVICE_REQUEST;
    return RdcuMdWgRead(&owner->device->wg, port, (UCHAR *)bytes, size, used);
}
STDMETHODIMP Stream::Write(PVOID bytes, ULONG size, PULONG used)
{
    if (!used) return STATUS_INVALID_PARAMETER;
    *used = 0;
    if (capture || (size && !bytes)) return STATUS_INVALID_DEVICE_REQUEST;
    return RdcuMdWgWrite(&owner->device->wg, port, (const UCHAR *)bytes, size, used);
}

#ifndef RDCUMD_SHARED_AUDIO
/* ---- PnP ---- */
typedef struct EXT { PDEVICE_OBJECT Pdo, Lower; Device *Adapter; } EXT;
static EXT *Extension(PDEVICE_OBJECT fdo)
{
    return (EXT *)((PUCHAR)fdo->DeviceExtension + PORT_CLASS_DEVICE_EXTENSION_SIZE);
}
static PDRIVER_DISPATCH PortPnp;

#endif

/* Pre-register the filter's interfaces to set its own FriendlyName and the
 * KS proxy CLSID; PcRegisterSubdevice registers the same interfaces (same
 * reference string) and enables them. */
static VOID NameFilter(PDEVICE_OBJECT pdo, PCWSTR reference, const GUID *cats, ULONG count, const WCHAR *name)
{
    UNICODE_STRING ref, value; ULONG i;
    RtlInitUnicodeString(&ref, reference);
    for (i = 0; i < count; i++) {
        UNICODE_STRING link; HANDLE key;
        RtlZeroMemory(&link, sizeof(link));
        if (!NT_SUCCESS(IoRegisterDeviceInterface(pdo, (LPGUID)&cats[i], &ref, &link))) continue;
        if (NT_SUCCESS(IoOpenDeviceInterfaceRegistryKey(&link, KEY_ALL_ACCESS, &key))) {
            ULONG n = 0;
            while (name[n] && n < 31) n++;
            RtlInitUnicodeString(&value, L"FriendlyName");
            ZwSetValueKey(key, &value, 0, REG_SZ, (PVOID)name, (n + 1) * sizeof(WCHAR));
            RtlInitUnicodeString(&value, L"CLSID");
            ZwSetValueKey(key, &value, 0, REG_SZ, (PVOID)proxy, sizeof(proxy));
            ZwClose(key);
        }
        RtlFreeUnicodeString(&link);
    }
}

/* PortCls keeps the subdevice name pointer (a create item name), so the
 * names are static; the reference string is also the interface's. */
static const PWCHAR SubdeviceName[RDCUMD_MAX_PORTS] = {
    L"Midi00",L"Midi01",L"Midi02",L"Midi03",L"Midi04",L"Midi05",L"Midi06",L"Midi07",
    L"Midi08",L"Midi09",L"Midi10",L"Midi11",L"Midi12",L"Midi13",L"Midi14",L"Midi15",
    L"Midi16",L"Midi17",L"Midi18",L"Midi19",L"Midi20",L"Midi21",L"Midi22",L"Midi23",
    L"Midi24",L"Midi25",L"Midi26",L"Midi27",L"Midi28",L"Midi29",L"Midi30",L"Midi31"
};

#ifdef RDCUMD_SHARED_AUDIO
/* One child gate, registered on the audio adapter. Names live as long as
   the filters, which hold d; they are distinct for each child interface. */
extern "C" NTSTATUS RdcuMdWdRegister(PDEVICE_OBJECT fdo, PDEVICE_OBJECT pdo,
    PIRP irp, PRESOURCELIST resources, PUNKNOWN owner, RDCUMD_WG *gate, ULONG ordinal)
{
#ifndef _WIN64
    DerefTarget = (PVOID)ObfDereferenceObject;
#endif
    PVOID memory = ExAllocatePoolWithTag(NonPagedPool, sizeof(Device), 'dDmR');
    if (!memory) return STATUS_INSUFFICIENT_RESOURCES;
    Device *d = new(memory) Device(fdo, pdo, gate, owner);
    NTSTATUS status = STATUS_SUCCESS;
    ULONG filters = RdcuMdWgFilters(gate);
    for (ULONG i = 0; i < filters && NT_SUCCESS(status); i++) {
        PPORT port = NULL; ULONG count; const GUID *cats;
        unsigned short raw[32]; WCHAR name[32];
        /* The first MIDIStreaming interface keeps record 0020's names. */
        PWCHAR reference = SubdeviceName[i];
        if (ordinal != 0) {
            ULONG k;
            for (k = 0; k < 6; k++) d->Names[i][k] = reference[k];
            d->Names[i][6] = L'I';
            d->Names[i][7] = L"0123456789ABCDEF"[(ordinal >> 4) & 15];
            d->Names[i][8] = L"0123456789ABCDEF"[ordinal & 15];
            d->Names[i][9] = 0;
            reference = d->Names[i];
        }
        memory = ExAllocatePoolWithTag(NonPagedPool, sizeof(Mini), 'mDmR');
        if (!memory) { status = STATUS_INSUFFICIENT_RESOURCES; break; }
        Mini *m = new(memory) Mini(d, i);
        status = m->Prepare();
        if (NT_SUCCESS(status)) status = PcNewPort(&port, CLSID_PortMidi);
        if (NT_SUCCESS(status)) status = port->Init(fdo, irp, (PMINIPORTMIDI)m, NULL, resources);
        if (NT_SUCCESS(status)) {
            RdcuMdWgName(gate, i, raw);
            for (ULONG j = 0; j < 32; j++) name[j] = (WCHAR)raw[j];
            cats = m->Categories(&count);
            NameFilter(pdo, reference, cats, count, name);
            status = PcRegisterSubdevice(fdo, reference, port);
        }
        if (port) port->Release();
        m->Release();
    }
    d->Release();
    return status;
}
#undef DeferBody
} /* namespace RdcuMdShared */
#else
/* The class table's settings from the device's driver key (record 0050,
   section 16), each its default where none is stored: REG_DWORD, or the
   REG_BINARY of 4 bytes a Windows 9x installation file writes. */
static void ReadSettings(PDEVICE_OBJECT pdo, ULONG *values)
{
    HANDLE key = NULL;
    BOOLEAN open = NT_SUCCESS(IoOpenDeviceRegistryKey(pdo, PLUGPLAY_REGKEY_DRIVER, KEY_READ, &key));
    for (ULONG i = 0; i < RdcuMdClass.SettingCount; i++) {
        const char *name = RdcuMdClass.Settings[i].Name;
        WCHAR w[40]; UNICODE_STRING us; ULONG n, got = 0;
        ULONG buf[(sizeof(KEY_VALUE_PARTIAL_INFORMATION) + 2 * sizeof(ULONG) - 1) / sizeof(ULONG)];
        PKEY_VALUE_PARTIAL_INFORMATION kv = (PKEY_VALUE_PARTIAL_INFORMATION)buf;
        values[i] = RdcuMdClass.Settings[i].Default;
        if (!open) continue;
        for (n = 0; name[n] && n < 39; n++) w[n] = (WCHAR)(UCHAR)name[n];
        us.Buffer = w; us.Length = (USHORT)(n * sizeof(WCHAR)); us.MaximumLength = us.Length;
        if (NT_SUCCESS(ZwQueryValueKey(key, &us, KeyValuePartialInformation, kv, sizeof(buf), &got)) &&
            (kv->Type == REG_DWORD || kv->Type == REG_BINARY) && kv->DataLength == sizeof(ULONG))
            values[i] = (ULONG)kv->Data[0] | ((ULONG)kv->Data[1] << 8) | ((ULONG)kv->Data[2] << 16) |
                        ((ULONG)kv->Data[3] << 24);
    }
    if (open) ZwClose(key);
}

/* PortCls's start routine: PASSIVE_LEVEL, on the thread that delivers the
 * start request, where the WDM host's threads are made (rdcuclwh.h). */
static NTSTATUS Start(PDEVICE_OBJECT fdo, PIRP irp, PRESOURCELIST resources)
{
    EXT *ext = Extension(fdo); NTSTATUS status; ULONG i, k, filterCount;
    unsigned short raw[32]; WCHAR name[32];
    ULONG values[1];
    PAGED_CODE();
    RdcuClStartTrace("start callback resources present", resources != NULL, 0, 0, 0);
    if (ext->Adapter) {
        RdcuClStartTrace("start result", STATUS_INVALID_DEVICE_STATE, 0, 0, 0);
        return STATUS_INVALID_DEVICE_STATE;   /* no restart after STOP */
    }
    PVOID memory = ExAllocatePoolWithTag(NonPagedPool, sizeof(Device), 'dDmR');
    if (!memory) {
        RdcuClStartTrace("start result", STATUS_INSUFFICIENT_RESOURCES, 0, 0, 0);
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    Device *d = new(memory) Device(fdo, ext->Pdo);
    ReadSettings(ext->Pdo, values);
    status = d->Prepare(ext->Lower, values);
    RdcuClStartTrace("prepare status", status, 0, 0, 0);
    if (!NT_SUCCESS(status)) { d->Shutdown(); d->Release(); return status; }
    filterCount = RdcuMdWgFilters(&d->wg);
    RdcuClStartTrace("filters count", filterCount, 0, 0, 0);
    for (i = 0; i < filterCount && NT_SUCCESS(status); i++) {
        PPORT port = NULL; ULONG count; const GUID *cats;
        memory = ExAllocatePoolWithTag(NonPagedPool, sizeof(Mini), 'mDmR');
        if (!memory) { status = STATUS_INSUFFICIENT_RESOURCES; break; }
        Mini *m = new(memory) Mini(d, i);
        status = m->Prepare();
        RdcuClStartTrace("mini prepare status filter", status, i, 0, 0);
        if (NT_SUCCESS(status)) {
            status = PcNewPort(&port, CLSID_PortMidi);
            RdcuClStartTrace("PcNewPort status filter", status, i, 0, 0);
        }
        if (NT_SUCCESS(status)) {
            status = port->Init(fdo, irp, (PMINIPORTMIDI)m, NULL, resources);
            RdcuClStartTrace("port Init status filter", status, i, 0, 0);
        }
        if (NT_SUCCESS(status)) {
            RdcuMdWgName(&d->wg, i, raw);
            for (k = 0; k < 32; k++) name[k] = (WCHAR)raw[k];
            cats = m->Categories(&count);
            NameFilter(ext->Pdo, SubdeviceName[i], cats, count, name);
            status = PcRegisterSubdevice(fdo, SubdeviceName[i], port);
            RdcuClStartTrace("PcRegisterSubdevice status filter", status, i, 0, 0);
        }
        if (port) port->Release();
        m->Release();
    }
    if (NT_SUCCESS(status)) {
        status = PcRegisterAdapterPowerManagement((PUNKNOWN)(IAdapterPowerManagement *)d, fdo);
        RdcuClStartTrace("power registration status", status, 0, 0, 0);
    }
    RdcuClStartTrace("start result", status, 0, 0, 0);
    if (NT_SUCCESS(status)) ext->Adapter = d;
    else { d->Shutdown(); d->Release(); }
    return status;
}

static NTSTATUS Add(PDRIVER_OBJECT driver, PDEVICE_OBJECT pdo)
{
    NTSTATUS status = PcAddAdapterDevice(driver, pdo, Start, RDCUMD_MAX_PORTS, PORT_CLASS_DEVICE_EXTENSION_SIZE + sizeof(EXT));
    RdcuClStartTrace("PcAddAdapterDevice status", status, 0, 0, 0);
    if (!NT_SUCCESS(status)) return status;
    PDEVICE_OBJECT lower = pdo, fdo = pdo->AttachedDevice;
    while (fdo && fdo->DriverObject != driver) { lower = fdo; fdo = fdo->AttachedDevice; }
    RdcuClStartTrace("AddDevice status", fdo ? STATUS_SUCCESS : STATUS_NO_SUCH_DEVICE, 0, 0, 0);
    if (!fdo) return STATUS_NO_SUCH_DEVICE;
    Extension(fdo)->Pdo = pdo; Extension(fdo)->Lower = lower; Extension(fdo)->Adapter = NULL;
    return STATUS_SUCCESS;
}

static NTSTATUS Pnp(PDEVICE_OBJECT fdo, PIRP irp)
{
    UCHAR minor = IoGetCurrentIrpStackLocation(irp)->MinorFunction;
    if (minor == IRP_MN_QUERY_STOP_DEVICE) {
        /* No resources to rebalance and no restart path: refuse the stop. */
        irp->IoStatus.Status = STATUS_UNSUCCESSFUL;
        IoCompleteRequest(irp, IO_NO_INCREMENT);
        return STATUS_UNSUCCESSFUL;
    }
    if (minor == IRP_MN_SURPRISE_REMOVAL) {
        /* The engine stops now. PortCls is not told: once it sees a
         * surprise removal it fails every later request on the device,
         * cleanup and close included (observed by usbmidi on Windows 2000),
         * so a client with open MIDI streams could never close them and the
         * REMOVE that follows the last close would never come. Its streams
         * keep working against the closed gate (writes are dropped, reads
         * give nothing, leaving RUN succeeds) until REMOVE, which PortCls
         * does see. */
        Device *d = Extension(fdo)->Adapter;
        if (d) d->Shutdown();
        irp->IoStatus.Status = STATUS_SUCCESS;
        IoSkipCurrentIrpStackLocation(irp);
        return IoCallDriver(Extension(fdo)->Lower, irp);
    }
    if (minor == IRP_MN_STOP_DEVICE || minor == IRP_MN_REMOVE_DEVICE) {
        Device *d = Extension(fdo)->Adapter;
        if (d) {
            d->Shutdown();
            if (minor == IRP_MN_REMOVE_DEVICE) { Extension(fdo)->Adapter = NULL; d->Release(); }
        }
    }
#ifdef RDCUMD_START_TRACE
    if (minor == IRP_MN_START_DEVICE) {
        RdcuClStartTrace("start dispatch entered", 0, 0, 0, 0);
        NTSTATUS status = PortPnp(fdo, irp);
        RdcuClStartTrace("start dispatch returned", status, 0, 0, 0);
        return status;
    }
#endif
    return PortPnp(fdo, irp);   /* no extension access after REMOVE */
}

extern "C" NTSTATUS DriverEntry(PDRIVER_OBJECT driver, PUNICODE_STRING path)
{
#ifndef _WIN64
    DerefTarget = (PVOID)ObfDereferenceObject;
#endif
    // the image held while anything of it can be called back (rdcuclaw.h;
    // record 0031, section 14, questions 930 and 933)
    RdcuClAwImage(driver);
    NTSTATUS status = PcInitializeAdapterDriver(driver, path, Add);
    RdcuClStartTrace("DriverEntry status", status, 0, 0, 0);
    if (NT_SUCCESS(status)) {
        PortPnp = driver->MajorFunction[IRP_MJ_PNP];
        driver->MajorFunction[IRP_MJ_PNP] = Pnp;
    }
    return status;
}

#endif /* RDCUMD_SHARED_AUDIO */
