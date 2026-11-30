/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 * Copyright (C) 2026 Yeo Kheng Meng
 *
 * rdcuauwd.cpp - the PortCls front end of the audio core (design record
 * 0043, section 12; roadmap task 7.10, step 3): a PortCls adapter with one
 * WaveCyclic filter and one Topology filter over the class table
 * RdcuAuClass (rdcuaucl.h), through its glue (rdcuauwg.h), which runs the
 * table on the WDM host of src/adapt, and its pure part (rdcuaufe.h). The
 * second copyright line is of usb-wdm-free's uacwdm.cpp and uacstream.h,
 * which this file is written after: their pins, ranges, intersection,
 * stream and ring, topology, remove hold and PnP path, every call of their
 * transport (uacusb.h) replaced by the glue's, their pairs,
 * diagnostics, gate and notifier left out (record 0043, section 12.2;
 * docs/legal-provenance.md); the passive destruction is the MIDI front
 * end's (rdcumdwd.cpp), with its x86 stub's assembly, which arrived with
 * usbmidi.cpp, kept as it stands. C++ as question 24 allows: the file
 * implements PortCls's interfaces; the core, the glue and the pure part
 * are C. The levels and recording source are section 13.
 *
 * One x86 binary serves Windows 98 Second Edition, ME and 2000 and later:
 * its imports are held to both Windows 98 lists (scripts/build-aufe.ps1).
 */
#define PC_NEW_NAMES
#include <initguid.h>
#include <portcls.h>
#ifndef VT_I4
#define VT_I4 3
#endif
#ifndef VT_BOOL
#define VT_BOOL 11
#endif
#ifndef KSPROPERTY_MEMBER_FLAG_BASICSUPPORT_MULTICHANNEL
#define KSPROPERTY_MEMBER_FLAG_BASICSUPPORT_MULTICHANNEL 2
#endif
extern "C" {
#include "rdcuauwg.h"
#include "rdcumdco.h"
#include "rdcuplat.h"
}
extern "C" NTSTATUS RdcuMdWdRegister(PDEVICE_OBJECT fdo, PDEVICE_OBJECT pdo,
    PIRP irp, PRESOURCELIST resources, PUNKNOWN owner, RDCUMD_WG *gate, ULONG ordinal);
inline void *operator new(size_t, void *p) { return p; }

/* The pure part's link has PCCONNECTION_DESCRIPTOR's layout. */
typedef char AuWdLinkSize[sizeof(RDCUAU_FE_LINK) == sizeof(PCCONNECTION_DESCRIPTOR) ? 1 : -1];
typedef char AuWdFilterNode[RDCUAU_FE_FILTER_NODE == PCFILTER_NODE ? 1 : -1];

#define AU_TAG_DEV  'dAuR'
#define AU_TAG_WAVE 'wAuR'
#define AU_TAG_TOPO 'tAuR'
#define AU_TAG_STRM 'sAuR'
#define AU_TAG_RING 'bAuR'
#define AU_TAG_FILE 'fAuR'

static KSDATARANGE analog = {
    sizeof(KSDATARANGE), 0, 0, 0, STATICGUIDOF(KSDATAFORMAT_TYPE_AUDIO),
    STATICGUIDOF(KSDATAFORMAT_SUBTYPE_ANALOG), STATICGUIDOF(KSDATAFORMAT_SPECIFIER_NONE)
};
static PKSDATARANGE bridgeRanges[] = { &analog };

/* ---- passive destruction ----
 * As the MIDI front end's, but always queued: a stream's final release may
 * come from inside a PortCls notification this file asks on the WDM host's
 * executor, where the stream's stop (RdcuClWhCall) would wait for itself
 * (uacstream.h: "never run Close/Stop/join inline on its caller"). A
 * reference on the FDO keeps the device object, and hence this image,
 * until the routine has dropped it; x86 must also load on 98 SE, which has
 * no IoAllocateWorkItem, so its routine is a naked stub that runs the
 * destruction and jumps to ObfDereferenceObject with the worker's own
 * return address on the stack, so no instruction of this image runs after
 * its device reference is dropped. */
typedef VOID (*AU_RUN)(PVOID context);
typedef struct AU_DEFER {
#ifdef _WIN64
    PIO_WORKITEM Item;
#else
    WORK_QUEUE_ITEM Item;
#endif
    PDEVICE_OBJECT Device; AU_RUN Run; PVOID Context;
} AU_DEFER;
static NTSTATUS DeferInit(AU_DEFER *d, PDEVICE_OBJECT fdo, AU_RUN run, PVOID context)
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
    AU_DEFER *d = (AU_DEFER *)context; PIO_WORKITEM item = d->Item;
    PDEVICE_OBJECT held = d->Device; AU_RUN run = d->Run; PVOID object = d->Context;
    UNREFERENCED_PARAMETER(device);
    run(object);
    IoFreeWorkItem(item);
    ObDereferenceObject(held);   /* IoQueueWorkItem holds its own reference */
}
#else
static PVOID DerefTarget;   /* ObfDereferenceObject, set in DriverEntry */
extern "C" PDEVICE_OBJECT __stdcall AuDeferBody(PVOID context)
{
    AU_DEFER *d = (AU_DEFER *)context;
    PDEVICE_OBJECT held = d->Device; AU_RUN run = d->Run; PVOID object = d->Context;
    run(object);                 /* frees the object holding d */
    return held;
}
static __declspec(naked) VOID __stdcall AuDeferStub(PVOID context)
{
    __asm {
        push dword ptr [esp+4]
        call AuDeferBody         ; eax = device to dereference
        mov ecx, eax             ; fastcall argument
        pop edx                  ; worker's return address
        add esp, 4               ; drop our stdcall argument
        push edx
        jmp dword ptr [DerefTarget]
    }
}
#endif
static VOID DeferQueue(AU_DEFER *d)
{
#ifdef _WIN64
    IoQueueWorkItem(d->Item, DeferRoutine, DelayedWorkQueue, d);
#else
    ExInitializeWorkItem(&d->Item, AuDeferStub, d);
    ExQueueWorkItem(&d->Item, DelayedWorkQueue);
#endif
}

/* ---- the remove hold of 98 SE and ME (uacwdm.cpp's design 30) ----
 * There PortCls's remove comes with no surprise removal before it while
 * clients still hold the device's pins and filters; a final release of a
 * miniport logged before a client's close left that close never
 * returning, or the KS fault screen. At PortCls's first release of a
 * miniport on the remove's thread, at PASSIVE, once, the hold waits while
 * a stream of the device is not yet destroyed, a create or close is
 * executing, or one ended under 250 ms ago, never past 5 s; it is not
 * taken when nothing of the device is left, or when PortCls's last power
 * state for it was not D0, and a device found powered down is first asked
 * back to D0 (rdcuaufe.h, the three rules). A timing rule, not a barrier.
 * Each device's entry is allocated at AddDevice, kept in a list outside
 * the device extension, and freed when PortCls's remove has returned. */
struct AU_FILES {
    LIST_ENTRY Link;
    PDEVICE_OBJECT Fdo;
    LONG Opens, Streams;
    LONG Busy;                  /* creates and closes executing in PortCls's dispatch */
    ULONGLONG Last;             /* interrupt time of the last create or close end, or stream destroy */
    PVOID Remover;              /* the thread in PortCls's remove (98 SE, ME), or NULL */
    LONG Held;                  /* that remove's hold has been taken */
    LONG Down;                  /* PortCls's last device power state for it was not D0 */
};
static KSPIN_LOCK FilesLock;
static LIST_ENTRY FilesList;
static AU_FILES *FilesFind(PDEVICE_OBJECT fdo)
{
    for (PLIST_ENTRY e = FilesList.Flink; e != &FilesList; e = e->Flink) {
        AU_FILES *f = CONTAINING_RECORD(e, AU_FILES, Link);
        if (f->Fdo == fdo) return f;
    }
    return NULL;
}
static void FilesNote(PDEVICE_OBJECT fdo, LONG opens, LONG streams, LONG busy)
{
    KIRQL old;
    KeAcquireSpinLock(&FilesLock, &old);
    AU_FILES *f = FilesFind(fdo);
    if (f) {
        f->Opens += opens; f->Streams += streams; f->Busy += busy;
        f->Last = KeQueryInterruptTime();
    }
    KeReleaseSpinLock(&FilesLock, old);
}
static void FilesPower(PDEVICE_OBJECT fdo, BOOLEAN down)
{
    KIRQL old;
    KeAcquireSpinLock(&FilesLock, &old);
    AU_FILES *f = FilesFind(fdo);
    if (f) f->Down = down;
    KeReleaseSpinLock(&FilesLock, old);
}
static BOOLEAN FilesDown(PDEVICE_OBJECT fdo)
{
    KIRQL old;
    BOOLEAN down = FALSE;
    KeAcquireSpinLock(&FilesLock, &old);
    AU_FILES *f = FilesFind(fdo);
    if (f) down = f->Down != 0;
    KeReleaseSpinLock(&FilesLock, old);
    return down;
}
static void FilesRemover(PDEVICE_OBJECT fdo, PVOID thread, BOOLEAN forget)
{
    KIRQL old;
    AU_FILES *gone = NULL;
    KeAcquireSpinLock(&FilesLock, &old);
    AU_FILES *f = FilesFind(fdo);
    if (f) {
        if (forget) { RemoveEntryList(&f->Link); gone = f; }
        else { f->Remover = thread; f->Held = 0; }
    }
    KeReleaseSpinLock(&FilesLock, old);
    if (gone) ExFreePool(gone);
}
static void RemoveHold(PDEVICE_OBJECT fdo)
{
    KIRQL old;
    BOOLEAN hold = FALSE;
    if (KeGetCurrentIrql() != PASSIVE_LEVEL) return;
    KeAcquireSpinLock(&FilesLock, &old);
    AU_FILES *f = FilesFind(fdo);
    LONG streams0 = 0, opens0 = 0, busy0 = 0, down = 0;
    if (f && f->Remover && f->Remover == (PVOID)PsGetCurrentThread() && !f->Held) {
        f->Held = 1; hold = TRUE;
        streams0 = f->Streams; opens0 = f->Opens; busy0 = f->Busy; down = f->Down;
    }
    KeReleaseSpinLock(&FilesLock, old);
    if (!hold) return;
    if (!RdcuAuFeRemoveTake(!down, streams0 > 0 ? (ULONG)streams0 : 0, opens0 > 0 ? (ULONG)opens0 : 0,
                            busy0 > 0 ? (ULONG)busy0 : 0)) return;
    ULONGLONG start = KeQueryInterruptTime();
    for (;;) {
        LONG streams = 0, busy = 0;
        ULONGLONG last = start, now;
        KeAcquireSpinLock(&FilesLock, &old);
        f = FilesFind(fdo);
        if (f) { streams = f->Streams; busy = f->Busy; if (f->Last > last) last = f->Last; }
        KeReleaseSpinLock(&FilesLock, old);
        now = KeQueryInterruptTime();
        /* 100 ns units to milliseconds with no 64-bit divide (VC6) */
        ULONG quiet = (ULONG)((now - last) >> 4) / 625, held = (ULONG)((now - start) >> 4) / 625;
        if (!RdcuAuFeRemoveHold(streams > 0 ? (ULONG)streams : 0, busy > 0 ? (ULONG)busy : 0, quiet, held))
            break;
        LARGE_INTEGER t;
        t.QuadPart = -100000;   /* 10 ms */
        KeDelayExecutionThread(KernelMode, FALSE, &t);
    }
}

/* ---- the device: owns the core through its glue; adapter power management ---- */
class Device : public IAdapterPowerManagement {
    LONG refs; BOOLEAN dead; KMUTEX lock;
    static void operator delete(PVOID memory) { ExFreePool(memory); }
public:
    RDCUAU_WG wg; PDEVICE_OBJECT fdo;
    Device(PDEVICE_OBJECT f) : refs(1), dead(FALSE), fdo(f) {
        RtlZeroMemory(&wg, sizeof(wg)); KeInitializeMutex(&lock, 0);
    }
    /* Shutdown has stopped the glue on every path that started it; this
       stop is then nothing (rdcuauwg.h). */
    ~Device() { RdcuAuWgRelease(&wg); }
    NTSTATUS Prepare(PDEVICE_OBJECT lower, const ULONG *values) {
        return RdcuAuWgStart(&wg, lower, values);
    }
    VOID Shutdown() {
        KeWaitForSingleObject(&lock, Executive, KernelMode, FALSE, NULL);
        if (!dead) { dead = TRUE; RdcuAuWgStop(&wg); }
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
        if (!n) { this->~Device(); ExFreePool(this); }
        return n;
    }
    /* The table's Suspend before the device leaves D0, its Resume once it
       is back (question 776); PortCls's state noted for the remove hold. */
    STDMETHODIMP_(void) PowerChangeState(POWER_STATE state) {
        FilesPower(fdo, (BOOLEAN)(state.DeviceState != PowerDeviceD0));
        KeWaitForSingleObject(&lock, Executive, KernelMode, FALSE, NULL);
        if (!dead) RdcuAuWgPower(&wg, (BOOLEAN)(state.DeviceState == PowerDeviceD0));
        KeReleaseMutex(&lock, FALSE);
    }
    STDMETHODIMP QueryPowerChangeState(POWER_STATE state) {
        UNREFERENCED_PARAMETER(state); return STATUS_SUCCESS;
    }
    STDMETHODIMP QueryDeviceCapabilities(PDEVICE_CAPABILITIES caps) {
        UNREFERENCED_PARAMETER(caps); return STATUS_SUCCESS;
    }
};

/* A KSDATAFORMAT_WAVEFORMATEX read into the pure part's form (uacstream.h's
   Parse, its GUIDs checked here). */
static BOOLEAN ReadFormat(PKSDATAFORMAT format, RDCUAU_FE_PCM *pcm)
{
    const ULONG waveOffset = FIELD_OFFSET(KSDATAFORMAT_WAVEFORMATEX, WaveFormatEx);
    RDCUAU_FE_WAVE w;
    if (!format || format->FormatSize < waveOffset + sizeof(WAVEFORMATEX) ||
        !IsEqualGUID(format->MajorFormat, KSDATAFORMAT_TYPE_AUDIO) ||
        !IsEqualGUID(format->SubFormat, KSDATAFORMAT_SUBTYPE_PCM) ||
        !IsEqualGUID(format->Specifier, KSDATAFORMAT_SPECIFIER_WAVEFORMATEX))
        return FALSE;
    PWAVEFORMATEX x = &((PKSDATAFORMAT_WAVEFORMATEX)format)->WaveFormatEx;
    RtlZeroMemory(&w, sizeof(w));
    w.Tag = x->wFormatTag; w.Channels = x->nChannels; w.Rate = x->nSamplesPerSec;
    w.AvgBytes = x->nAvgBytesPerSec; w.BlockAlign = x->nBlockAlign; w.Bits = x->wBitsPerSample;
    w.CbSize = x->cbSize; w.Room = format->FormatSize - waveOffset - sizeof(WAVEFORMATEX);
    if (x->wFormatTag == WAVE_FORMAT_EXTENSIBLE &&
        format->FormatSize >= waveOffset + sizeof(WAVEFORMATEXTENSIBLE)) {
        PWAVEFORMATEXTENSIBLE e = (PWAVEFORMATEXTENSIBLE)x;
        w.ValidBits = e->Samples.wValidBitsPerSample;
        w.Mask = e->dwChannelMask;
        w.SubPcm = IsEqualGUID(e->SubFormat, KSDATAFORMAT_SUBTYPE_PCM) ? 1 : 0;
    }
    return RdcuAuFeParse(&w, pcm) ? TRUE : FALSE;
}

class Wave;

/* ---- a stream: IMiniportWaveCyclicStream and the IDmaChannel over its ring ---- */
class Stream : public IMiniportWaveCyclicStream, public IDmaChannel {
    LONG refs; Wave *owner; BOOLEAN capture; LONG *gate; PSERVICEGROUP group;
    KSSTATE state; RDCUAU_FE_PCM pcm; AU_DEFER defer; BOOLEAN published;
    static void operator delete(PVOID memory) { ExFreePool(memory); }
    static VOID Destroy(PVOID p);
    static void Notify(PVOID context);
public:
    enum { GateFree = 0, GateOpen = 1, GateClosing = 2 };
    RDCUAU_WG_RING ring;
    Stream(Wave *o, BOOLEAN c, LONG *g, const RDCUAU_FE_PCM *p);
    ~Stream();
    NTSTATUS Prepare(PDEVICE_OBJECT fdo, ULONG queueMs);
    void Publish();
    PSERVICEGROUP Group() { return group; }
    STDMETHODIMP QueryInterface(REFIID id, PVOID *out) {
        if (!out) return STATUS_INVALID_PARAMETER;
        *out = NULL;
        if (IsEqualGUID(id, IID_IUnknown) || IsEqualGUID(id, IID_IMiniportWaveCyclicStream))
            *out = (PMINIPORTWAVECYCLICSTREAM)this;
        else if (IsEqualGUID(id, IID_IDmaChannel)) *out = (PDMACHANNEL)this;
        else return STATUS_INVALID_PARAMETER;
        AddRef(); return STATUS_SUCCESS;
    }
    STDMETHODIMP_(ULONG) AddRef() { return InterlockedIncrement(&refs); }
    STDMETHODIMP_(ULONG) Release();
    /* IMiniportWaveCyclicStream */
    STDMETHODIMP SetFormat(PKSDATAFORMAT format) {
        /* the stream runs one format: only that one */
        RDCUAU_FE_PCM next;
        if (state == KSSTATE_RUN) return STATUS_INVALID_DEVICE_STATE;
        if (!ReadFormat(format, &next)) return STATUS_INVALID_PARAMETER;
        return next.Channels == pcm.Channels && next.Bits == pcm.Bits && next.Container == pcm.Container &&
               next.Rate == pcm.Rate && next.Mask == pcm.Mask ? STATUS_SUCCESS : STATUS_INVALID_PARAMETER;
    }
    STDMETHODIMP_(ULONG) SetNotificationFreq(ULONG interval, PULONG frameSize) {
        KIRQL irql; ULONG bytes = 0;
        KeAcquireSpinLock(&ring.Lock, &irql);
        interval = RdcuAuFeRingNotify(&ring.Ring, pcm.Rate, interval, &bytes);
#ifdef RDCUAU_START_TRACE
        ring.Trace.FreqMs = interval; ring.Trace.FreqBytes = bytes;
#endif
        KeReleaseSpinLock(&ring.Lock, irql);
        if (frameSize) *frameSize = bytes;
        return interval;
    }
    STDMETHODIMP SetState(KSSTATE next);
    STDMETHODIMP GetPosition(PULONG position) {
        if (!position) return STATUS_INVALID_PARAMETER;
        KIRQL irql;
        KeAcquireSpinLock(&ring.Lock, &irql);
        *position = RdcuAuFeRingPosition(&ring.Ring, capture);
#ifdef RDCUAU_START_TRACE
        if (capture) {
            /* The offset alone cannot distinguish a full lap from no progress. */
            ULONGLONG advance = ring.Trace.Bytes - ring.Trace.PosBytesAt;
            ring.Trace.PosCalls++;
            ring.Trace.PosAdvance += advance;
            ring.Trace.PosBytesAt = ring.Trace.Bytes;
            if (ring.Ring.Used != 0 && advance >= ring.Ring.Used) ring.Trace.PosLapReads++;
            ring.Trace.PosLast = *position;
            if (*position > ring.Trace.PosMax) ring.Trace.PosMax = *position;
        }
#endif
        KeReleaseSpinLock(&ring.Lock, irql);
        return STATUS_SUCCESS;
    }
    STDMETHODIMP NormalizePhysicalPosition(PLONGLONG position) {
        if (!position || *position < 0) return STATUS_INVALID_PARAMETER;
        ULONG hi, lo;
        ULONGLONG v = (ULONGLONG)*position;
        if (!RdcuAuFeTime((ULONG)(v >> 32), (ULONG)v, pcm.BytesPerSecond, &hi, &lo))
            return STATUS_INVALID_PARAMETER;
        *position = (LONGLONG)(((ULONGLONG)hi << 32) | lo);
        return STATUS_SUCCESS;
    }
    STDMETHODIMP_(void) Silence(PVOID address, ULONG count) {
        if (address && count) RtlZeroMemory(address, count);   /* signed PCM */
    }
    /* IDmaChannel: the ring, allocated with the stream; no physical DMA */
    STDMETHODIMP AllocateBuffer(ULONG size, PPHYSICAL_ADDRESS constraint) {
        UNREFERENCED_PARAMETER(constraint);
        return ring.Buffer && size && size <= ring.Ring.Capacity ? STATUS_SUCCESS : STATUS_INVALID_PARAMETER;
    }
    STDMETHODIMP_(void) FreeBuffer() {
        /* the published address stays until the final release */
        KIRQL irql;
        KeAcquireSpinLock(&ring.Lock, &irql);
        if (ring.Buffer) RtlZeroMemory(ring.Buffer, ring.Ring.Capacity);
        KeReleaseSpinLock(&ring.Lock, irql);
    }
    STDMETHODIMP_(ULONG) TransferCount() { return 0; }
    STDMETHODIMP_(ULONG) MaximumBufferSize() { return ring.Ring.Capacity; }
    STDMETHODIMP_(ULONG) AllocatedBufferSize() { return ring.Ring.Capacity; }
    STDMETHODIMP_(ULONG) BufferSize() {
        KIRQL irql;
        KeAcquireSpinLock(&ring.Lock, &irql);
        ULONG size = ring.Ring.Used;
        KeReleaseSpinLock(&ring.Lock, irql);
        return size;
    }
    STDMETHODIMP_(void) SetBufferSize(ULONG size) {
        KIRQL irql;
        KeAcquireSpinLock(&ring.Lock, &irql);
#ifdef RDCUAU_START_TRACE
        ULONG used = ring.Ring.Used;
#endif
        RdcuAuFeRingSetUsed(&ring.Ring, size);
#ifdef RDCUAU_START_TRACE
        if (ring.Ring.Used != used) ring.Trace.PosBytesAt = ring.Trace.Bytes;
        ring.Trace.SizeCalls++; ring.Trace.SizeAsked = size;
#endif
        KeReleaseSpinLock(&ring.Lock, irql);
    }
    STDMETHODIMP_(PVOID) SystemAddress() { return ring.Buffer; }
    STDMETHODIMP_(PHYSICAL_ADDRESS) PhysicalAddress() {
        PHYSICAL_ADDRESS address; address.QuadPart = 0; return address;
    }
    STDMETHODIMP_(PADAPTER_OBJECT) GetAdapterObject() { return NULL; }
    STDMETHODIMP_(void) CopyTo(PVOID destination, PVOID source, ULONG count) {
        KIRQL irql;
        KeAcquireSpinLock(&ring.Lock, &irql);
        ULONG_PTR at = (ULONG_PTR)destination - (ULONG_PTR)ring.Buffer;
        if (source && count && ring.Buffer && (ULONG_PTR)destination >= (ULONG_PTR)ring.Buffer &&
            at <= 0xFFFFFFFFUL && RdcuAuFeRingContains(&ring.Ring, (ULONG)at, count))
            RtlCopyMemory(destination, source, count);
        KeReleaseSpinLock(&ring.Lock, irql);
    }
    STDMETHODIMP_(void) CopyFrom(PVOID destination, PVOID source, ULONG count) {
        KIRQL irql;
        KeAcquireSpinLock(&ring.Lock, &irql);
        ULONG_PTR at = (ULONG_PTR)source - (ULONG_PTR)ring.Buffer;
#ifdef RDCUAU_START_TRACE
        ring.Trace.Copies++;
        ring.Trace.CopyRequested += count;
#endif
        if (destination && count && ring.Buffer && (ULONG_PTR)source >= (ULONG_PTR)ring.Buffer &&
            at <= 0xFFFFFFFFUL && RdcuAuFeRingContains(&ring.Ring, (ULONG)at, count)) {
            RtlCopyMemory(destination, source, count);
#ifdef RDCUAU_START_TRACE
            ring.Trace.CopyBytes += count;
            if (at + count > ring.Trace.CopyEnd) ring.Trace.CopyEnd = (ULONG)(at + count);
#endif
        }
#ifdef RDCUAU_START_TRACE
        else ring.Trace.Refused++;
#endif
        KeReleaseSpinLock(&ring.Lock, irql);
    }
};

/* ---- the wave filter ---- */
static const GUID *JackGuid(ULONG type, BOOLEAN capture)
{
    /* a playback bridge is a speaker or headphones only (uacwdm.cpp: on XP
       an S/PDIF output bridge became a mixer destination with no waveOut) */
    if (!capture) return type == 0x0302 ? &KSNODETYPE_HEADPHONES : &KSNODETYPE_SPEAKER;
    switch (type) {
    case 0x0601: return &KSNODETYPE_ANALOG_CONNECTOR;
    case 0x0603: return &KSNODETYPE_LINE_CONNECTOR;
    case 0x0605: return &KSNODETYPE_SPDIF_INTERFACE;
    case 0x0703: return &KSNODETYPE_CD_PLAYER;
    case 0x0201: return &KSNODETYPE_MICROPHONE;
    case 0x0602: return &KSNODETYPE_DIGITAL_AUDIO_INTERFACE;
    default: return &KSNODETYPE_MICROPHONE;
    }
}

struct AU_PIN_RANGES {
    ULONG Count;
    KSDATARANGE_AUDIO Range[RDCUAU_FE_RANGES];
    PKSDATARANGE List[RDCUAU_FE_RANGES];
};

class Wave : public IMiniportWaveCyclic {
    LONG refs; const RDCUAU_FE_GRAPH *graph; PPORTWAVECYCLIC port;
    AU_PIN_RANGES ranges[2];
    PCPIN_DESCRIPTOR pins[4]; PCNODE_DESCRIPTOR nodes[2]; GUID categories[3];
    PCFILTER_DESCRIPTOR filter;
    static void operator delete(PVOID memory) { ExFreePool(memory); }
    static void Pin(PCPIN_DESCRIPTOR *p, ULONG instances, ULONG count, PKSDATARANGE *list,
                    KSPIN_DATAFLOW flow, KSPIN_COMMUNICATION comm, const GUID *category) {
        RtlZeroMemory(p, sizeof(*p));
        p->MaxGlobalInstanceCount = p->MaxFilterInstanceCount = instances;
        p->KsPinDescriptor.DataRangesCount = count;
        p->KsPinDescriptor.DataRanges = list;
        p->KsPinDescriptor.DataFlow = flow;
        p->KsPinDescriptor.Communication = comm;
        p->KsPinDescriptor.Category = category;
    }
    /* One KSDATARANGE_AUDIO for each format and rate (a clock's discrete
       rates are no range), in the pure part's order. */
    void Ranges(BOOLEAN capture) {
        const RDCUAU_FE_DIR *d = RdcuAuWgFormats(&device->wg, capture);
        AU_PIN_RANGES *r = &ranges[capture ? 1 : 0];
        RDCUAU_FE_OFFER o;
        r->Count = 0;
        for (ULONG k = 0; k < d->Ranges && RdcuAuFeOffer(d, k, &o); k++) {
            KSDATARANGE_AUDIO *x = &r->Range[r->Count];
            RtlZeroMemory(x, sizeof(*x));
            x->DataRange.FormatSize = sizeof(KSDATARANGE_AUDIO);
            x->DataRange.MajorFormat = KSDATAFORMAT_TYPE_AUDIO;
            x->DataRange.SubFormat = KSDATAFORMAT_SUBTYPE_PCM;
            x->DataRange.Specifier = KSDATAFORMAT_SPECIFIER_WAVEFORMATEX;
            x->MaximumChannels = o.Channels;
            x->MinimumBitsPerSample = x->MaximumBitsPerSample = o.Container;
            x->MinimumSampleFrequency = x->MaximumSampleFrequency = o.Rate;
            r->List[r->Count] = (PKSDATARANGE)x;
            r->Count++;
            RdcuClStartTrace("wave offer direction rate channels container", capture, o.Rate,
                             o.Channels, o.Container);
        }
    }
public:
    Device *device; PDEVICE_OBJECT fdo;
    LONG active[2];             /* each direction's one-stream gate (Stream's GateFree...) */
    Wave(Device *d) : refs(1), graph(NULL), port(NULL), device(d), fdo(d->fdo) {
        d->AddRef(); active[0] = active[1] = Stream::GateFree;
        RtlZeroMemory(ranges, sizeof(ranges)); RtlZeroMemory(pins, sizeof(pins));
        RtlZeroMemory(nodes, sizeof(nodes)); RtlZeroMemory(&filter, sizeof(filter));
    }
    ~Wave() { device->Release(); }
    const RDCUAU_FE_GRAPH *Graph() const { return graph; }
    ULONG Jack(BOOLEAN capture) const { return RdcuAuWgFormats(&device->wg, capture)->Jack; }
    void Notify(PSERVICEGROUP group) { if (port && group) port->Notify(group); }
    /* PnP start: the wave filter for what the device has (uacwdm.cpp's
       Prepare). A capture-only device keeps a stub render pin with no
       instance and the analog range alone (98 SE's WDMAud fault). */
    NTSTATUS Prepare() {
        BOOLEAN render = RdcuAuWgFormats(&device->wg, FALSE)->Count != 0;
        BOOLEAN capture = RdcuAuWgFormats(&device->wg, TRUE)->Count != 0;
        graph = RdcuAuFeGraphFor(render, capture);
        if (!graph) return STATUS_NOT_SUPPORTED;
        Ranges(FALSE); Ranges(TRUE);
        ULONG c = 0, cats = RdcuAuFeCategories(render, capture);
        categories[c++] = KSCATEGORY_AUDIO;
        if (cats & RDCUAU_FE_CAT_RENDER) categories[c++] = KSCATEGORY_RENDER;
        if (cats & RDCUAU_FE_CAT_CAPTURE) categories[c++] = KSCATEGORY_CAPTURE;
        if (graph->RenderPin >= 0) {
            if (render && ranges[0].Count)
                Pin(&pins[graph->RenderPin], 1, ranges[0].Count, ranges[0].List,
                    KSPIN_DATAFLOW_IN, KSPIN_COMMUNICATION_SINK, &KSCATEGORY_AUDIO);
            else
                Pin(&pins[graph->RenderPin], 0, 1, bridgeRanges,
                    KSPIN_DATAFLOW_IN, KSPIN_COMMUNICATION_SINK, &KSCATEGORY_AUDIO);
            Pin(&pins[graph->RenderBridge], 0, 1, bridgeRanges,
                KSPIN_DATAFLOW_OUT, KSPIN_COMMUNICATION_NONE, &KSCATEGORY_AUDIO);
            nodes[graph->Dac].Type = &KSNODETYPE_DAC;
        }
        if (graph->CapturePin >= 0) {
            Pin(&pins[graph->CapturePin], 1, ranges[1].Count, ranges[1].List,
                KSPIN_DATAFLOW_OUT, KSPIN_COMMUNICATION_SINK, &PINNAME_CAPTURE);
            Pin(&pins[graph->CaptureBridge], 0, 1, bridgeRanges,
                KSPIN_DATAFLOW_IN, KSPIN_COMMUNICATION_NONE, &KSCATEGORY_AUDIO);
            nodes[graph->Adc].Type = &KSNODETYPE_ADC;
        }
        filter.PinSize = sizeof(PCPIN_DESCRIPTOR);
        filter.PinCount = graph->WavePins; filter.Pins = pins;
        filter.NodeSize = sizeof(PCNODE_DESCRIPTOR);
        filter.NodeCount = graph->WaveNodes; filter.Nodes = nodes;
        filter.ConnectionCount = graph->WaveLinkCount;
        filter.Connections = (const PCCONNECTION_DESCRIPTOR *)graph->WaveLinks;
        filter.CategoryCount = c; filter.Categories = categories;
        return STATUS_SUCCESS;
    }
    STDMETHODIMP QueryInterface(REFIID id, PVOID *out) {
        *out = NULL;
        if (!IsEqualGUID(id, IID_IUnknown) && !IsEqualGUID(id, IID_IMiniport) &&
            !IsEqualGUID(id, IID_IMiniportWaveCyclic)) return STATUS_INVALID_PARAMETER;
        *out = (PMINIPORTWAVECYCLIC)this; AddRef(); return STATUS_SUCCESS;
    }
    STDMETHODIMP_(ULONG) AddRef() { return InterlockedIncrement(&refs); }
    STDMETHODIMP_(ULONG) Release() {
        RemoveHold(fdo);    /* PortCls's remove on 98 SE and ME */
        LONG n = InterlockedDecrement(&refs);
        if (!n) { this->~Wave(); ExFreePool(this); }
        return n;
    }
    STDMETHODIMP GetDescription(PPCFILTER_DESCRIPTOR *out) { *out = &filter; return STATUS_SUCCESS; }
    /* PortCls's default handler makes only mono or stereo WAVEFORMATEX:
       this one answers each declared range (one format at one rate),
       WAVEFORMATEXTENSIBLE where the pure part says (uacwdm.cpp). */
    STDMETHODIMP DataRangeIntersection(ULONG pin, PKSDATARANGE range, PKSDATARANGE match,
                                       ULONG size, PVOID result, PULONG needed) {
        if (!needed) return STATUS_INVALID_PARAMETER;
        *needed = 0;
        if (!graph || !range || !match) return STATUS_NO_MATCH;
        RdcuClStartTrace("wave intersection pin input match output sizes", pin, range->FormatSize,
                         match->FormatSize, size);
        BOOLEAN capture;
        if ((LONG)pin == graph->RenderPin) capture = FALSE;
        else if ((LONG)pin == graph->CapturePin) capture = TRUE;
        else return STATUS_NOT_IMPLEMENTED;
        AU_PIN_RANGES *r = &ranges[capture ? 1 : 0];
        ULONG k;
        for (k = 0; k < r->Count; k++) if (r->List[k] == match) break;
        if (k == r->Count) return STATUS_NO_MATCH;
        RDCUAU_FE_OFFER o;
        if (!RdcuAuFeOffer(RdcuAuWgFormats(&device->wg, capture), k, &o)) return STATUS_NO_MATCH;
        if (!IsEqualGUID(range->MajorFormat, KSDATAFORMAT_TYPE_AUDIO) &&
            !IsEqualGUID(range->MajorFormat, KSDATAFORMAT_TYPE_WILDCARD)) return STATUS_NO_MATCH;
        if (!IsEqualGUID(range->SubFormat, KSDATAFORMAT_SUBTYPE_PCM) &&
            !IsEqualGUID(range->SubFormat, KSDATAFORMAT_SUBTYPE_WILDCARD)) return STATUS_NO_MATCH;
        if (IsEqualGUID(range->Specifier, KSDATAFORMAT_SPECIFIER_WAVEFORMATEX) &&
            range->FormatSize >= sizeof(KSDATARANGE_AUDIO)) {
            const KSDATARANGE_AUDIO *c = (const KSDATARANGE_AUDIO *)range;
            if (!RdcuAuFeAdmit(&o, c->MaximumChannels, c->MinimumBitsPerSample, c->MaximumBitsPerSample,
                               c->MinimumSampleFrequency, c->MaximumSampleFrequency)) return STATUS_NO_MATCH;
        } else if (!IsEqualGUID(range->Specifier, KSDATAFORMAT_SPECIFIER_WILDCARD) &&
                   !IsEqualGUID(range->Specifier, KSDATAFORMAT_SPECIFIER_WAVEFORMATEX)) {
            return STATUS_NO_MATCH;
        }
        ULONG length = o.Extensible ? sizeof(KSDATAFORMAT) + sizeof(WAVEFORMATEXTENSIBLE)
                                    : sizeof(KSDATAFORMAT_WAVEFORMATEX);
        *needed = length;
        RdcuClStartTrace("wave match direction rate channels container", capture, o.Rate,
                         o.Channels, o.Container);
        if (!size) return STATUS_BUFFER_OVERFLOW;
        if (size < length || !result) return STATUS_BUFFER_TOO_SMALL;
        RtlZeroMemory(result, length);
        PKSDATAFORMAT out = (PKSDATAFORMAT)result;
        out->FormatSize = length;
        out->SampleSize = o.Channels * (o.Container / 8);
        out->MajorFormat = KSDATAFORMAT_TYPE_AUDIO;
        out->SubFormat = KSDATAFORMAT_SUBTYPE_PCM;
        out->Specifier = KSDATAFORMAT_SPECIFIER_WAVEFORMATEX;
        PWAVEFORMATEX w = (PWAVEFORMATEX)(out + 1);
        w->wFormatTag = (USHORT)(o.Extensible ? WAVE_FORMAT_EXTENSIBLE : WAVE_FORMAT_PCM);
        w->nChannels = (USHORT)o.Channels;
        w->nSamplesPerSec = o.Rate;
        w->wBitsPerSample = (USHORT)o.Container;
        w->nBlockAlign = (USHORT)(o.Channels * (o.Container / 8));
        w->nAvgBytesPerSec = o.Rate * w->nBlockAlign;
        if (o.Extensible) {
            PWAVEFORMATEXTENSIBLE e = (PWAVEFORMATEXTENSIBLE)w;
            w->cbSize = sizeof(WAVEFORMATEXTENSIBLE) - sizeof(WAVEFORMATEX);
            e->Samples.wValidBitsPerSample = (USHORT)o.Bits;
            e->dwChannelMask = o.Mask;
            e->SubFormat = KSDATAFORMAT_SUBTYPE_PCM;
        }
        return STATUS_SUCCESS;
    }
    STDMETHODIMP Init(PUNKNOWN adapter, PRESOURCELIST resources, PPORTWAVECYCLIC p) {
        UNREFERENCED_PARAMETER(adapter); UNREFERENCED_PARAMETER(resources);
        port = p;   /* borrowed: the port owns this miniport */
        return STATUS_SUCCESS;
    }
    STDMETHODIMP NewStream(PMINIPORTWAVECYCLICSTREAM *stream, PUNKNOWN outer, POOL_TYPE pool,
                           ULONG pin, BOOLEAN capture, PKSDATAFORMAT format,
                           PDMACHANNEL *dma, PSERVICEGROUP *service);
};

/* ---- the topology filter's controls (record 0043, section 13) ---- */
static NTSTATUS MixerHandler(PPCPROPERTY_REQUEST r);
static const PCPROPERTY_ITEM volumeItems[] = {
    { &KSPROPSETID_Audio, KSPROPERTY_AUDIO_VOLUMELEVEL,
      PCPROPERTY_ITEM_FLAG_GET | PCPROPERTY_ITEM_FLAG_SET | PCPROPERTY_ITEM_FLAG_BASICSUPPORT, MixerHandler }
};
static const PCPROPERTY_ITEM muteItems[] = {
    { &KSPROPSETID_Audio, KSPROPERTY_AUDIO_MUTE,
      PCPROPERTY_ITEM_FLAG_GET | PCPROPERTY_ITEM_FLAG_SET | PCPROPERTY_ITEM_FLAG_BASICSUPPORT, MixerHandler }
};
static const PCPROPERTY_ITEM muxItems[] = {
    { &KSPROPSETID_Audio, KSPROPERTY_AUDIO_MUX_SOURCE,
      PCPROPERTY_ITEM_FLAG_GET | PCPROPERTY_ITEM_FLAG_SET | PCPROPERTY_ITEM_FLAG_BASICSUPPORT, MixerHandler }
};
DEFINE_PCAUTOMATION_TABLE_PROP(volumeTable, volumeItems);
DEFINE_PCAUTOMATION_TABLE_PROP(muteTable, muteItems);
DEFINE_PCAUTOMATION_TABLE_PROP(muxTable, muxItems);

class Topology : public IMiniportTopology {
    LONG refs; Wave *wave;
    PCPIN_DESCRIPTOR pins[RDCUAU_FE_MIX_PINS];
    PCNODE_DESCRIPTOR nodes[RDCUAU_FE_MIX_NODES]; GUID categories[2];
    RDCUAU_FE_MIXER_GRAPH graph;
    PCFILTER_DESCRIPTOR filter;
    static void operator delete(PVOID memory) { ExFreePool(memory); }
    static void Bridge(PCPIN_DESCRIPTOR *p, KSPIN_DATAFLOW flow, const GUID *category) {
        RtlZeroMemory(p, sizeof(*p));
        p->KsPinDescriptor.DataRangesCount = 1;
        p->KsPinDescriptor.DataRanges = bridgeRanges;
        p->KsPinDescriptor.DataFlow = flow;
        p->KsPinDescriptor.Communication = KSPIN_COMMUNICATION_NONE;
        p->KsPinDescriptor.Category = category;
    }
public:
    Topology(Wave *w) : refs(1), wave(w) {
        const RDCUAU_CL_MIXER *m = &w->device->wg.Mixer;
        RdcuAuFeMixerGraph(w->Graph(), m->Volume[0], m->Volume[1], m->Mute[1], m->Sources, &graph);
        const RDCUAU_FE_GRAPH *g = &graph.Graph;
        w->AddRef();
        RtlZeroMemory(pins, sizeof(pins)); RtlZeroMemory(nodes, sizeof(nodes));
        if (g->TopoRenderIn >= 0) {
            Bridge(&pins[g->TopoRenderIn], KSPIN_DATAFLOW_IN, &KSCATEGORY_AUDIO);
            Bridge(&pins[g->TopoSpeaker], KSPIN_DATAFLOW_OUT, JackGuid(w->Jack(FALSE), FALSE));
        }
        if (g->TopoMic >= 0) {
            for (ULONG s = 0; s < graph.Sources; s++)
                Bridge(&pins[graph.SourcePin[s]], KSPIN_DATAFLOW_IN,
                       JackGuid(m->Sources ? m->Type[s] : w->Jack(TRUE), TRUE));
            Bridge(&pins[g->TopoCaptureOut], KSPIN_DATAFLOW_OUT, &KSCATEGORY_AUDIO);
        }
        for (ULONG i = 0; i < g->TopoNodes; i++) {
            ULONG kind = graph.Kind[i];
            nodes[i].Type = kind == RDCUAU_FE_VOLUME ? &KSNODETYPE_VOLUME :
                            kind == RDCUAU_FE_MUTE ? &KSNODETYPE_MUTE :
                            kind == RDCUAU_FE_MUX ? &KSNODETYPE_MUX : &KSNODETYPE_SUM;
            nodes[i].AutomationTable = kind == RDCUAU_FE_VOLUME ? &volumeTable :
                                      kind == RDCUAU_FE_MUTE ? &muteTable :
                                      kind == RDCUAU_FE_MUX ? &muxTable : NULL;
        }
        categories[0] = KSCATEGORY_AUDIO; categories[1] = KSCATEGORY_TOPOLOGY;
        RtlZeroMemory(&filter, sizeof(filter));
        filter.PinSize = sizeof(PCPIN_DESCRIPTOR);
        filter.PinCount = g->TopoPins; filter.Pins = pins;
        filter.NodeSize = sizeof(PCNODE_DESCRIPTOR);
        filter.NodeCount = g->TopoNodes; filter.Nodes = nodes;
        filter.ConnectionCount = g->TopoLinkCount;
        filter.Connections = (const PCCONNECTION_DESCRIPTOR *)g->TopoLinks;
        filter.CategoryCount = 2; filter.Categories = categories;
    }
    NTSTATUS Mixer(PPCPROPERTY_REQUEST r) {
        PAGED_CODE();
        if (KeGetCurrentIrql() != PASSIVE_LEVEL) return STATUS_INVALID_DEVICE_REQUEST;
        if (r->Node >= graph.Graph.TopoNodes) return STATUS_INVALID_PARAMETER;
        ULONG kind = graph.Kind[r->Node], capture = graph.Capture[r->Node];
        ULONG id = r->PropertyItem->Id;
        if ((kind == RDCUAU_FE_VOLUME && id != KSPROPERTY_AUDIO_VOLUMELEVEL) ||
            (kind == RDCUAU_FE_MUTE && id != KSPROPERTY_AUDIO_MUTE) ||
            (kind == RDCUAU_FE_MUX && id != KSPROPERTY_AUDIO_MUX_SOURCE) ||
            kind == RDCUAU_FE_SUM) return STATUS_INVALID_DEVICE_REQUEST;
        ULONG control = kind == RDCUAU_FE_VOLUME ? RDCUAU_CL_VOLUME :
                        kind == RDCUAU_FE_MUTE ? RDCUAU_CL_MUTE : RDCUAU_CL_SOURCE;
        RDCUAU_WG *wg = &wave->device->wg;
        ULONG channels = wg->Mixer.Channels[capture];
        if (r->Verb & KSPROPERTY_TYPE_BASICSUPPORT) {
            ULONG members = kind == RDCUAU_FE_VOLUME ? channels : 1;
            ULONG full = sizeof(KSPROPERTY_DESCRIPTION) + sizeof(KSPROPERTY_MEMBERSHEADER) +
                         members * sizeof(KSPROPERTY_STEPPING_LONG);
            ULONG access = KSPROPERTY_TYPE_GET | KSPROPERTY_TYPE_SET | KSPROPERTY_TYPE_BASICSUPPORT;
            if (!r->ValueSize) { r->ValueSize = full; return STATUS_BUFFER_OVERFLOW; }
            if (!r->Value) return STATUS_INVALID_PARAMETER;
            if (r->ValueSize < sizeof(KSPROPERTY_DESCRIPTION)) {
                if (r->ValueSize < sizeof(ULONG)) return STATUS_BUFFER_TOO_SMALL;
                *(PULONG)r->Value = access; r->ValueSize = sizeof(ULONG); return STATUS_SUCCESS;
            }
            PKSPROPERTY_DESCRIPTION d = (PKSPROPERTY_DESCRIPTION)r->Value;
            RtlZeroMemory(d, sizeof(*d));
            d->AccessFlags = access; d->DescriptionSize = full;
            d->PropTypeSet.Set = KSPROPTYPESETID_General;
            d->PropTypeSet.Id = kind == RDCUAU_FE_MUTE ? VT_BOOL : VT_I4;
            d->MembersListCount = 1;
            if (r->ValueSize < full) { r->ValueSize = sizeof(*d); return STATUS_SUCCESS; }
            PKSPROPERTY_MEMBERSHEADER m = (PKSPROPERTY_MEMBERSHEADER)(d + 1);
            PKSPROPERTY_STEPPING_LONG step = (PKSPROPERTY_STEPPING_LONG)(m + 1);
            RtlZeroMemory(m, full - sizeof(*d));
            m->MembersFlags = KSPROPERTY_MEMBER_STEPPEDRANGES;
            m->MembersSize = sizeof(*step); m->MembersCount = members;
            if (kind == RDCUAU_FE_VOLUME) m->Flags = KSPROPERTY_MEMBER_FLAG_BASICSUPPORT_MULTICHANNEL;
            for (ULONG c = 0; c < members; c++) {
                UAC_VOL_RANGE range; LONG value = 0;
                if (kind == RDCUAU_FE_VOLUME) {
                    NTSTATUS status = RdcuAuWgMixer(wg, capture, control, c, 0, &value, &range);
                    if (!NT_SUCCESS(status)) return status;
                    step[c].SteppingDelta = (ULONG)range.KsStep;
                    step[c].Bounds.SignedMinimum = range.KsMin;
                    step[c].Bounds.SignedMaximum = range.KsMax;
                } else {
                    step[c].SteppingDelta = 1;
                    step[c].Bounds.SignedMinimum = kind == RDCUAU_FE_MUX ? 1 : 0;
                    step[c].Bounds.SignedMaximum = kind == RDCUAU_FE_MUX ? (LONG)wg->Mixer.Sources : 1;
                }
            }
            r->ValueSize = full; return STATUS_SUCCESS;
        }
        LONG channel = -1;
        if (kind != RDCUAU_FE_MUX) {
            if (!r->Instance || r->InstanceSize < sizeof(LONG)) return STATUS_INVALID_PARAMETER;
            channel = *(PLONG)r->Instance;
            if (channel < -1 || (channel >= 0 && (ULONG)channel >= channels)) return STATUS_INVALID_PARAMETER;
        }
        if (!r->ValueSize) { r->ValueSize = sizeof(LONG); return STATUS_BUFFER_OVERFLOW; }
        if (!r->Value || r->ValueSize < sizeof(LONG)) return STATUS_BUFFER_TOO_SMALL;
        if (!(r->Verb & (KSPROPERTY_TYPE_GET | KSPROPERTY_TYPE_SET))) return STATUS_INVALID_DEVICE_REQUEST;
        LONG value = (r->Verb & KSPROPERTY_TYPE_SET) ? *(PLONG)r->Value : 0;
        NTSTATUS status = RdcuAuWgMixer(wg, capture, control, channel,
                                       (r->Verb & KSPROPERTY_TYPE_SET) != 0, &value, NULL);
        if (NT_SUCCESS(status)) { *(PLONG)r->Value = value; r->ValueSize = sizeof(LONG); }
        return status;
    }
    ~Topology() { wave->Release(); }
    STDMETHODIMP QueryInterface(REFIID id, PVOID *out) {
        *out = NULL;
        if (!IsEqualGUID(id, IID_IUnknown) && !IsEqualGUID(id, IID_IMiniport) &&
            !IsEqualGUID(id, IID_IMiniportTopology)) return STATUS_INVALID_PARAMETER;
        *out = (PMINIPORTTOPOLOGY)this; AddRef(); return STATUS_SUCCESS;
    }
    STDMETHODIMP_(ULONG) AddRef() { return InterlockedIncrement(&refs); }
    STDMETHODIMP_(ULONG) Release() {
        RemoveHold(wave->fdo);   /* PortCls's remove on 98 SE and ME */
        LONG n = InterlockedDecrement(&refs);
        if (!n) { this->~Topology(); ExFreePool(this); }
        return n;
    }
    STDMETHODIMP GetDescription(PPCFILTER_DESCRIPTOR *out) { *out = &filter; return STATUS_SUCCESS; }
    STDMETHODIMP DataRangeIntersection(ULONG pin, PKSDATARANGE range, PKSDATARANGE match,
                                       ULONG size, PVOID result, PULONG needed) {
        UNREFERENCED_PARAMETER(pin); UNREFERENCED_PARAMETER(range); UNREFERENCED_PARAMETER(match);
        UNREFERENCED_PARAMETER(size); UNREFERENCED_PARAMETER(result);
        if (needed) *needed = 0;
        return STATUS_NOT_IMPLEMENTED;
    }
    STDMETHODIMP Init(PUNKNOWN adapter, PRESOURCELIST resources, PPORTTOPOLOGY port) {
        UNREFERENCED_PARAMETER(adapter); UNREFERENCED_PARAMETER(resources);
        UNREFERENCED_PARAMETER(port); return STATUS_SUCCESS;
    }
};

static NTSTATUS MixerHandler(PPCPROPERTY_REQUEST r)
{
    if (!r || !r->MajorTarget || !r->PropertyItem) return STATUS_INVALID_PARAMETER;
    return ((Topology *)(PMINIPORTTOPOLOGY)r->MajorTarget)->Mixer(r);
}

/* ---- the stream's body ---- */
Stream::Stream(Wave *o, BOOLEAN c, LONG *g, const RDCUAU_FE_PCM *p)
    : refs(1), owner(o), capture(c), gate(g), group(NULL), state(KSSTATE_STOP), pcm(*p), published(FALSE)
{
    RtlZeroMemory(&defer, sizeof(defer)); RtlZeroMemory(&ring, sizeof(ring));
    KeInitializeSpinLock(&ring.Lock);
    owner->AddRef();
}
NTSTATUS Stream::Prepare(PDEVICE_OBJECT fdo, ULONG queueMs)
{
    NTSTATUS status = DeferInit(&defer, fdo, Destroy, this);
    if (!NT_SUCCESS(status)) return status;
    ULONG size = RdcuAuFeRingSize(pcm.BytesPerSecond, pcm.BlockAlign, queueMs);
    if (!size) return STATUS_INVALID_PARAMETER;
    ring.Buffer = (UCHAR *)ExAllocatePoolWithTag(NonPagedPool, size, AU_TAG_RING);
    if (!ring.Buffer) return STATUS_INSUFFICIENT_RESOURCES;
    RtlZeroMemory(ring.Buffer, size);
    RdcuAuFeRingInit(&ring.Ring, size, pcm.BlockAlign, pcm.Rate);
    ring.Notify = Notify; ring.NotifyContext = this;
    return PcNewServiceGroup(&group, NULL);
}
/* Given to the callbacks once the stream is whole; from then its destroy
   is a queued one (Release). */
void Stream::Publish()
{
    published = TRUE;
    FilesNote(owner->fdo, 0, 1, 0);
    RdcuAuWgPublish(&owner->device->wg, capture, &ring);
}
void Stream::Notify(PVOID context)
{
    Stream *s = (Stream *)context;
#ifdef RDCUAU_START_TRACE
    KIRQL irql;
    KeAcquireSpinLock(&s->ring.Lock, &irql);
    s->ring.Trace.Notifies++;
    KeReleaseSpinLock(&s->ring.Lock, irql);
#endif
    s->owner->Notify(s->group);
}
STDMETHODIMP_(ULONG) Stream::Release()
{
    LONG n = InterlockedDecrement(&refs);
    if (!n) {
        if (published) {
            /* the gate stays held until the destroy has run, marked
               closing so the next open can wait for it (uacstream.h) */
            InterlockedExchange(gate, GateClosing);
            DeferQueue(&defer);
        } else {
            /* Create's own failure paths: nothing was given out */
            PDEVICE_OBJECT held = defer.Device;
#ifdef _WIN64
            if (defer.Item) IoFreeWorkItem(defer.Item);
#endif
            this->~Stream(); ExFreePool(this);
            if (held) ObDereferenceObject(held);
        }
    }
    return n;
}
VOID Stream::Destroy(PVOID p)
{
    Stream *s = (Stream *)p;
    s->~Stream(); ExFreePool(s);    /* the routine frees its item and drops the reference */
}
Stream::~Stream()
{
    PDEVICE_OBJECT fdo = owner->fdo;
    BOOLEAN counted = published;
    if (published) {
        /* stopped, then the ring taken away from the callbacks, so none
           touches it once it is freed, the detach's included */
        RdcuAuWgHalt(&owner->device->wg, capture);
        RdcuAuWgPublish(&owner->device->wg, capture, NULL);
    }
    if (group) group->Release();
    if (ring.Buffer) ExFreePool(ring.Buffer);
    InterlockedExchange(gate, GateFree);
    if (counted) FilesNote(fdo, 0, -1, 0);
    owner->Release();
}
STDMETHODIMP Stream::SetState(KSSTATE next)
{
    if (next == KSSTATE_RUN) {
        NTSTATUS status = RdcuAuWgRun(&owner->device->wg, capture, &pcm);
        if (NT_SUCCESS(status)) state = next;
        return status;
    }
    if (next != KSSTATE_STOP && next != KSSTATE_ACQUIRE && next != KSSTATE_PAUSE)
        return STATUS_INVALID_PARAMETER;
    /* the fetch cursor stays: it is the position, and a position moving
       back reads to PortCls as a wrap; the bytes of the transfers ended
       are dropped, never sent again (uacstream.h) */
    if (state == KSSTATE_RUN) RdcuAuWgHalt(&owner->device->wg, capture);
    state = next;
    if (next == KSSTATE_STOP) {
        KIRQL irql;
        KeAcquireSpinLock(&ring.Lock, &irql);
        RdcuAuFeRingStop(&ring.Ring, ring.Buffer);
#ifdef RDCUAU_START_TRACE
        ring.Trace.PosBytesAt = ring.Trace.Bytes;
#endif
        KeReleaseSpinLock(&ring.Lock, irql);
    }
    return STATUS_SUCCESS;
}

/* uacstream.h's wait for the previous stream's queued destroy: at PASSIVE,
   while the gate reads closing, at most 2 s. */
static void WaitClosing(LONG *gate)
{
    ULONGLONG start = KeQueryInterruptTime();
    while (InterlockedCompareExchange(gate, Stream::GateClosing, Stream::GateClosing) == Stream::GateClosing) {
        if ((ULONG)((KeQueryInterruptTime() - start) >> 4) / 625 >= 2000) break;
        LARGE_INTEGER t; t.QuadPart = -100000;     /* 10 ms */
        KeDelayExecutionThread(KernelMode, FALSE, &t);
    }
}

STDMETHODIMP Wave::NewStream(PMINIPORTWAVECYCLICSTREAM *stream, PUNKNOWN outer, POOL_TYPE pool,
                             ULONG pin, BOOLEAN capture, PKSDATAFORMAT format,
                             PDMACHANNEL *dma, PSERVICEGROUP *service)
{
    UNREFERENCED_PARAMETER(pool);
    RDCUAU_FE_PCM p;
    *stream = NULL; *dma = NULL; *service = NULL;
    RdcuClStartTrace("wave new stream pin capture aggregated bytes", pin, capture,
                     outer != NULL, format ? format->FormatSize : 0);
    if (outer || !graph || KeGetCurrentIrql() != PASSIVE_LEVEL) return STATUS_INVALID_PARAMETER;
    if (capture ? (LONG)pin != graph->CapturePin : (LONG)pin != graph->RenderPin)
        return STATUS_INVALID_PARAMETER;
    const RDCUAU_FE_DIR *d = RdcuAuWgFormats(&device->wg, capture);
    if (!d->Count || !ReadFormat(format, &p) || RdcuAuFeLookup(d, &p) < 0) return STATUS_INVALID_PARAMETER;
    LONG *gate = &active[capture ? 1 : 0];
    WaitClosing(gate);
    if (InterlockedCompareExchange(gate, Stream::GateOpen, Stream::GateFree) != Stream::GateFree)
        return STATUS_DEVICE_BUSY;
    PVOID memory = ExAllocatePoolWithTag(NonPagedPool, sizeof(Stream), AU_TAG_STRM);
    if (!memory) { InterlockedExchange(gate, Stream::GateFree); return STATUS_INSUFFICIENT_RESOURCES; }
    Stream *s = new(memory) Stream(this, capture, gate, &p);
    NTSTATUS status = s->Prepare(fdo, RdcuAuWgQueueMs(&device->wg));
    if (!NT_SUCCESS(status)) { s->Release(); return status; }
    s->Publish();
    *stream = (PMINIPORTWAVECYCLICSTREAM)s;     /* the construction's reference */
    s->AddRef(); *dma = (PDMACHANNEL)s;
    s->Group()->AddRef(); *service = s->Group();
    return STATUS_SUCCESS;
}

/* ---- PnP ---- */
typedef struct EXT {
    PDEVICE_OBJECT Pdo, Lower; Device *Adapter; Wave *Miniport; LONG Surprised;
} EXT;
static EXT *Extension(PDEVICE_OBJECT fdo)
{
    return (EXT *)((PUCHAR)fdo->DeviceExtension + PORT_CLASS_DEVICE_EXTENSION_SIZE);
}
static PDRIVER_DISPATCH PortPnp;
static PDRIVER_DISPATCH PortFile[IRP_MJ_MAXIMUM_FUNCTION + 1];

/* The class table's settings from the device's driver key (record 0043,
   section 12.8), each its default where none is stored: REG_DWORD, or the
   REG_BINARY of 4 bytes a Windows 9x installation file writes. */
static void ReadSettings(PDEVICE_OBJECT pdo, ULONG *values)
{
    HANDLE key = NULL;
    BOOLEAN open = NT_SUCCESS(IoOpenDeviceRegistryKey(pdo, PLUGPLAY_REGKEY_DRIVER, KEY_READ, &key));
    for (ULONG i = 0; i < RDCUAU_FN_SETTINGS; i++) {
        const char *name = RdcuAuFnClass.Settings[i].Name;
        WCHAR w[40]; UNICODE_STRING us; ULONG n, got = 0;
        ULONG buf[(sizeof(KEY_VALUE_PARTIAL_INFORMATION) + 2 * sizeof(ULONG) - 1) / sizeof(ULONG)];
        PKEY_VALUE_PARTIAL_INFORMATION kv = (PKEY_VALUE_PARTIAL_INFORMATION)buf;
        values[i] = RdcuAuFnClass.Settings[i].Default;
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

#ifdef RDCUAU_START_TRACE
static NTSTATUS AuStartStatus(const char *stage, NTSTATUS status)
{
    RdcuClStartTrace(stage, status, 0, 0, 0);
    return status;
}
#else
#define AuStartStatus(stage, status) (status)
#endif

#include "rdcuaups.h"

/* PortCls's start routine: PASSIVE_LEVEL, on the thread that delivers the
   start request, where the WDM host's threads are made (rdcuclwh.h). */
static NTSTATUS Start(PDEVICE_OBJECT fdo, PIRP irp, PRESOURCELIST resources)
{
    EXT *ext = Extension(fdo);
    ULONG values[RDCUAU_FN_SETTINGS];
    RdcuClStartTrace("start callback resources present", resources != NULL, 0, 0, 0);
    if (ext->Adapter) return AuStartStatus("start already active", STATUS_INVALID_DEVICE_STATE);
    PVOID memory = ExAllocatePoolWithTag(NonPagedPool, sizeof(Device), AU_TAG_DEV);
    if (!memory) return AuStartStatus("adapter allocation", STATUS_INSUFFICIENT_RESOURCES);
    Device *d = new(memory) Device(fdo);
    ReadSettings(ext->Pdo, values);
    NTSTATUS s = AuStartStatus("audio prepare", d->Prepare(ext->Lower, values));
    if (!NT_SUCCESS(s)) { d->Shutdown(); d->Release(); return s; }
    Wave *w = NULL;
    if (RdcuAuWgFormats(&d->wg, FALSE)->Count || RdcuAuWgFormats(&d->wg, TRUE)->Count) {
        memory = ExAllocatePoolWithTag(NonPagedPool, sizeof(Wave), AU_TAG_WAVE);
        if (!memory) {
            d->Shutdown(); d->Release();
            return AuStartStatus("wave allocation", STATUS_INSUFFICIENT_RESOURCES);
        }
        w = new(memory) Wave(d);
        s = AuStartStatus("wave prepare", w->Prepare());
        Topology *t = NULL;
        PPORT wave = NULL, topo = NULL;
        if (NT_SUCCESS(s)) {
            memory = ExAllocatePoolWithTag(NonPagedPool, sizeof(Topology), AU_TAG_TOPO);
            if (memory) t = new(memory) Topology(w);
            else s = AuStartStatus("topology allocation", STATUS_INSUFFICIENT_RESOURCES);
        }
        const RDCUAU_FE_GRAPH *g = w->Graph();
        if (NT_SUCCESS(s)) s = AuStartStatus("wave PcNewPort", PcNewPort(&wave, CLSID_PortWaveCyclic));
        if (NT_SUCCESS(s)) s = AuStartStatus("wave port Init", wave->Init(fdo, irp, (PMINIPORTWAVECYCLIC)w, NULL, resources));
        if (NT_SUCCESS(s)) s = AuStartStatus("topology PcNewPort", PcNewPort(&topo, CLSID_PortTopology));
        if (NT_SUCCESS(s)) s = AuStartStatus("topology port Init", topo->Init(fdo, irp, (PMINIPORTTOPOLOGY)t, NULL, resources));
        /* Publish only after both Init calls, with Topology first for SysAudio. */
        if (NT_SUCCESS(s)) s = AuPublishPorts(fdo, topo, wave, g);
        if (t) t->Release();
        if (wave) wave->Release();
        if (topo) topo->Release();
    }
    for (ULONG midi = 0; midi < d->wg.MidiCount && NT_SUCCESS(s); midi++)
        s = AuStartStatus("MIDI port registration", RdcuMdWdRegister(fdo, ext->Pdo, irp, resources,
            (PUNKNOWN)(IAdapterPowerManagement *)d, &d->wg.Midi[midi], midi));
    if (NT_SUCCESS(s))
        s = AuStartStatus("PcRegisterAdapterPowerManagement",
            PcRegisterAdapterPowerManagement((PUNKNOWN)(IAdapterPowerManagement *)d, fdo));
    if (NT_SUCCESS(s)) {
        ext->Adapter = d; ext->Miniport = w;    /* the construction's references */
    } else {
        d->Shutdown(); if (w) w->Release(); d->Release();
    }
    return AuStartStatus("start callback result", s);
}

static NTSTATUS Add(PDRIVER_OBJECT driver, PDEVICE_OBJECT pdo)
{
    /* the remove hold's entry first, so a device is never added without it */
    AU_FILES *files = (AU_FILES *)ExAllocatePoolWithTag(NonPagedPool, sizeof(AU_FILES), AU_TAG_FILE);
    if (!files) return AuStartStatus("AddDevice allocation", STATUS_INSUFFICIENT_RESOURCES);
    RtlZeroMemory(files, sizeof(*files));
    NTSTATUS status = PcAddAdapterDevice(driver, pdo, Start, 2 + RDCUAU_FN_MIDI_MAX * RDCUMD_MAX_PORTS, PORT_CLASS_DEVICE_EXTENSION_SIZE + sizeof(EXT));
    RdcuClStartTrace("PcAddAdapterDevice", status, 0, 0, 0);
    if (!NT_SUCCESS(status)) { ExFreePool(files); return status; }
    /* no XP-only IoGetLowerDeviceObject: AddDevice runs before PnP starts the stack */
    PDEVICE_OBJECT lower = pdo, fdo = pdo->AttachedDevice;
    while (fdo && fdo->DriverObject != driver) { lower = fdo; fdo = fdo->AttachedDevice; }
    if (!fdo) { ExFreePool(files); return AuStartStatus("AddDevice FDO lookup", STATUS_NO_SUCH_DEVICE); }
    EXT *ext = Extension(fdo);
    ext->Pdo = pdo; ext->Lower = lower; ext->Adapter = NULL; ext->Miniport = NULL; ext->Surprised = 0;
    files->Fdo = fdo;
    KIRQL old;
    KeAcquireSpinLock(&FilesLock, &old);
    InsertTailList(&FilesList, &files->Link);
    KeReleaseSpinLock(&FilesLock, old);
    return AuStartStatus("AddDevice result", STATUS_SUCCESS);
}

/* A query to stop is refused (no resources to rebalance, no restart path);
   a stop, a surprise removal and a removal shut the device down first and
   are then passed to PortCls, as uacwdm.cpp passes them. No extension
   access after PortCls has the removal. */
static NTSTATUS Pnp(PDEVICE_OBJECT fdo, PIRP irp)
{
    UCHAR minor = IoGetCurrentIrpStackLocation(irp)->MinorFunction;
    EXT *ext = Extension(fdo);
    if (minor == IRP_MN_QUERY_STOP_DEVICE) {
        irp->IoStatus.Status = STATUS_UNSUCCESSFUL;
        IoCompleteRequest(irp, IO_NO_INCREMENT);
        return STATUS_UNSUCCESSFUL;
    }
    BOOLEAN midiRemoval = ext->Adapter ? RdcuAuWgMidiRemoval(&ext->Adapter->wg) : FALSE;
    if (minor == IRP_MN_STOP_DEVICE || minor == IRP_MN_SURPRISE_REMOVAL || minor == IRP_MN_REMOVE_DEVICE) {
        if (minor == IRP_MN_SURPRISE_REMOVAL) ext->Surprised = 1;
        if (ext->Adapter) ext->Adapter->Shutdown();
        if (minor == IRP_MN_REMOVE_DEVICE) {
            if (ext->Miniport) { ext->Miniport->Release(); ext->Miniport = NULL; }
            if (ext->Adapter) { ext->Adapter->Release(); ext->Adapter = NULL; }
        }
    }
    if (minor == IRP_MN_SURPRISE_REMOVAL && midiRemoval) {
        irp->IoStatus.Status = STATUS_SUCCESS;
        IoSkipCurrentIrpStackLocation(irp);
        return IoCallDriver(ext->Lower, irp);
    }
    BOOLEAN remove = (BOOLEAN)(minor == IRP_MN_REMOVE_DEVICE);
    BOOLEAN old = (BOOLEAN)(RdcuPlatIsVmm() != 0), surprised = (BOOLEAN)(ext->Surprised != 0);
    /* 98 SE and ME: the remove with no surprise removal before it marks
       this thread for the hold; a device PortCls left powered down is
       asked back to D0 first */
    if (remove && old && !surprised) FilesRemover(fdo, (PVOID)PsGetCurrentThread(), FALSE);
    if (remove && RdcuAuFeRemoveWake(old, surprised, FilesDown(fdo))) PcRequestNewPowerState(fdo, PowerDeviceD0);
#ifdef RDCUAU_START_TRACE
    if (minor == IRP_MN_START_DEVICE) RdcuClStartTrace("start dispatch entered", 0, 0, 0, 0);
#endif
    NTSTATUS status = PortPnp(fdo, irp);
#ifdef RDCUAU_START_TRACE
    if (minor == IRP_MN_START_DEVICE) RdcuClStartTrace("start dispatch returned", status, 0, 0, 0);
#endif
    if (remove) FilesRemover(fdo, NULL, TRUE);
    return status;
}

/* Every create and close through PortCls's dispatch, counted for the
   remove hold from entry to return, its end stamped (the major read
   before the call: the request may be completed when it returns). */
static NTSTATUS FileDispatch(PDEVICE_OBJECT fdo, PIRP irp)
{
    UCHAR major = IoGetCurrentIrpStackLocation(irp)->MajorFunction;
    FilesNote(fdo, 0, 0, 1);
    NTSTATUS s = PortFile[major](fdo, irp);
    LONG opens = major == IRP_MJ_CREATE ? (NT_SUCCESS(s) && s != STATUS_PENDING ? 1 : 0) : -1;
    FilesNote(fdo, opens, 0, -1);
    return s;
}

extern "C" NTSTATUS DriverEntry(PDRIVER_OBJECT driver, PUNICODE_STRING path)
{
#ifndef _WIN64
    DerefTarget = (PVOID)ObfDereferenceObject;
#endif
    RdcuClStartTrace("DriverEntry entered", 0, 0, 0, 0);
    /* which kernel this is, read as facts first thing (design record 0021): the WDM version says nothing of it */
    RdcuPlatInit(path != NULL ? (const unsigned short *)path->Buffer : NULL, path != NULL ? (unsigned int)path->Length : 0);
    KeInitializeSpinLock(&FilesLock);
    InitializeListHead(&FilesList);
    /* The first bind needs the adapter's image hold before it sends any URB. */
    RdcuClAwImage(driver);
    NTSTATUS status = AuStartStatus("PcInitializeAdapterDriver",
        PcInitializeAdapterDriver(driver, path, Add));
    if (NT_SUCCESS(status)) {
        PortPnp = driver->MajorFunction[IRP_MJ_PNP];
        driver->MajorFunction[IRP_MJ_PNP] = Pnp;
        PortFile[IRP_MJ_CREATE] = driver->MajorFunction[IRP_MJ_CREATE];
        driver->MajorFunction[IRP_MJ_CREATE] = FileDispatch;
        PortFile[IRP_MJ_CLOSE] = driver->MajorFunction[IRP_MJ_CLOSE];
        driver->MajorFunction[IRP_MJ_CLOSE] = FileDispatch;
    }
    return status;
}
