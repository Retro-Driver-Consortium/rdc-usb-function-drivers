/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 *
 * Run the start callback's publication code against fake PortCls ports.
 */
#include <stdio.h>
#include <string.h>
#include <wchar.h>

typedef long NTSTATUS;
typedef unsigned long ULONG;
typedef int *PDEVICE_OBJECT;
typedef void *PVOID;
struct GUID {
    unsigned long Data1;
    unsigned short Data2, Data3;
    unsigned char Data4[8];
};
struct IUnknown {
    virtual unsigned long Release() = 0;
};
typedef IUnknown *PUNKNOWN;
#define STDMETHOD_(type, name) virtual type name
#define PURE = 0
#define NT_SUCCESS(s) ((s) >= 0)
#define AuStartStatus(stage, status) ((void)(stage), (status))

struct RDCUAU_FE_GRAPH {
    long RenderBridge, TopoRenderIn, TopoCaptureOut, CaptureBridge;
};
struct Port : public IUnknown {
    NTSTATUS QueryInterface(const GUID &id, PVOID *object);
    unsigned long Release();
};
typedef Port *PPORT;

static NTSTATUS PcRegisterSubdevice(PDEVICE_OBJECT fdo, const wchar_t *name, PPORT port);
static NTSTATUS PcRegisterPhysicalConnection(PDEVICE_OBJECT fdo, PPORT from,
                                             unsigned long fromPin, PPORT to, unsigned long toPin);
#include "rdcuaups.h"

static Port topology, wave;
static int device, failed, checks;
static char calls[16];
static unsigned int count;
enum {
    UndoTopology = 1, UndoWave = 2, UndoConnection = 4,
    UndoBoth = UndoTopology | UndoWave, UndoAll = UndoBoth | UndoConnection
};
static int failAt, supportsUndo, undoFails, badArgument;

static void Call(char code)
{
    if (count + 1 >= sizeof(calls)) {
        badArgument = 1;
        return;
    }
    calls[count++] = code;
    calls[count] = 0;
}

/* Uppercase rollback calls are Topology's, lowercase calls are Wave's. */
struct Undo : public AuUnregisterSubdevice {
    Port *Owner;
    Undo(Port *owner) : Owner(owner) {}
    NTSTATUS UnregisterSubdevice(PDEVICE_OBJECT fdo, PUNKNOWN port)
    {
        if (fdo != &device || port != Owner) badArgument = 1;
        Call(Owner == &topology ? 'U' : 'u');
        return (undoFails & UndoBoth) ? -90 : 0;
    }
    unsigned long Release()
    {
        Call(Owner == &topology ? 'D' : 'd');
        return 0;
    }
};
static Undo undoTopology(&topology), undoWave(&wave);

struct UndoRender : public AuUnregisterPhysicalConnection {
    NTSTATUS UnregisterPhysicalConnection(PDEVICE_OBJECT fdo, PUNKNOWN from,
                                          ULONG fromPin, PUNKNOWN to, ULONG toPin)
    {
        if (fdo != &device || from != &wave || fromPin != 3 ||
            to != &topology || toPin != 5) badArgument = 1;
        Call('F');
        return (undoFails & UndoConnection) ? -92 : 0;
    }
    unsigned long Release()
    {
        Call('X');
        return 0;
    }
};
static UndoRender undoRender;

NTSTATUS Port::QueryInterface(const GUID &id, PVOID *object)
{
    /* WDK 7.1 inc/ddk/portcls.h, DEFINE_GUID for both unregister interfaces,
       written in canonical GUID form so the fixture is independent of the
       production initializer and of the host compiler's struct layout. */
    char actual[37];
    sprintf(actual, "%08lx-%04x-%04x-%02x%02x-%02x%02x%02x%02x%02x%02x",
            id.Data1, (unsigned int)id.Data2, (unsigned int)id.Data3,
            (unsigned int)id.Data4[0], (unsigned int)id.Data4[1],
            (unsigned int)id.Data4[2], (unsigned int)id.Data4[3],
            (unsigned int)id.Data4[4], (unsigned int)id.Data4[5],
            (unsigned int)id.Data4[6], (unsigned int)id.Data4[7]);
    if (strcmp(actual, "6c38e231-2a0d-428d-81f8-07cc428bb9a4") == 0) {
        if (this != &wave) badArgument = 1;
        Call('P');
        *object = (supportsUndo & UndoConnection) ? &undoRender : NULL;
        return *object ? 0 : -91;
    }
    int isTopology = this == &topology;
    int supported = supportsUndo & (isTopology ? UndoTopology : UndoWave);
    Call(isTopology ? 'Q' : 'q');
    if (strcmp(actual, "16738177-e199-41f9-9a87-abb2a5432f21") != 0) {
        badArgument = 1;
        supported = 0;
    }
    *object = supported ? (isTopology ? &undoTopology : &undoWave) : NULL;
    return supported ? 0 : -91;
}

unsigned long Port::Release()
{
    /* The caller still owns the local port references. */
    badArgument = 1;
    return 0;
}

static NTSTATUS RecordRegistration(char code)
{
    Call(code);
    return count == (unsigned int)failAt ? -(NTSTATUS)failAt : 0;
}

static NTSTATUS PcRegisterSubdevice(PDEVICE_OBJECT fdo, const wchar_t *name, PPORT port)
{
    if (fdo == &device && port == &topology && wcscmp(name, L"Topology") == 0)
        return RecordRegistration('T');
    if (fdo == &device && port == &wave && wcscmp(name, L"Wave") == 0)
        return RecordRegistration('W');
    badArgument = 1;
    return -99;
}

static NTSTATUS PcRegisterPhysicalConnection(PDEVICE_OBJECT fdo, PPORT from,
                                             unsigned long fromPin, PPORT to, unsigned long toPin)
{
    if (fdo == &device && from == &wave && to == &topology && fromPin == 3 && toPin == 5)
        return RecordRegistration('R');
    if (fdo == &device && from == &topology && to == &wave && fromPin == 7 && toPin == 9)
        return RecordRegistration('C');
    badArgument = 1;
    return -99;
}

static void Check(const char *expected, int render, int capture, int failure,
                  int canUndo, int failUndo)
{
    RDCUAU_FE_GRAPH graph = { render, 5, 7, capture };
    count = 0;
    calls[0] = 0;
    badArgument = 0;
    failAt = failure;
    supportsUndo = canUndo;
    undoFails = failUndo;
    NTSTATUS s = AuPublishPorts(&device, &topology, &wave, &graph);
    ++checks;
    if (s != -failure || strcmp(calls, expected) != 0 || badArgument) {
        printf("FAIL expected %s and %d, got %s and %ld, bad argument %d\n",
               expected, -failure, calls, s, badArgument);
        ++failed;
    }
}

int main()
{
    Check("TWRC",       3,  9, 0, UndoBoth, 0);
    Check("TWR",        3, -1, 0, UndoBoth, 0);
    Check("TWC",       -1,  9, 0, UndoBoth, 0);
    Check("TW",        -1, -1, 0, UndoBoth, 0);
    Check("T",          3,  9, 1, UndoBoth, 0);
    Check("TWQUD",      3,  9, 2, UndoBoth, 0);
    Check("TWQUD",      3,  9, 2, UndoBoth, UndoBoth);
    Check("TWQ",        3,  9, 2, 0, 0);
    Check("TWRqudQUD",  3,  9, 3, UndoBoth, 0);
    Check("TWRCPqQFXudUD", 3, 9, 4, UndoAll, 0);
    Check("TWCqudQUD", -1,  9, 3, UndoBoth, 0);
    Check("TWRqQ",      3,  9, 3, 0, 0);
    Check("TWRCP",      3,  9, 4, 0, 0);
    Check("TWRqudQUD",  3,  9, 3, UndoBoth, UndoBoth);
    Check("TWRCPqQFXudUD", 3, 9, 4, UndoAll, UndoBoth);
    Check("TWRqQUD",    3,  9, 3, UndoTopology, 0);
    Check("TWRCPqQXd",  3,  9, 4, UndoConnection | UndoWave, 0);
    Check("TWRCPqQXD",  3,  9, 4, UndoConnection | UndoTopology, 0);
    Check("TWRCPqQX",   3,  9, 4, UndoConnection, 0);
    Check("TWRCP",      3,  9, 4, UndoBoth, 0);
    Check("TWRCPqQFXdD", 3, 9, 4, UndoAll, UndoConnection);
    printf("rdcuaups: %d checks, %d failures\n", checks, failed);
    return failed != 0;
}
