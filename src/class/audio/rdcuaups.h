/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 *
 * PortCls publication from rdcuauwd.cpp and the host test's fake ports.
 */
#ifndef RDCUAUPS_H
#define RDCUAUPS_H

/* The Windows 2000 DDK lacks these optional interfaces. Their IDs and
   method signatures are from the WDK 7.1's portcls.h. Query at runtime. */
static const GUID AuUnregisterSubdeviceId = {
    0x16738177L, 0xe199, 0x41f9, { 0x9a, 0x87, 0xab, 0xb2, 0xa5, 0x43, 0x2f, 0x21 }
};

struct AuUnregisterSubdevice : public IUnknown {
    STDMETHOD_(NTSTATUS, UnregisterSubdevice)(PDEVICE_OBJECT fdo, PUNKNOWN port) PURE;
};

static const GUID AuUnregisterPhysicalConnectionId = {
    0x6c38e231L, 0x2a0d, 0x428d, { 0x81, 0xf8, 0x07, 0xcc, 0x42, 0x8b, 0xb9, 0xa4 }
};

struct AuUnregisterPhysicalConnection : public IUnknown {
    STDMETHOD_(NTSTATUS, UnregisterPhysicalConnection)(PDEVICE_OBJECT fdo,
        PUNKNOWN from, ULONG fromPin, PUNKNOWN to, ULONG toPin) PURE;
};

static AuUnregisterSubdevice *AuQueryUnregisterSubdevice(PPORT port)
{
    PVOID object = NULL;
    if (!NT_SUCCESS(port->QueryInterface(AuUnregisterSubdeviceId, &object)))
        return NULL;
    return (AuUnregisterSubdevice *)object;
}

static void AuWithdrawPort(PDEVICE_OBJECT fdo, PPORT port, const char *stage)
{
    /* Older PortCls keeps the registration until device removal. */
    AuUnregisterSubdevice *unregisterPort = AuQueryUnregisterSubdevice(port);
    if (unregisterPort) {
        (void)AuStartStatus(stage, unregisterPort->UnregisterSubdevice(fdo, port));
        unregisterPort->Release();
    }
}

static void AuWithdrawRenderAndPorts(PDEVICE_OBJECT fdo, PPORT topo, PPORT wave,
                                     const RDCUAU_FE_GRAPH *g)
{
    PVOID object = NULL;
    if (!NT_SUCCESS(wave->QueryInterface(AuUnregisterPhysicalConnectionId, &object)))
        return;

    AuUnregisterPhysicalConnection *connection = (AuUnregisterPhysicalConnection *)object;
    AuUnregisterSubdevice *unregisterWave = AuQueryUnregisterSubdevice(wave);
    AuUnregisterSubdevice *unregisterTopo = AuQueryUnregisterSubdevice(topo);

    /* Leave the registrations to PortCls unless we can withdraw both ends. */
    bool renderWithdrawn = false;
    if (unregisterWave && unregisterTopo) {
        NTSTATUS s = AuStartStatus("render UnregisterPhysicalConnection",
            connection->UnregisterPhysicalConnection(fdo, wave, g->RenderBridge, topo, g->TopoRenderIn));
        renderWithdrawn = NT_SUCCESS(s);
    }
    connection->Release();
    if (unregisterWave) {
        if (renderWithdrawn)
            (void)AuStartStatus("wave UnregisterSubdevice", unregisterWave->UnregisterSubdevice(fdo, wave));
        unregisterWave->Release();
    }
    if (unregisterTopo) {
        if (renderWithdrawn)
            (void)AuStartStatus("topology UnregisterSubdevice", unregisterTopo->UnregisterSubdevice(fdo, topo));
        unregisterTopo->Release();
    }
}

static NTSTATUS AuPublishPorts(PDEVICE_OBJECT fdo, PPORT topo, PPORT wave,
                               const RDCUAU_FE_GRAPH *g)
{
    /* SysAudio can discover Wave as soon as PortCls publishes it. */
    NTSTATUS s = AuStartStatus("topology PcRegisterSubdevice", PcRegisterSubdevice(fdo, L"Topology", topo));
    if (!NT_SUCCESS(s)) return s;

    s = AuStartStatus("wave PcRegisterSubdevice", PcRegisterSubdevice(fdo, L"Wave", wave));
    if (!NT_SUCCESS(s)) {
        AuWithdrawPort(fdo, topo, "topology UnregisterSubdevice");
        return s;
    }

    if (g->RenderBridge >= 0)
        s = AuStartStatus("render PcRegisterPhysicalConnection",
            PcRegisterPhysicalConnection(fdo, wave, g->RenderBridge, topo, g->TopoRenderIn));
    if (NT_SUCCESS(s) && g->CaptureBridge >= 0) {
        s = AuStartStatus("capture PcRegisterPhysicalConnection",
            PcRegisterPhysicalConnection(fdo, topo, g->TopoCaptureOut, wave, g->CaptureBridge));
        if (!NT_SUCCESS(s) && g->RenderBridge >= 0) {
            AuWithdrawRenderAndPorts(fdo, topo, wave, g);
            return s;
        }
    }
    if (!NT_SUCCESS(s)) {
        AuWithdrawPort(fdo, wave, "wave UnregisterSubdevice");
        AuWithdrawPort(fdo, topo, "topology UnregisterSubdevice");
    }
    return s;
}
#endif
