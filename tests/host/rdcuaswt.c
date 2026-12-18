/*
 * rdcuaswt.c - the host test of the UAS WDM front end (design record 0037,
 * section 11; question 705): src/basic/uas/rdcuasfd.c and rdcuaspd.c over
 * a small kernel of the test's own (tests/host/uaswdm), with a WDM host, a
 * UAS engine, a platform helper and a driver below of the test's in place
 * of rdcuclwh.c, rdcuasxp.c and rdcuplat.c; linked with the real field map
 * (rdcuasfm.c), SRB part (rdcumsfs.c), ids (rdcuaswp.c), the UAS core's
 * pure part (rdcuasiu.c, for its direction table) and rdcuclut.c.
 *
 * Read here: DriverEntry's table; AddDevice and its failures; the start
 * passed down first, the engine bound by the match, the thread made, the
 * units made on NT and not under VMM, and the start's failures leaving no
 * host and no thread; the bus relations; a unit's ids, text, capabilities,
 * target relation, start, stop, surprise removal and removal; each SRB
 * function; the data's address with and without an MDL, outside it, and a
 * failed mapping; both status maps; a KEPT answer left pending and its
 * memory and devices kept; an abort found held, found in the engine and not
 * found; the thread's calls and their order; the engine's hold of a unit
 * given LOCK_QUEUE and UNLOCK_QUEUE, its bypass and the request accepted
 * before the lock (record 0046, section 2); the device controls; the stop, a
 * restart with another set of units (a unit withdrawn after a failed
 * discovery among them), the thread joined on its end event and then, where
 * WDM 1.10 is answered, on its object and on its handle, and where it is not
 * (98, 98 SE, ME) by a pause of 10 ms with no wait on either (question
 * 1003);
 * a drive's settings read from the device's own key and given to the WDM
 * host (record 0046, section 4); the serial read on the host's executor
 * and kept by each unit as of its making (section 5); pass-through and
 * SMART, buffered and direct, their answers, a kept one, and the unit
 * devices' names (section 6);
 * power, the engine suspended on the thread before a power-down goes below
 * and resumed after a power-up has completed below (record 0037, section
 * 15); the removal; no memory left but what a kept request keeps; under VMM
 * with the I/O Supervisor side of the test's (rdcuasfv.c, record 0047): the
 * side taken, the unit core's host made after the engine's instance is
 * admitted, the device published before that host starts with no lower
 * device, the transport given, the notices reaching the side with the
 * function device, the side's own devices' requests taken before any
 * extension is read, its children in the bus relations, the engine stopped
 * before the unit core's host, the units left before the side's Gone, a
 * unit core host that does not start unpublished and deleted, and no side
 * taken leaving the units in the log. Not
 * read: a second processor, the real host and engine (their own suites),
 * the stacks' own answers.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <setjmp.h>
#include <wdm.h>
#include <srb.h>
#include <ntddstor.h>
#include "rdcumsip.h"
#include <ntddscsi.h>
#include "rdcuasfe.h"
#include "rdcumsis.h"
#include "rdcuclut.h"
#include "rdcuplat.h"

NTSTATUS DriverEntry(PDRIVER_OBJECT Driver, PUNICODE_STRING Path);

/* The kit's values, which rdcuaspd.c gives itself where a kit lacks them. */
#define FILE_DEVICE_SECURE_OPEN         0x00000100UL
#define IOCTL_ATA_PASS_THROUGH          0x0004D02CUL
#define IOCTL_ATA_PASS_THROUGH_DIRECT   0x0004D030UL

static int checks;
static int failures;

static void check(int ok, const char *what)
{
    checks++;
    if (!ok) {
        failures++;
        printf("FAIL: %s\n", what);
        /* An altered ownership rule must stop before later cases follow
           the invalid object it left behind. */
        exit(1);
    }
}

static char trail[4096];

static void Note(const char *what)
{
    if (strlen(trail) + strlen(what) + 2 < sizeof(trail)) {
        strcat(trail, what);
        strcat(trail, " ");
    }
}

/* ------------------------------------------------------------------ */
/* The small kernel                                                   */
/* ------------------------------------------------------------------ */

#define EVENT_KIND  0x45564E54
#define THREAD_KIND 0x54485244

static long allocated;
static int failAlloc;           /* the n-th allocation from now fails (1 the next) */
static int locksHeld;

static KIRQL curIrql;

PVOID ExAllocatePoolWithTag(int type, ULONG n, ULONG tag)
{
    (void)tag;
    check(type != PagedPool || curIrql == PASSIVE_LEVEL, "paged pool asked at passive alone");
    if (failAlloc != 0 && --failAlloc == 0) {
        return NULL;
    }
    allocated++;
    return malloc(n != 0 ? n : 1);
}

void ExFreePool(PVOID p)
{
    allocated--;
    free(p);
}

void KeInitializeSpinLock(KSPIN_LOCK *l)
{
    l->Held = 0;
}

/* The IRQL the code runs at: a spin lock raises it to DISPATCH_LEVEL and
   its release lowers it again (record 0046: the hold's and the
   pass-through's paths run at DISPATCH_LEVEL); a wait, a key's read and a
   thread's making ask for PASSIVE_LEVEL (curIrql, above). */
void KeAcquireSpinLock(KSPIN_LOCK *l, KIRQL *irql)
{
    check(l->Held == 0, "a spin lock not taken twice");
    l->Held = 1;
    locksHeld++;
    *irql = curIrql;
    curIrql = 2;    /* DISPATCH_LEVEL */
}

void KeReleaseSpinLock(KSPIN_LOCK *l, KIRQL irql)
{
    check(l->Held == 1, "a spin lock released once taken");
    l->Held = 0;
    locksHeld--;
    curIrql = irql;
}

void KeInitializeEvent(PKEVENT e, int type, BOOLEAN state)
{
    e->Kind = EVENT_KIND;
    e->Type = type;
    e->Signalled = state;
}

LONG KeSetEvent(PKEVENT e, LONG inc, BOOLEAN wait)
{
    (void)inc;
    (void)wait;
    e->Signalled = 1;
    return 0;
}

void KeClearEvent(PKEVENT e)
{
    e->Signalled = 0;
}

LONG InterlockedIncrement(LONG *p)
{
    return ++*p;
}

/* raceTo, when not 0: written into *p once, just before the next exchange
   compares, as another device's start raising the count between this
   one's read and its exchange would */
static LONG raceTo;
static int exchanges;

LONG InterlockedCompareExchange(LONG *p, LONG exchange, LONG comperand)
{
    LONG was;

    exchanges++;
    if (raceTo != 0) {
        *p = raceTo;
        raceTo = 0;
    }
    was = *p;
    if (was == comperand) {
        *p = exchange;
    }
    return was;
}

LONG InterlockedDecrement(LONG *p)
{
    return --*p;
}

/* Threads: one runs only when the test runs it, or when its end is waited
   for; a wait of its own on an event not signalled gives the processor
   back to the test. */
typedef struct {
    int Kind;
    PKSTART_ROUTINE Routine;
    PVOID Ctx;
    int Ended;
    int Refs;
    int HandleOpen;
} TTHREAD;

#define THREADS_MAX 64
static TTHREAD threads[THREADS_MAX];
/* A separate array lets the CRT set the alignment of each jump buffer. */
static jmp_buf threadJumps[THREADS_MAX];
static int threadCount;
static TTHREAD *inThread;
static int failThread;
static int failObRef;

static void RunThread(TTHREAD *t)
{
    TTHREAD *prev = inThread;

    if (t->Ended) {
        return;
    }
    inThread = t;
    if (setjmp(threadJumps[t - threads]) == 0) {
        t->Routine(t->Ctx);
    }
    inThread = prev;
}

static void RunThreads(void)
{
    int i;

    for (i = 0; i < threadCount; i++) {
        RunThread(&threads[i]);
    }
}

static void RunToEnd(TTHREAD *t)
{
    RunThread(t);
    check(t->Ended, "a thread waited for has ended");
}

/* The WDM version the kernel answers: 1.10 (2000 and later, NT under
   rdc-winwdm's host), or with wdm100 set 1.00 alone, as 98, 98 SE and ME
   answer (record 0031, section 14, item 1). Where 1.10 is not answered a
   wait on a thread's object or handle never ends (reading 13 of record
   0031's section 14, read on 98 SE), so such a wait is a failure here. */
static int wdm100;
static int platVmm;
static int objectWaits;         /* waits on a thread's object */
static int handleWaits;         /* waits on a thread's handle */
static int pauses;
static LONGLONG lastPause;
static int pauseAfterEnd;       /* the last pause came after the newest thread had ended */

BOOLEAN IoIsWdmVersionAvailable(UCHAR major, UCHAR minor)
{
    if (major != 1) {
        return (BOOLEAN)(major < 1);
    }
    return (BOOLEAN)(minor <= (wdm100 ? 0x00 : 0x10));
}

NTSTATUS KeDelayExecutionThread(int mode, BOOLEAN alertable, PLARGE_INTEGER interval)
{
    (void)mode;
    (void)alertable;
    check(locksHeld == 0, "no spin lock held over a pause");
    pauses++;
    lastPause = interval->QuadPart;
    pauseAfterEnd = threadCount > 0 && threads[threadCount - 1].Ended;
    Note("pause");
    return STATUS_SUCCESS;
}

/* The interrupt time (record 0037, section 17.6): it moves only as waits
   end by their timeouts. A thread's wait of one second, the front end's
   wait for work, yields to the test as a wait with no timeout does,
   unless the test has let seconds pass (secondsToRun), when it ends by its
   timeout and the time moves a second; any other timed wait on an event
   not signalled ends by its timeout at once, the time moved by it. */
static ULONGLONG fakeNow = (ULONGLONG)1000000000;
static int secondsToRun;
static int unsatisfiedWait;
static PKEVENT earlyWait;
static void (*rundownWaitHook)(PKEVENT event);
static int timedWaits;          /* waits that ended by a timeout other than a second's */

ULONGLONG KeQueryInterruptTime(void)
{
    return fakeNow;
}

NTSTATUS KeWaitForSingleObject(PVOID o, int reason, int mode, BOOLEAN alertable, PVOID timeout)
{
    PKEVENT e = (PKEVENT)o;
    LONGLONG rel = (timeout != NULL) ? ((PLARGE_INTEGER)timeout)->QuadPart : 0;

    (void)reason;
    (void)mode;
    (void)alertable;
    check(timeout == NULL || rel < 0, "a timeout relative");
    check(locksHeld == 0, "no spin lock held over a wait");
    check(curIrql == PASSIVE_LEVEL, "a wait at passive");
    if (((TTHREAD *)o)->Kind == THREAD_KIND) {
        check(((TTHREAD *)o)->Refs > 0, "a thread's end waited for on an object referenced");
        check(!platVmm && !wdm100, "thread-object waits require NT with WDM 1.10");
        objectWaits++;
        if (!platVmm && !wdm100) {
            RunToEnd((TTHREAD *)o);
        }
        return STATUS_SUCCESS;
    }
    check(e->Kind == EVENT_KIND, "a wait on an initialized event");
    if (timeout == NULL && e == earlyWait && !e->Signalled) {
        earlyWait = NULL;
        return STATUS_UNSUCCESSFUL;
    }
    if (rundownWaitHook != NULL) {
        rundownWaitHook(e);
    }
    if (!e->Signalled && inThread == NULL) {
        /* only a thread of the test's can signal it */
        RunThreads();
    }
    if (e->Signalled) {
        if (unsatisfiedWait) {
            unsatisfiedWait = 0;
            return (NTSTATUS)-1;
        }
        if (e->Type == SynchronizationEvent) {
            e->Signalled = 0;
        }
        return STATUS_SUCCESS;
    }
    if (timeout != NULL && (rel != -10000000 || (inThread != NULL && secondsToRun > 0))) {
        if (rel == -10000000) {
            secondsToRun--;
        } else {
            timedWaits++;
        }
        fakeNow += (ULONGLONG)(-rel);
        return STATUS_TIMEOUT;
    }
    if (inThread != NULL) {
        longjmp(threadJumps[inThread - threads], 1);
    }
    check(0, "a wait on an event nothing can signal");
    return STATUS_SUCCESS;
}

/* The adapter is replaced by the front-end suite. */
void RdcuClAwWaitSignal(void *object)
{
    while (KeWaitForSingleObject(object, Executive, KernelMode, FALSE, NULL) != STATUS_SUCCESS) {
        fakeNow += 10000;
    }
}

NTSTATUS PsCreateSystemThread(HANDLE *h, ULONG access, PVOID attr, HANDLE process, PVOID client,
                              PKSTART_ROUTINE routine, PVOID ctx)
{
    TTHREAD *t;

    (void)access;
    (void)attr;
    (void)process;
    (void)client;
    check(curIrql == PASSIVE_LEVEL, "a thread made at passive");
    check(threadCount < THREADS_MAX, "room for another thread of the test's");
    if (failThread || threadCount >= THREADS_MAX) {
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    t = &threads[threadCount++];
    memset(t, 0, sizeof(*t));
    t->Kind = THREAD_KIND;
    t->Routine = routine;
    t->Ctx = ctx;
    t->HandleOpen = 1;
    *h = t;
    Note("thread");
    return STATUS_SUCCESS;
}

NTSTATUS PsTerminateSystemThread(NTSTATUS s)
{
    (void)s;
    check(inThread != NULL, "a thread ends itself");
    if (inThread != NULL) {
        inThread->Ended = 1;
        longjmp(threadJumps[inThread - threads], 2);
    }
    return STATUS_SUCCESS;
}

NTSTATUS ObReferenceObjectByHandle(HANDLE h, ULONG access, PVOID type, int mode, PVOID *obj, PVOID info)
{
    (void)access;
    (void)type;
    (void)mode;
    (void)info;
    if (failObRef) {
        return STATUS_UNSUCCESSFUL;
    }
    ((TTHREAD *)h)->Refs++;
    *obj = h;
    return STATUS_SUCCESS;
}

NTSTATUS ZwWaitForSingleObject(HANDLE h, BOOLEAN alertable, PLARGE_INTEGER timeout)
{
    (void)alertable;
    (void)timeout;
    check(((TTHREAD *)h)->HandleOpen, "a thread's end waited for on its open handle");
    check(locksHeld == 0 && curIrql == PASSIVE_LEVEL, "a wait on a handle at passive, no spin lock held");
    check(!platVmm && !wdm100, "thread-handle waits require NT with WDM 1.10");
    handleWaits++;
    if (!platVmm && !wdm100) {
        RunToEnd((TTHREAD *)h);
    }
    return STATUS_SUCCESS;
}

/* The device's own key: one key, its values set by the test. */
#define REGKEY_KIND 0x5245474BL
typedef struct { int Kind; int Open; } TREGKEY;
typedef struct { const char *Name; ULONG Type; ULONG Length; UCHAR Data[8]; } TVALUE;
static TREGKEY regKey = { REGKEY_KIND, 0 };
static TVALUE regValues[4];
static int regCount;
static TVALUE machineValues[3];
static int machineCount;
static int machineQueries;
static int failRegOpen;
static int regOpens;
static ULONG lastRegWhich;
static PDEVICE_OBJECT lastRegDev;

static void RegValue(TVALUE *entry, const char *name, ULONG type, ULONG length, ULONG value)
{
    entry->Name = name;
    entry->Type = type;
    entry->Length = length;
    entry->Data[0] = (UCHAR)value;
    entry->Data[1] = (UCHAR)(value >> 8);
    entry->Data[2] = (UCHAR)(value >> 16);
    entry->Data[3] = (UCHAR)(value >> 24);
}

static void RegSet(int i, const char *name, ULONG type, ULONG length, ULONG value)
{
    RegValue(&regValues[i], name, type, length, value);
    if (regCount < i + 1) {
        regCount = i + 1;
    }
}


/* The policy's independent lower request and the usbstor registry view. */
static NTSTATUS policyStatus = STATUS_NOT_SUPPORTED;
static ULONG policyBytes = 1048576UL;
static int policyMalformed, policyHold, policyCancelEnds = 1;
static PIRP policyHeld;
static ULONG policyQueries;
static ULONG selectedBytes;
static ULONG pipeCeiling = RDCUUAS_COMMAND_MAX;
static UCHAR devDesc[18] = { 18, 1, 0, 2, 0, 0, 0, 64, 0x81, 0x07, 0x81, 0x55, 0, 1, 1, 2, 0, 1 };
static ULONG limitFound, limitType, limitLength, limitValue;
static ULONG noteValues[5], noteWrites;
static int failNoteOpen;

void RtlInitUnicodeString(PUNICODE_STRING u, const WCHAR *s)
{
    ULONG n = 0;
    while (s[n]) { n++; }
    u->Buffer = (WCHAR *)s;
    u->Length = (USHORT)(n * 2);
    u->MaximumLength = (USHORT)((n + 1) * 2);
}

NTSTATUS ZwSetValueKey(HANDLE key, PUNICODE_STRING name, ULONG index, ULONG type, PVOID data, ULONG len)
{
    static const char *names[5] = { "RdcUsbUasCommandBytes", "RdcUsbUasCommandSource",
        "RdcUsbUasCommandStatus", "RdcUsbUasDeviceLimit", "RdcUsbUasDeviceLimitWhy" };
    ULONG i, j;
    check(key == &regKey && regKey.Open, "note in the open device key");
    check(index == 0 && type == REG_DWORD && len == 4, "notes are four-byte DWORDs");
    for (i = 0; i < 5; i++) {
        for (j = 0; names[i][j] && name->Buffer[j] == (WCHAR)names[i][j]; j++) { }
        if (!names[i][j] && !name->Buffer[j]) {
            noteValues[i] = *(ULONG *)data;
            noteWrites++;
            return STATUS_SUCCESS;
        }
    }
    check(0, "each note has its held name");
    return STATUS_INVALID_PARAMETER;
}

static int RegNameIs(const WCHAR *wide, const char *ascii)
{
    ULONG i;
    for (i = 0; ascii[i] != 0 && wide[i] == (WCHAR)ascii[i]; i++) { }
    return wide[i] == 0 && ascii[i] == 0;
}

NTSTATUS RtlQueryRegistryValues(ULONG relative, const WCHAR *path, RTL_QUERY_REGISTRY_TABLE *table,
                               PVOID context, PVOID environment)
{
    static const char prefix[] = "usbstor\\";
    ULONG i;
    (void)environment;
    check(locksHeld == 0 && curIrql == PASSIVE_LEVEL, "registry queries run at passive");
    if (relative == RTL_REGISTRY_HANDLE || relative == RTL_REGISTRY_SERVICES) {
        TVALUE *values = regValues;
        int count = regCount;
        int j;

        check(table[1].QueryRoutine == NULL &&
              table[0].Flags == (RTL_QUERY_REGISTRY_REQUIRED | RTL_QUERY_REGISTRY_NOEXPAND),
              "field setting requests one raw required value");
        if (relative == RTL_REGISTRY_SERVICES) {
            check(RegNameIs(path, "RdcUsb"), "field settings directly under Services\\RdcUsb");
            values = machineValues;
            count = machineCount;
            machineQueries++;
        } else {
            check((HANDLE)path == &regKey && regKey.Open, "field setting uses the open device key");
        }
        for (j = 0; j < count; j++) {
            TVALUE *v = &values[j];
            if (v->Name != NULL && RegNameIs(table[0].Name, v->Name)) {
                return table[0].QueryRoutine(table[0].Name, v->Type, v->Data, v->Length,
                                             context, table[0].EntryContext);
            }
        }
        if (relative == RTL_REGISTRY_HANDLE && platVmm) {
            (void)table[0].QueryRoutine(table[0].Name, REG_NONE, NULL, 0,
                                        context, table[0].EntryContext);
        }
        return STATUS_OBJECT_NAME_NOT_FOUND;
    }
    check(relative == RTL_REGISTRY_CONTROL, "limit relative to Control");
    for (i = 0; i < 8; i++) { check(path[i] == prefix[i], "usbstor path prefix"); }
    check(path[16] == 0 && table[1].QueryRoutine == NULL, "VID/PID path and terminated table");
    check(table[0].Flags == (RTL_QUERY_REGISTRY_REQUIRED | RTL_QUERY_REGISTRY_NOEXPAND), "raw required value");
    if (limitFound) {
        return table[0].QueryRoutine(table[0].Name, limitType, &limitValue, limitLength, context, table[0].EntryContext);
    }
    return STATUS_OBJECT_NAME_NOT_FOUND;
}

static NTSTATUS LowerPolicy(PIRP irp)
{
    UAS_BR_POLICY *r = (UAS_BR_POLICY *)IoGetCurrentIrpStackLocation(irp)->Parameters.Others.Argument1;
    policyQueries++;
    check(r->Signature == UAS_BR_POLICY_SIGNATURE && r->Version == 1 && r->Size == 48, "policy request header");
    if (policyHold) {
        policyHeld = irp;
        return STATUS_PENDING;
    }
    r->CommandBytes = policyBytes;
    r->MinBytes = UAS_BR_POLICY_MIN_BYTES;
    r->MaxBytes = UAS_BR_POLICY_MAX_BYTES;
    r->StepBytes = UAS_BR_POLICY_STEP_BYTES;
    r->Status = 0;
    r->Reserved[0] = policyMalformed ? 1 : 0;
    irp->IoStatus.Status = policyStatus;
    IofCompleteRequest(irp, 0);
    return policyStatus;
}

NTSTATUS IoOpenDeviceRegistryKey(PDEVICE_OBJECT d, ULONG which, ULONG access, HANDLE *key)
{
    check(locksHeld == 0 && curIrql == PASSIVE_LEVEL, "no spin lock held over a key's open, at passive");
    check(access == KEY_READ || access == KEY_WRITE, "the key opened to read or write");
    if (access == KEY_WRITE && failNoteOpen) { return STATUS_OBJECT_NAME_NOT_FOUND; }
    regOpens++;
    lastRegWhich = which;
    lastRegDev = d;
    if (failRegOpen) {
        return STATUS_OBJECT_NAME_NOT_FOUND;
    }
    check(!regKey.Open, "the key not opened twice");
    regKey.Open = 1;
    *key = &regKey;
    return STATUS_SUCCESS;
}

NTSTATUS ZwQueryValueKey(HANDLE key, PUNICODE_STRING name, KEY_VALUE_INFORMATION_CLASS cls, PVOID info, ULONG length,
                         PULONG result)
{
    PKEY_VALUE_PARTIAL_INFORMATION kv = (PKEY_VALUE_PARTIAL_INFORMATION)info;
    char ascii[80];
    ULONG need;
    int i;

    check(key == &regKey && regKey.Open, "a value read from the open key");
    check(cls == KeyValuePartialInformation, "the value's partial information asked");
    for (i = 0; i < name->Length / 2 && i < (int)sizeof(ascii) - 1; i++) {
        ascii[i] = (char)name->Buffer[i];
    }
    ascii[i] = 0;
    for (i = 0; i < regCount; i++) {
        if (regValues[i].Name != NULL && strcmp(regValues[i].Name, ascii) == 0) {
            break;
        }
    }
    if (i == regCount) {
        return STATUS_OBJECT_NAME_NOT_FOUND;
    }
    need = (ULONG)offsetof(KEY_VALUE_PARTIAL_INFORMATION, Data) + regValues[i].Length;
    *result = need;
    if (length < need) {
        return (NTSTATUS)0x80000005L;   /* STATUS_BUFFER_OVERFLOW */
    }
    kv->TitleIndex = 0;
    kv->Type = regValues[i].Type;
    kv->DataLength = regValues[i].Length;
    memcpy(kv->Data, regValues[i].Data, regValues[i].Length);
    return STATUS_SUCCESS;
}

NTSTATUS ZwClose(HANDLE h)
{
    if (((TREGKEY *)h)->Kind == REGKEY_KIND) {
        check(regKey.Open, "the key closed once opened");
        regKey.Open = 0;
        return STATUS_SUCCESS;
    }
    ((TTHREAD *)h)->HandleOpen = 0;
    return STATUS_SUCCESS;
}

void ObfReferenceObject(PVOID o)
{
    ((PDEVICE_OBJECT)o)->Refs++;
}

void ObfDereferenceObject(PVOID o)
{
    if (((TTHREAD *)o)->Kind == THREAD_KIND) {
        ((TTHREAD *)o)->Refs--;
    } else {
        ((PDEVICE_OBJECT)o)->Refs--;
    }
}

/* Devices */
static long devicesAlive;
static int failCreate;
static int failAttach;
static int invalidations;
static PDEVICE_OBJECT lastDeleted;
static PDEVICE_OBJECT lastSource;   /* the device the last attach put on the stack */

/* Named devices, as the object manager holds names: one device a name;
   names other drivers hold (the system's own SCSI ports, the storage front
   end's) are in takenNames. */
#define NAMED_MAX 64
#define TAKEN_MAX 80
static PDEVICE_OBJECT named[NAMED_MAX];
static const char *takenNames[TAKEN_MAX];
static char takenStore[TAKEN_MAX][24];
static char lastTried[40];          /* the last name a device was asked for */
static int failNamed;               /* every named make fails, not a collision */
static struct { ULONG Disk, Floppy, CdRom, Tape, ScsiPort, Serial; } configCounts;

PVOID IoGetConfigurationInformation(VOID)
{
    return &configCounts;
}

static int NameHeld(const char *n)
{
    int i;

    for (i = 0; i < TAKEN_MAX; i++) {
        if (takenNames[i] != NULL && strcmp(takenNames[i], n) == 0) {
            return 1;
        }
    }
    for (i = 0; i < NAMED_MAX; i++) {
        if (named[i] != NULL && strcmp(named[i]->Name, n) == 0) {
            return 1;
        }
    }
    return 0;
}

static PDEVICE_OBJECT NamedDevice(const char *n)
{
    int i;

    for (i = 0; i < NAMED_MAX; i++) {
        if (named[i] != NULL && strcmp(named[i]->Name, n) == 0) {
            return named[i];
        }
    }
    return NULL;
}

NTSTATUS IoCreateDevice(PDRIVER_OBJECT driver, ULONG extension, PUNICODE_STRING name, ULONG type,
                        ULONG characteristics, BOOLEAN exclusive, PDEVICE_OBJECT *out)
{
    PDEVICE_OBJECT d;
    char ascii[40];
    int i;

    (void)exclusive;
    ascii[0] = 0;
    if (name != NULL) {
        check(name->Buffer != NULL && name->Length % 2 == 0 && name->Length / 2 < sizeof(ascii) &&
              name->MaximumLength >= name->Length, "a device's name well formed");
        for (i = 0; i < name->Length / 2 && i < (int)sizeof(ascii) - 1; i++) {
            ascii[i] = (char)name->Buffer[i];
        }
        ascii[i] = 0;
        /* the port number's search, not a unit's name */
        if (strncmp(ascii, "\\Device\\ScsiPort", 16) == 0) {
            strcpy(lastTried, ascii);
        }
        if (failNamed) {
            return STATUS_INSUFFICIENT_RESOURCES;
        }
        if (NameHeld(ascii)) {
            return STATUS_OBJECT_NAME_COLLISION;
        }
    }
    if (failCreate) {
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    d = (PDEVICE_OBJECT)calloc(1, sizeof(DEVICE_OBJECT));
    strcpy(d->Name, ascii);
    d->Characteristics = characteristics;
    if (ascii[0] != 0) {
        for (i = 0; i < NAMED_MAX && named[i] != NULL; i++) {
        }
        check(i < NAMED_MAX, "room for a named device");
        if (i < NAMED_MAX) {
            named[i] = d;
        }
    }
    d->DeviceExtension = calloc(1, extension);
    d->DriverObject = driver;
    d->DeviceType = type;
    d->Flags = DO_DEVICE_INITIALIZING;
    devicesAlive++;
    *out = d;
    return STATUS_SUCCESS;
}

PDEVICE_OBJECT IoAttachDeviceToDeviceStack(PDEVICE_OBJECT source, PDEVICE_OBJECT target)
{
    if (failAttach) {
        return NULL;
    }
    source->AttachedTo = target;
    lastSource = source;
    return target;
}

void IoDetachDevice(PDEVICE_OBJECT target)
{
    (void)target;
    Note("detach");
}

void IoDeleteDevice(PDEVICE_OBJECT d)
{
    int i;

    check(!d->Deleted, "a device deleted once");
    for (i = 0; i < NAMED_MAX; i++) {
        if (named[i] == d) {
            named[i] = NULL;
        }
    }
    d->Deleted = 1;
    lastDeleted = d;
    devicesAlive--;
    free(d->DeviceExtension);
    free(d);
}

void IoInvalidateDeviceRelations(PDEVICE_OBJECT d, DEVICE_RELATION_TYPE type)
{
    (void)d;
    check(type == BusRelations, "the bus relations invalidated");
    invalidations++;
}

NTSTATUS IofCallDriver(PDEVICE_OBJECT d, PIRP irp)
{
    irp->Cur--;
    check(irp->Cur >= 0, "a stack location for the driver below");
    return d->Below(d, irp);
}

void IofCompleteRequest(PIRP irp, int boost)
{
    int i;
    PIO_COMPLETION_ROUTINE r;

    (void)boost;
    check(locksHeld == 0, "no spin lock held over a completion");
    /* a completion a routine stops (more processing) is not the IRP's end */
    for (i = irp->Cur; i < UASWDM_STACK; i++) {
        r = irp->Stack[i].Routine;
        if (r != NULL) {
            irp->Stack[i].Routine = NULL;
            if (r(NULL, irp, irp->Stack[i].Context) == STATUS_MORE_PROCESSING_REQUIRED) {
                return;
            }
        }
    }
    irp->Completed++;
    /* a completed IRP is no longer its drivers': its stack read as cleared */
    memset(irp->Stack, 0xEE, sizeof(irp->Stack));
}

/* An IRP the driver made itself (record 0037, section 17.6): its stack
   from the top, nothing else of it kept. */
void IoInitializeIrp(PIRP irp, USHORT size, CCHAR stack)
{
    (void)stack;
    check(size >= sizeof(IRP), "room for the IRP");
    memset(irp, 0, size);
    irp->Cur = UASWDM_STACK;
}

/* The bus's records as the driver below takes them: each logged, then
   answered as the test says - at once with teleStatus, or the bus's
   rule (failures refused STATUS_DEVICE_BUSY until a telemetry was
   taken), or held, a cancel ending the held one or not. */
#define TELE_LOG 64
static ULONG teleLog[TELE_LOG][UAS_BR_WORDS];
static int teleSends;
static NTSTATUS teleStatus = STATUS_SUCCESS;
static int teleBusRule = 1;
static int teleTaken;           /* a telemetry taken since the test's reset */
static int teleHold;            /* the next send held */
static PIRP teleHeld;
static int teleCancelEnds = 1;  /* a cancel of the held send completes it */
static int teleCancels;

static NTSTATUS LowerTele(PIRP irp)
{
    PIO_STACK_LOCATION sl = IoGetCurrentIrpStackLocation(irp);
    const ULONG *w = (const ULONG *)sl->Parameters.Others.Argument1;
    NTSTATUS s = teleStatus;
    ULONG n;

    check(sl->Parameters.DeviceIoControl.IoControlCode == UAS_BR_IOCTL, "the telemetry request's code");
    check(w != NULL && (w[2] == 164 || w[2] == 144 || w[2] == 180), "a record of the bus's sizes");
    if (teleSends < TELE_LOG && w != NULL) {
        n = w[2] / 4;
        memset(teleLog[teleSends], 0, sizeof(teleLog[0]));
        memcpy(teleLog[teleSends], w, (n <= UAS_BR_WORDS ? n : UAS_BR_WORDS) * 4);
    }
    teleSends++;
    if (teleHold) {
        teleHold = 0;
        teleHeld = irp;
        return STATUS_PENDING;
    }
    if (NT_SUCCESS(s) && teleBusRule && w != NULL) {
        if (w[0] == UAS_BR_TELE_SIGNATURE) {
            teleTaken = 1;
        } else if (!teleTaken) {
            s = STATUS_DEVICE_BUSY;
        }
    }
    irp->IoStatus.Status = s;
    IofCompleteRequest(irp, 0);
    return s;
}

static KSPIN_LOCK cancelLock;

PDRIVER_CANCEL IoSetCancelRoutine(PIRP irp, PDRIVER_CANCEL routine)
{
    PDRIVER_CANCEL old = irp->CancelRoutine;

    irp->CancelRoutine = routine;
    return old;
}

VOID IoAcquireCancelSpinLock(KIRQL *irql)
{
    KeAcquireSpinLock(&cancelLock, irql);
}

VOID IoReleaseCancelSpinLock(KIRQL irql)
{
    KeReleaseSpinLock(&cancelLock, irql);
}

BOOLEAN IoCancelIrp(PIRP irp)
{
    if (irp == policyHeld) {
        if (policyCancelEnds) {
            policyHeld = NULL;
            irp->IoStatus.Status = STATUS_CANCELLED;
            IofCompleteRequest(irp, 0);
        }
        return TRUE;
    }
    if (irp != teleHeld) {
        PDRIVER_CANCEL routine;

        IoAcquireCancelSpinLock(&irp->CancelIrql);
        irp->Cancel = TRUE;
        routine = IoSetCancelRoutine(irp, NULL);
        if (routine != NULL) {
            routine(NULL, irp);
            return TRUE;
        }
        IoReleaseCancelSpinLock(irp->CancelIrql);
        return FALSE;
    }
    teleCancels++;
    if (irp == teleHeld && teleCancelEnds) {
        teleHeld = NULL;
        irp->IoStatus.Status = STATUS_CANCELLED;
        IofCompleteRequest(irp, 0);
    }
    return TRUE;
}

static int nextPower;

void PoStartNextPowerIrp(PIRP irp)
{
    (void)irp;
    nextPower++;
}

static int poCalls;

NTSTATUS PoCallDriver(PDEVICE_OBJECT d, PIRP irp)
{
    poCalls++;
    return IofCallDriver(d, irp);
}

/* A program's buffers (record 0046, section 6.2): the IRQL and thread
   the dispatch runs at, the MDLs made, locked and freed, and a probe that
   raises. */
static int curThread;
static int tryRaise;
static int mdlsLive;
static int mdlsLocked;
static int failMdl;
static LOCK_OPERATION lastLockOp;
static KPROCESSOR_MODE lastLockMode;
static BOOLEAN wow64 = TRUE;

int UasWdmTry(void)
{
    if (tryRaise) {
        tryRaise = 0;
        return 0;
    }
    return 1;
}

KIRQL KeGetCurrentIrql(void)
{
    return curIrql;
}

PVOID KeGetCurrentThread(void)
{
    return &curThread;
}

PMDL IoAllocateMdl(PVOID va, ULONG length, BOOLEAN secondary, BOOLEAN charge, PIRP irp)
{
    PMDL m;

    check(!secondary && !charge && irp == NULL, "an MDL of the caller's buffer alone");
    if (failMdl) {
        return NULL;
    }
    m = (PMDL)ExAllocatePoolWithTag(NonPagedPool, sizeof(MDL), 0);
    memset(m, 0, sizeof(*m));
    m->Va = va;
    m->ByteCount = length;
    m->Backing = (PUCHAR)va;
    mdlsLive++;
    return m;
}

void MmProbeAndLockPages(PMDL m, KPROCESSOR_MODE mode, LOCK_OPERATION op)
{
    check(m != NULL && curIrql == PASSIVE_LEVEL, "the probe at passive");
    lastLockOp = op;
    lastLockMode = mode;
    mdlsLocked++;
}

void MmUnlockPages(PMDL m)
{
    (void)m;
    check(mdlsLocked > 0, "pages unlocked once locked");
    mdlsLocked--;
}

void IoFreeMdl(PMDL m)
{
    mdlsLive--;
    ExFreePool(m);
}

BOOLEAN IoIs32bitProcess(PIRP irp)
{
    check(irp->RequestorMode == UserMode, "the process asked of a user's request alone");
    return wow64;
}

static int failMap;
static int maps;

PVOID MmMapLockedPages(PMDL m, int mode)
{
    (void)mode;
    maps++;
    if (failMap) {
        return NULL;
    }
    return m->Backing;
}

/* ------------------------------------------------------------------ */
/* The driver below                                                   */
/* ------------------------------------------------------------------ */

static NTSTATUS lowerStart = STATUS_SUCCESS;
static int lowerCalls;
static int lowerPowers;
static int lowerPending;         /* the next power request answered pending, completed by the test */
static PIRP lowerHeld;
static UCHAR lowerMinor;
static PDEVICE_RELATIONS lowerSaw;

static NTSTATUS LowerDispatch(PDEVICE_OBJECT d, PIRP irp)
{
    PIO_STACK_LOCATION sl = IoGetCurrentIrpStackLocation(irp);
    NTSTATUS s = irp->IoStatus.Status;

    (void)d;
    if (sl->MajorFunction == IRP_MJ_INTERNAL_DEVICE_CONTROL) {
        if (sl->Parameters.DeviceIoControl.IoControlCode == UAS_BR_POLICY_IOCTL) { return LowerPolicy(irp); }
        return LowerTele(irp);
    }
    lowerCalls++;
    lowerMinor = sl->MinorFunction;
    if (sl->MajorFunction == IRP_MJ_PNP && sl->MinorFunction == IRP_MN_START_DEVICE) {
        Note("lowerstart");
        s = lowerStart;
    } else if (sl->MajorFunction == IRP_MJ_PNP) {
        if (sl->MinorFunction == IRP_MN_QUERY_DEVICE_RELATIONS) {
            lowerSaw = (PDEVICE_RELATIONS)irp->IoStatus.Information;
        }
        Note("lowerpnp");
    } else if (sl->MajorFunction == IRP_MJ_POWER) {
        Note("lowerpower");
        lowerPowers++;
        check((sl->Control & 1) == 0, "the driver below given no pending mark of the driver above");
        if (sl->MinorFunction == IRP_MN_SET_POWER) {
            /* the bus takes a set-power */
            s = STATUS_SUCCESS;
        }
        if (lowerPending > 0) {
            lowerPending--;
            lowerHeld = irp;
            irp->PendingReturned = TRUE;
            return STATUS_PENDING;
        }
    } else {
        Note("lowerother");
    }
    irp->IoStatus.Status = s;
    IofCompleteRequest(irp, 0);
    return s;
}

/* ------------------------------------------------------------------ */
/* The WDM host and the engine of the test                            */
/* ------------------------------------------------------------------ */

struct RdcuClHost { int Magic; int Started; int InlineRetire; const RDCUCL_CLASS *Cls; RDCUCL_INST *Inst; };
struct RdcuClInst { int Magic; };

/* The engine's settings, by the names and defaults of rdcuasxp.c's table
   (record 0046, section 4). */
static const RDCUCL_SETTING testSettings[5] = {
    { "RdcUsbUasNoAtaPassThrough", 0, 0, 1 },
    { "RdcUsbUasFastReset", 0, 0, 1 },
    { "RdcUsbUasMaxCommands", 0, 0, 0xFFFFFFFFUL },
    { "RdcUsbUasFixedTag", 0, 0, 1 },
    { "RdcUsbUasMaxPieceKB", 0, 0, 0xFFFFFFFFUL }
};
const RDCUCL_CLASS RdcuUasClass = { 0, "uas", NULL, 0, testSettings, 5 };

static struct RdcuClInst theInst;
static int failHostCreate;
static RDCUCL_STATUS hostStartAnswer = RDCUCL_OK;
static int hostsMade;
static int hostsLive;
static ULONG lastIfNumber;
static PDEVICE_OBJECT lastBindLower;
static const RDCUCL_CLASS *lastClass;
static int lastValuesGiven;         /* the front end gave values, copied below */
static ULONG lastValueCopy[5];

static RDCUUAS_REQ *engQ[32];
static int engN;
static int engHolding;          /* a Suspend's hold stands (RdcuClWhSuspend below) */
static RDCUCL_STATUS submitAnswer = RDCUCL_OK;
static int submits;
static int aborts;
static int resetLuns;
static int resetDevs;
static int flushes;
static int opens;
static RDCUCL_STATUS openAnswer = RDCUCL_OK;
static int closes;
static ULONG lastCloseStatus;
static ULONG lastCloseLun;
static RDCUUAS_REQ *heldCtl;
static RDCUUAS_LUN_INFO lunInfo;

/* The engine's hold of a unit's queue, as rdcuasif.h has it: a request of
   a held unit accepted without RDCUUAS_RF_PAST_HOLD waits, in order, in
   engWait; the release starts them; a flush, a close, an abort and the
   detach end them as queued ones. Each start is logged in startLog. */
static RDCUUAS_REQ *engWait[32];
static int engW;
static int lunHeld[RDCUUAS_MAX_LUNS];
static int holdCalls;
static int releaseCalls;
static RDCUCL_STATUS holdAnswer = RDCUCL_OK;
static RDCUUAS_REQ *startLog[256];
static int starts;

static void EngStart(RDCUUAS_REQ *r)
{
    check(engN < 32, "the engine's queue holds the request");
    engQ[engN++] = r;
    if (starts < 256) {
        startLog[starts] = r;
    }
    starts++;
}

static void EngTake(RDCUUAS_REQ *r)
{
    int i;

    for (i = 0; i < engN && engQ[i] != r; i++) {
    }
    if (i < engN) {
        engQ[i] = engQ[--engN];
        return;
    }
    for (i = 0; i < engW && engWait[i] != r; i++) {
    }
    if (i < engW) {
        for (; i + 1 < engW; i++) {
            engWait[i] = engWait[i + 1];
        }
        engW--;
    }
}

static int EngWaiting(RDCUUAS_REQ *r)
{
    int i;

    for (i = 0; i < engW; i++) {
        if (engWait[i] == r) {
            return 1;
        }
    }
    return 0;
}

static int EngHas(RDCUUAS_REQ *r)
{
    int i;

    for (i = 0; i < engN; i++) {
        if (engQ[i] == r) {
            return 1;
        }
    }
    return EngWaiting(r);
}

/* Every waiting request of lun (every unit's for lun -1) ended with
   status, in order. */
static void EngEndWaiting(long lun, ULONG status);

/* The engine completes a request it holds. */
static void EngDone(RDCUUAS_REQ *r, ULONG status, ULONG scsi, ULONG senseLength, ULONG transferred)
{
    EngTake(r);
    r->SrbStatus = status;
    r->ScsiStatus = scsi;
    r->SenseLength = senseLength;
    r->Transferred = transferred;
    r->Complete(r);
}

static PVOID imageGiven;            /* RdcuClAwImage's driver object (record 0031, section 14) */

void RdcuClAwImage(struct _DRIVER_OBJECT *drv)
{
    imageGiven = drv;
}

RDCUCL_STATUS RdcuClWhCreate(const RDCUCL_CLASS *cls, const ULONG *values, RDCUCL_HOST **host)
{
    ULONG i;

    check(locksHeld == 0, "no spin lock held over the host's create");
    Note("hostcreate");
    lastClass = cls;
    lastValuesGiven = (values != NULL);
    /* The host copies them (rdcuclwh.h); the front end frees its own. */
    for (i = 0; i < cls->SettingCount; i++) {
        lastValueCopy[i] = values != NULL ? values[i] : 0xEEEEEEEEUL;
    }
    if (failHostCreate) {
        return RDCUCL_E_NOMEM;
    }
    *host = (RDCUCL_HOST *)calloc(1, sizeof(RDCUCL_HOST));
    (*host)->Magic = 0x5A;
    (*host)->Cls = cls;
    hostsMade++;
    hostsLive++;
    return RDCUCL_OK;
}

/* The unit core's host on 98 and ME (record 0047, section 6): started with
   no lower device, its Attach run as the executor runs it; its stop runs
   its Detach. */
static RDCUCL_STATUS unitStartAnswer = RDCUCL_OK;
static char seq[512];

static void Seq(const char *what)
{
    if (strlen(seq) + strlen(what) + 2 < sizeof(seq)) {
        strcat(seq, what);
        strcat(seq, " ");
    }
}

RDCUCL_STATUS RdcuClWhStart(RDCUCL_HOST *host, struct _DEVICE_OBJECT *lower, const ULONG *mask,
                            ULONG interface_number)
{
    RDCUCL_STATUS s;

    if (host->Cls != &RdcuUasClass) {
        check(lower == NULL && mask == NULL && interface_number != RDCUCL_WH_IF_MATCH,
              "the unit core's host started with no lower device and a number");
        Seq("ustart");
        if (unitStartAnswer != RDCUCL_OK) {
            return unitStartAnswer;
        }
        s = host->Cls->Attach(host, NULL, interface_number, &host->Inst);
        if (s == RDCUCL_OK) {
            host->Started = 1;
        }
        return s;
    }
    Note("hoststart");
    check(mask == NULL, "every interface of the function bound");
    lastIfNumber = interface_number;
    lastBindLower = lower;
    if (hostStartAnswer == RDCUCL_OK) {
        host->Started = 1;
    }
    return hostStartAnswer;
}

PVOID RdcuClWhAllocPrefix(ULONG size, ULONG clear)
{
    void *p = malloc(size);

    if (p != NULL) {
        memset(p, 0, clear);
    }
    return p;
}

void RdcuClWhUseInlineRetire(RDCUCL_HOST *host)
{
    check(!host->Started && locksHeld == 0, "inline retire selected before host start");
    host->InlineRetire = 1;
}

void RdcuClWhEnableHandback(RDCUCL_HOST *host)
{
    (void)host;
}

RDCUCL_STATUS RdcuClWhStartSized(RDCUCL_HOST *host, struct _DEVICE_OBJECT *lower,
                                 const ULONG *mask, ULONG interface_number,
                                 RDCUCL_AW_SIZE size, PVOID context)
{
    if (hostStartAnswer == RDCUCL_OK && size != NULL) {
        selectedBytes = size(context, devDesc, pipeCeiling);
        lunInfo.MaxTransfer = selectedBytes;
    }
    return RdcuClWhStart(host, lower, mask, interface_number);
}

static RDCUUAS_REQ *mapperAbortCtl;
static int holdOpticalAbort;
static ULONGLONG opticalAbortAt;
static RDCUUAS_REQ *opticalAbortCtl;

void RdcuClWhStop(RDCUCL_HOST *host)
{
    check(locksHeld == 0, "no spin lock held over the host's stop");
    if (host->Cls != &RdcuUasClass) {
        Seq("ustop");
        if (host->Started) {
            host->Cls->Detach(host->Inst);
        }
        host->Started = 0;
        return;
    }
    Seq("estop");
    Note("hoststop");
    /* the engine's Detach: a Suspend's hold ended with it (record 0033,
       question 650), every request ended NO_DEVICE, those a unit's hold
       keeps included, and no hold left */
    engHolding = 0;
    while (engN != 0) {
        EngDone(engQ[engN - 1], RDCUUAS_SRB_NO_DEVICE, 0, 0, 0);
    }
    EngEndWaiting(-1, RDCUUAS_SRB_NO_DEVICE);
    if (mapperAbortCtl != NULL) {
        RDCUUAS_REQ *ctl = mapperAbortCtl;
        long blocks = allocated;

        mapperAbortCtl = NULL;
        check(((UAS_CMD *)ctl->Context)->Refs == 1,
              "REMOVE returned the victim and left the abort reference alive");
        ctl->SrbStatus = RDCUUAS_SRB_NO_DEVICE;
        ctl->Complete(ctl);
        check(allocated == blocks - 1, "abort handback during REMOVE frees the command");
    }
    if (opticalAbortCtl != NULL) {
        RDCUUAS_REQ *ctl = opticalAbortCtl;

        opticalAbortCtl = NULL;
        ctl->SrbStatus = RDCUUAS_SRB_NO_DEVICE;
        ctl->Complete(ctl);
    }
    memset(lunHeld, 0, sizeof(lunHeld));
    host->Started = 0;
}

void RdcuClWhDelete(RDCUCL_HOST *host)
{
    if (host->Cls != &RdcuUasClass) {
        Seq("udelete");
    }
    Note("hostdelete");
    check(host->Magic == 0x5A && !host->Started, "a host deleted once stopped");
    host->Magic = 0;
    free(host);
    hostsLive--;
}

RDCUCL_INST *RdcuClWhInst(const RDCUCL_HOST *host)
{
    (void)host;
    return &theInst;
}

/* The function's handle and its endpoint 0, for the serial (record 0046,
   section 5): the device descriptor's iSerialNumber in devDesc[16], the
   string descriptor serialDesc of serialLen bytes, the largest control
   transfer maxControl (0: not stated). RdcuClWhCall runs its function at
   once, as the executor would, inExecutor set meanwhile. */
struct RdcuClDev { int Magic; };
static struct RdcuClDev theDev;
static int devNone;
static UCHAR serialDesc[256];
static ULONG serialLen;
static ULONG maxControl;
static RDCUCL_STATUS ctlAnswer = RDCUCL_OK;
static RDCUCL_STATUS whCallAnswer = RDCUCL_OK;
static UCHAR lastSetup[8];
static ULONG lastCtlLength;
static int ctlCalls;
static int whCalls;
static int inExecutor;

RDCUCL_DEV *RdcuClWhDev(const RDCUCL_HOST *host)
{
    (void)host;
    return devNone ? NULL : &theDev;
}

RDCUCL_STATUS RdcuClWhCall(RDCUCL_HOST *host, RDCUCL_WH_FN fn, PVOID context)
{
    check(host != NULL && host->Magic == 0x5A && host->Started, "a call on the started host");
    check(locksHeld == 0, "no spin lock held over a call on the executor");
    whCalls++;
    if (whCallAnswer != RDCUCL_OK) {
        return whCallAnswer;
    }
    inExecutor = 1;
    fn(&theInst, context);
    inExecutor = 0;
    return RDCUCL_OK;
}

RDCUCL_STATUS RdcuClDevInfo(RDCUCL_DEV *dev, RDCUCL_DEV_INFO *info)
{
    check(dev == &theDev, "the device's information of the function's handle");
    memset(info, 0, sizeof(*info));
    memcpy(info->Device, devDesc, 18);
    return RDCUCL_OK;
}

RDCUCL_STATUS RdcuClDevQuery(RDCUCL_DEV *dev, ULONG name, ULONG *value)
{
    check(dev == &theDev, "a query of the function's handle");
    if (name != RDCUCL_Q_MAX_CONTROL || maxControl == 0) {
        return RDCUCL_E_NOT_SUPPLIED;
    }
    *value = maxControl;
    return RDCUCL_OK;
}

RDCUCL_STATUS RdcuClDevControl(RDCUCL_DEV *dev, const UCHAR *setup, PVOID buffer, ULONG length, ULONG timeout_ms,
                               ULONG *bytes)
{
    ULONG wLength = (ULONG)setup[6] | ((ULONG)setup[7] << 8);
    ULONG n;

    check(dev == &theDev, "a control transfer on the function's handle");
    check(inExecutor, "a control transfer made on the executor (record 0046, section 5)");
    check(locksHeld == 0, "no spin lock held over a control transfer");
    check(timeout_ms != 0 && wLength <= length, "a control transfer's bounds");
    memcpy(lastSetup, setup, 8);
    lastCtlLength = length;
    ctlCalls++;
    *bytes = 0;
    if (ctlAnswer != RDCUCL_OK) {
        return ctlAnswer;
    }
    n = serialLen < wLength ? serialLen : wLength;
    memcpy(buffer, serialDesc, n);
    *bytes = n;
    return RDCUCL_OK;
}

/* A string descriptor of the ASCII text s, its bLength as written. */
static void SerialSet(const char *s)
{
    ULONG i;

    memset(serialDesc, 0, sizeof(serialDesc));
    for (i = 0; s[i] != 0 && 2 + 2 * i + 1 < sizeof(serialDesc); i++) {
        serialDesc[2 + 2 * i] = (UCHAR)s[i];
    }
    serialLen = 2 + 2 * i;
    serialDesc[0] = (UCHAR)serialLen;
    serialDesc[1] = 0x03;
}

/* The engine's power entries, as rdcuasif.h has them: Suspend holds the
   queue (a request accepted from then on starts at Resume, counted in
   heldSubmits) and drains what was in flight at its entry, each ended
   SUCCESS; suspendHook, when set, runs inside the drain as a request that
   arrives meanwhile would; Resume lifts the hold. */
static int suspends;
static int resumes;
static int heldSubmits;
static RDCUCL_STATUS suspendAnswer = RDCUCL_OK;
static RDCUCL_STATUS resumeAnswer = RDCUCL_OK;
static void (*suspendHook)(void);
static int lowerPowersAtSuspend;

RDCUCL_STATUS RdcuClWhSuspend(RDCUCL_HOST *host, ULONG *answer)
{
    RDCUUAS_REQ *inFlight[32];
    int n;
    int i;

    check(host != NULL && host->Magic == 0x5A && host->Started, "a Suspend on the started host");
    check(locksHeld == 0, "no spin lock held over a Suspend");
    check(inThread != NULL, "a Suspend made on the front end's thread");
    Note("suspend");
    suspends++;
    lowerPowersAtSuspend = lowerPowers;
    if (suspendAnswer != RDCUCL_OK) {
        return suspendAnswer;
    }
    engHolding = 1;
    n = engN;
    for (i = 0; i < n; i++) {
        inFlight[i] = engQ[i];
    }
    if (suspendHook != NULL) {
        suspendHook();
    }
    for (i = 0; i < n; i++) {
        EngDone(inFlight[i], RDCUUAS_SRB_SUCCESS, 0, 0, 16);
    }
    Note("drained");
    *answer = RDCUCL_SUSPEND_QUIET | RDCUCL_SUSPEND_KEEP;
    return RDCUCL_OK;
}

void RdcuClWhPowerDeclare(RDCUCL_HOST *host, RDCUCL_WH_POWER *power, ULONG answer)
{
    check(host != NULL && locksHeld == 0 && inThread != NULL && engHolding,
          "declaration while the engine is held on the worker");
    check(answer == (RDCUCL_SUSPEND_QUIET | RDCUCL_SUSPEND_KEEP),
          "declaration uses the Suspend answer");
    check(lowerPowers == lowerPowersAtSuspend, "declaration before forwarding the power-down");
    power->Declared = TRUE;
}

static UAS_FDO *Fdo(void);

void RdcuClWhPowerWithdraw(RDCUCL_HOST *host, RDCUCL_WH_POWER *power)
{
    if (power->Declared) {
        check(host->Started && !Fdo()->ThreadRuns && inThread == NULL && locksHeld == 0,
              "stop withdraws after the worker joined and before host stop");
        Note("withdraw");
    }
    power->Declared = FALSE;
}

RDCUCL_STATUS RdcuClWhPowerWake(RDCUCL_HOST *host, RDCUCL_WH_POWER *power)
{
    check(host != NULL && host->Magic == 0x5A && host->Started, "a Resume on the started host");
    check(locksHeld == 0, "no spin lock held over a Resume");
    check(inThread != NULL, "a Resume made on the front end's thread");
    check(power->Declared, "wake carries the declaration");
    power->Declared = FALSE;
    Note("resume");
    resumes++;
    engHolding = 0;
    return resumeAnswer;
}

static int checkMapperSubmitRef;
static int completeMapperSubmit;

RDCUCL_STATUS RdcuUasSubmit(RDCUCL_INST *inst, RDCUUAS_REQ *req)
{
    check(inst == &theInst, "a submit on the instance");
    check(locksHeld == 0, "no spin lock held over a submit");
    if (checkMapperSubmitRef) {
        const UAS_CMD *cmd = (const UAS_CMD *)req->Context;

        check(cmd->Refs == 2, "mapper submit holds the command across inline completion");
    }
    submits++;
    if (submitAnswer != RDCUCL_OK) {
        return submitAnswer;
    }
    if (engHolding) {
        heldSubmits++;
    }
    if (req->Lun < RDCUUAS_MAX_LUNS && lunHeld[req->Lun] && (req->Flags & RDCUUAS_RF_PAST_HOLD) == 0) {
        check(engW < 32, "the engine's hold keeps the request");
        engWait[engW++] = req;
        return RDCUCL_OK;
    }
    EngStart(req);
    if (completeMapperSubmit) {
        int before = aborts;
        UAS_CMD *cmd = (UAS_CMD *)req->Context;

        fakeNow += 400000000;
        secondsToRun = 1;
        RunThreads();
        secondsToRun = 0;
        check(aborts == before, "the tick skips a command while Submit is on the stack");
        EngDone(req, RDCUUAS_SRB_SUCCESS, 0, req->Length, 0);
        check(cmd->Refs == 1, "inline completion left only the mapper submit reference");
    }
    return RDCUCL_OK;
}

static void EngEndWaiting(long lun, ULONG status)
{
    int i;

    for (i = 0; i < engW;) {
        if (lun < 0 || engWait[i]->Lun == (ULONG)lun) {
            EngDone(engWait[i], status, 0, 0, 0);
        } else {
            i++;
        }
    }
}

RDCUCL_STATUS RdcuUasHoldLun(RDCUCL_INST *inst, ULONG lun)
{
    check(inst == &theInst, "a hold on the instance");
    check(locksHeld == 0, "no spin lock held over a hold");
    holdCalls++;
    if (holdAnswer != RDCUCL_OK) {
        return holdAnswer;
    }
    if (lun >= RDCUUAS_MAX_LUNS) {
        return RDCUCL_E_PARAM;
    }
    lunHeld[lun] = 1;
    return RDCUCL_OK;
}

RDCUCL_STATUS RdcuUasReleaseLun(RDCUCL_INST *inst, ULONG lun)
{
    int i;

    check(inst == &theInst, "a release on the instance");
    check(locksHeld == 0, "no spin lock held over a release");
    releaseCalls++;
    if (holdAnswer != RDCUCL_OK) {
        return holdAnswer;
    }
    if (lun >= RDCUUAS_MAX_LUNS) {
        return RDCUCL_E_PARAM;
    }
    lunHeld[lun] = 0;
    /* the held requests started in their order */
    for (i = 0; i < engW;) {
        if (engWait[i]->Lun == lun) {
            RDCUUAS_REQ *r = engWait[i];

            EngTake(r);
            EngStart(r);
        } else {
            i++;
        }
    }
    return RDCUCL_OK;
}

static RDCUUAS_REQ *lastVictim;
static int holdMapperAbort;
static RDCUCL_STATUS mapperAbortAnswer = RDCUCL_OK;

void RdcuUasDepart(RDCUCL_INST *inst)
{
    check(inst == &theInst && locksHeld == 0, "departure is fenced outside the FDO lock");
    Note("gone");
}

static BOOLEAN engineOpticalBusy;

/* Context: fixture dispatch or work. Lock: FDO lock held. */
BOOLEAN RdcuUasOpticalBusy(RDCUCL_INST *inst)
{
    check(inst == &theInst && locksHeld == 1, "background query pins the engine under FDO lock");
    return engineOpticalBusy;
}

void RdcuUasHoldDispatch(RDCUCL_INST *inst)
{
    check(inst == &theInst && locksHeld == 0, "forced power fences outside the FDO lock");
    engHolding = 1;
}

void RdcuUasSealDispatch(RDCUCL_INST *inst)
{
    check(inst == &theInst && locksHeld == 0 && engHolding,
          "forced power checks for quiet after dispatch is held");
}

RDCUCL_STATUS RdcuUasAbort(RDCUCL_INST *inst, RDCUUAS_REQ *victim, RDCUUAS_REQ *ctl)
{
    (void)inst;
    check(locksHeld == 0, "no spin lock held over an abort");
    check(inThread != NULL, "an abort made on the front end's thread");
    aborts++;
    lastVictim = victim;
    if (holdOpticalAbort) {
        opticalAbortAt = fakeNow;
        opticalAbortCtl = ctl;
        return RDCUCL_OK;
    }
    if (holdMapperAbort || mapperAbortAnswer != RDCUCL_OK) {
        check(((UAS_CMD *)ctl->Context)->Refs == 3,
              "the tick owns both a call reference and an abort handback reference");
    }
    if (mapperAbortAnswer != RDCUCL_OK) {
        return mapperAbortAnswer;
    }
    if (holdMapperAbort) {
        mapperAbortCtl = ctl;
        return RDCUCL_OK;
    }
    if (!EngHas(victim)) {
        ctl->SrbStatus = RDCUUAS_SRB_ABORT_FAILED;
        ctl->Complete(ctl);
        return RDCUCL_OK;
    }
    /* a victim still queued: ended ABORTED inside the call, and ctl */
    EngDone(victim, RDCUUAS_SRB_ABORTED, 0, 0, 0);
    ctl->SrbStatus = RDCUUAS_SRB_SUCCESS;
    ctl->Complete(ctl);
    return RDCUCL_OK;
}

RDCUCL_STATUS RdcuUasResetLun(RDCUCL_INST *inst, RDCUUAS_REQ *ctl)
{
    (void)inst;
    check(inThread != NULL, "a unit's reset asked on the front end's thread");
    check(ctl->Complete != NULL, "a reset with its completion");
    resetLuns++;
    heldCtl = ctl;
    return RDCUCL_OK;
}

RDCUCL_STATUS RdcuUasResetDevice(RDCUCL_INST *inst, RDCUUAS_REQ *ctl)
{
    (void)inst;
    check(inThread != NULL, "a device reset asked on the front end's thread");
    resetDevs++;
    heldCtl = ctl;
    return RDCUCL_OK;
}

RDCUCL_STATUS RdcuUasFlush(RDCUCL_INST *inst, ULONG lun)
{
    int i;

    (void)inst;
    check(inThread != NULL, "a flush made on the front end's thread");
    flushes++;
    for (i = engN - 1; i >= 0; i--) {
        if (engQ[i]->Lun == lun) {
            EngDone(engQ[i], RDCUUAS_SRB_REQUEST_FLUSHED, 0, 0, 0);
        }
    }
    EngEndWaiting((long)lun, RDCUUAS_SRB_REQUEST_FLUSHED);
    return RDCUCL_OK;
}

RDCUCL_STATUS RdcuUasOpenLun(RDCUCL_INST *inst, ULONG lun)
{
    (void)inst;
    (void)lun;
    check(locksHeld == 0, "no spin lock held over a unit's open");
    opens++;
    return openAnswer;
}

RDCUCL_STATUS RdcuUasCloseLun(RDCUCL_INST *inst, ULONG lun, ULONG srbStatus)
{
    int i;

    (void)inst;
    check(locksHeld == 0, "no spin lock held over a unit's close");
    closes++;
    lastCloseStatus = srbStatus;
    lastCloseLun = lun;
    for (i = engN - 1; i >= 0; i--) {
        if (engQ[i]->Lun == lun) {
            EngDone(engQ[i], srbStatus, 0, 0, 0);
        }
    }
    /* its held requests ended too, and its hold lifted (rdcuasif.h) */
    EngEndWaiting((long)lun, srbStatus);
    if (lun < RDCUUAS_MAX_LUNS) {
        lunHeld[lun] = 0;
    }
    return RDCUCL_OK;
}

void RdcuUasLunInfo(RDCUCL_INST *inst, RDCUUAS_LUN_INFO *info)
{
    (void)inst;
    *info = lunInfo;
}

static char logText[8192];

BOOLEAN RdcuClLogLine(const char *text)
{
    if (strlen(logText) + strlen(text) + 2 < sizeof(logText)) {
        strcat(logText, text);
        strcat(logText, "\n");
    }
    return TRUE;
}


void __stdcall RdcuPlatInit(const unsigned short *path, unsigned int bytes)
{
    (void)path;
    (void)bytes;
}

int __stdcall RdcuPlatIsVmm(void)
{
    return platVmm;
}

int __stdcall RdcuPlatIsNt(void)
{
    return !platVmm;
}

unsigned long __stdcall RdcuPlatFacts(void)
{
    return 0x00010203UL;
}

/* ------------------------------------------------------------------ */
/* Requests                                                           */
/* ------------------------------------------------------------------ */

static DRIVER_OBJECT driver;
static DRIVER_EXTENSION driverExt;
static DEVICE_OBJECT busPdo;
static PDEVICE_OBJECT fdoDev;

static PIRP NewIrp(UCHAR major, UCHAR minor)
{
    PIRP irp = (PIRP)calloc(1, sizeof(IRP));

    irp->Cur = UASWDM_STACK - 1;
    irp->IoStatus.Status = STATUS_NOT_SUPPORTED;    /* as a PnP request arrives */
    irp->Stack[irp->Cur].MajorFunction = major;
    irp->Stack[irp->Cur].MinorFunction = minor;
    return irp;
}

static NTSTATUS Send(PDEVICE_OBJECT d, PIRP irp)
{
    return driver.MajorFunction[irp->Stack[irp->Cur].MajorFunction](d, irp);
}

/* A Plug and Play request completed at once; its IRP freed. */
static NTSTATUS Pnp(PDEVICE_OBJECT d, UCHAR minor)
{
    PIRP irp = NewIrp(IRP_MJ_PNP, minor);
    NTSTATUS s = Send(d, irp);

    check(irp->Completed == 1, "a Plug and Play request completed once");
    free(irp);
    return s;
}

static UAS_FDO *Fdo(void)
{
    return (UAS_FDO *)fdoDev->DeviceExtension;
}

static UAS_PDO *Unit(ULONG i)
{
    return Fdo()->Units[i];
}

static void InfoUnits(ULONG count)
{
    ULONG i;

    memset(&lunInfo, 0, sizeof(lunInfo));
    lunInfo.Count = count;
    for (i = 0; i < count; i++) {
        lunInfo.Lun[i] = i;
        memcpy(lunInfo.Inquiry[i], "\0\0\6\2\x1F\0\0\0SanDisk Extreme Pro     1.00", 36);
    }
    lunInfo.Inquiry[1][0] = 0x05;
    lunInfo.MaxTransfer = 131072;
    lunInfo.Streamed = TRUE;
}

typedef struct {
    PIRP Irp;
    SCSI_REQUEST_BLOCK Srb;
    UCHAR Sense[32];
    UCHAR Data[8192];
    MDL Mdl;
    UCHAR Backing[8192];
} TSRB;

static TSRB *NewSrb(UCHAR function)
{
    TSRB *t = (TSRB *)calloc(1, sizeof(TSRB));

    t->Irp = NewIrp(IRP_MJ_SCSI, 0);
    t->Irp->Stack[t->Irp->Cur].Parameters.Scsi.Srb = &t->Srb;
    t->Srb.Function = function;
    t->Srb.SenseInfoBuffer = t->Sense;
    t->Srb.SenseInfoBufferLength = sizeof(t->Sense);
    return t;
}

/* READ (10) of len bytes, its data through the IRP's MDL at offset. */
static TSRB *NewRead(ULONG len, int withMdl, ULONG offset)
{
    static const UCHAR read10[10] = { 0x28, 0, 0, 0, 0, 8, 0, 0, 1, 0 };
    TSRB *t = NewSrb(SRB_FUNCTION_EXECUTE_SCSI);

    memcpy(t->Srb.Cdb, read10, 10);
    t->Srb.CdbLength = 10;
    t->Srb.SrbFlags = SRB_FLAGS_DATA_IN;
    t->Srb.DataTransferLength = len;
    t->Srb.TimeOutValue = 10;
    if (withMdl) {
        t->Mdl.Va = t->Data;
        t->Mdl.ByteCount = 8192;
        t->Mdl.Backing = t->Backing;
        t->Irp->MdlAddress = &t->Mdl;
        t->Srb.DataBuffer = t->Data + offset;
    } else {
        t->Srb.DataBuffer = t->Data;
    }
    return t;
}

static void FreeSrb(TSRB *t)
{
    free(t->Irp);
    free(t);
}

static NTSTATUS SendSrb(UAS_PDO *pdo, TSRB *t)
{
    return Send(pdo->Self, t->Irp);
}

static RDCUUAS_REQ *Newest(void)
{
    return engN != 0 ? engQ[engN - 1] : NULL;
}

static RDCUUAS_REQ *NewestWaiting(void)
{
    return engW != 0 ? engWait[engW - 1] : NULL;
}

/* ------------------------------------------------------------------ */
/* The tests                                                          */
/* ------------------------------------------------------------------ */

static void Reset(void)
{
    trail[0] = 0;
}

static void TestEntry(void)
{
    UNICODE_STRING path;
    int i;
    int same = 1;

    memset(&driver, 0, sizeof(driver));
    driver.DriverExtension = &driverExt;
    path.Buffer = NULL;
    path.Length = 0;
    path.MaximumLength = 0;
    imageGiven = NULL;
    check(DriverEntry(&driver, &path) == STATUS_SUCCESS, "DriverEntry succeeds");
    check(imageGiven == (PVOID)&driver, "DriverEntry gives the adapter its driver object, which holds the image");
    for (i = 0; i <= IRP_MJ_MAXIMUM_FUNCTION; i++) {
        if (driver.MajorFunction[i] == NULL || driver.MajorFunction[i] != driver.MajorFunction[0]) {
            same = 0;
        }
    }
    check(same, "every major function to the one dispatch");
    check(driverExt.AddDevice != NULL && driver.DriverUnload != NULL, "AddDevice and the unload set");
}

static void TestAdd(void)
{
    PDEVICE_OBJECT before;

    busPdo.Below = LowerDispatch;
    busPdo.Flags = DO_POWER_PAGABLE;
    failCreate = 1;
    check(driverExt.AddDevice(&driver, &busPdo) == STATUS_INSUFFICIENT_RESOURCES, "AddDevice: no device");
    failCreate = 0;
    failAttach = 1;
    before = lastDeleted;
    check(driverExt.AddDevice(&driver, &busPdo) == STATUS_NO_SUCH_DEVICE, "AddDevice: not attached");
    check(lastDeleted != before && devicesAlive == 0, "an unattached device deleted");
    failAttach = 0;
    check(driverExt.AddDevice(&driver, &busPdo) == STATUS_SUCCESS, "AddDevice succeeds");
    fdoDev = lastSource;
    check(devicesAlive == 1, "one function device");
    check((fdoDev->Flags & DO_POWER_PAGABLE) != 0 && (fdoDev->Flags & DO_DEVICE_INITIALIZING) == 0,
          "the power flag of the device below, ready");
    check(Fdo()->Kind == UAS_FE_KIND_FDO && Fdo()->Lower == &busPdo, "the function device on the device below");
}

static void TestStartFailures(void)
{
    /* the bus below fails the start: no host */
    lowerStart = STATUS_UNSUCCESSFUL;
    Reset();
    check(Pnp(fdoDev, IRP_MN_START_DEVICE) == STATUS_UNSUCCESSFUL, "a start the bus failed fails");
    check(strstr(trail, "hostcreate") == NULL, "no host made after the bus failed the start");
    lowerStart = STATUS_SUCCESS;

    failHostCreate = 1;
    check(Pnp(fdoDev, IRP_MN_START_DEVICE) == STATUS_INSUFFICIENT_RESOURCES, "the host's create failed: no memory");
    failHostCreate = 0;

    hostStartAnswer = RDCUCL_E_NOT_SUPPLIED;
    Reset();
    check(Pnp(fdoDev, IRP_MN_START_DEVICE) == STATUS_UNSUCCESSFUL, "an attach refused fails the start");
    check(hostsLive == 0 && strstr(trail, "hostdelete") != NULL, "the refused host deleted");
    hostStartAnswer = RDCUCL_E_GONE;
    check(Pnp(fdoDev, IRP_MN_START_DEVICE) == STATUS_NO_SUCH_DEVICE, "a device gone: no such device");
    hostStartAnswer = RDCUCL_OK;

    failThread = 1;
    Reset();
    check(Pnp(fdoDev, IRP_MN_START_DEVICE) == STATUS_INSUFFICIENT_RESOURCES, "no thread fails the start");
    check(hostsLive == 0 && strstr(trail, "hoststop hostdelete") != NULL, "the bound host stopped and deleted");
    failThread = 0;
    check(Fdo()->Host == NULL && Fdo()->Inst == NULL && Fdo()->UnitCount == 0, "nothing left by a failed start");
}

/* A drive's own settings (record 0046, section 4; question 1019): each
   start read, the attach then refused, so that nothing else of the start
   stands. */
static void StartRefused(void)
{
    check(Pnp(fdoDev, IRP_MN_START_DEVICE) == STATUS_UNSUCCESSFUL, "a start whose attach is refused");
}

static void TestFieldSettings(void)
{
    static const char *names[] = {
        "RdcUsbUasMaxCommands", "RdcUsbUasFixedTag", "RdcUsbUasMaxPieceKB"
    };
    static const char *machineLogs[] = {
        "RdcUsbUasMaxCommands 3 (machine key)",
        "RdcUsbUasFixedTag 1 (machine key)",
        "RdcUsbUasMaxPieceKB 16 (machine key)"
    };
    static const char *deviceLogs[] = {
        "RdcUsbUasMaxCommands 1 (hardware key)",
        "RdcUsbUasFixedTag 0 (hardware key)",
        "RdcUsbUasMaxPieceKB 32 (hardware key)"
    };
    static const ULONG fromMachine[] = { 3, 1, 16 };
    static const ULONG fromDevice[] = { 1, 0, 32 };
    int oldVmm = platVmm;
    int mode, missing, i;

    machineCount = 3;
    for (mode = 0; mode < 2; mode++) {
        platVmm = mode;
        for (missing = 0; missing <= 3; missing++) {
            regCount = 0;
            machineQueries = 0;
            logText[0] = 0;
            for (i = 0; i < 3; i++) {
                RegValue(&machineValues[i], names[i], mode ? REG_BINARY : REG_DWORD, 4, fromMachine[i]);
                RegSet(i, i == missing ? NULL : names[i], REG_DWORD, 4, fromDevice[i]);
            }
            StartRefused();
            check(machineQueries == (missing < 3 ? 1 : 0), "only the absent switch queries Services");
            for (i = 0; i < 3; i++) {
                check(lastValueCopy[RDCUUAS_SET_MAX_COMMANDS + i] ==
                      (i == missing ? fromMachine[i] : fromDevice[i]), "each switch resolves independently");
                check(strstr(logText, i == missing ? machineLogs[i] : deviceLogs[i]) != NULL,
                      "startup reports each switch's source");
            }
        }

        RegSet(0, names[0], REG_BINARY, 2, 7);
        machineQueries = 0;
        logText[0] = 0;
        StartRefused();
        check(lastValueCopy[RDCUUAS_SET_MAX_COMMANDS] == 0 && machineQueries == 0 &&
              strstr(logText, "RdcUsbUasMaxCommands 0 (default)") != NULL,
              "a malformed device value takes the built-in default without fallback");

        failRegOpen = 1;
        machineQueries = 0;
        StartRefused();
        check(machineQueries == 3, "all field settings check Services if the device key cannot open");
        for (i = 0; i < 3; i++) {
            check(lastValueCopy[RDCUUAS_SET_MAX_COMMANDS + i] == fromMachine[i],
                  "machine switch applies with no device key");
        }
        failRegOpen = 0;
    }
    platVmm = oldVmm;
    regCount = 0;
    machineCount = 0;
    StartRefused();
    for (i = 0; i < 3; i++) {
        check(lastValueCopy[RDCUUAS_SET_MAX_COMMANDS + i] == 0, "both keys absent use the default");
    }
}

static void TestSettings(void)
{
    long before = allocated;

    hostStartAnswer = RDCUCL_E_NOT_SUPPLIED;
    regCount = 0;
    regOpens = 0;
    RegSet(0, "RdcUsbUasNoAtaPassThrough", REG_DWORD, 4, 1);
    RegSet(1, "RdcUsbUasFastReset", REG_BINARY, 4, 1);
    logText[0] = 0;
    StartRefused();
    check(regOpens == 1 && lastRegWhich == PLUGPLAY_REGKEY_DEVICE && lastRegDev == &busPdo,
          "the device's own key opened once, on the bus's device");
    check(lastValuesGiven && lastValueCopy[0] == 1 && lastValueCopy[1] == 1,
          "a REG_DWORD and a 4-byte REG_BINARY read as stored");
    check(!regKey.Open, "the key closed");
    check(strstr(logText, "rdcuasfd: setting RdcUsbUasNoAtaPassThrough 1") != NULL &&
          strstr(logText, "rdcuasfd: setting RdcUsbUasFastReset 1") != NULL, "the settings logged");
    /* each byte in its place: the host, not the front end, holds a value
       to its range */
    RegSet(0, "RdcUsbUasNoAtaPassThrough", REG_BINARY, 4, 0x01020304UL);
    StartRefused();
    check(lastValueCopy[0] == 0x01020304UL, "the four bytes in their order, given as stored");
    /* another type, another length: the default */
    RegSet(0, "RdcUsbUasNoAtaPassThrough", 1UL /* REG_SZ */, 4, 1);
    RegSet(1, "RdcUsbUasFastReset", REG_DWORD, 2, 1);
    StartRefused();
    check(lastValueCopy[0] == 0 && lastValueCopy[1] == 0, "a value of another type or length: the default");
    RegSet(1, "RdcUsbUasFastReset", REG_DWORD, 8, 1);
    StartRefused();
    check(lastValueCopy[1] == 0, "a value longer than 4 bytes: the default");
    /* absent */
    regCount = 0;
    StartRefused();
    check(lastValuesGiven && lastValueCopy[0] == 0 && lastValueCopy[1] == 0, "no value stored: the defaults");
    /* the key does not open */
    RegSet(0, "RdcUsbUasNoAtaPassThrough", REG_DWORD, 4, 1);
    failRegOpen = 1;
    StartRefused();
    check(lastValuesGiven && lastValueCopy[0] == 0 && !regKey.Open, "a key that does not open: the defaults");
    failRegOpen = 0;
    /* no memory for the values: none given, the host's defaults */
    failAlloc = 1;
    StartRefused();
    check(!lastValuesGiven, "no memory for the values: the host given none");
    failAlloc = 0;
    TestFieldSettings();
    hostStartAnswer = RDCUCL_OK;
    check(allocated == before, "the values freed after the host copied them");
}

static void TestStart(void)
{
    PDEVICE_OBJECT port;

    /* the system's own two SCSI ports (its IDE channels) hold 0 and 1 */
    takenNames[0] = "\\Device\\ScsiPort0";
    takenNames[1] = "\\Device\\ScsiPort1";
    configCounts.ScsiPort = 2;
    InfoUnits(2);
    invalidations = 0;
    logText[0] = 0;
    Reset();
    check(Pnp(fdoDev, IRP_MN_START_DEVICE) == STATUS_SUCCESS, "the start succeeds");
    check(strncmp(trail, "lowerstart hostcreate hoststart thread", 38) == 0, "the start passed down first, then the host and the thread");
    check(lastClass == &RdcuUasClass && lastValuesGiven && lastValueCopy[0] == 0 && lastValueCopy[1] == 0,
          "the engine's class table, its settings at their defaults with none stored");
    check(lastRegDev == &busPdo && lastRegWhich == PLUGPLAY_REGKEY_DEVICE && !regKey.Open,
          "the settings read from the device's own key on the bus's device, closed again");
    check(whCalls == 1 && ctlCalls == 0 && Fdo()->Serial[0] == 0 && Unit(0)->Serial[0] == 0,
          "a device with no serial's index: no string read, no serial (record 0046, section 5)");
    check(lastIfNumber == RDCUCL_WH_IF_MATCH && lastBindLower == &busPdo, "the interface left to the match, on the device below");
    check(Fdo()->UnitCount == 2 && Unit(0)->Present && Unit(1)->Present, "a device for each unit");
    check(Unit(0)->Lun == 0 && Unit(1)->Lun == 1, "the units' numbers");
    check(invalidations == 1, "the bus relations invalidated once");
    check(Fdo()->MaxTransfer == 65536 && Fdo()->Streamed, "the largest command and the transport kept");
    check(devicesAlive == 4, "the function device, its port number's device and two units");
    check((Unit(0)->Self->Flags & DO_DEVICE_INITIALIZING) == 0 && (Unit(0)->Self->Flags & DO_DIRECT_IO) != 0,
          "a unit's device ready, direct I/O");
    check(strcmp(Unit(0)->Self->Name, "\\Device\\RdcuUas1") == 0 && strcmp(Unit(1)->Self->Name, "\\Device\\RdcuUas2") == 0 &&
          Unit(0)->Self->Characteristics == FILE_DEVICE_SECURE_OPEN,
          "each unit's device named, its own security checked below its name (record 0046, section 6.3)");
    /* its own SCSI port number, the first free name (question 926) */
    port = NamedDevice("\\Device\\ScsiPort2");
    check(port != NULL && Fdo()->PortDev == port && Fdo()->PortNumber == 2,
          "the first SCSI port number no device has, held by name");
    check(port != NULL && ((UAS_PORT *)port->DeviceExtension)->Kind == UAS_FE_KIND_PORT &&
          ((UAS_PORT *)port->DeviceExtension)->Number == 2 && (port->Flags & DO_DEVICE_INITIALIZING) == 0,
          "the holder marked as such, ready");
    check(configCounts.ScsiPort == 3, "the count of SCSI ports raised past it (question 927)");
    check(strstr(logText, "rdcuasfd: SCSI port number 2") != NULL, "the number logged");
}

static void TestRelations(void)
{
    PIRP irp;
    PDEVICE_RELATIONS old;
    PDEVICE_RELATIONS rel;
    DEVICE_OBJECT other;

    memset(&other, 0, sizeof(other));
    irp = NewIrp(IRP_MJ_PNP, IRP_MN_QUERY_DEVICE_RELATIONS);
    irp->Stack[irp->Cur].Parameters.QueryDeviceRelations.Type = BusRelations;
    old = (PDEVICE_RELATIONS)ExAllocatePoolWithTag(PagedPool, sizeof(DEVICE_RELATIONS), 0);
    old->Count = 1;
    old->Objects[0] = &other;
    irp->IoStatus.Information = (ULONG_PTR)old;
    check(Send(fdoDev, irp) == STATUS_SUCCESS, "the bus relations answered");
    rel = (PDEVICE_RELATIONS)irp->IoStatus.Information;
    check(rel != NULL && rel->Count == 3 && rel->Objects[0] == &other && rel->Objects[1] == Unit(0)->Self &&
          rel->Objects[2] == Unit(1)->Self, "the units added to the list the request carried");
    check(lowerSaw == rel, "the list passed down");
    check(Unit(0)->Self->Refs == 1 && Unit(1)->Self->Refs == 1, "each unit referenced");
    Unit(0)->Self->Refs = 0;
    Unit(1)->Self->Refs = 0;
    ExFreePool(rel);
    free(irp);

    irp = NewIrp(IRP_MJ_PNP, IRP_MN_QUERY_DEVICE_RELATIONS);
    irp->Stack[irp->Cur].Parameters.QueryDeviceRelations.Type = RemovalRelations;
    (void)Send(fdoDev, irp);
    check(irp->IoStatus.Information == 0 && irp->Completed == 1, "other relations passed down untouched");
    free(irp);
}

/* The id an IRP answered, its NULs between strings shown as '|'; a list
   (multi) ends at two NULs, a single id at one. */
static const char *Wide(PIRP irp, char *out, int multi)
{
    WCHAR *w = (WCHAR *)irp->IoStatus.Information;
    int i;

    for (i = 0; w != NULL && i < 500 && (w[i] != 0 || (multi && w[i + 1] != 0)); i++) {
        out[i] = (char)(w[i] != 0 ? w[i] : '|');
    }
    out[i] = 0;
    return out;
}

static void QueryId(UAS_PDO *pdo, BUS_QUERY_ID_TYPE type, const char *want, const char *what)
{
    PIRP irp = NewIrp(IRP_MJ_PNP, IRP_MN_QUERY_ID);
    char text[512];

    irp->Stack[irp->Cur].Parameters.QueryId.IdType = type;
    check(Send(pdo->Self, irp) == STATUS_SUCCESS, what);
    check(strcmp(Wide(irp, text, type == BusQueryHardwareIDs || type == BusQueryCompatibleIDs), want) == 0, what);
    ExFreePool((PVOID)irp->IoStatus.Information);
    free(irp);
}

static void TestUnitPnp(void)
{
    PIRP irp;
    DEVICE_CAPABILITIES caps;
    PDEVICE_RELATIONS rel;
    char text[512];

    QueryId(Unit(0), BusQueryDeviceID, "RDCUUAS\\Disk&Ven_SanDisk&Prod_Extreme_Pro&Rev_1.00", "the device id");
    QueryId(Unit(0), BusQueryHardwareIDs,
            "RDCUUAS\\DiskSanDisk_Extreme_Pro_____1.00|RDCUUAS\\DiskSanDisk_Extreme_Pro_____|RDCUUAS\\DiskSanDisk_|USBSTOR\\GenDisk|GenDisk",
            "the hardware ids");
    QueryId(Unit(1), BusQueryCompatibleIDs, "RDCUUAS\\CdRom", "a CD unit's compatible id");
    QueryId(Unit(1), BusQueryInstanceID, "1", "the instance: the unit's number, no serial");

    irp = NewIrp(IRP_MJ_PNP, IRP_MN_QUERY_DEVICE_TEXT);
    irp->Stack[irp->Cur].Parameters.QueryDeviceText.DeviceTextType = DeviceTextDescription;
    check(Send(Unit(0)->Self, irp) == STATUS_SUCCESS, "the description");
    check(strcmp(Wide(irp, text, 0), "SanDisk Extreme Pro UAS Device") == 0, "the description's text");
    ExFreePool((PVOID)irp->IoStatus.Information);
    free(irp);

    irp = NewIrp(IRP_MJ_PNP, IRP_MN_QUERY_DEVICE_TEXT);
    irp->Stack[irp->Cur].Parameters.QueryDeviceText.DeviceTextType = DeviceTextLocationInformation;
    check(Send(Unit(0)->Self, irp) == STATUS_NOT_SUPPORTED && irp->IoStatus.Information == 0,
          "the location left with the status it came with");
    free(irp);

    memset(&caps, 0, sizeof(caps));
    caps.Version = 1;
    caps.Size = sizeof(caps);
    caps.UniqueID = TRUE;
    irp = NewIrp(IRP_MJ_PNP, IRP_MN_QUERY_CAPABILITIES);
    irp->Stack[irp->Cur].Parameters.DeviceCapabilities.Capabilities = &caps;
    check(Send(Unit(1)->Self, irp) == STATUS_SUCCESS, "the capabilities");
    check(!caps.UniqueID && caps.SurpriseRemovalOK && !caps.Removable && caps.Address == 1 && caps.UINumber == 1 &&
          caps.DeviceState[PowerSystemWorking] == PowerDeviceD0 && caps.DeviceState[PowerSystemHibernate] == PowerDeviceD3,
          "the capabilities' values");
    free(irp);
    caps.Version = 2;
    irp = NewIrp(IRP_MJ_PNP, IRP_MN_QUERY_CAPABILITIES);
    irp->Stack[irp->Cur].Parameters.DeviceCapabilities.Capabilities = &caps;
    check(Send(Unit(1)->Self, irp) == STATUS_UNSUCCESSFUL, "capabilities of another version refused");
    free(irp);

    irp = NewIrp(IRP_MJ_PNP, IRP_MN_QUERY_DEVICE_RELATIONS);
    irp->Stack[irp->Cur].Parameters.QueryDeviceRelations.Type = TargetDeviceRelation;
    check(Send(Unit(0)->Self, irp) == STATUS_SUCCESS, "the target relation");
    rel = (PDEVICE_RELATIONS)irp->IoStatus.Information;
    check(rel->Count == 1 && rel->Objects[0] == Unit(0)->Self && Unit(0)->Self->Refs == 1, "the unit itself, referenced");
    Unit(0)->Self->Refs = 0;
    ExFreePool(rel);
    free(irp);

    check(Pnp(Unit(0)->Self, IRP_MN_QUERY_RESOURCES) == STATUS_NOT_SUPPORTED, "another request keeps its status");
    check(Pnp(Unit(0)->Self, IRP_MN_QUERY_STOP_DEVICE) == STATUS_SUCCESS, "a query of a stop succeeds");
    opens = 0;
    check(Pnp(Unit(0)->Self, IRP_MN_START_DEVICE) == STATUS_SUCCESS && Pnp(Unit(1)->Self, IRP_MN_START_DEVICE) == STATUS_SUCCESS,
          "the units start");
    check(opens == 2 && Unit(0)->Started, "each unit opened in the engine");
}

static void TestExecute(void)
{
    TSRB *t;
    RDCUUAS_REQ *r;
    long before = allocated;

    /* through the MDL, at an offset */
    t = NewRead(4096, 1, 512);
    maps = 0;
    check(SendSrb(Unit(0), t) == STATUS_PENDING && t->Irp->Pending, "a command pending");
    r = Newest();
    check(r != NULL && submits > 0, "the command given to the engine");
    check(r != NULL && r->Buffer == t->Backing + 512 && maps == 1, "the data at the MDL's system address plus the offset");
    check(r != NULL && r->Lun == 0 && r->Length == 4096 && r->Direction == UAS_DIR_IN && r->TimeoutS == 10 &&
          r->Cdb[0] == 0x28 && r->CdbLength == 10 && r->SenseRoom == RDCUUAS_FM_SENSE, "the request's fields");
    check(t->Irp->Completed == 0, "not completed before the engine answers");
    EngDone(r, RDCUUAS_SRB_SUCCESS, 0, 0, 4096);
    check(t->Irp->Completed == 1 && t->Irp->IoStatus.Status == STATUS_SUCCESS && t->Irp->IoStatus.Information == 4096,
          "completed with success and the bytes moved");
    check(t->Srb.SrbStatus == RDCUUAS_SRB_SUCCESS && t->Srb.DataTransferLength == 4096, "the SRB's answer");
    check(allocated == before, "the record freed");
    FreeSrb(t);

    /* a paging read: the MDL has no address of its own (0) and the SRB's
       DataBuffer is that 0 plus its offset, here 0 (record 0037, section 14) */
    t = NewRead(4096, 1, 0);
    t->Mdl.Va = NULL;
    t->Srb.DataBuffer = NULL;
    maps = 0;
    logText[0] = 0;
    check(SendSrb(Unit(0), t) == STATUS_PENDING && strstr(logText, "refused") == NULL,
          "a read whose DataBuffer is 0 within its MDL taken, not refused");
    r = Newest();
    check(r != NULL && r->Buffer == t->Backing && r->Length == 4096 && maps == 1,
          "its data at the MDL's system address");
    if (r != NULL && r->Buffer == t->Backing && t->Irp->Completed == 0) {
        EngDone(r, RDCUUAS_SRB_SUCCESS, 0, 0, 4096);
    }
    check(t->Irp->IoStatus.Status == STATUS_SUCCESS && t->Srb.DataTransferLength == 4096, "the paging read answered");
    FreeSrb(t);
    /* with neither an MDL nor a DataBuffer, data is still refused */
    t = NewRead(512, 0, 0);
    t->Srb.DataBuffer = NULL;
    check(SendSrb(Unit(0), t) == STATUS_INVALID_DEVICE_REQUEST && t->Srb.SrbStatus == RDCUUAS_SRB_INVALID_REQUEST,
          "data with no MDL and no DataBuffer refused at once");
    FreeSrb(t);

    /* a mapped MDL is not mapped again */
    t = NewRead(512, 1, 0);
    t->Mdl.MdlFlags = MDL_MAPPED_TO_SYSTEM_VA;
    t->Mdl.MappedSystemVa = t->Backing + 16;
    maps = 0;
    (void)SendSrb(Unit(0), t);
    r = Newest();
    check(r->Buffer == t->Backing + 16 && maps == 0, "an MDL already mapped used as it is");
    /* an error with sense */
    memset(r->Sense, 0x70, 40);
    EngDone(r, RDCUUAS_SRB_ERROR | RDCUUAS_SRB_AUTOSENSE_VALID, 2, 40, 100);
    check(t->Irp->IoStatus.Status == STATUS_IO_DEVICE_ERROR && t->Irp->IoStatus.Information == 100,
          "an error: device error, the bytes moved");
    check(t->Srb.SrbStatus == (RDCUUAS_SRB_ERROR | RDCUUAS_SRB_AUTOSENSE_VALID) && t->Srb.ScsiStatus == 2 &&
          t->Srb.SenseInfoBufferLength == 32 && t->Sense[31] == 0x70, "the sense copied no further than the SRB's buffer");
    FreeSrb(t);

    /* no MDL */
    t = NewRead(512, 0, 0);
    (void)SendSrb(Unit(0), t);
    r = Newest();
    check(r->Buffer == t->Data, "no MDL: the SRB's own address");
    EngDone(r, RDCUUAS_SRB_DATA_OVERRUN, 0, 0, 100);
    check(t->Irp->IoStatus.Status == STATUS_SUCCESS && t->Srb.SrbStatus == RDCUUAS_SRB_DATA_OVERRUN,
          "a short transfer: success, the status unchanged");
    FreeSrb(t);

    /* timeout, aborted */
    t = NewRead(512, 0, 0);
    (void)SendSrb(Unit(0), t);
    EngDone(Newest(), RDCUUAS_SRB_TIMEOUT, 0, 0, 0);
    check(t->Irp->IoStatus.Status == STATUS_IO_TIMEOUT, "a timeout: the timeout status");
    FreeSrb(t);

    /* outside the MDL */
    t = NewRead(4096, 1, 4097);
    logText[0] = 0;
    check(SendSrb(Unit(0), t) == STATUS_INVALID_DEVICE_REQUEST && t->Srb.SrbStatus == RDCUUAS_SRB_INVALID_REQUEST &&
          t->Irp->Completed == 1, "data past the MDL refused at once");
    check(strstr(logText, "rdcuaspd: unit 0 refused data outside its MDL (opcode, length, MDL bytes) 00000028 "
                          "00001000 00002000") != NULL, "the refusal logged with its opcode and lengths (question 929)");
    FreeSrb(t);
    t = NewRead(16, 1, 0);
    t->Srb.DataBuffer = t->Data - 1;
    check(SendSrb(Unit(0), t) == STATUS_INVALID_DEVICE_REQUEST, "data before the MDL refused at once");
    FreeSrb(t);
    /* a mapping that fails */
    failMap = 1;
    t = NewRead(16, 1, 0);
    check(SendSrb(Unit(0), t) == STATUS_DEVICE_BUSY && t->Srb.SrbStatus == RDCUUAS_SRB_BUSY &&
          t->Irp->IoStatus.Status == STATUS_DEVICE_BUSY, "a failed mapping: busy at once");
    FreeSrb(t);
    failMap = 0;
    /* refused by the SRB part */
    t = NewRead(16, 0, 0);
    t->Srb.CdbLength = 17;
    logText[0] = 0;
    check(SendSrb(Unit(0), t) == STATUS_INVALID_DEVICE_REQUEST && t->Srb.SrbStatus == RDCUUAS_SRB_INVALID_REQUEST,
          "a CDB of 17 bytes refused at once");
    check(strstr(logText, "rdcuaspd: unit 0 refused command (opcode, flags, length) 00000028 ") != NULL,
          "the planner's refusal logged");
    FreeSrb(t);
    /* refused by the engine */
    submitAnswer = RDCUCL_E_PARAM;
    t = NewRead(16, 0, 0);
    logText[0] = 0;
    check(SendSrb(Unit(0), t) == STATUS_PENDING && t->Srb.SrbStatus == RDCUUAS_SRB_INVALID_REQUEST &&
          t->Irp->IoStatus.Status == STATUS_INVALID_DEVICE_REQUEST && t->Irp->Completed == 1, "a request the engine refuses");
    check(strstr(logText, "rdcuaspd: unit 0 refused command at the engine (opcode, status) 00000028 ") != NULL,
          "the engine's refusal logged");
    FreeSrb(t);
    submitAnswer = RDCUCL_E_GONE;
    t = NewRead(16, 0, 0);
    (void)SendSrb(Unit(0), t);
    check(t->Srb.SrbStatus == RDCUUAS_SRB_NO_DEVICE && t->Irp->IoStatus.Status == STATUS_NO_SUCH_DEVICE,
          "a request the engine takes no more");
    FreeSrb(t);
    submitAnswer = RDCUCL_OK;
    /* no memory for the record */
    failAlloc = 1;
    t = NewRead(16, 0, 0);
    check(SendSrb(Unit(0), t) == STATUS_DEVICE_BUSY && t->Srb.SrbStatus == RDCUUAS_SRB_BUSY, "no record: busy");
    FreeSrb(t);
    failAlloc = 0;
    check(allocated == before && engN == 0 && Fdo()->Users == 0, "nothing left by the commands");
}

static void TestHold(void)
{
    TSRB *a;
    TSRB *b;
    TSRB *c;
    TSRB *lk;
    TSRB *ul;
    RDCUUAS_REQ *ra;
    RDCUUAS_REQ *rb;
    RDCUUAS_REQ *rc;

    /* accepted before the lock: the engine's from then on, which holds it
       too unless it has started (record 0046, section 2, closing record
       0037, section 7's difference); the test's engine started it */
    a = NewRead(16, 0, 0);
    (void)SendSrb(Unit(0), a);
    ra = Newest();
    check(ra != NULL && (ra->Flags & RDCUUAS_RF_PAST_HOLD) == 0, "a request without the bypass not past the hold");
    lk = NewSrb(SRB_FUNCTION_LOCK_QUEUE);
    holdCalls = 0;
    /* at DISPATCH_LEVEL, as a class driver may send it */
    curIrql = DISPATCH_LEVEL;
    check(SendSrb(Unit(0), lk) == STATUS_SUCCESS && lk->Srb.SrbStatus == RDCUUAS_SRB_SUCCESS, "the lock succeeds");
    curIrql = PASSIVE_LEVEL;
    check(holdCalls == 1 && lunHeld[0], "the lock given to the engine's hold of the unit");
    check(EngHas(ra), "a request accepted before the lock stays in the engine");
    b = NewRead(16, 0, 0);
    submits = 0;
    check(SendSrb(Unit(0), b) == STATUS_PENDING && submits == 1 && b->Irp->Completed == 0,
          "a request after the lock given to the engine, not ended");
    rb = NewestWaiting();
    check(rb != NULL && rb->Context != NULL && EngWaiting(rb), "the engine's hold keeps it");
    c = NewRead(16, 0, 0);
    c->Srb.SrbFlags |= SRB_FLAGS_BYPASS_LOCKED_QUEUE;
    starts = 0;
    (void)SendSrb(Unit(0), c);
    rc = Newest();
    check(starts == 1 && rc != NULL && rc != ra && (rc->Flags & RDCUUAS_RF_PAST_HOLD) != 0,
          "a request with the bypass carried past the hold and started");
    EngDone(rc, RDCUUAS_SRB_SUCCESS, 0, 0, 16);
    check(c->Irp->Completed == 1, "the bypass command completed");
    EngDone(ra, RDCUUAS_SRB_SUCCESS, 0, 0, 16);
    check(a->Irp->Completed == 1, "the request accepted before the lock completed");
    ul = NewSrb(SRB_FUNCTION_UNLOCK_QUEUE);
    releaseCalls = 0;
    starts = 0;
    curIrql = DISPATCH_LEVEL;
    check(SendSrb(Unit(0), ul) == STATUS_SUCCESS && releaseCalls == 1 && !lunHeld[0],
          "the unlock given to the engine's release, at DISPATCH_LEVEL");
    curIrql = PASSIVE_LEVEL;
    check(starts == 1 && startLog[0] == rb && b->Irp->Completed == 0, "the held request started by the release");
    EngDone(rb, RDCUUAS_SRB_SUCCESS, 0, 0, 16);
    check(b->Irp->Completed == 1, "the held request completed after the unlock");
    FreeSrb(ul);
    /* the engine's refusals of a hold */
    holdAnswer = RDCUCL_E_PARAM;
    ul = NewSrb(SRB_FUNCTION_LOCK_QUEUE);
    check(SendSrb(Unit(0), ul) == STATUS_INVALID_DEVICE_REQUEST && ul->Srb.SrbStatus == RDCUUAS_SRB_INVALID_REQUEST,
          "a hold the engine refuses for its unit: invalid request");
    FreeSrb(ul);
    holdAnswer = RDCUCL_E_GONE;
    ul = NewSrb(SRB_FUNCTION_UNLOCK_QUEUE);
    check(SendSrb(Unit(0), ul) == STATUS_NO_SUCH_DEVICE && ul->Srb.SrbStatus == RDCUUAS_SRB_NO_DEVICE,
          "a release the engine refuses as gone: no device");
    holdAnswer = RDCUCL_OK;
    /* nothing of this test left in the engine before its records are
       freed, so that a hold not kept fails here and not later on freed
       memory */
    check(engN == 0 && engW == 0, "nothing left in the engine after the hold's test");
    while (engN != 0) {
        EngDone(engQ[0], RDCUUAS_SRB_SUCCESS, 0, 0, 0);
    }
    EngEndWaiting(-1, RDCUUAS_SRB_SUCCESS);
    FreeSrb(a);
    FreeSrb(b);
    FreeSrb(c);
    FreeSrb(lk);
    FreeSrb(ul);
}

static void TestAbort(void)
{
    TSRB *v;
    TSRB *ab;
    TSRB *lk;
    TSRB *ul;
    long before = allocated;

    /* a victim the engine holds: on the thread */
    v = NewRead(16, 0, 0);
    (void)SendSrb(Unit(0), v);
    ab = NewSrb(SRB_FUNCTION_ABORT_COMMAND);
    ab->Srb.NextSrb = &v->Srb;
    aborts = 0;
    check(SendSrb(Unit(0), ab) == STATUS_PENDING && aborts == 0, "an abort given to the thread");
    RunThreads();
    check(aborts == 1 && v->Irp->Completed == 1 && v->Irp->IoStatus.Status == STATUS_CANCELLED,
          "the victim aborted: cancelled");
    check(ab->Irp->Completed == 1 && ab->Srb.SrbStatus == RDCUUAS_SRB_SUCCESS && ab->Irp->IoStatus.Status == STATUS_SUCCESS,
          "the abort succeeded");
    check(allocated == before, "the victim's and the abort's records freed");
    FreeSrb(v);
    FreeSrb(ab);

    /* not found */
    v = NewRead(16, 0, 0);
    ab = NewSrb(SRB_FUNCTION_ABORT_COMMAND);
    ab->Srb.NextSrb = &v->Srb;
    check(SendSrb(Unit(0), ab) == STATUS_INVALID_DEVICE_REQUEST && ab->Srb.SrbStatus == RDCUUAS_SRB_ABORT_FAILED,
          "an abort of no request the unit has: abort failed");
    FreeSrb(ab);
    /* no SRB named (record 0046, section 3) */
    ab = NewSrb(SRB_FUNCTION_ABORT_COMMAND);
    ab->Srb.NextSrb = NULL;
    aborts = 0;
    check(SendSrb(Unit(0), ab) == STATUS_INVALID_DEVICE_REQUEST && ab->Srb.SrbStatus == RDCUUAS_SRB_ABORT_FAILED &&
          aborts == 0, "an abort that names no SRB: abort failed at once");
    FreeSrb(ab);

    /* a victim the engine's hold keeps: on the thread, ended ABORTED
       inside the engine's abort */
    lk = NewSrb(SRB_FUNCTION_LOCK_QUEUE);
    (void)SendSrb(Unit(0), lk);
    (void)SendSrb(Unit(0), v);
    check(EngWaiting(NewestWaiting()) && v->Irp->Completed == 0, "the victim kept by the hold");
    ab = NewSrb(SRB_FUNCTION_ABORT_COMMAND);
    ab->Srb.NextSrb = &v->Srb;
    aborts = 0;
    check(SendSrb(Unit(0), ab) == STATUS_PENDING, "an abort of a held request given to the thread");
    RunThreads();
    check(aborts == 1 && ab->Irp->Completed == 1 && ab->Srb.SrbStatus == RDCUUAS_SRB_SUCCESS,
          "the abort of a held request made by the engine, success");
    check(v->Irp->Completed == 1 && v->Srb.SrbStatus == RDCUUAS_SRB_ABORTED && v->Irp->IoStatus.Status == STATUS_CANCELLED,
          "the held request aborted");
    check(engW == 0, "nothing left in the engine's hold");
    ul = NewSrb(SRB_FUNCTION_UNLOCK_QUEUE);
    (void)SendSrb(Unit(0), ul);
    check(allocated == before, "nothing left by the aborts");
    /* nothing of this test left on the thread or in the engine before its
       records are freed (as TestHold) */
    check(engN == 0 && engW == 0 && Fdo()->WorkHead == NULL, "nothing left in the engine or on the thread after the aborts");
    RunThreads();
    while (engN != 0) {
        EngDone(engQ[0], RDCUUAS_SRB_SUCCESS, 0, 0, 0);
    }
    FreeSrb(v);
    FreeSrb(ab);
    FreeSrb(lk);
    FreeSrb(ul);
}

static void TestResetsAndFlush(void)
{
    TSRB *rs;
    TSRB *v;
    TSRB *v2;
    TSRB *lk;
    TSRB *fl;
    TSRB *ul;
    long before = allocated;

    rs = NewSrb(SRB_FUNCTION_RESET_DEVICE);
    resetLuns = 0;
    check(SendSrb(Unit(1), rs) == STATUS_PENDING && resetLuns == 0, "a reset given to the thread");
    RunThreads();
    check(resetLuns == 1 && heldCtl != NULL && heldCtl->Lun == 1, "the unit's reset asked for its unit");
    heldCtl->SrbStatus = RDCUUAS_SRB_SUCCESS;
    heldCtl->Complete(heldCtl);
    check(rs->Irp->Completed == 1 && rs->Srb.SrbStatus == RDCUUAS_SRB_SUCCESS, "the reset's outcome");
    FreeSrb(rs);

    rs = NewSrb(0x20);  /* SRB_FUNCTION_RESET_LOGICAL_UNIT */
    (void)SendSrb(Unit(0), rs);
    RunThreads();
    check(resetLuns == 2, "RESET_LOGICAL_UNIT to the unit's reset");
    heldCtl->SrbStatus = RDCUUAS_SRB_ERROR;
    heldCtl->Complete(heldCtl);
    check(rs->Srb.SrbStatus == RDCUUAS_SRB_ERROR && rs->Irp->IoStatus.Status == STATUS_INVALID_DEVICE_REQUEST,
          "a failed reset answered at once's way");
    FreeSrb(rs);

    rs = NewSrb(SRB_FUNCTION_RESET_BUS);
    resetDevs = 0;
    (void)SendSrb(Unit(0), rs);
    RunThreads();
    check(resetDevs == 1, "RESET_BUS to the device reset");
    heldCtl->SrbStatus = RDCUUAS_SRB_SUCCESS;
    heldCtl->Complete(heldCtl);
    FreeSrb(rs);

    /* the flush: the engine's started and held requests */
    v = NewRead(16, 0, 0);
    (void)SendSrb(Unit(0), v);
    lk = NewSrb(SRB_FUNCTION_LOCK_QUEUE);
    (void)SendSrb(Unit(0), lk);
    v2 = NewRead(16, 0, 0);
    (void)SendSrb(Unit(0), v2);
    fl = NewSrb(SRB_FUNCTION_FLUSH_QUEUE);
    flushes = 0;
    check(SendSrb(Unit(0), fl) == STATUS_PENDING, "a flush given to the thread");
    RunThreads();
    check(flushes == 1 && fl->Srb.SrbStatus == RDCUUAS_SRB_SUCCESS, "the flush made");
    check(v->Srb.SrbStatus == RDCUUAS_SRB_REQUEST_FLUSHED && v2->Srb.SrbStatus == RDCUUAS_SRB_REQUEST_FLUSHED &&
          v2->Irp->IoStatus.Status == STATUS_CANCELLED, "the engine's and the held request flushed");
    ul = NewSrb(SRB_FUNCTION_UNLOCK_QUEUE);
    (void)SendSrb(Unit(0), ul);
    check(allocated == before, "nothing left by the resets and the flush");
    FreeSrb(v);
    FreeSrb(v2);
    FreeSrb(lk);
    FreeSrb(fl);
    FreeSrb(ul);
}

static void TestOtherSrbs(void)
{
    TSRB *t;
    TSRB *t2;

    t = NewSrb(SRB_FUNCTION_CLAIM_DEVICE);
    check(SendSrb(Unit(0), t) == STATUS_SUCCESS && t->Srb.DataBuffer == Unit(0)->Self, "a claim: the unit's device");
    t2 = NewSrb(SRB_FUNCTION_CLAIM_DEVICE);
    check(SendSrb(Unit(0), t2) == STATUS_DEVICE_BUSY && t2->Srb.SrbStatus == RDCUUAS_SRB_BUSY, "one claimant");
    FreeSrb(t2);
    t2 = NewSrb(SRB_FUNCTION_RELEASE_DEVICE);
    check(SendSrb(Unit(0), t2) == STATUS_SUCCESS && !Unit(0)->Claimed, "the claim released");
    FreeSrb(t2);
    FreeSrb(t);
    t = NewSrb(SRB_FUNCTION_RELEASE_QUEUE);
    check(SendSrb(Unit(0), t) == STATUS_SUCCESS, "the queue released: success");
    FreeSrb(t);
    t = NewSrb(SRB_FUNCTION_FLUSH);
    check(SendSrb(Unit(0), t) == STATUS_SUCCESS, "a flush of the cache: success");
    FreeSrb(t);
    t = NewSrb(SRB_FUNCTION_SHUTDOWN);
    check(SendSrb(Unit(0), t) == STATUS_SUCCESS, "a shutdown: success");
    FreeSrb(t);
    t = NewSrb(SRB_FUNCTION_IO_CONTROL);
    logText[0] = 0;
    check(SendSrb(Unit(0), t) == STATUS_INVALID_DEVICE_REQUEST && t->Srb.SrbStatus == RDCUUAS_SRB_INVALID_REQUEST,
          "another function refused");
    check(strstr(logText, "rdcuaspd: unit 0 refused SRB function 00000002 ") != NULL, "the SRB function logged");
    FreeSrb(t);
    t = NewSrb(SRB_FUNCTION_EXECUTE_SCSI);
    t->Irp->Stack[t->Irp->Cur].Parameters.Scsi.Srb = NULL;
    check(SendSrb(Unit(0), t) == STATUS_INVALID_PARAMETER, "no SRB: invalid parameter");
    FreeSrb(t);
}

static NTSTATUS Control(UAS_PDO *pdo, ULONG code, PVOID buf, ULONG inLen, ULONG outLen, ULONG_PTR *got)
{
    PIRP irp = NewIrp(IRP_MJ_DEVICE_CONTROL, 0);
    NTSTATUS s;

    irp->Stack[irp->Cur].Parameters.DeviceIoControl.IoControlCode = code;
    irp->Stack[irp->Cur].Parameters.DeviceIoControl.InputBufferLength = inLen;
    irp->Stack[irp->Cur].Parameters.DeviceIoControl.OutputBufferLength = outLen;
    irp->AssociatedIrp.SystemBuffer = buf;
    s = Send(pdo->Self, irp);
    *got = irp->IoStatus.Information;
    check(irp->Completed == 1, "a device control completed once");
    free(irp);
    return s;
}

static void TestControl(void)
{
    union { STORAGE_PROPERTY_QUERY q; STORAGE_DEVICE_DESCRIPTOR d; STORAGE_ADAPTER_DESCRIPTOR a;
            SCSI_ADDRESS s; UCHAR b[256]; } u;
    ULONG_PTR got;

    memset(&u, 0, sizeof(u));
    u.q.PropertyId = StorageDeviceProperty;
    u.q.QueryType = PropertyStandardQuery;
    check(Control(Unit(1), IOCTL_STORAGE_QUERY_PROPERTY, &u, sizeof(u.q), sizeof(STORAGE_DESCRIPTOR_HEADER), &got) ==
          STATUS_SUCCESS && got == sizeof(STORAGE_DESCRIPTOR_HEADER), "the device property's header alone");
    check(u.d.Size > sizeof(STORAGE_DEVICE_DESCRIPTOR), "the header's size names the whole");
    memset(&u, 0, sizeof(u));
    u.q.PropertyId = StorageDeviceProperty;
    check(Control(Unit(1), IOCTL_STORAGE_QUERY_PROPERTY, &u, sizeof(u.q), sizeof(u), &got) == STATUS_SUCCESS &&
          got == u.d.Size, "the whole device property");
    check(u.d.DeviceType == 5 && u.d.BusType == BusTypeUsb && u.d.CommandQueueing && u.d.SerialNumberOffset == 0 &&
          u.d.RawPropertiesLength == 36, "the device property's fields");
    check(strcmp((char *)u.b + u.d.VendorIdOffset, "SanDisk ") == 0 &&
          strcmp((char *)u.b + u.d.ProductIdOffset, "Extreme Pro     ") == 0 &&
          strcmp((char *)u.b + u.d.ProductRevisionOffset, "1.00") == 0, "the vendor, product and revision");
    memset(&u, 0, sizeof(u));
    u.q.PropertyId = StorageAdapterProperty;
    check(Control(Unit(0), IOCTL_STORAGE_QUERY_PROPERTY, &u, sizeof(u.q), sizeof(u), &got) == STATUS_SUCCESS &&
          got == sizeof(STORAGE_ADAPTER_DESCRIPTOR), "the adapter property");
    check(u.a.MaximumTransferLength == 65536 && u.a.MaximumPhysicalPages == 17 && u.a.BusType == BusTypeUsb &&
          u.a.CommandQueueing, "the adapter property's fields");
    memset(&u, 0, sizeof(u));
    u.q.PropertyId = StorageAdapterProperty;
    u.q.QueryType = PropertyExistsQuery;
    check(Control(Unit(0), IOCTL_STORAGE_QUERY_PROPERTY, &u, sizeof(u.q), sizeof(u), &got) == STATUS_SUCCESS && got == 0,
          "a query whether it exists");
    u.q.PropertyId = (STORAGE_PROPERTY_ID)7;
    u.q.QueryType = PropertyStandardQuery;
    check(Control(Unit(0), IOCTL_STORAGE_QUERY_PROPERTY, &u, sizeof(u.q), sizeof(u), &got) == STATUS_NOT_SUPPORTED,
          "another property not supported");
    u.q.PropertyId = StorageDeviceProperty;
    /* one byte: shorter than the query's head with any enum size */
    check(Control(Unit(0), IOCTL_STORAGE_QUERY_PROPERTY, &u, 1, sizeof(u), &got) == STATUS_INFO_LENGTH_MISMATCH,
          "a short query refused");
    memset(&u, 0, sizeof(u));
    u.q.PropertyId = StorageDeviceProperty;
    check(Control(Unit(0), IOCTL_STORAGE_QUERY_PROPERTY, &u, sizeof(u.q), 4, &got) == STATUS_INFO_LENGTH_MISMATCH,
          "no room for the header refused");
    memset(&u, 0, sizeof(u));
    check(Control(Unit(1), IOCTL_SCSI_GET_ADDRESS, &u, 0, sizeof(SCSI_ADDRESS), &got) == STATUS_SUCCESS &&
          got == sizeof(SCSI_ADDRESS) && u.s.Lun == 1 && u.s.Length == sizeof(SCSI_ADDRESS) &&
          u.s.PortNumber == 2 && u.s.PathId == 0 && u.s.TargetId == 0,
          "the SCSI address: the function device's own port number, the unit's number");
    {
        PIRP irp = NewIrp(IRP_MJ_DEVICE_CONTROL, 0);

        check(Fdo()->PortDev != NULL && Send(Fdo()->PortDev, irp) == STATUS_INVALID_DEVICE_REQUEST &&
              irp->Completed == 1, "the port number's holder takes no request");
        free(irp);
    }
    check(Control(Unit(1), IOCTL_SCSI_GET_ADDRESS, &u, 0, 2, &got) == STATUS_BUFFER_TOO_SMALL, "no room for the address");
    logText[0] = 0;
    check(Control(Unit(1), 0x00070000UL, &u, 0, sizeof(u), &got) == STATUS_INVALID_DEVICE_REQUEST &&
          strstr(logText, "rdcuaspd: unit 1 refused device control (code, in, out) 00070000 ") != NULL,
          "an unknown device control logged with its code (question 929)");
    /* the 64th logged, the 65th not, the count held at 64 */
    Unit(1)->Refusals = UAS_REFUSALS_LOGGED - 1;
    logText[0] = 0;
    check(Control(Unit(1), 0x00070000UL, &u, 0, sizeof(u), &got) == STATUS_INVALID_DEVICE_REQUEST &&
          strstr(logText, "refused") != NULL && Unit(1)->Refusals == UAS_REFUSALS_LOGGED, "the 64th refusal logged");
    logText[0] = 0;
    check(Control(Unit(1), 0x00070000UL, &u, 0, sizeof(u), &got) == STATUS_INVALID_DEVICE_REQUEST &&
          strstr(logText, "refused") == NULL, "no line past the unit's first 64 refusals, the request still refused");
    check(Control(Unit(1), 0x00070000UL, &u, 0, sizeof(u), &got) == STATUS_INVALID_DEVICE_REQUEST &&
          strstr(logText, "refused") == NULL && Unit(1)->Refusals == UAS_REFUSALS_LOGGED,
          "the count held at 64, never past it, so it cannot wrap");
    Unit(1)->Refusals = 0;
    /* a property query not taken, logged */
    memset(&u, 0, sizeof(u));
    u.q.PropertyId = (STORAGE_PROPERTY_ID)7;
    u.q.QueryType = PropertyStandardQuery;
    logText[0] = 0;
    check(Control(Unit(1), IOCTL_STORAGE_QUERY_PROPERTY, &u, sizeof(u.q), sizeof(u), &got) == STATUS_NOT_SUPPORTED &&
          strstr(logText, "rdcuaspd: unit 1 refused property query (property, type) 00000007 00000000") != NULL,
          "a property not taken logged");
    memset(&u, 0, sizeof(u));
    u.q.PropertyId = StorageDeviceProperty;
    u.q.QueryType = (STORAGE_QUERY_TYPE)2;
    logText[0] = 0;
    check(Control(Unit(1), IOCTL_STORAGE_QUERY_PROPERTY, &u, sizeof(u.q), sizeof(u), &got) == STATUS_NOT_SUPPORTED &&
          strstr(logText, "rdcuaspd: unit 1 refused property query (property, type) 00000000 00000002") != NULL,
          "a query type not taken logged");
}

/* ------------------------------------------------------------------ */
/* Pass-through and SMART (record 0046, section 6)                    */
/* ------------------------------------------------------------------ */

/* The test's layout of a request: the 32-bit one on x86, and on amd64 the
   native one, the request a driver's (kernel mode), unless asked for a
   process's 32-bit one. */
#if defined(_WIN64)
#define PT_NATIVE 1
#else
#define PT_NATIVE 0
#endif
static UCHAR ptBuf[2][1024];
static int ptNext;
static UCHAR ptUser[4096];
static PIRP keptPt[3];

static void Put32(UCHAR *p, ULONG v)
{
    p[0] = (UCHAR)v;
    p[1] = (UCHAR)(v >> 8);
    p[2] = (UCHAR)(v >> 16);
    p[3] = (UCHAR)(v >> 24);
}

static ULONG Get32(const UCHAR *p)
{
    return (ULONG)p[0] | ((ULONG)p[1] << 8) | ((ULONG)p[2] << 16) | ((ULONG)p[3] << 24);
}

/* A SCSI pass-through of one CDB byte op (6 bytes), data in or out of
   length bytes at 100 (buffered) or in ptUser (direct), 32 bytes of sense
   at 64, a timeout of 10 s; native picks the 64-bit layout. */
static void Spt(UCHAR *b, int native, UCHAR op, ULONG dataIn, ULONG length, int direct)
{
    ULONG hs = native ? 56 : 44;
    ULONG_PTR a = (ULONG_PTR)ptUser;

    memset(b, 0, 1024);
    b[0] = (UCHAR)hs;
    b[6] = 6;
    b[7] = 32;
    b[8] = (UCHAR)dataIn;
    Put32(b + 12, length);
    Put32(b + 16, 10);
    if (direct) {
        Put32(b + (native ? 24 : 20), (ULONG)a);
#if defined(_WIN64)
        if (native) {
            Put32(b + 28, (ULONG)(a >> 32));
        }
#endif
    } else {
        Put32(b + (native ? 24 : 20), 100);
    }
    Put32(b + (native ? 32 : 24), 64);
    b[native ? 36 : 28] = op;
    b[(native ? 36 : 28) + 4] = (UCHAR)length;
}

/* An IRP of a device control on the system buffer ptBuf[ptNext], sent by a
   process of this thread (direct) or as the layout asks. */
static PIRP PtIrp(ULONG code, UCHAR op, ULONG dataIn, ULONG length, int direct, int native)
{
    PIRP irp = NewIrp(IRP_MJ_DEVICE_CONTROL, 0);
    UCHAR *b = ptBuf[ptNext];

    ptNext ^= 1;
    Spt(b, native, op, dataIn, length, direct);
    irp->AssociatedIrp.SystemBuffer = b;
    irp->Stack[irp->Cur].Parameters.DeviceIoControl.IoControlCode = code;
    irp->Stack[irp->Cur].Parameters.DeviceIoControl.InputBufferLength = native ? 56 : 44;
    irp->Stack[irp->Cur].Parameters.DeviceIoControl.OutputBufferLength = 400;
    /* a process's 32-bit request on amd64, a driver's native one */
    irp->RequestorMode = (KPROCESSOR_MODE)(native ? KernelMode : UserMode);
    irp->Tail.Overlay.Thread = &curThread;
    return irp;
}

/* The SMART envelope: SRB_IO_CONTROL with SCSIDISK, then the payload. */
static PIRP SmartIrp(ULONG control, UCHAR command, UCHAR feature, ULONG outLength)
{
    PIRP irp = NewIrp(IRP_MJ_DEVICE_CONTROL, 0);
    UCHAR *b = ptBuf[ptNext];

    ptNext ^= 1;
    memset(b, 0, 1024);
    Put32(b, 28);
    memcpy(b + 4, "SCSIDISK", 8);
    Put32(b + 12, 10);
    Put32(b + 16, control);
    Put32(b + 24, outLength - 28);
    /* SENDCMDINPARAMS: cBufferSize, the IDEREGS, the drive number */
    Put32(b + 28, 512);
    b[32] = feature;
    b[33] = 1;
    b[34] = 1;
    b[35] = 0x4F;
    b[36] = 0xC2;
    b[37] = 0xA0;
    b[38] = command;
    irp->AssociatedIrp.SystemBuffer = b;
    irp->Stack[irp->Cur].Parameters.DeviceIoControl.IoControlCode = IOCTL_SCSI_MINIPORT;
    irp->Stack[irp->Cur].Parameters.DeviceIoControl.InputBufferLength = 28 + 32;
    irp->Stack[irp->Cur].Parameters.DeviceIoControl.OutputBufferLength = outLength;
    return irp;
}

/* An ATA pass-through of IDENTIFY DEVICE, 512 bytes in, at 100 or in
   ptUser (the direct form). */
static PIRP AtaIrp(ULONG code, int native)
{
    PIRP irp = PtIrp(code, 0, 0, 0, 0, native);
    UCHAR *b = (UCHAR *)irp->AssociatedIrp.SystemBuffer;
    ULONG_PTR a = (ULONG_PTR)ptUser;

    memset(b, 0, 1024);
    b[0] = (UCHAR)(native ? 48 : 40);
    b[2] = 0x02;                        /* AtaFlags: data in */
    Put32(b + 8, 512);
    Put32(b + 12, 5);
    if (code == IOCTL_ATA_PASS_THROUGH_DIRECT) {
        Put32(b + (native ? 24 : 20), (ULONG)a);
#if defined(_WIN64)
        if (native) {
            Put32(b + 28, (ULONG)(a >> 32));
        }
#endif
    } else {
        Put32(b + (native ? 24 : 20), 100);
    }
    b[(native ? 40 : 32) + 5] = 0xA0;   /* the device */
    b[(native ? 40 : 32) + 6] = 0xEC;   /* IDENTIFY DEVICE */
    irp->Stack[irp->Cur].Parameters.DeviceIoControl.InputBufferLength = native ? 48 : 40;
    irp->Stack[irp->Cur].Parameters.DeviceIoControl.OutputBufferLength = 612;
    return irp;
}

static RDCUUAS_STATS statsAnswer;
static RDCUUAS_FAILS failsAnswer;
static int failsReads;

void RdcuUasStats(RDCUCL_INST *inst, RDCUUAS_STATS *stats)
{
    check(inst == &theInst, "the counters of the instance");
    *stats = statsAnswer;
}

void RdcuUasFailures(RDCUCL_INST *inst, RDCUUAS_FAILS *fails)
{
    check(inst == &theInst, "the failure ring of the instance");
    check(locksHeld == 0, "the ring read with no spin lock held");
    failsReads++;
    *fails = failsAnswer;
}

/* Dispatch at the PDO and inspect the request handed to the engine. */
static void TestOpticalTimeout(void)
{
    PIRP irp;
    UCHAR *b;
    RDCUUAS_REQ *r;
    TSRB *t;
    unsigned i;
    unsigned at = PT_NATIVE ? 36 : 28;

    for (i = 0; i < 3; ++i) {
        irp = PtIrp(i == 1 ? IOCTL_SCSI_PASS_THROUGH_DIRECT : IOCTL_SCSI_PASS_THROUGH,
                    0x5B, 2, 0, i == 1, PT_NATIVE);
        b = (UCHAR *)irp->AssociatedIrp.SystemBuffer;
        b[6] = 10;
        b[at + 2] = 2;
        Put32(b + 16, 480);
        check(Send(Unit(i == 2 ? 0 : 1)->Self, irp) == STATUS_PENDING, "optical CLOSE submitted");
        r = Newest();
        check(r->TimeoutS == (i == 2 ? 120UL : 480UL),
              "buffered and direct optical CLOSE retain 480 seconds, disk keeps 120");
        check(r->CdbLength == 10 && memcmp(r->Cdb, b + at, 10) == 0, "CLOSE CDB unchanged");
        EngDone(r, RDCUUAS_SRB_SUCCESS, 0, 0, 0);
        check(irp->Completed == 1 && Get32(b + 16) == 480, "CLOSE caller timeout unchanged");
        free(irp);
    }
    for (i = 0; i < 4; ++i) {
        t = NewSrb(SRB_FUNCTION_EXECUTE_SCSI);
        t->Srb.CdbLength = 10;
        t->Srb.Cdb[0] = (UCHAR)(i == 0 ? 0x35 : 0x43);
        t->Srb.TimeOutValue = i == 0 ? 260UL : (i == 1 ? 360UL : 361UL);
        check(SendSrb(Unit(i == 3 ? 0 : 1), t) == STATUS_PENDING, "native optical SRB submitted");
        r = Newest();
        check(r->TimeoutS == (i == 0 ? 260UL : (i == 3 ? 361UL : 360UL)),
              "native writer keeps 260 seconds and clamps 361 only on optical");
        EngDone(r, RDCUUAS_SRB_SUCCESS, 0, 0, 0);
        FreeSrb(t);
    }
}

/* Inspect both SPTI layouts after validation and native writer SRBs. */
static void TestOpticalForms(void)
{
    static const UCHAR op[] = { 0x43, 0x51, 0x43, 0x43, 0xA1, 0x5B };
    static const ULONG caller[] = { 240, 240, 360, 361, 9600, 0 };
    static const ULONG chosen[] = { 240, 240, 360, 360, 9600, 30 };
    unsigned i, direct;
    unsigned at = PT_NATIVE ? 36 : 28;
    PIRP irp;
    UCHAR *b;
    RDCUUAS_REQ *r;
    TSRB *t;

    for (direct = 0; direct < 2; ++direct) {
        for (i = 0; i < sizeof(op); ++i) {
            irp = PtIrp(direct ? IOCTL_SCSI_PASS_THROUGH_DIRECT : IOCTL_SCSI_PASS_THROUGH,
                        op[i], 2, 0, (int)direct, PT_NATIVE);
            b = (UCHAR *)irp->AssociatedIrp.SystemBuffer;
            b[6] = (UCHAR)(op[i] == 0xA1 ? 12 : 10);
            if (op[i] == 0xA1) {
                b[at + 1] = 1;    /* partial BLANK, nonzero starting address */
                b[at + 2] = 0x20;
            }
            Put32(b + 16, caller[i]);
            check(Send(Unit(1)->Self, irp) == STATUS_PENDING, "optical form submitted");
            r = Newest();
            check(r->TimeoutS == chosen[i] && (r->Flags & RDCUUAS_RF_NT_OPTICAL) != 0 &&
                  memcmp(r->Cdb, b + at, b[6]) == 0, "SPTI form budget and unchanged CDB");
            EngDone(r, RDCUUAS_SRB_SUCCESS, 0, 0, 0);
            check(irp->Completed == 1 && Get32(b + 16) == caller[i], "SPTI header timeout unchanged");
            free(irp);
        }
    }
    for (i = 0; i < 2; ++i) {
        t = NewSrb(SRB_FUNCTION_EXECUTE_SCSI);
        t->Srb.CdbLength = 10;
        t->Srb.Cdb[0] = (UCHAR)(i == 0 ? 0x2A : 0x43);
        t->Srb.TimeOutValue = 260;
        t->Srb.DataTransferLength = 16;
        t->Srb.DataBuffer = t->Data;
        t->Srb.SrbFlags = (i == 0 ? SRB_FLAGS_DATA_OUT : SRB_FLAGS_DATA_IN);
        if (i == 0) {
            t->Irp->Flags |= IRP_PAGING_IO;
        }
        check(SendSrb(Unit(1), t) == STATUS_PENDING, "ordinary native writer SRB submitted");
        check((Newest()->Flags & RDCUUAS_RF_PAGING) == (i == 0 ? RDCUUAS_RF_PAGING : 0),
              "paging flag follows native IRP");
        r = Newest();
        check(r->TimeoutS == 260 && r->Length == 16 && r->Buffer == t->Data,
              "native WRITE and READ TOC retain 260 seconds and caller mapping");
        EngDone(r, RDCUUAS_SRB_SUCCESS, 0, 0, 16);
        FreeSrb(t);
    }
}

/* A direct FORMAT's classification never takes ownership of its data. */
static void TestOpticalDirectCancel(void)
{
    static const UCHAR format[] = { 0, 0, 0, 8, 0, 0, 0, 0, 0x98, 0, 0, 0 };
    PIRP irp = PtIrp(IOCTL_SCSI_PASS_THROUGH_DIRECT, 0x04, 0, sizeof(format), 1, PT_NATIVE);
    UCHAR *b = (UCHAR *)irp->AssociatedIrp.SystemBuffer;
    RDCUUAS_REQ *r;
    int prior = mdlsLocked;

    b[6] = 6;
    b[(PT_NATIVE ? 36 : 28) + 1] = 0x11;
    Put32(b + 16, 20000);
    memcpy(ptUser, format, sizeof(format));
    check(Send(Unit(1)->Self, irp) == STATUS_PENDING, "direct FORMAT submitted");
    r = Newest();
    check(r->TimeoutS == 14400 && r->Buffer == ptUser && mdlsLocked == prior + 1 &&
          memcmp(r->Buffer, format, sizeof(format)) == 0, "FORMAT keeps the original mapped parameter list");
    (void)IoCancelIrp(irp);
    check(irp->Completed == 0 && mdlsLocked == prior + 1, "cancel cannot release a mapped FORMAT buffer");
    RunThreads();
    check(irp->Completed == 1 && irp->IoStatus.Status == STATUS_CANCELLED && mdlsLocked == prior,
          "FORMAT cancel unlocks pages after engine handback");
    free(irp);
}

/* On a live optical command, verify ownership at the PDO/engine seam. */
static void TestOpticalCancel(void)
{
    UAS_PDO *pdo = Unit(1);
    PIRP irp;
    PIRP query;
    RDCUUAS_REQ *r;
    UCHAR *b;
    int before;
    unsigned i;

    for (i = 0; i < 4; ++i) {
        irp = PtIrp(IOCTL_SCSI_PASS_THROUGH, 0x5B, 2, 0, 0, PT_NATIVE);
        b = (UCHAR *)irp->AssociatedIrp.SystemBuffer;
        b[6] = 10;
        Put32(b + 16, 480);
        irp->Cancel = (BOOLEAN)(i == 0);
        before = aborts;
        if (i == 3) {
            lunHeld[pdo->Lun] = 1;
        }
        check(Send(pdo->Self, irp) == STATUS_PENDING, "optical SPTI pending");
        if (i == 0 && irp->Completed != 0) {
            check(irp->IoStatus.Status == STATUS_CANCELLED && aborts == before,
                  "pre-cancelled SPTI never submits an abort");
        } else {
            r = i == 3 ? NewestWaiting() : Newest();
            if (i != 0) {
                query = NewIrp(IRP_MJ_POWER, IRP_MN_QUERY_POWER);
                query->Stack[query->Cur].Parameters.Power.Type = SystemPowerState;
                query->Stack[query->Cur].Parameters.Power.State.SystemState = PowerSystemSleeping3;
                check(Send(fdoDev, query) == STATUS_DEVICE_BUSY, "burn vetoes downward query power");
                free(query);
            }
            if (i == 1 || i == 3) {
                (void)IoCancelIrp(irp);
                check(irp->Completed == 0, "cancel leaves the pending IRP with the engine");
                RunThreads();
                check(aborts == before + 1 && irp->Completed == 1 &&
                      irp->IoStatus.Status == STATUS_CANCELLED, "SPTI abort completes only at engine handback");
            } else if (i == 2) {
                (void)IoCancelIrp(irp);
                EngDone(r, RDCUUAS_SRB_SUCCESS, 0, 0, 0);
                RunThreads();
                check(irp->Completed == 1 && irp->IoStatus.Status == STATUS_SUCCESS,
                      "real completion wins the cancel race");
            } else {
                check(FALSE, "pre-cancelled SPTI never submits");
            }
            if (!irp->Completed) {
                EngDone(r, RDCUUAS_SRB_SUCCESS, 0, 0, 0);
            }
        }
        free(irp);
        lunHeld[pdo->Lun] = 0;
    }
}

static void TestPassThrough(void)
{
    PIRP irp;
    RDCUUAS_REQ *r;
    UCHAR *b;
    long before = allocated;
    int native = PT_NATIVE;

    /* buffered SCSI: INQUIRY, 36 bytes in at 100 */
    irp = PtIrp(IOCTL_SCSI_PASS_THROUGH, 0x12, 1, 36, 0, native);
    b = (UCHAR *)irp->AssociatedIrp.SystemBuffer;
    b[300] = 0xCC;
    submits = 0;
    check(Send(Unit(0)->Self, irp) == STATUS_PENDING && irp->Pending && submits == 1, "a SCSI pass-through to the engine");
    check(b[300] == 0, "the output past the input zeroed");
    r = Newest();
    check(r != NULL && r->Cdb[0] == 0x12 && r->CdbLength == 6 && r->Length == 36 && r->Direction == UAS_DIR_IN &&
          r->Buffer == b + 100 && r->TimeoutS == 10 && r->Attribute == UAS_TASK_SIMPLE &&
          r->Flags == RDCUUAS_RF_PROGRAM && r->SenseRoom == RDCUUAS_FM_SENSE && r->Lun == 0,
          "its request: the plan's CDB, data in the system buffer, a program's (record 0037, section 17.3)");
    EngDone(r, RDCUUAS_SRB_SUCCESS, 0, 0, 36);
    check(irp->Completed == 1 && irp->IoStatus.Status == STATUS_SUCCESS && irp->IoStatus.Information == 136 &&
          Get32(b + 12) == 36 && b[2] == 0, "answered: the bytes moved, the information to the data's end");
    free(irp);

    /* a check condition with sense */
    irp = PtIrp(IOCTL_SCSI_PASS_THROUGH, 0x00, 0, 0, 0, native);
    b = (UCHAR *)irp->AssociatedIrp.SystemBuffer;
    (void)Send(Unit(0)->Self, irp);
    r = Newest();
    check(r->Direction == UAS_DIR_NONE && r->Length == 0 && r->Buffer == NULL, "no data: none given");
    memset(r->Sense, 0x70, 18);
    EngDone(r, RDCUUAS_SRB_ERROR | RDCUUAS_SRB_AUTOSENSE_VALID, 2, 18, 0);
    check(irp->IoStatus.Status == STATUS_SUCCESS && b[2] == 2 && b[7] == 18 && b[64] == 0x70 && b[81] == 0x70 &&
          b[82] == 0, "a check condition: its status and sense in the caller's buffer");
    free(irp);

    /* a transport failure */
    irp = PtIrp(IOCTL_SCSI_PASS_THROUGH, 0x00, 0, 0, 0, native);
    (void)Send(Unit(0)->Self, irp);
    EngDone(Newest(), RDCUUAS_SRB_TIMEOUT, 0, 0, 0);
    check(irp->IoStatus.Status == STATUS_IO_TIMEOUT && irp->IoStatus.Information == 0, "a timeout: the timeout status");
    free(irp);

    /* the header refused: short, a too-small output, a CDB the plan refuses */
    irp = PtIrp(IOCTL_SCSI_PASS_THROUGH, 0x12, 1, 36, 0, native);
    irp->Stack[irp->Cur].Parameters.DeviceIoControl.InputBufferLength = 10;
    logText[0] = 0;
    check(Send(Unit(0)->Self, irp) == STATUS_INVALID_PARAMETER && irp->Completed == 1 &&
          strstr(logText, "refused pass-through header") != NULL, "a short header refused, logged");
    free(irp);
    irp = PtIrp(IOCTL_SCSI_PASS_THROUGH, 0x12, 1, 36, 0, native);
    irp->Stack[irp->Cur].Parameters.DeviceIoControl.OutputBufferLength = 20;
    check(Send(Unit(0)->Self, irp) == STATUS_BUFFER_TOO_SMALL, "no room for the header back: too small");
    free(irp);
    irp = PtIrp(IOCTL_SCSI_PASS_THROUGH, 0x83, 0, 0, 0, native);
    check(Send(Unit(0)->Self, irp) == STATUS_INVALID_PARAMETER, "a command of other targets refused");
    free(irp);
    irp = PtIrp(IOCTL_SCSI_PASS_THROUGH_DIRECT, 0x28, 1, 65536UL * 4, 1, native);
    check(Send(Unit(0)->Self, irp) == STATUS_INVALID_PARAMETER && mdlsLive == 0,
          "more than the engine's largest command refused");
    free(irp);
    irp = PtIrp(IOCTL_SCSI_PASS_THROUGH, 0x12, 1, 36, 0, native);
    irp->AssociatedIrp.SystemBuffer = NULL;
    check(Send(Unit(0)->Self, irp) == STATUS_INVALID_PARAMETER, "no system buffer refused");
    free(irp);
#if defined(_WIN64)
    /* a process's request read in the 32-bit layout, a driver's natively */
    irp = PtIrp(IOCTL_SCSI_PASS_THROUGH, 0x00, 0, 0, 0, 0);
    irp->RequestorMode = KernelMode;
    check(Send(Unit(0)->Self, irp) == STATUS_INVALID_PARAMETER, "a driver's request not read in the 32-bit layout");
    free(irp);
    wow64 = FALSE;
    irp = PtIrp(IOCTL_SCSI_PASS_THROUGH, 0x00, 0, 0, 0, 0);
    check(Send(Unit(0)->Self, irp) == STATUS_INVALID_PARAMETER, "a 64-bit process's request not read in the 32-bit layout");
    free(irp);
    wow64 = TRUE;
    irp = PtIrp(IOCTL_SCSI_PASS_THROUGH, 0x00, 0, 0, 0, 0);
    check(Send(Unit(0)->Self, irp) == STATUS_PENDING, "a 32-bit process's request read in its layout");
    EngDone(Newest(), RDCUUAS_SRB_SUCCESS, 0, 0, 0);
    free(irp);
#endif

    /* direct, data in: the caller's pages locked for writing, mapped,
       unlocked at the answer */
    irp = PtIrp(IOCTL_SCSI_PASS_THROUGH_DIRECT, 0x28, 1, 512, 1, native);
    check(Send(Unit(0)->Self, irp) == STATUS_PENDING && mdlsLocked == 1 && lastLockOp == IoWriteAccess &&
          lastLockMode == irp->RequestorMode, "a direct read: the caller's pages locked for the device to write");
    r = Newest();
    check(r->Buffer == ptUser && r->Length == 512 && r->Direction == UAS_DIR_IN, "its data at the pages' system address");
    /* answered at DISPATCH_LEVEL, as a completion may be */
    curIrql = DISPATCH_LEVEL;
    EngDone(r, RDCUUAS_SRB_SUCCESS, 0, 0, 512);
    curIrql = PASSIVE_LEVEL;
    check(irp->IoStatus.Status == STATUS_SUCCESS && mdlsLocked == 0 && mdlsLive == 0, "answered, its pages unlocked");
    free(irp);
    /* the ATA direct form: IDENTIFY DEVICE into the caller's pages */
    irp = AtaIrp(IOCTL_ATA_PASS_THROUGH_DIRECT, native);
    check(Send(Unit(0)->Self, irp) == STATUS_PENDING && mdlsLocked == 1 && lastLockOp == IoWriteAccess,
          "an ATA direct read: the caller's pages locked");
    r = Newest();
    check(r->Cdb[0] == 0x85 && r->Cdb[14] == 0xEC && r->Buffer == ptUser && r->Length == 512 && r->Direction == UAS_DIR_IN,
          "ATA PASS-THROUGH (16) into the caller's pages");
    curIrql = DISPATCH_LEVEL;
    EngDone(r, RDCUUAS_SRB_SUCCESS, 0, 0, 512);
    curIrql = PASSIVE_LEVEL;
    check(irp->IoStatus.Status == STATUS_SUCCESS && mdlsLive == 0 &&
          ((UCHAR *)irp->AssociatedIrp.SystemBuffer)[(native ? 40 : 32) + 6] == 0x50, "answered, its registers back, unlocked");
    free(irp);
    /* direct, data out: locked for reading */
    irp = PtIrp(IOCTL_SCSI_PASS_THROUGH_DIRECT, 0x2A, 0, 512, 1, native);
    (void)Send(Unit(0)->Self, irp);
    check(lastLockOp == IoReadAccess && Newest()->Direction == UAS_DIR_OUT, "a direct write: locked for reading");
    EngDone(Newest(), RDCUUAS_SRB_ERROR, 0, 0, 0);
    check(irp->IoStatus.Status == STATUS_IO_DEVICE_ERROR && mdlsLive == 0, "a failed write: device error, unlocked");
    free(irp);
    /* direct refusals */
    curIrql = DISPATCH_LEVEL;
    irp = PtIrp(IOCTL_SCSI_PASS_THROUGH_DIRECT, 0x28, 1, 512, 1, native);
    check(Send(Unit(0)->Self, irp) == STATUS_INVALID_DEVICE_REQUEST && mdlsLive == 0, "a direct form above passive refused");
    free(irp);
    curIrql = PASSIVE_LEVEL;
    if (!native) {
        irp = PtIrp(IOCTL_SCSI_PASS_THROUGH_DIRECT, 0x28, 1, 512, 1, native);
        irp->Tail.Overlay.Thread = &failures;
        check(Send(Unit(0)->Self, irp) == STATUS_INVALID_DEVICE_REQUEST && mdlsLive == 0,
              "a user's direct form in another thread refused");
        free(irp);
    }
    irp = PtIrp(IOCTL_SCSI_PASS_THROUGH_DIRECT, 0x28, 1, 512, 1, native);
    irp->MdlAddress = (PMDL)&curThread;
    check(Send(Unit(0)->Self, irp) == STATUS_INVALID_DEVICE_REQUEST && mdlsLive == 0, "a direct form with an MDL refused");
    free(irp);
    tryRaise = 1;
    irp = PtIrp(IOCTL_SCSI_PASS_THROUGH_DIRECT, 0x28, 1, 512, 1, native);
    check(Send(Unit(0)->Self, irp) == STATUS_INVALID_USER_BUFFER && mdlsLive == 0 && mdlsLocked == 0,
          "a probe that raises: invalid user buffer, the MDL freed");
    free(irp);
    failMdl = 1;
    irp = PtIrp(IOCTL_SCSI_PASS_THROUGH_DIRECT, 0x28, 1, 512, 1, native);
    check(Send(Unit(0)->Self, irp) == STATUS_INSUFFICIENT_RESOURCES, "no MDL: no resources");
    free(irp);
    failMdl = 0;
    failMap = 1;
    irp = PtIrp(IOCTL_SCSI_PASS_THROUGH_DIRECT, 0x28, 1, 512, 1, native);
    check(Send(Unit(0)->Self, irp) == STATUS_INSUFFICIENT_RESOURCES && mdlsLive == 0 && mdlsLocked == 0,
          "a mapping that fails: no resources, the pages unlocked");
    free(irp);
    failMap = 0;

    /* the engine refuses it, or the unit is gone */
    submitAnswer = RDCUCL_E_GONE;
    irp = PtIrp(IOCTL_SCSI_PASS_THROUGH_DIRECT, 0x28, 1, 512, 1, native);
    check(Send(Unit(0)->Self, irp) == STATUS_PENDING && irp->Completed == 1 &&
          irp->IoStatus.Status == STATUS_NO_SUCH_DEVICE && mdlsLive == 0, "a pass-through the engine takes no more");
    free(irp);
    submitAnswer = RDCUCL_OK;

    /* a flush ends one the hold keeps, through the same answer */
    lunHeld[0] = 1;
    irp = PtIrp(IOCTL_SCSI_PASS_THROUGH, 0x00, 0, 0, 0, native);
    (void)Send(Unit(0)->Self, irp);
    r = NewestWaiting();
    check(r != NULL && (r->Flags & RDCUUAS_RF_PAST_HOLD) == 0, "a pass-through never past the hold");
    EngEndWaiting(0, RDCUUAS_SRB_REQUEST_FLUSHED);
    lunHeld[0] = 0;
    check(irp->Completed == 1 && irp->IoStatus.Status == STATUS_IO_DEVICE_ERROR, "a flushed pass-through: device error");
    free(irp);

    /* an abort that names no SRB does not take a pass-through */
    irp = PtIrp(IOCTL_SCSI_PASS_THROUGH, 0x00, 0, 0, 0, native);
    (void)Send(Unit(0)->Self, irp);
    {
        TSRB *ab = NewSrb(SRB_FUNCTION_ABORT_COMMAND);

        ab->Srb.NextSrb = NULL;
        check(SendSrb(Unit(0), ab) == STATUS_INVALID_DEVICE_REQUEST && irp->Completed == 0,
              "an abort naming no SRB leaves the pass-through");
        FreeSrb(ab);
    }
    EngDone(Newest(), RDCUUAS_SRB_SUCCESS, 0, 0, 0);
    free(irp);

    /* ATA pass-through, IDENTIFY DEVICE: the CDB the pure part builds */
    irp = PtIrp(IOCTL_ATA_PASS_THROUGH, 0, 0, 0, 0, native);
    b = (UCHAR *)irp->AssociatedIrp.SystemBuffer;
    memset(b, 0, 1024);
    b[0] = (UCHAR)(native ? 48 : 40);
    b[2] = 0x02;                        /* AtaFlags: data in */
    Put32(b + 8, 512);
    Put32(b + 12, 5);
    Put32(b + (native ? 24 : 20), 100);
    b[(native ? 40 : 32) + 5] = 0xA0;   /* the device */
    b[(native ? 40 : 32) + 6] = 0xEC;   /* IDENTIFY DEVICE */
    irp->Stack[irp->Cur].Parameters.DeviceIoControl.InputBufferLength = native ? 48 : 40;
    irp->Stack[irp->Cur].Parameters.DeviceIoControl.OutputBufferLength = 612;
    check(Send(Unit(0)->Self, irp) == STATUS_PENDING, "an ATA pass-through to the engine");
    r = Newest();
    check(r->Cdb[0] == 0x85 && r->CdbLength == 16 && r->Cdb[14] == 0xEC && r->Length == 512 &&
          r->Direction == UAS_DIR_IN && r->Buffer == b + 100 && r->TimeoutS == 5, "ATA PASS-THROUGH (16) of the task file");
    EngDone(r, RDCUUAS_SRB_SUCCESS, 0, 0, 512);
    check(irp->IoStatus.Status == STATUS_SUCCESS && Get32(b + 8) == 512 && b[(native ? 40 : 32) + 6] == 0x50,
          "its registers written back, Status 50h");
    free(irp);

    /* SMART: the version answered here; with the drive's setting, not
       supported */
    irp = SmartIrp(0x1B0500UL, 0, 0, 28 + 24);
    check(Send(Unit(0)->Self, irp) == STATUS_SUCCESS && irp->IoStatus.Information == 28 + 24 &&
          ((UCHAR *)irp->AssociatedIrp.SystemBuffer)[28 + 1] == 1, "SMART's version answered at once");
    free(irp);
    statsAnswer.NoAtaPassThrough = TRUE;
    irp = SmartIrp(0x1B0500UL, 0, 0, 28 + 24);
    check(Send(Unit(0)->Self, irp) == STATUS_NOT_SUPPORTED, "a drive set RdcUsbUasNoAtaPassThrough: SMART not supported");
    free(irp);
    statsAnswer.NoAtaPassThrough = FALSE;
    /* SMART READ DATA through the engine, with room past the reply */
    irp = SmartIrp(0x1B0502UL, 0xB0, 0xD0, 28 + 16 + 512 + 8);
    submits = 0;
    check(Send(Unit(0)->Self, irp) == STATUS_PENDING && submits == 1, "SMART READ DATA to the engine");
    r = Newest();
    check(r->Cdb[0] == 0x85 && r->Length == 512 && r->Direction == UAS_DIR_IN && r->Buffer != NULL,
          "into a buffer of the front end's");
    memset(r->Buffer, 0x11, 512);
    curIrql = DISPATCH_LEVEL;
    EngDone(r, RDCUUAS_SRB_SUCCESS, 0, 0, 512);
    curIrql = PASSIVE_LEVEL;
    check(irp->IoStatus.Status == STATUS_SUCCESS && irp->IoStatus.Information == 28 + 16 + 512 &&
          ((UCHAR *)irp->AssociatedIrp.SystemBuffer)[28 + 16] == 0x11 &&
          Get32((UCHAR *)irp->AssociatedIrp.SystemBuffer + 24) == 16 + 512 &&
          Get32((UCHAR *)irp->AssociatedIrp.SystemBuffer + 12) == 0 && Get32((UCHAR *)irp->AssociatedIrp.SystemBuffer + 20) == 0,
          "the drive's data in the reply, the envelope's length, return code and timeout written");
    free(irp);
    /* the same answered by the engine for a drive set so (its class D) */
    irp = SmartIrp(0x1B0502UL, 0xB0, 0xD0, 28 + 16 + 512);
    (void)Send(Unit(0)->Self, irp);
    r = Newest();
    memset(r->Sense, 0, 18);
    r->Sense[0] = 0x70;
    r->Sense[2] = 0x05;
    r->Sense[12] = 0x24;
    EngDone(r, RDCUUAS_SRB_ERROR | RDCUUAS_SRB_AUTOSENSE_VALID, 2, 18, 0);
    check(irp->IoStatus.Status == STATUS_NOT_SUPPORTED, "SMART the engine answered INVALID FIELD IN CDB: not supported");
    free(irp);
    /* an envelope of another signature; a plan refused */
    irp = SmartIrp(0x1B0502UL, 0xB0, 0xD0, 28 + 16 + 512);
    ((UCHAR *)irp->AssociatedIrp.SystemBuffer)[4] = 'X';
    check(Send(Unit(0)->Self, irp) == STATUS_INVALID_DEVICE_REQUEST, "another signature: not this driver's");
    free(irp);
    irp = SmartIrp(0x1B0502UL, 0xB0, 0x00, 28 + 16 + 512);
    submits = 0;
    check(Send(Unit(0)->Self, irp) == STATUS_INVALID_PARAMETER && submits == 0, "a SMART plan refused, nothing sent");
    free(irp);

    check(engN == 0 && engW == 0 && mdlsLive == 0 && allocated == before, "nothing left by the pass-throughs");
}

static void TestOpens(void)
{
    PIRP irp;

    irp = NewIrp(IRP_MJ_CREATE, 0);
    check(Send(Unit(0)->Self, irp) == STATUS_SUCCESS, "an open of a unit succeeds");
    free(irp);
    irp = NewIrp(IRP_MJ_CLEANUP, 0);
    check(Send(Unit(0)->Self, irp) == STATUS_SUCCESS, "a cleanup succeeds");
    free(irp);
    irp = NewIrp(IRP_MJ_CLOSE, 0);
    check(Send(Unit(0)->Self, irp) == STATUS_SUCCESS, "a close succeeds");
    free(irp);
    irp = NewIrp(IRP_MJ_SYSTEM_CONTROL, 0);
    check(Send(Unit(0)->Self, irp) == STATUS_NOT_SUPPORTED && irp->Completed == 1, "a unit's system control keeps its status");
    free(irp);
    irp = NewIrp(IRP_MJ_READ, 0);
    logText[0] = 0;
    check(Send(Unit(0)->Self, irp) == STATUS_INVALID_DEVICE_REQUEST, "a read of a unit refused");
    check(strstr(logText, "rdcuaspd: unit 0 refused request (major, minor) 00000003 00000000") != NULL,
          "the major function logged");
    free(irp);
    irp = NewIrp(IRP_MJ_READ, 0);
    check(Send(fdoDev, irp) == STATUS_INVALID_DEVICE_REQUEST, "a read of the function device refused");
    free(irp);
    irp = NewIrp(IRP_MJ_SYSTEM_CONTROL, 0);
    lowerCalls = 0;
    (void)Send(fdoDev, irp);
    check(lowerCalls == 1, "the function device's system control passed down");
    free(irp);
}

static void TestPower(void)
{
    PIRP irp;

    irp = NewIrp(IRP_MJ_POWER, IRP_MN_SET_POWER);
    nextPower = 0;
    poCalls = 0;
    (void)Send(fdoDev, irp);
    check(nextPower == 1 && poCalls == 1 && irp->Completed == 1, "the function device's power passed down by PoCallDriver");
    free(irp);
    irp = NewIrp(IRP_MJ_POWER, IRP_MN_SET_POWER);
    check(Send(Unit(0)->Self, irp) == STATUS_SUCCESS && nextPower == 2, "a unit's set power succeeds");
    free(irp);
    irp = NewIrp(IRP_MJ_POWER, 0x00);
    check(Send(Unit(0)->Self, irp) == STATUS_NOT_SUPPORTED, "a unit's other power request keeps its status");
    free(irp);
}

/* A set-power of the function device (record 0037, section 15). */
static PIRP PowerIrp(POWER_STATE_TYPE type, int state)
{
    PIRP irp = NewIrp(IRP_MJ_POWER, IRP_MN_SET_POWER);

    irp->Stack[irp->Cur].Parameters.Power.Type = type;
    if (type == SystemPowerState) {
        irp->Stack[irp->Cur].Parameters.Power.State.SystemState = (SYSTEM_POWER_STATE)state;
    } else {
        irp->Stack[irp->Cur].Parameters.Power.State.DeviceState = (DEVICE_POWER_STATE)state;
    }
    return irp;
}

static TSRB *duringDrain;

/* A command that reaches a unit while the engine drains. */
static void SendDuringDrain(void)
{
    duringDrain = NewRead(16, 0, 0);
    check(SendSrb(Unit(0), duringDrain) == STATUS_PENDING && duringDrain->Irp->Completed == 0,
          "a command sent during the drain given to the engine, pending");
}

/* Asleep with the system and the device both below working, then both
   wakes passed down and left pending below at once; order 0 completes the
   system's first, 1 the device's first, 2 fails the device's below and
   then sends it again with success. The engine is resumed only once both
   have succeeded below (question 966). */
static void TestWakeOrder(int order)
{
    PIRP s3 = PowerIrp(SystemPowerState, PowerSystemSleeping3);
    PIRP d3 = PowerIrp(DevicePowerState, PowerDeviceD3);
    PIRP s0 = PowerIrp(SystemPowerState, PowerSystemWorking);
    PIRP d0 = PowerIrp(DevicePowerState, PowerDeviceD0);
    PIRP first;
    PIRP second;
    LONG holds = Fdo()->Holds;
    int before;

    (void)Send(fdoDev, s3);
    (void)Send(fdoDev, d3);
    RunThreads();
    check(Fdo()->Asleep && s3->Completed == 1 && d3->Completed == 1, "asleep, the system and the device below working");
    before = resumes;
    lowerPending = 2;
    check(Send(fdoDev, s0) == STATUS_PENDING && Send(fdoDev, d0) == STATUS_PENDING, "both wakes pending below");
    check(Fdo()->PowerLow == (UAS_FE_LOW_SYSTEM | UAS_FE_LOW_DEVICE), "no state taken as working before its wake completes");
    first = order == 1 ? d0 : s0;
    second = order == 1 ? s0 : d0;
    first->IoStatus.Status = STATUS_SUCCESS;
    IofCompleteRequest(first, 0);
    RunThreads();
    check(resumes == before && Fdo()->Asleep, "no Resume while the other wake is still pending below");
    second->IoStatus.Status = order == 2 ? STATUS_UNSUCCESSFUL : STATUS_SUCCESS;
    IofCompleteRequest(second, 0);
    RunThreads();
    if (order == 2) {
        check(resumes == before && Fdo()->Asleep && Fdo()->PowerLow == UAS_FE_LOW_DEVICE,
              "a device wake failed below: no Resume, the device still below D0");
        free(d0);
        d0 = PowerIrp(DevicePowerState, PowerDeviceD0);
        (void)Send(fdoDev, d0);
        RunThreads();
    }
    check(resumes == before + 1 && !Fdo()->Asleep && Fdo()->PowerLow == 0 && !engHolding,
          "resumed once both wakes have succeeded below");
    check(Fdo()->Holds == holds && nextPower >= 4, "the wakes' holds let go");
    free(s3);
    free(d3);
    free(s0);
    free(d0);
}

/* The engine suspended before a power-down goes below and resumed after a
   power-up has completed below (questions 965 to 967). */
static void TestPowerSleep(void)
{
    TSRB *t;
    PIRP s3;
    PIRP d3;
    PIRP q;
    PIRP s0;
    PIRP d0;
    LONG holds = Fdo()->Holds;

    /* a command in flight at the power-down, a new one during the drain */
    t = NewRead(16, 0, 0);
    check(SendSrb(Unit(0), t) == STATUS_PENDING && engN == 1, "a command in flight before the sleep");
    suspends = 0;
    resumes = 0;
    heldSubmits = 0;
    lowerPowers = 0;
    nextPower = 0;
    duringDrain = NULL;
    suspendHook = SendDuringDrain;
    s3 = PowerIrp(SystemPowerState, PowerSystemSleeping3);
    Reset();
    check(Send(fdoDev, s3) == STATUS_PENDING && s3->Pending && s3->Completed == 0,
          "a system sleep's set-power left pending for the thread");
    check(lowerPowers == 0 && suspends == 0 && Fdo()->Holds == holds + 1,
          "nothing passed down before the thread runs, the device held for it");
    check(Fdo()->PowerLow == 0, "the queued sleep has yet to go below");
    RunThreads();
    check(Fdo()->PowerLow == UAS_FE_LOW_SYSTEM, "the forwarded sleep marks the system below working");
    suspendHook = NULL;
    if (duringDrain == NULL) {
        printf("FAIL: no drain ran at the system sleep; the test cannot go on\n");
        exit(1);
    }
    check(suspends == 1 && lowerPowersAtSuspend == 0, "the engine suspended before the request went below");
    check(strstr(trail, "suspend drained lowerpower") != NULL, "suspended and drained, then passed down");
    check(t->Irp->Completed == 1 && t->Srb.SrbStatus == RDCUUAS_SRB_SUCCESS,
          "the command in flight ended by the drain before the power-down");
    check(s3->Completed == 1 && nextPower == 1 && lowerPowers == 1 && Fdo()->Holds == holds,
          "the set-power passed down once, the next one let go, the device's hold let go");
    check(duringDrain != NULL && heldSubmits == 1 && engN == 1 && duringDrain->Irp->Completed == 0,
          "the command sent during the drain held by the engine, not ended");
    check(Fdo()->Asleep, "the engine asleep");

    /* the device set below D0 as well: no second Suspend */
    d3 = PowerIrp(DevicePowerState, PowerDeviceD3);
    check(Send(fdoDev, d3) == STATUS_PENDING, "a device set-power below D0 given to the thread");
    RunThreads();
    check(suspends == 1 && d3->Completed == 1 && nextPower == 2 && lowerPowers == 2,
          "D3 after the sleep: no second Suspend, passed down");
    check(Fdo()->PowerLow == (UAS_FE_LOW_SYSTEM | UAS_FE_LOW_DEVICE), "both states kept as below working");

    /* a query and an unspecified state passed down as they are */
    q = NewIrp(IRP_MJ_POWER, IRP_MN_QUERY_POWER);
    check(Send(fdoDev, q) == STATUS_NOT_SUPPORTED && q->Completed == 1 && nextPower == 3,
          "a query passed down at once");
    free(q);
    q = PowerIrp(DevicePowerState, PowerDeviceUnspecified);
    (void)Send(fdoDev, q);
    check(q->Completed == 1 && nextPower == 4 && Fdo()->PowerLow == (UAS_FE_LOW_SYSTEM | UAS_FE_LOW_DEVICE),
          "an unspecified device state passed down at once, the states unchanged");
    free(q);

    /* the system back to working, completed below later */
    s0 = PowerIrp(SystemPowerState, PowerSystemWorking);
    lowerPending = 1;
    lowerHeld = NULL;
    check(Send(fdoDev, s0) == STATUS_PENDING && lowerHeld == s0 && Fdo()->Holds == holds + 1,
          "the wake passed down at once, the device held for its completion");
    RunThreads();
    check(resumes == 0 && !Fdo()->ResumeCheck, "no Resume before the wake has completed below");
    s0->IoStatus.Status = STATUS_SUCCESS;
    IofCompleteRequest(s0, 0);
    check(s0->Completed == 1 && s0->Pending && nextPower == 5 && Fdo()->Holds == holds && Fdo()->ResumeCheck,
          "the wake completed below: marked pending, the next one let go, the hold let go, the thread asked");
    check(resumes == 0, "the Resume left to the thread");
    RunThreads();
    check(resumes == 0 && Fdo()->Asleep && duringDrain->Irp->Completed == 0,
          "no Resume while the device is below D0: the command still held");

    /* the device back to D0: resumed */
    d0 = PowerIrp(DevicePowerState, PowerDeviceD0);
    Reset();
    (void)Send(fdoDev, d0);
    check(d0->Completed == 1 && resumes == 0 && Fdo()->PowerLow == 0, "D0 completed below, the Resume left to the thread");
    RunThreads();
    check(resumes == 1 && !Fdo()->Asleep && strstr(trail, "lowerpower resume") != NULL,
          "the engine resumed after the device's D0 completed below");
    if (Newest() == NULL || duringDrain->Irp->Completed != 0) {
        printf("FAIL: the command sent during the drain is no longer the engine's; the test cannot go on\n");
        exit(1);
    }
    EngDone(Newest(), RDCUUAS_SRB_SUCCESS, 0, 0, 16);
    check(duringDrain->Irp->Completed == 1 && duringDrain->Irp->IoStatus.Status == STATUS_SUCCESS,
          "the command held over the sleep completes after the resume");
    free(s3);
    free(d3);
    free(s0);
    free(d0);
    FreeSrb(t);
    FreeSrb(duringDrain);
    duringDrain = NULL;

    /* both wakes pending below at once, the system's completed first: no
       Resume until the device's has completed */
    TestWakeOrder(0);
    /* the device's completed first */
    TestWakeOrder(1);
    /* the device's wake failed below: no Resume until one succeeds */
    TestWakeOrder(2);

    /* A new sleep queued after a wake completed below, before the worker runs. */
    suspends = resumes = 0;
    s3 = PowerIrp(SystemPowerState, PowerSystemSleeping3);
    (void)Send(fdoDev, s3);
    RunThreads();
    free(s3);
    s0 = PowerIrp(SystemPowerState, PowerSystemWorking);
    (void)Send(fdoDev, s0);
    s3 = PowerIrp(SystemPowerState, PowerSystemSleeping3);
    (void)Send(fdoDev, s3);
    Reset();
    RunThreads();
    check(resumes == 1 && suspends == 2 && s3->Completed == 1 &&
          Fdo()->BusPower.Declared && strstr(trail, "resume suspend drained lowerpower") != NULL,
          "the completed wake runs before the next sleep and its declaration");
    free(s3);
    free(s0);
    s0 = PowerIrp(SystemPowerState, PowerSystemWorking);
    (void)Send(fdoDev, s0);
    RunThreads();
    free(s0);

    /* a Suspend not made: no Resume owed */
    suspends = 0;
    resumes = 0;
    suspendAnswer = RDCUCL_E_CANCELLED;
    s3 = PowerIrp(SystemPowerState, PowerSystemHibernate);
    (void)Send(fdoDev, s3);
    RunThreads();
    suspendAnswer = RDCUCL_OK;
    check(suspends == 1 && !Fdo()->Asleep && s3->Completed == 1, "a Suspend not made: passed down, not asleep");
    s0 = PowerIrp(SystemPowerState, PowerSystemWorking);
    (void)Send(fdoDev, s0);
    RunThreads();
    check(resumes == 0 && s0->Completed == 1 && Fdo()->PowerLow == 0, "no Resume after a Suspend not made");
    check(Fdo()->Holds == holds, "every power request's hold let go");
    free(s3);
    free(s0);
}

/* A power-down waiting at the stop, power with no engine, and the states
   at a restart (question 968). */
static void TestPowerStop(void)
{
    PIRP s3;
    PIRP d3;
    PIRP s0;
    LONG holds = Fdo()->Holds;
    int before;

    s3 = PowerIrp(SystemPowerState, PowerSystemSleeping1);
    check(Send(fdoDev, s3) == STATUS_PENDING, "a sleep's set-power waiting for the thread");
    before = suspends;
    Reset();
    check(Pnp(fdoDev, IRP_MN_STOP_DEVICE) == STATUS_SUCCESS, "the stop with a set-power waiting");
    check(s3->Completed == 1 && suspends == before && Fdo()->Holds == holds,
          "the waiting set-power passed down at the thread's end, no Suspend, its hold let go");
    check(strstr(trail, "lowerpower hoststop") != NULL, "passed down before the engine's detach");
    free(s3);

    /* no engine: at once */
    d3 = PowerIrp(DevicePowerState, PowerDeviceD3);
    check(Send(fdoDev, d3) != STATUS_PENDING && d3->Completed == 1 && !d3->Pending && lowerMinor == IRP_MN_SET_POWER,
          "with no engine a device set-power passed down at once");
    check(Fdo()->PowerLow == (UAS_FE_LOW_SYSTEM | UAS_FE_LOW_DEVICE), "the states kept with no engine");
    free(d3);
    check(Pnp(fdoDev, IRP_MN_START_DEVICE) == STATUS_SUCCESS, "a restart");
    check(Fdo()->PowerLow == 0 && !Fdo()->Asleep, "a started device working");

    /* asleep at a stop: the detach ends the hold; the next engine starts awake */
    s3 = PowerIrp(SystemPowerState, PowerSystemSleeping3);
    (void)Send(fdoDev, s3);
    RunThreads();
    check(Fdo()->Asleep && engHolding, "asleep before the stop");
    free(s3);
    Reset();
    check(Pnp(fdoDev, IRP_MN_STOP_DEVICE) == STATUS_SUCCESS && !engHolding, "a stop while asleep detaches");
    check(strstr(trail, "withdraw hoststop") != NULL, "stop withdraws the live declaration before detach");
    check(Pnp(fdoDev, IRP_MN_START_DEVICE) == STATUS_SUCCESS && !Fdo()->Asleep, "the restarted engine awake");
    before = suspends;
    s3 = PowerIrp(SystemPowerState, PowerSystemSleeping3);
    (void)Send(fdoDev, s3);
    RunThreads();
    check(suspends == before + 1 && Fdo()->Asleep, "the restarted engine suspended at the next sleep");
    s0 = PowerIrp(SystemPowerState, PowerSystemWorking);
    before = resumes;
    (void)Send(fdoDev, s0);
    RunThreads();
    check(resumes == before + 1 && !Fdo()->Asleep && !engHolding, "and resumed");
    check(Fdo()->Holds == holds, "no hold left by the power requests");
    free(s3);
    free(s0);
}

/* After a unit's surprise removal: every request but a close or a cleanup
   answered no device, nothing given to the engine or the thread. */
static void TestAfterSurprise(UAS_PDO *pdo)
{
    union { STORAGE_PROPERTY_QUERY q; UCHAR b[64]; } u;
    ULONG_PTR got;
    TSRB *t;
    PIRP irp;
    int before = resetDevs + resetLuns + flushes;
    NTSTATUS s;

    /* A request the driver leaves pending is still the thread's: freeing it
       would hand the thread freed memory, so the test ends there. */
    t = NewSrb(SRB_FUNCTION_RESET_BUS);
    s = SendSrb(pdo, t);
    check(s == STATUS_NO_SUCH_DEVICE && t->Srb.SrbStatus == RDCUUAS_SRB_NO_DEVICE,
          "a reset after the surprise removal: no device at once");
    if (s == STATUS_PENDING) {
        printf("FAIL: a reset after the surprise removal left pending; the test cannot go on\n");
        exit(1);
    }
    FreeSrb(t);
    t = NewSrb(SRB_FUNCTION_FLUSH_QUEUE);
    s = SendSrb(pdo, t);
    check(s == STATUS_NO_SUCH_DEVICE, "a flush after the surprise removal: no device at once");
    if (s == STATUS_PENDING) {
        printf("FAIL: a flush after the surprise removal left pending; the test cannot go on\n");
        exit(1);
    }
    FreeSrb(t);
    RunThreads();
    check(resetDevs + resetLuns + flushes == before, "nothing reaches the engine after the surprise removal");
    memset(&u, 0, sizeof(u));
    u.q.PropertyId = StorageAdapterProperty;
    check(Control(pdo, IOCTL_STORAGE_QUERY_PROPERTY, &u, sizeof(u.q), sizeof(u), &got) == STATUS_NO_SUCH_DEVICE,
          "a property query after the surprise removal: no device");
    irp = NewIrp(IRP_MJ_CREATE, 0);
    check(Send(pdo->Self, irp) == STATUS_NO_SUCH_DEVICE, "an open after the surprise removal: no device");
    free(irp);
    irp = NewIrp(IRP_MJ_CLOSE, 0);
    check(Send(pdo->Self, irp) == STATUS_SUCCESS, "a close after the surprise removal succeeds");
    free(irp);
    irp = NewIrp(IRP_MJ_CLEANUP, 0);
    check(Send(pdo->Self, irp) == STATUS_SUCCESS, "a cleanup after the surprise removal succeeds");
    free(irp);
}

static void TestUnitClose(void)
{
    TSRB *a;
    TSRB *h;
    TSRB *lk;
    TSRB *ul;

    a = NewRead(16, 0, 0);
    (void)SendSrb(Unit(1), a);
    lk = NewSrb(SRB_FUNCTION_LOCK_QUEUE);
    (void)SendSrb(Unit(1), lk);
    h = NewRead(16, 0, 0);
    (void)SendSrb(Unit(1), h);
    {
        long was = allocated;   /* with a's and h's records, which the close frees too */
        PIRP d = PtIrp(IOCTL_SCSI_PASS_THROUGH_DIRECT, 0x28, 1, 512, 1, PT_NATIVE);
        PIRP s = SmartIrp(0x1B0502UL, 0xB0, 0xD0, 28 + 16 + 512);

        (void)Send(Unit(1)->Self, d);
        (void)Send(Unit(1)->Self, s);
        check(mdlsLocked == 1 && d->Completed == 0 && s->Completed == 0, "a direct pass-through and a SMART command held");
        closes = 0;
        check(Pnp(Unit(1)->Self, IRP_MN_STOP_DEVICE) == STATUS_SUCCESS, "a unit's stop");
        check(d->Completed == 1 && d->IoStatus.Status == STATUS_IO_DEVICE_ERROR && s->Completed == 1 &&
              s->IoStatus.Status == STATUS_IO_DEVICE_ERROR && mdlsLocked == 0 && mdlsLive == 0 && allocated == was - 2,
              "the close ends them: their pages unlocked, SMART's data freed, the records freed");
        free(d);
        free(s);
    }
    check(closes == 1 && lastCloseLun == 1 && lastCloseStatus == RDCUUAS_SRB_REQUEST_FLUSHED, "closed flushed");
    check(a->Srb.SrbStatus == RDCUUAS_SRB_REQUEST_FLUSHED && h->Srb.SrbStatus == RDCUUAS_SRB_REQUEST_FLUSHED,
          "its requests ended with the close's status, the held one too");
    /* a request that reaches the closed unit, its queue still locked: not
       held, answered no device (no held list fills after its drain) */
    FreeSrb(h);
    h = NewRead(16, 0, 0);
    submits = 0;
    check(SendSrb(Unit(1), h) == STATUS_PENDING && h->Irp->Completed == 1 && h->Srb.SrbStatus == RDCUUAS_SRB_NO_DEVICE &&
          submits == 0, "a request to a closed unit answered no device, not given to the engine");
    check(!lunHeld[1], "the close lifted the unit's hold");
    openAnswer = RDCUCL_E_GONE;
    check(Pnp(Unit(1)->Self, IRP_MN_START_DEVICE) == STATUS_NO_SUCH_DEVICE && !Unit(1)->Open && !Unit(1)->Started,
          "a start the engine refuses fails, the unit left closed");
    openAnswer = RDCUCL_E_FAILED;
    check(Pnp(Unit(1)->Self, IRP_MN_START_DEVICE) == STATUS_UNSUCCESSFUL, "another refusal: unsuccessful");
    openAnswer = RDCUCL_OK;
    check(Pnp(Unit(1)->Self, IRP_MN_START_DEVICE) == STATUS_SUCCESS, "a unit restarted");
    check(Unit(1)->Open, "a started unit admits requests again");
    check(Pnp(Unit(1)->Self, IRP_MN_SURPRISE_REMOVAL) == STATUS_SUCCESS && lastCloseStatus == RDCUUAS_SRB_NO_DEVICE,
          "a unit's surprise removal closes it, no device");
    TestAfterSurprise(Unit(1));
    check(Pnp(Unit(1)->Self, IRP_MN_START_DEVICE) == STATUS_SUCCESS, "a unit restarted again");
    ul = NewSrb(SRB_FUNCTION_UNLOCK_QUEUE);
    (void)SendSrb(Unit(1), ul);
    FreeSrb(a);
    FreeSrb(h);
    FreeSrb(lk);
    FreeSrb(ul);
}

static void TestStopRestart(void)
{
    TSRB *t;
    TSRB *pend;
    TSRB *lk;
    TSRB *held;
    TSRB *ul;
    UAS_PDO *u0;
    UAS_PDO *u1;
    long devs;
    int waitsBefore;
    int pausesBefore;

    /* a request in the engine and a reset on the thread's list at the stop */
    t = NewRead(16, 0, 0);
    (void)SendSrb(Unit(0), t);
    pend = NewSrb(SRB_FUNCTION_RESET_DEVICE);
    (void)SendSrb(Unit(0), pend);
    lk = NewSrb(SRB_FUNCTION_LOCK_QUEUE);
    (void)SendSrb(Unit(0), lk);
    held = NewRead(16, 0, 0);
    (void)SendSrb(Unit(0), held);
    {
        PIRP d = PtIrp(IOCTL_SCSI_PASS_THROUGH_DIRECT, 0x28, 1, 512, 1, PT_NATIVE);
        PIRP s = SmartIrp(0x1B0502UL, 0xB0, 0xD0, 28 + 16 + 512);
        long was;

        lunHeld[0] = 0;
        (void)Send(Unit(0)->Self, d);
        lunHeld[0] = 1;
        was = allocated;
        (void)Send(Unit(0)->Self, s);
        check(mdlsLocked == 1 && d->Completed == 0 && s->Completed == 0 && allocated == was + 2,
              "a direct pass-through in the engine and a SMART command held at the stop");
        Reset();
        waitsBefore = objectWaits;
        pausesBefore = pauses;
        check(Pnp(fdoDev, IRP_MN_STOP_DEVICE) == STATUS_SUCCESS, "the stop");
        check(d->Completed == 1 && d->IoStatus.Status == STATUS_NO_SUCH_DEVICE && mdlsLocked == 0 && mdlsLive == 0,
              "the detach ends it no device, its pages unlocked");
        check(s->Completed == 1 && s->IoStatus.Status == STATUS_NO_SUCH_DEVICE && engN == 0 && engW == 0,
              "the detach ends the SMART command no device, nothing left in the engine");
        free(d);
        free(s);
    }
    check(strstr(trail, "hoststop hostdelete lowerpnp") != NULL, "the engine detached, then passed down");
    check(threads[threadCount - 1].Ended && threads[threadCount - 1].Refs == 0, "the thread ended, its object let go");
    check(objectWaits == waitsBefore + 1 && pauses == pausesBefore,
          "where WDM 1.10 is answered the join waits on the thread's object, with no pause");
    check(pend->Irp->Completed == 1 && pend->Srb.SrbStatus == RDCUUAS_SRB_NO_DEVICE, "the thread's list ended no device");
    check(t->Irp->Completed == 1 && t->Srb.SrbStatus == RDCUUAS_SRB_NO_DEVICE, "the engine's request ended at the detach");
    check(held->Irp->Completed == 1 && held->Srb.SrbStatus == RDCUUAS_SRB_NO_DEVICE, "a held request ended at the stop");
    /* a request after the stop, the queue still locked: not held */
    FreeSrb(held);
    held = NewRead(16, 0, 0);
    (void)SendSrb(Unit(0), held);
    check(held->Irp->Completed == 1 && held->Srb.SrbStatus == RDCUUAS_SRB_NO_DEVICE && engW == 0,
          "a request after the stop to a locked unit answered no device");
    ul = NewSrb(SRB_FUNCTION_UNLOCK_QUEUE);
    check(SendSrb(Unit(0), ul) == STATUS_NO_SUCH_DEVICE && ul->Srb.SrbStatus == RDCUUAS_SRB_NO_DEVICE,
          "an unlock with no engine: no device");
    FreeSrb(lk);
    FreeSrb(held);
    FreeSrb(ul);
    check(hostsLive == 0 && Fdo()->Host == NULL && Fdo()->Inst == NULL, "no host after the stop");
    FreeSrb(t);
    FreeSrb(pend);
    t = NewRead(16, 0, 0);
    check(SendSrb(Unit(0), t) == STATUS_PENDING && t->Srb.SrbStatus == RDCUUAS_SRB_NO_DEVICE, "a request after the stop: no device");
    FreeSrb(t);
    t = NewSrb(SRB_FUNCTION_RESET_BUS);
    (void)SendSrb(Unit(0), t);
    check(t->Srb.SrbStatus == RDCUUAS_SRB_NO_DEVICE, "a reset after the stop: no device");
    FreeSrb(t);
    check(Fdo()->UnitCount == 2, "the units kept across the stop");

    /* restart: unit 0 and a new unit 2; unit 1 not listed (as after a
       failed INQUIRY, record 0037, section 3) */
    u0 = Unit(0);
    u1 = Unit(1);
    InfoUnits(3);
    lunInfo.Count = 2;
    lunInfo.Lun[1] = 2;
    memcpy(lunInfo.Inquiry[0], "\x05\0\6\2\x1F\0\0\0OtherVenOtherProduct    2.00", 36);
    devs = devicesAlive;
    failObRef = 1;
    invalidations = 0;
    /* a serial at the restart: odd characters folded, one beyond ASCII
       (record 0046, section 5) */
    takenNames[3] = "\\Device\\RdcuUas3";
    devDesc[16] = 3;
    SerialSet("AB C\x01\x7F");
    serialDesc[2 + 2 * 5 + 1] = 0x01;
    ctlCalls = 0;
    check(Pnp(fdoDev, IRP_MN_START_DEVICE) == STATUS_SUCCESS, "the restart");
    failObRef = 0;
    check(ctlCalls == 1 && lastSetup[0] == 0x80 && lastSetup[1] == 0x06 && lastSetup[2] == 3 && lastSetup[3] == 0x03 &&
          lastSetup[4] == 0x09 && lastSetup[5] == 0x04 && lastSetup[6] == 255 && lastSetup[7] == 0 && lastCtlLength == 255,
          "the serial's string descriptor asked, language 0409h, 255 bytes");
    check(strcmp(Fdo()->Serial, "AB_C__") == 0, "the serial read, each character outside 21h to 7Eh folded to '_'");
    check(strcmp(Unit(2)->Self->Name, "\\Device\\RdcuUas4") == 0, "a name held: the next number taken");
    takenNames[3] = NULL;
    check(Fdo()->UnitCount == 3 && Unit(0) == u0 && Unit(1) == u1 && Unit(2)->Lun == 2, "unit 0 kept, unit 2 new");
    check(u0->Present && !u1->Present && Unit(2)->Present, "unit 1 withdrawn, the others present");
    check(u0->Inquiry[0] == 0 && devicesAlive == devs + 1, "a kept unit's ids those of its making");
    check(Fdo()->PortNumber == 2 && NamedDevice("\\Device\\ScsiPort2") == Fdo()->PortDev &&
          NamedDevice("\\Device\\ScsiPort3") == NULL && configCounts.ScsiPort == 3,
          "the port number kept across the stop, no second one taken at the restart");
    check(invalidations == 1, "the relations invalidated at the restart");
    check(u0->Serial[0] == 0 && strcmp(Unit(2)->Serial, "AB_C__") == 0,
          "a kept unit keeps no serial as of its making, a new unit takes the start's");
    {
        DEVICE_CAPABILITIES caps;
        PIRP irp;
        union { STORAGE_PROPERTY_QUERY q; STORAGE_DEVICE_DESCRIPTOR d; UCHAR b[256]; } u;
        ULONG_PTR got;

        QueryId(Unit(2), BusQueryInstanceID, "AB_C__&2", "a new unit's instance: the serial and its number");
        QueryId(u0, BusQueryInstanceID, "0", "a kept unit's instance: its number alone, as at its making");
        memset(&caps, 0, sizeof(caps));
        caps.Version = 1;
        caps.Size = sizeof(caps);
        irp = NewIrp(IRP_MJ_PNP, IRP_MN_QUERY_CAPABILITIES);
        irp->Stack[irp->Cur].Parameters.DeviceCapabilities.Capabilities = &caps;
        (void)Send(Unit(2)->Self, irp);
        check(caps.UniqueID, "a unit with a serial: unique");
        free(irp);
        caps.UniqueID = TRUE;
        irp = NewIrp(IRP_MJ_PNP, IRP_MN_QUERY_CAPABILITIES);
        irp->Stack[irp->Cur].Parameters.DeviceCapabilities.Capabilities = &caps;
        (void)Send(u0->Self, irp);
        check(!caps.UniqueID, "a unit made with no serial: not unique, whatever a later start read");
        free(irp);
        memset(&u, 0, sizeof(u));
        u.q.PropertyId = StorageDeviceProperty;
        u.q.QueryType = PropertyStandardQuery;
        check(Control(Unit(2), IOCTL_STORAGE_QUERY_PROPERTY, &u, sizeof(u.q), sizeof(u), &got) == STATUS_SUCCESS &&
              got == u.d.Size && u.d.SerialNumberOffset != 0 && u.d.SerialNumberOffset < u.d.Size &&
              strcmp((char *)u.b + u.d.SerialNumberOffset, "AB_C__") == 0, "the device property carries the serial");
        check(strcmp((char *)u.b + u.d.ProductRevisionOffset, "1.00") == 0,
              "the revision before it whole");
        memset(&u, 0, sizeof(u));
        u.q.PropertyId = StorageDeviceProperty;
        check(Control(u0, IOCTL_STORAGE_QUERY_PROPERTY, &u, sizeof(u.q), sizeof(u), &got) == STATUS_SUCCESS &&
              u.d.SerialNumberOffset == 0, "a unit made with no serial: none in its property");
    }
}

/* The serial at each start (record 0046, section 5; question 1021): read
   again, a failure leaving it empty and the start going on, the host's
   call refused, the adapter's largest control transfer, a descriptor of
   another type or shorter than read; a kept unit keeping its own. */
static void TestSerialStarts(void)
{
    char want[8];

    check(Pnp(fdoDev, IRP_MN_STOP_DEVICE) == STATUS_SUCCESS, "a stop before the serial's starts");
    ctlAnswer = RDCUCL_E_TIMEOUT;
    ctlCalls = 0;
    check(Pnp(fdoDev, IRP_MN_START_DEVICE) == STATUS_SUCCESS && ctlCalls == 1 && Fdo()->Serial[0] == 0,
          "a read that fails: no serial, the start goes on");
    check(strcmp(Unit(2)->Serial, "AB_C__") == 0, "a kept unit keeps the serial of its making");
    ctlAnswer = RDCUCL_OK;
    (void)Pnp(fdoDev, IRP_MN_STOP_DEVICE);
    whCallAnswer = RDCUCL_E_CANCELLED;
    ctlCalls = 0;
    logText[0] = 0;
    check(Pnp(fdoDev, IRP_MN_START_DEVICE) == STATUS_SUCCESS && ctlCalls == 0 && Fdo()->Serial[0] == 0 &&
          strstr(logText, "rdcuasfd: the serial not read") != NULL, "a call the host does not run: no serial, logged");
    whCallAnswer = RDCUCL_OK;
    (void)Pnp(fdoDev, IRP_MN_STOP_DEVICE);
    maxControl = 8;
    check(Pnp(fdoDev, IRP_MN_START_DEVICE) == STATUS_SUCCESS && lastSetup[6] == 8 && lastSetup[7] == 0 &&
          strcmp(Fdo()->Serial, "AB_") == 0, "the adapter's largest control transfer bounds the read");
    (void)Pnp(fdoDev, IRP_MN_STOP_DEVICE);
    maxControl = 2;
    ctlCalls = 0;
    check(Pnp(fdoDev, IRP_MN_START_DEVICE) == STATUS_SUCCESS && ctlCalls == 0 && Fdo()->Serial[0] == 0,
          "room for no character: nothing asked");
    maxControl = 0;
    (void)Pnp(fdoDev, IRP_MN_STOP_DEVICE);
    serialDesc[1] = 0x02;
    check(Pnp(fdoDev, IRP_MN_START_DEVICE) == STATUS_SUCCESS && Fdo()->Serial[0] == 0,
          "a descriptor not a string's: no serial");
    serialDesc[1] = 0x03;
    (void)Pnp(fdoDev, IRP_MN_STOP_DEVICE);
    serialDesc[0] = 6;
    strcpy(want, "AB");
    check(Pnp(fdoDev, IRP_MN_START_DEVICE) == STATUS_SUCCESS && strcmp(Fdo()->Serial, want) == 0,
          "a descriptor's bLength shorter than read: its own length");
    serialDesc[0] = (UCHAR)serialLen;
    (void)Pnp(fdoDev, IRP_MN_STOP_DEVICE);
    devNone = 1;
    ctlCalls = 0;
    check(Pnp(fdoDev, IRP_MN_START_DEVICE) == STATUS_SUCCESS && ctlCalls == 0 && Fdo()->Serial[0] == 0,
          "no handle: no serial");
    devNone = 0;
    (void)Pnp(fdoDev, IRP_MN_STOP_DEVICE);
    /* this start's thread's object not referenced: joined on its handle at
       the removal (TestKeptAndRemove) */
    failObRef = 1;
    check(Pnp(fdoDev, IRP_MN_START_DEVICE) == STATUS_SUCCESS && strcmp(Fdo()->Serial, "AB_C__") == 0,
          "the serial read again at a start");
    failObRef = 0;
    check(strcmp(Unit(2)->Serial, "AB_C__") == 0 && Unit(0)->Serial[0] == 0, "each unit's own serial unchanged");
    devDesc[16] = 0;
}

static void TestRemoveAbsentUnit(void)
{
    UAS_PDO *u1 = Unit(1);
    PDEVICE_OBJECT self = u1->Self;
    PIRP irp;
    PDEVICE_RELATIONS rel;

    irp = NewIrp(IRP_MJ_PNP, IRP_MN_QUERY_DEVICE_RELATIONS);
    irp->Stack[irp->Cur].Parameters.QueryDeviceRelations.Type = BusRelations;
    (void)Send(fdoDev, irp);
    rel = (PDEVICE_RELATIONS)irp->IoStatus.Information;
    check(rel->Count == 2 && rel->Objects[0] != self && rel->Objects[1] != self, "a withdrawn unit not in the relations");
    rel->Objects[0]->Refs = 0;
    rel->Objects[1]->Refs = 0;
    ExFreePool(rel);
    free(irp);
    check(Pnp(self, IRP_MN_REMOVE_DEVICE) == STATUS_SUCCESS, "the withdrawn unit's removal");
    check(lastDeleted == self && Fdo()->UnitCount == 2, "the withdrawn unit deleted and unlinked");
}

/* Context: host fixture. Locks: none held. */
static void TestBackgroundPower(void)
{
    PIRP query;
    UAS_PDO *pdo;

    check(driverExt.AddDevice(&driver, &busPdo) == STATUS_SUCCESS, "background optical add");
    fdoDev = lastSource;
    InfoUnits(2);
    check(Pnp(fdoDev, IRP_MN_START_DEVICE) == STATUS_SUCCESS, "background optical start");
    pdo = Unit(1);
    engineOpticalBusy = TRUE;
    query = NewIrp(IRP_MJ_POWER, IRP_MN_QUERY_POWER);
    query->Stack[query->Cur].Parameters.Power.Type = DevicePowerState;
    query->Stack[query->Cur].Parameters.Power.State.DeviceState = PowerDeviceD3;
    check(Send(fdoDev, query) == STATUS_DEVICE_BUSY, "acknowledged writer vetoes query D3");
    free(query);
    check(Pnp(fdoDev, IRP_MN_QUERY_REMOVE_DEVICE) == STATUS_DEVICE_BUSY,
          "acknowledged writer vetoes query remove");
    check(Pnp(fdoDev, IRP_MN_QUERY_STOP_DEVICE) == STATUS_DEVICE_BUSY,
          "acknowledged writer vetoes query stop");
    engineOpticalBusy = FALSE;
    check(Pnp(fdoDev, IRP_MN_QUERY_STOP_DEVICE) == STATUS_SUCCESS,
          "query stop succeeds after protection retires");
    check(Pnp(fdoDev, IRP_MN_QUERY_REMOVE_DEVICE) == STATUS_SUCCESS,
          "query remove succeeds after protection retires");
    check(Pnp(fdoDev, IRP_MN_REMOVE_DEVICE) == STATUS_SUCCESS, "background FDO removal");
    check(Pnp(pdo->Self, IRP_MN_REMOVE_DEVICE) == STATUS_SUCCESS, "background optical child removal");
}

/* Context: host fixture. Locks: none held. */
static void TestOpticalQueryVeto(void)
{
    PIRP query;
    UAS_PDO *pdo;

    check(driverExt.AddDevice(&driver, &busPdo) == STATUS_SUCCESS, "optical query add");
    fdoDev = lastSource;
    InfoUnits(2);
    check(Pnp(fdoDev, IRP_MN_START_DEVICE) == STATUS_SUCCESS, "optical query start");
    pdo = Unit(1);
    query = PowerIrp(SystemPowerState, PowerSystemSleeping3);
    query->Stack[query->Cur].MinorFunction = IRP_MN_QUERY_POWER;
    query->IoStatus.Status = STATUS_SUCCESS;
    check(Send(fdoDev, query) == STATUS_SUCCESS && Fdo()->OpticalQuery == UAS_FE_LOW_SYSTEM,
          "successful S3 query holds optical admission");
    free(query);

    query = PowerIrp(SystemPowerState, PowerSystemSleeping3);
    query->Stack[query->Cur].MinorFunction = IRP_MN_QUERY_POWER;
    query->IoStatus.Status = STATUS_DEVICE_BUSY;
    check(Send(fdoDev, query) == STATUS_DEVICE_BUSY && Fdo()->OpticalQuery == 0,
          "a lower veto of a repeated S3 query releases the optical hold");
    free(query);

    query = PowerIrp(DevicePowerState, PowerDeviceD3);
    query->Stack[query->Cur].MinorFunction = IRP_MN_QUERY_POWER;
    query->IoStatus.Status = STATUS_SUCCESS;
    check(Send(fdoDev, query) == STATUS_SUCCESS && Fdo()->OpticalQuery == UAS_FE_LOW_DEVICE,
          "successful D3 query holds optical admission");
    free(query);

    engineOpticalBusy = TRUE;
    query = PowerIrp(DevicePowerState, PowerDeviceD3);
    query->Stack[query->Cur].MinorFunction = IRP_MN_QUERY_POWER;
    check(Send(fdoDev, query) == STATUS_DEVICE_BUSY && Fdo()->OpticalQuery == 0,
          "a local D3 veto releases the optical hold");
    free(query);
    engineOpticalBusy = FALSE;
    check(Pnp(fdoDev, IRP_MN_REMOVE_DEVICE) == STATUS_SUCCESS, "optical query remove");
    check(Pnp(pdo->Self, IRP_MN_REMOVE_DEVICE) == STATUS_SUCCESS, "optical query child removal");
}

/* Context: host fixture. Locks: none held. */
static void TestOpticalSleepHandback(void)
{
    PIRP irp[2];
    PIRP power;
    UAS_PDO *pdo;
    UCHAR *b;
    RDCUUAS_REQ *victim;
    ULONGLONG started;
    int prior, i, beforeSuspend;

    check(driverExt.AddDevice(&driver, &busPdo) == STATUS_SUCCESS, "optical sleep add");
    fdoDev = lastSource;
    InfoUnits(2);
    check(Pnp(fdoDev, IRP_MN_START_DEVICE) == STATUS_SUCCESS, "optical sleep start");
    pdo = Unit(1);
    for (i = 0; i < 2; ++i) {
        irp[i] = PtIrp(IOCTL_SCSI_PASS_THROUGH, 0x5B, 2, 0, 0, PT_NATIVE);
        b = (UCHAR *)irp[i]->AssociatedIrp.SystemBuffer;
        b[6] = 10;
        Put32(b + 16, 480);
        check(Send(pdo->Self, irp[i]) == STATUS_PENDING, "two live optical requests");
    }
    victim = Newest();
    prior = aborts;
    beforeSuspend = suspends;
    started = fakeNow;
    power = PowerIrp(SystemPowerState, PowerSystemSleeping3);
    check(Send(fdoDev, power) == STATUS_PENDING, "forced S3 queues");
    RunThreads();
    check(power->Completed == 1 && aborts == prior + 1 && lastVictim == victim &&
          irp[1]->Completed == 1 && irp[0]->Completed == 0 && fakeNow == started,
          "forced S3 waits for the chosen abort's handback only");
    check(Fdo()->Asleep && engHolding && !Fdo()->BusPower.Declared && suspends == beforeSuspend,
          "forced S3 holds dispatch without declaring outstanding work quiet");
    free(power);
    check(Pnp(fdoDev, IRP_MN_SURPRISE_REMOVAL) == STATUS_SUCCESS, "optical sleeping device surprise removal");
    check(Pnp(fdoDev, IRP_MN_REMOVE_DEVICE) == STATUS_SUCCESS, "optical sleeping device removal");
    check(irp[0]->Completed == 1 && irp[1]->Completed == 1, "each optical request returns once");
    free(irp[0]);
    free(irp[1]);
    check(Pnp(pdo->Self, IRP_MN_REMOVE_DEVICE) == STATUS_SUCCESS, "optical sleep child removal");
}

static UAS_PDO *rundownPdo;
static UAS_FDO *rundownFdo;

/* Let a held dispatch leave while the parent waits for its reference. */
static void FinishPdoRundown(PKEVENT event)
{
    PIRP newer;

    if (event != &rundownPdo->Idle) {
        return;
    }
    rundownWaitHook = NULL;
    check(rundownPdo->Fdo == rundownFdo, "an admitted PDO dispatch retains its parent through rundown");
    newer = NewIrp(IRP_MJ_CREATE, 0);
    check(Send(rundownPdo->Self, newer) == STATUS_NO_SUCH_DEVICE,
          "PDO rundown blocks admission even with its parent still linked");
    free(newer);
    check(InterlockedDecrement(&rundownPdo->Busy) == 0, "the last held PDO dispatch leaves");
    (void)KeSetEvent(event, IO_NO_INCREMENT, FALSE);
}

/* Context: host fixture. Locks: none held. */
static void TestPdoRundown(void)
{
    check(driverExt.AddDevice(&driver, &busPdo) == STATUS_SUCCESS, "PDO rundown add");
    fdoDev = lastSource;
    InfoUnits(2);
    check(Pnp(fdoDev, IRP_MN_START_DEVICE) == STATUS_SUCCESS, "PDO rundown start");
    rundownFdo = Fdo();
    rundownPdo = Unit(1);
    (void)InterlockedIncrement(&rundownPdo->Busy);
    rundownWaitHook = FinishPdoRundown;
    check(Pnp(fdoDev, IRP_MN_REMOVE_DEVICE) == STATUS_SUCCESS, "PDO rundown parent removal");
    check(rundownWaitHook == NULL && rundownPdo->Fdo == NULL,
          "PDO unlink follows dispatch rundown");
    check(Pnp(rundownPdo->Self, IRP_MN_REMOVE_DEVICE) == STATUS_SUCCESS, "PDO rundown child removal");
}

/* Context: host fixture. Locks: none held. */
static void TestDiskStop(void)
{
    UAS_PDO *pdo;
    TSRB *lock;
    TSRB *read;

    check(driverExt.AddDevice(&driver, &busPdo) == STATUS_SUCCESS, "disk stop add");
    fdoDev = lastSource;
    InfoUnits(1);
    check(Pnp(fdoDev, IRP_MN_START_DEVICE) == STATUS_SUCCESS, "disk stop start");
    pdo = Unit(0);
    lock = NewSrb(SRB_FUNCTION_LOCK_QUEUE);
    check(SendSrb(pdo, lock) == STATUS_SUCCESS, "disk queue locked");
    FreeSrb(lock);
    check(Pnp(fdoDev, IRP_MN_STOP_DEVICE) == STATUS_SUCCESS, "disk stop");

    read = NewRead(16, 0, 0);
    (void)SendSrb(pdo, read);
    check(read->Irp->Completed == 1 && read->Srb.SrbStatus == RDCUUAS_SRB_NO_DEVICE,
          "a held disk request after stop returns no device");
    FreeSrb(read);
    check(Pnp(fdoDev, IRP_MN_REMOVE_DEVICE) == STATUS_SUCCESS, "disk stop remove");
    check(Pnp(pdo->Self, IRP_MN_REMOVE_DEVICE) == STATUS_SUCCESS, "disk stop child removal");
}

static void CheckOpticalStopAdmission(PKEVENT event)
{
    PIRP irp;
    UCHAR *b;
    int before = submits;

    (void)event;
    rundownWaitHook = NULL;
    irp = PtIrp(IOCTL_SCSI_PASS_THROUGH, 0x5B, 2, 0, 0, PT_NATIVE);
    b = (UCHAR *)irp->AssociatedIrp.SystemBuffer;
    b[6] = 10;
    Put32(b + 16, 480);
    (void)Send(Unit(1)->Self, irp);
    check(irp->Completed == 1 && irp->IoStatus.Status == STATUS_NO_SUCH_DEVICE && submits == before,
          "optical stop fences admission before waiting for the abort");
    free(irp);
}

/* A withheld abort/handback consumes the FD phase, not the burn budget. */
static void TestOpticalRemoval(void)
{
    PIRP irp;
    UCHAR *b;
    UAS_PDO *pdo;
    ULONGLONG started;
    ULONG i;
    int prior;
    PIRP power;

    for (i = 0; i != 4; ++i) {
        check(driverExt.AddDevice(&driver, &busPdo) == STATUS_SUCCESS, "optical removal add");
        fdoDev = lastSource;
        InfoUnits(2);
        check(Pnp(fdoDev, IRP_MN_START_DEVICE) == STATUS_SUCCESS, "optical removal start");
        pdo = Unit(1);
        irp = PtIrp(IOCTL_SCSI_PASS_THROUGH, 0x5B, 2, 0, 0, PT_NATIVE);
        b = (UCHAR *)irp->AssociatedIrp.SystemBuffer;
        b[6] = 10;
        Put32(b + 16, 480);
        check(Send(pdo->Self, irp) == STATUS_PENDING, "optical removal has a live writer");
        check(Pnp(fdoDev, IRP_MN_QUERY_REMOVE_DEVICE) == STATUS_DEVICE_BUSY, "writer vetoes query remove");
        started = fakeNow;
        prior = aborts;
        holdOpticalAbort = 1;
        if (i == 2) {
            int beforeSuspend = suspends;
            RDCUUAS_REQ *victim = Newest();
            PIRP retired = PtIrp(IOCTL_SCSI_PASS_THROUGH, 0x5B, 2, 0, 0, PT_NATIVE);

            b = (UCHAR *)retired->AssociatedIrp.SystemBuffer;
            b[6] = 10;
            Put32(b + 16, 480);
            check(Send(pdo->Self, retired) == STATUS_PENDING, "a second optical request is pending");
            (void)IoCancelIrp(retired);
            EngDone(Newest(), RDCUUAS_SRB_ABORTED, 0, 0, 0);
            check(retired->Completed == 1 && retired->IoStatus.Status == STATUS_CANCELLED,
                  "a queued control can outlive its completed victim");

            (void)IoCancelIrp(irp);
            power = PowerIrp(SystemPowerState, PowerSystemSleeping3);
            check(Send(fdoDev, power) == STATUS_PENDING, "forced S3 queues even with a writer");
            RunThreads();
            check(power->Completed == 1 && fakeNow - started == 100000000UL &&
                  aborts == prior + 1 && suspends == beforeSuspend && irp->Completed == 0,
                  "forced S3 forwards at the optical cutoff without a second flush");
            check(lastVictim == victim && opticalAbortAt == started,
                  "rundown picks the live writer before waiting on handback");
            free(retired);
            free(power);
            started = fakeNow;
        }
        if (i == 0) {
            check(Pnp(fdoDev, IRP_MN_SURPRISE_REMOVAL) == STATUS_SUCCESS, "optical surprise removal");
            check(aborts == prior && fakeNow - started < 100000000UL, "gone writer needs no TMF or timed FD wait");
            check(strstr(trail, "gone hoststop") != NULL, "mark the nexus gone before host teardown");
        }
        if (i == 3) {
            rundownWaitHook = CheckOpticalStopAdmission;
            check(Pnp(fdoDev, IRP_MN_STOP_DEVICE) == STATUS_SUCCESS, "forced optical stop");
            check(rundownWaitHook == NULL, "optical stop reached its wait");
            check(aborts == prior + 1 && fakeNow - started == 100000000UL,
                  "forced optical stop runs bounded abort before unbinding");
            check(strstr(trail, "gone hoststop") != NULL, "stop departs before host teardown");
        }
        check(Pnp(fdoDev, IRP_MN_REMOVE_DEVICE) == STATUS_SUCCESS, "optical actual remove");
        if (i == 1) {
            check(aborts == prior + 1 && fakeNow - started == 100000000UL,
                  "optical orderly rundown stops waiting at ten seconds");
        }
        holdOpticalAbort = 0;
        check(irp->Completed == 1 && irp->IoStatus.Status == STATUS_NO_SUCH_DEVICE &&
              opticalAbortCtl == NULL, "detach hands back the active request and its abort once");
        free(irp);
        check(Pnp(pdo->Self, IRP_MN_REMOVE_DEVICE) == STATUS_SUCCESS, "remove optical child");
    }
}

/* The engine retired its count before the PDO was unlinked. Its final
   callback still has to write the SRB and return the upper IRP. */
static void TestLateSrb(void)
{
    UAS_PDO *pdo = Unit(0);
    UAS_FDO *fdo = Fdo();
    long unitRefs = pdo->Self->Refs;
    long parentRefs = fdo->Self->Refs;
    TSRB *t = NewRead(64, 1, 0);
    RDCUUAS_REQ *req;

    (void)SendSrb(pdo, t);
    req = Newest();
    EngTake(req);
    check(t->Irp->Completed == 0 && t->Irp->Pending &&
          pdo->Self->Refs == unitRefs + 1 && fdo->Self->Refs == parentRefs + 1,
          "late SRB: pending, both device objects referenced");
    pdo->Fdo = NULL;
    req->SrbStatus = RDCUUAS_SRB_NO_DEVICE;
    req->Complete(req);
    pdo->Fdo = fdo;
    check(t->Irp->Completed == 1 && t->Irp->IoStatus.Status == STATUS_NO_SUCH_DEVICE &&
          t->Srb.SrbStatus == RDCUUAS_SRB_NO_DEVICE && t->Srb.DataTransferLength == 0,
          "late SRB: handback completes the retained IRP once after unlink");
    check(pdo->Active == NULL && pdo->Self->Refs == unitRefs && fdo->Self->Refs == parentRefs,
          "late SRB: the active entry and both device references are released");
    FreeSrb(t);
}

static void TestKeptAndRemove(void)
{
    TSRB *k;
    long before;
    UAS_PDO *orphan;
    int waitsBefore;
    int pausesBefore;

    k = NewRead(64, 1, 0);
    (void)SendSrb(Unit(0), k);
    before = allocated;
    EngDone(Newest(), RDCUUAS_SRB_KEPT, 0, 0, 0);
    check(k->Irp->Completed == 0 && k->Irp->Pending, "a KEPT request's IRP left pending");
    check(allocated == before && Unit(0)->Kept && Fdo()->Kept, "its record kept, its devices marked");
    check(Unit(0)->Active == NULL && Fdo()->Users == 0, "this driver's own waits do not count it");
    /* a buffered and a direct pass-through kept: nothing written, unlocked
       or freed, their IRPs pending through the removals (record 0046,
       section 6.2) */
    {
        PIRP p1;
        PIRP p2;
        RDCUUAS_REQ *r;

        p1 = PtIrp(IOCTL_SCSI_PASS_THROUGH, 0x12, 1, 36, 0, PT_NATIVE);
        (void)Send(Unit(0)->Self, p1);
        r = Newest();
        ((UCHAR *)p1->AssociatedIrp.SystemBuffer)[2] = 0x5A;
        EngDone(r, RDCUUAS_SRB_KEPT, 0, 0, 0);
        check(p1->Completed == 0 && p1->Pending && ((UCHAR *)p1->AssociatedIrp.SystemBuffer)[2] == 0x5A,
              "a kept pass-through: pending, nothing written");
        p2 = PtIrp(IOCTL_SCSI_PASS_THROUGH_DIRECT, 0x28, 1, 512, 1, PT_NATIVE);
        (void)Send(Unit(0)->Self, p2);
        EngDone(Newest(), RDCUUAS_SRB_KEPT, 0, 0, 0);
        check(p2->Completed == 0 && mdlsLocked == 1 && mdlsLive == 1, "a kept direct pass-through: its pages kept locked");
        keptPt[0] = p1;
        keptPt[1] = p2;
        keptPt[2] = SmartIrp(0x1B0502UL, 0xB0, 0xD0, 28 + 16 + 512);
        (void)Send(Unit(0)->Self, keptPt[2]);
        r = Newest();
        EngDone(r, RDCUUAS_SRB_KEPT, 0, 0, 0);
        check(keptPt[2]->Completed == 0 && r->Buffer != NULL, "a kept SMART command: pending, its data buffer kept");
    }
    before = allocated;

    /* the units' removals, then the function device's */
    check(Pnp(Unit(0)->Self, IRP_MN_REMOVE_DEVICE) == STATUS_SUCCESS, "a present unit's removal");
    check(Unit(0)->Removed && Fdo()->UnitCount == 2, "a present unit stays until its function device goes");
    Reset();
    waitsBefore = handleWaits;
    pausesBefore = pauses;
    check(Pnp(fdoDev, IRP_MN_SURPRISE_REMOVAL) == STATUS_SUCCESS, "the surprise removal");
    check(strstr(trail, "hoststop hostdelete") != NULL, "the engine detached at the surprise removal");
    check(threads[threadCount - 1].Ended && !threads[threadCount - 1].HandleOpen,
          "the thread whose object was not referenced joined on its handle, the handle closed");
    check(handleWaits == waitsBefore + 1 && pauses == pausesBefore,
          "where WDM 1.10 is answered the join waits on the thread's handle, with no pause");
    /* the other unit surprise-removed, its removal not yet come (its handles open) */
    check(Pnp(Unit(1)->Self, IRP_MN_SURPRISE_REMOVAL) == STATUS_SUCCESS, "the other unit's surprise removal");
    orphan = Unit(1);
    Reset();
    check(Pnp(fdoDev, IRP_MN_REMOVE_DEVICE) == STATUS_SUCCESS, "the removal");
    check(strstr(trail, "lowerpnp detach") != NULL, "passed down, then detached from the stack");
    check(devicesAlive == 3, "the kept unit, the function device and the unit awaiting its removal left");
    check(NamedDevice("\\Device\\ScsiPort2") == NULL && Fdo()->PortDev == NULL && configCounts.ScsiPort == 3,
          "the port number given back at the removal, the count not lowered");
    check(orphan->Fdo == NULL && !orphan->Removed, "the unit awaiting its removal cut off from the function device");
    check(Pnp(orphan->Self, IRP_MN_REMOVE_DEVICE) == STATUS_SUCCESS && devicesAlive == 2,
          "its own removal later deletes it");
    check(Pnp(fdoDev, IRP_MN_QUERY_REMOVE_DEVICE) == STATUS_DELETE_PENDING, "nothing admitted after the removal");
    /* the kept records (the SRB's and two pass-throughs', with the direct
       one's MDL) are all that is left */
    check(allocated == 6 && mdlsLocked == 1 && keptPt[0]->Completed == 0 && keptPt[1]->Completed == 0 &&
          keptPt[2]->Completed == 0, "no memory left but the kept records, the direct one's MDL and SMART's data");
    free(k->Irp);
    free(k);
    free(keptPt[0]);
    free(keptPt[1]);
    free(keptPt[2]);
}

/* ------------------------------------------------------------------ */
/* The side and the unit core of the test (record 0047)               */
/* ------------------------------------------------------------------ */

/* x86 alone, as rdcuasfv.c: no VMM runs an amd64 image. */
#if !defined(_WIN64)

static int sideOffered;
static int sideNtkern;
static int sideAsyncEnabled;
static int sideAsked;
static PVOID sideDriver;
static const unsigned short *sidePath;
static unsigned int sideBytes;
static DEVICE_OBJECT sideDev;           /* a device of the side's own */
static UAS_FDO sideExt;                 /* its extension, zeroed: a front end's dispatch of it
                                           answers it as a function device's unknown request */
static DEVICE_OBJECT sideKid;           /* a unit's child */
static int sideArrived;
static int sideLeft;
static int sideChanged;
static int sideGone;
static int sideFeOther;                 /* a notice or a call with another Fe than the device */
static int sideTook;
static int sideBegins;                  /* the side's second phase called */
static int sideOnAtBegin;               /* the side published when it was */
static PVOID sideBeginDriver;
static long sideBeginAnswer;            /* what it answers: 0, or a failure */

static void SideArrived(PVOID fe, RDCUMS_UNIT *u)
{
    (void)u;
    sideArrived++;
    sideFeOther += (fe != (PVOID)Fdo());
    Seq("arrived");
}

static void SideLeft(PVOID fe, RDCUMS_UNIT *u)
{
    (void)u;
    sideLeft++;
    sideFeOther += (fe != (PVOID)Fdo());
    Seq("left");
}

static void SideChanged(PVOID fe, RDCUMS_UNIT *u)
{
    (void)u;
    sideChanged++;
    sideFeOther += (fe != (PVOID)Fdo());
}

static long SideRequest(PVOID dev, PVOID irp, int *taken)
{
    (void)irp;
    if (dev == (PVOID)&sideDev) {
        *taken = 1;
        sideTook++;
        return 0x1234L;
    }
    *taken = 0;
    return 0;
}

static unsigned long SideChildren(PVOID fe, PVOID *pdos, unsigned long max)
{
    sideFeOther += (fe != (PVOID)Fdo());
    if (max < 1) {
        return 0;
    }
    pdos[0] = &sideKid;
    return 1;
}

static void SideGone(PVOID fe)
{
    sideGone++;
    sideFeOther += (fe != (PVOID)Fdo());
    Seq("gone");
}

static long SideBegin(PVOID driver, PVOID path)
{
    (void)path;
    sideBegins++;
    sideOnAtBegin = UasFvOn();
    sideBeginDriver = driver;
    return sideBeginAnswer;
}

static const RDCUMS_WD_SIDE testSide = {
    "test-ios", SideArrived, SideLeft, SideChanged, SideBegin, SideRequest, NULL, 0, SideChildren, SideGone
};

const RDCUMS_WD_SIDE *RdcuMsIvSide(void *driver, const unsigned short *path, unsigned int bytes)
{
    sideAsked++;
    sideDriver = driver;
    sidePath = path;
    sideBytes = bytes;
    return sideOffered ? &testSide : NULL;
}

int RdcuMsIvIsBootSide(const RDCUMS_WD_SIDE *side)
{
    return side == &testSide && sideNtkern;
}

void RdcuMsIsEnableAsyncDisk(void)
{
    sideAsyncEnabled++;
}

ULONG RdcuUasMuBridgeHeader(void)
{
    return 480;
}

void RdcuUasMuSubmit(void *context, const RDCUMS_XCMD *cmd, RDCUMS_XDONE done, void *arg)
{
    (void)context;
    (void)cmd;
    (void)done;
    (void)arg;
}

static char fakeUnits[RDCUUAS_MAX_LUNS];
static struct RdcuClInst unitInst;
static RDCUMS_XPORT xportSeen;
static RDCUCL_HOST *msHostSeen;
static int attachOvers;
static RDCUCL_INST *enteredAtAttach;
static int muInits;
static RDCUCL_HOST *muHost;
static ULONG unitsArrived;

static void FakeCommand(void *context, RDCUMS_XCMD *cmd)
{
    (void)context;
    (void)cmd;
}

void RdcuUasMuInit(RDCUUAS_MU *mu, RDCUCL_HOST *host, RDCUCL_INST *(*enter)(PVOID fe), void (*leave)(PVOID fe),
                   PVOID fe, const RDCUUAS_LUN_INFO *info, RDCUMS_XPORT *xport)
{
    ULONG i;

    muInits++;
    memset(mu, 0, sizeof(*mu));
    mu->Host = host;
    mu->Enter = enter;
    mu->Leave = leave;
    mu->Fe = fe;
    mu->Count = info->Count;
    for (i = 0; i < info->Count && i < RDCUUAS_MAX_LUNS; i++) {
        mu->Lun[i] = info->Lun[i];
    }
    memset(xport, 0, sizeof(*xport));
    xport->Command = FakeCommand;
    xport->Context = mu;
    xport->Units = info->Count;
    xport->MaxXfer = info->MaxTransfer;
    muHost = host;
}

/* The unit core's attach over the transport: the engine entered and left
   through it, and each unit's arrival told. */
RDCUCL_STATUS RdcuMsAttachOver(RDCUCL_HOST *host, const RDCUMS_XPORT *xport, RDCUMS_INST **inst)
{
    RDCUUAS_MU *mu = (RDCUUAS_MU *)xport->Context;
    ULONG i;

    attachOvers++;
    xportSeen = *xport;
    msHostSeen = host;
    enteredAtAttach = mu->Enter(mu->Fe);
    if (enteredAtAttach != NULL) {
        mu->Leave(mu->Fe);
    }
    unitsArrived = 0;
    for (i = 0; i < xport->Units && i < RDCUUAS_MAX_LUNS; i++) {
        RdcuMsUnitArrived(host, (RDCUMS_UNIT *)(void *)&fakeUnits[i]);
        unitsArrived++;
    }
    *inst = &unitInst;
    return RDCUCL_OK;
}

static void UcDetach(RDCUCL_INST *inst)
{
    ULONG i;

    check(inst == &unitInst, "the unit core's own instance detached");
    Seq("detach");
    for (i = 0; i < unitsArrived; i++) {
        RdcuMsUnitLeft(msHostSeen, (RDCUMS_UNIT *)(void *)&fakeUnits[i]);
    }
    unitsArrived = 0;
}

static ULONG UcWork(RDCUCL_INST *inst, ULONG *notBefore)
{
    (void)inst;
    (void)notBefore;
    return RDCUCL_WORK_IDLE;
}

const RDCUCL_CLASS RdcuMsClass = {
    RDCUCL_CONTRACT_VERSION, "storage", NULL, 0, NULL, 0, NULL, UcDetach, UcWork, NULL, NULL, NULL, NULL, NULL, NULL
};

/* Under VMM with the side (record 0047, sections 5 to 7). */
static void TestVmmSide(void)
{
    PDEVICE_RELATIONS rel;
    PIRP irp;
    NTSTATUS st;
    int made;
    int inv;

    platVmm = 1;
    sideOffered = 1;
    sideAsked = 0;
    sideBegins = 0;
    sideOnAtBegin = 0;
    sideBeginAnswer = 0;
    {
        static WCHAR key[] = L"System\\CurrentControlSet\\Services\\Class\\USB\\0004";
        UNICODE_STRING kp;

        kp.Buffer = key;
        kp.Length = (USHORT)(sizeof(key) - sizeof(WCHAR));
        kp.MaximumLength = (USHORT)sizeof(key);
        UasFvBegin(&driver, &kp);
        check(sidePath == (const unsigned short *)key && sideBytes == kp.Length,
              "the side given the registry path DriverEntry was given (record 0034, section 2.16)");
    }
    check(sideAsked == 1 && sideDriver == (PVOID)&driver && UasFvOn(), "under VMM the side taken at the start of the driver");
    check(sideBegins == 1 && sideOnAtBegin && sideBeginDriver == (PVOID)&driver,
          "the side's second phase called once, after the side is published (record 0034, section 2.15)");
    check(driverExt.AddDevice(&driver, &busPdo) == STATUS_SUCCESS, "a function device under VMM with the side");
    fdoDev = lastSource;
    InfoUnits(2);
    seq[0] = 0;
    sideArrived = sideLeft = sideChanged = sideGone = sideFeOther = sideTook = 0;
    attachOvers = 0;
    muInits = 0;
    made = hostsMade;
    check(Pnp(fdoDev, IRP_MN_START_DEVICE) == STATUS_SUCCESS, "the start under VMM with the side");
    check(hostsMade == made + 2 && muInits == 1 && attachOvers == 1, "the engine's host, then the unit core's, attached over the transport");
    check(strstr(seq, "ustart") != NULL && msHostSeen == muHost && Fdo()->MsHost == muHost && muHost != NULL,
          "the unit core's host published on the device and started");
    check(enteredAtAttach == &theInst, "the engine's instance admitted before the unit core's attach");
    check(Fdo()->Mu.Fe == (PVOID)Fdo() && Fdo()->Mu.Count == 2 && xportSeen.Units == 2 && xportSeen.MaxXfer == 65536,
          "the transport over the engine's two units, its largest command the engine's");
    check(xportSeen.Submit == NULL && sideAsyncEnabled == 0 && xportSeen.IosBridgeHeader == 0,
          "WINWDM own-IOS keeps the worker path");
    check(xportSeen.Vendor == 0x0781 && xportSeen.Product == 0x5581, "the device's vendor and product for the log");
    check(sideArrived == 2 && sideFeOther == 0, "each unit's arrival told the side with the function device");
    check(Fdo()->UnitCount == 0, "no unit device of the front end's under VMM");
    /* the side's own device: taken by the side first, not by the front end */
    memset(&sideExt, 0, sizeof(sideExt));
    sideDev.DeviceExtension = &sideExt;
    irp = NewIrp(IRP_MJ_CREATE, 0);
    st = Send(&sideDev, irp);
    check(st == (NTSTATUS)0x1234L && sideTook == 1, "a request of the side's own device taken by the side");
    free(irp);
    /* a notice of a medium's change */
    RdcuMsMediumChanged(muHost, (RDCUMS_UNIT *)(void *)&fakeUnits[0]);
    check(sideChanged == 1 && sideFeOther == 0, "a medium's change told the side");
    inv = invalidations;
    RdcuMsWdRescan(Fdo());
    check(invalidations == inv + 1, "the side's rescan asks the bus relations again");
    /* the bus relations: the side's children */
    irp = NewIrp(IRP_MJ_PNP, IRP_MN_QUERY_DEVICE_RELATIONS);
    irp->Stack[irp->Cur].Parameters.QueryDeviceRelations.Type = BusRelations;
    (void)Send(fdoDev, irp);
    rel = (PDEVICE_RELATIONS)irp->IoStatus.Information;
    check(rel != NULL && rel->Count == 1 && rel->Objects[0] == &sideKid && irp->IoStatus.Status == STATUS_SUCCESS,
          "the side's child in the bus relations under VMM");
    if (rel != NULL) {
        ExFreePool(rel);
    }
    free(irp);
    /* the removal: the engine first, then the unit core's host, its units
       left, then the side's Gone */
    seq[0] = 0;
    check(Pnp(fdoDev, IRP_MN_REMOVE_DEVICE) == STATUS_SUCCESS, "the removal under VMM with the side");
    check(strcmp(seq, "estop ustop detach left left udelete gone ") == 0,
          "the engine stopped, then the unit core's host, its units left, deleted, then the side's Gone");
    check(sideLeft == 2 && sideGone == 1 && sideFeOther == 0, "every unit left, the side's children gone with the device");

    sideNtkern = 1;
    UasFvBegin(&driver, NULL);
    check(driverExt.AddDevice(&driver, &busPdo) == STATUS_SUCCESS, "a function device on NTKERN");
    fdoDev = lastSource;
    check(Pnp(fdoDev, IRP_MN_START_DEVICE) == STATUS_SUCCESS, "start on NTKERN");
    check(xportSeen.Submit == RdcuUasMuSubmit && sideAsyncEnabled == 1 &&
          xportSeen.IosBridgeHeader == RdcuUasMuBridgeHeader(),
          "NTKERN VMM enables deferred pieces and gives the side the bridge header size");
    made = lowerCalls;
    check(Pnp(fdoDev, IRP_MN_QUERY_REMOVE_DEVICE) == STATUS_SUCCESS &&
          Pnp(fdoDev, IRP_MN_CANCEL_REMOVE_DEVICE) == STATUS_SUCCESS &&
          lowerCalls == made + 2 && !engHolding && xportSeen.Submit == RdcuUasMuSubmit,
          "NTKERN query and cancel remove pass through without closing deferred admission");
    check(Pnp(fdoDev, IRP_MN_REMOVE_DEVICE) == STATUS_SUCCESS, "remove the NTKERN device");
    sideNtkern = 0;

    /* a unit core's host that does not start: unpublished, deleted, the
       device running on */
    check(driverExt.AddDevice(&driver, &busPdo) == STATUS_SUCCESS, "a second function device under VMM");
    fdoDev = lastSource;
    unitStartAnswer = RDCUCL_E_NOMEM;
    seq[0] = 0;
    sideArrived = 0;
    check(Pnp(fdoDev, IRP_MN_START_DEVICE) == STATUS_SUCCESS, "the start goes on when the unit core's host does not");
    check(strcmp(seq, "ustart udelete ") == 0 && Fdo()->MsHost == NULL && Fdo()->Inst == &theInst,
          "the unit core's host unpublished and deleted, the engine bound");
    RdcuMsUnitArrived(muHost, (RDCUMS_UNIT *)(void *)&fakeUnits[0]);
    check(sideArrived == 0, "a notice of the host deleted reaches no side");
    unitStartAnswer = RDCUCL_OK;
    seq[0] = 0;
    check(Pnp(fdoDev, IRP_MN_REMOVE_DEVICE) == STATUS_SUCCESS, "its removal");
    check(strcmp(seq, "estop gone ") == 0, "the engine stopped, no unit core's host to stop, the side's Gone");

    /* no side under VMM: the units in the log, no unit core's host */
    /* a side whose second phase fails: not taken */
    sideOffered = 1;
    sideBegins = 0;
    sideBeginAnswer = -1;
    UasFvBegin(&driver, NULL);
    check(sideBegins == 1 && !UasFvOn(), "a side whose second phase fails is not taken");
    sideBeginAnswer = 0;
    sideOffered = 0;
    sideBegins = 0;
    UasFvBegin(&driver, NULL);
    check(!UasFvOn() && sideBegins == 0, "no side taken, no second phase called");
    /* the side's holding device, which has no extension, reached while no
       side's table is published (inside the side's start at DriverEntry):
       refused, its extension never read */
    sideDev.DeviceExtension = NULL;
    irp = NewIrp(IRP_MJ_CREATE, 0);
    st = Send(&sideDev, irp);
    check(st == STATUS_INVALID_DEVICE_REQUEST && irp->Completed == 1 && irp->IoStatus.Status == STATUS_INVALID_DEVICE_REQUEST,
          "a request of a device with no extension, no side published: refused");
    free(irp);
    sideDev.DeviceExtension = &sideExt;
    check(driverExt.AddDevice(&driver, &busPdo) == STATUS_SUCCESS, "a function device under VMM, no side");
    fdoDev = lastSource;
    made = hostsMade;
    seq[0] = 0;
    check(Pnp(fdoDev, IRP_MN_START_DEVICE) == STATUS_SUCCESS && hostsMade == made + 1 && Fdo()->MsHost == NULL &&
          seq[0] == 0, "no side: the engine's host alone");
    check(Pnp(fdoDev, IRP_MN_REMOVE_DEVICE) == STATUS_SUCCESS, "its removal");
    platVmm = 0;
    UasFvBegin(&driver, NULL);
}
#endif /* !_WIN64 */

static void TestVmm(void)
{
    PIRP irp;
    long devs;

    platVmm = 1;
    check(driverExt.AddDevice(&driver, &busPdo) == STATUS_SUCCESS, "a second function device");
    fdoDev = lastSource;
    devs = devicesAlive;
    invalidations = 0;
    InfoUnits(2);
    logText[0] = 0;
    check(Pnp(fdoDev, IRP_MN_START_DEVICE) == STATUS_SUCCESS, "the start under VMM");
    check(Fdo()->UnitCount == 0 && devicesAlive == devs && invalidations == 0, "no unit device under VMM");
    check(Fdo()->PortDev == NULL && configCounts.ScsiPort == 3, "no SCSI port number under VMM");
    check(strstr(logText, "unit 1, type 05, no unit device under VMM") != NULL, "each unit named in the log");
    irp = NewIrp(IRP_MJ_PNP, IRP_MN_QUERY_DEVICE_RELATIONS);
    irp->Stack[irp->Cur].Parameters.QueryDeviceRelations.Type = BusRelations;
    (void)Send(fdoDev, irp);
    check(irp->IoStatus.Information == 0 && lowerSaw == NULL, "the bus relations passed down untouched under VMM");
    free(irp);
    check(Pnp(fdoDev, IRP_MN_REMOVE_DEVICE) == STATUS_SUCCESS, "the removal under VMM");
    platVmm = 0;
}

static void TestMapper(void)
{
    static const ULONG denied[] = {
        IOCTL_SCSI_PASS_THROUGH, IOCTL_SCSI_PASS_THROUGH_DIRECT,
        IOCTL_ATA_PASS_THROUGH, IOCTL_ATA_PASS_THROUGH_DIRECT, IOCTL_SCSI_MINIPORT
    };
    union {
        STORAGE_PROPERTY_QUERY q;
        STORAGE_ADAPTER_DESCRIPTOR a;
        SCSI_ADDRESS address;
    } buf;
    PIRP irp;
    PDEVICE_RELATIONS rel;
    UAS_PDO *pdo;
    TSRB *t;
    TSRB *abort;
    RDCUUAS_REQ *r;
    ULONG_PTR got;
    unsigned int i;
    int was;
    long blocks;
    long devices;
    PDEVICE_OBJECT firstChild;
    PDEVICE_OBJECT secondChild;
    PUCHAR large;
    PUCHAR aligned;
    TSRB *probe;
    RDCUUAS_REQ *sample;
    unsigned int bytes;
    int mapped;
#if !defined(_WIN64)
    int gone;
#endif

    platVmm = 1;
#if !defined(_WIN64)
    sideOffered = 1;
    UasFvBegin(&driver, NULL);
    check(UasFvOn(), "the IOS side is available during mapper START and REMOVE");
#endif
    policyStatus = STATUS_SUCCESS;
    policyBytes = 2097152;
    InfoUnits(5);
    lunInfo.Inquiry[2][0] = 0x0E;
    lunInfo.Inquiry[3][1] = 0x80;
    lunInfo.Inquiry[4][0] = 0x20;
    RegSet(0, "RdcUsbUasMapper", REG_BINARY, 4, 1);
    check(driverExt.AddDevice(&driver, &busPdo) == STATUS_SUCCESS, "mapper function added");
    fdoDev = lastSource;
    invalidations = 0;
    logText[0] = 0;
    check(Pnp(fdoDev, IRP_MN_START_DEVICE) == STATUS_SUCCESS, "mapper START");
    check(Fdo()->Mapper && !Fdo()->Host->InlineRetire && Fdo()->PortDev == NULL && Fdo()->MsHost == NULL &&
          Fdo()->UnitCount == 2 && invalidations == 0 &&
          strstr(logText, "mapper mode, RdcUsbUasMapper 1 (hardware key)") != NULL &&
          strstr(logText, "mapper omits unit 1, type 05") != NULL &&
          strstr(logText, "mapper omits unit 3, type 00, RMB 1") != NULL,
          "mapper exposes only fixed disks and does not invalidate at START");
    if (Fdo()->UnitCount != 2) {
        exit(1);
    }
    Fdo()->Br.TeleOff = TRUE;   /* The abort deadline must tick without telemetry. */
    pdo = Unit(1);
    check(pdo->Lun == 2 && pdo->Self->Characteristics == 0 &&
          (pdo->Self->Flags & DO_POWER_PAGABLE) != 0 && (fdoDev->Flags & DO_POWER_PAGABLE) != 0,
          "mapper PDO characteristics and power flags");
    irp = NewIrp(IRP_MJ_PNP, IRP_MN_QUERY_DEVICE_RELATIONS);
    irp->Stack[irp->Cur].Parameters.QueryDeviceRelations.Type = BusRelations;
    check(Send(fdoDev, irp) == STATUS_SUCCESS, "mapper BusRelations answered");
    rel = (PDEVICE_RELATIONS)irp->IoStatus.Information;
    check(rel != NULL && rel->Count == 2 && rel->Objects[0] == Unit(0)->Self &&
          rel->Objects[1] == pdo->Self, "only fixed disks reported to the mapper");
    if (rel != NULL) {
        for (i = 0; i < rel->Count; i++) {
            rel->Objects[i]->Refs--;
        }
        ExFreePool(rel);
    }
    free(irp);
    irp = NewIrp(IRP_MJ_PNP, IRP_MN_QUERY_DEVICE_RELATIONS);
    irp->Stack[irp->Cur].Parameters.QueryDeviceRelations.Type = TargetDeviceRelation;
    (void)Send(fdoDev, irp);
    check(irp->IoStatus.Information == 0 && lowerSaw == NULL,
          "the mapper leaves non-bus relations to the lower device");
    free(irp);

    Fdo()->PortNumber = 17;
    check(Control(pdo, IOCTL_SCSI_GET_ADDRESS, &buf, 0, sizeof(buf.address), &got) == STATUS_SUCCESS &&
          got == sizeof(buf.address) && buf.address.Length == sizeof(buf.address) &&
          buf.address.PortNumber == 0 && buf.address.PathId == 0 && buf.address.TargetId == 0 &&
          buf.address.Lun == 2, "mapper address is 0/0/0/LUN");
    buf.q.PropertyId = StorageAdapterProperty;
    buf.q.QueryType = PropertyStandardQuery;
    check(Control(pdo, IOCTL_STORAGE_QUERY_PROPERTY, &buf, sizeof(buf.q), sizeof(buf), &got) == STATUS_SUCCESS &&
          buf.a.MaximumTransferLength == 65536 && Fdo()->MaxTransfer == 262144 &&
          selectedBytes == 262144 && noteValues[0] == 262144,
          "the advertisement is clamped and the engine limit remains available");
    for (i = 0; i < sizeof(denied) / sizeof(denied[0]); i++) {
        logText[0] = 0;
        check(Control(pdo, denied[i], &buf, 0, 0, &got) == STATUS_INVALID_DEVICE_REQUEST && got == 0 &&
              strstr(logText, "denied IOCTL") != NULL, "first denied mapper IOCTL logged");
        logText[0] = 0;
        check(Control(pdo, denied[i], &buf, 0, 0, &got) == STATUS_INVALID_DEVICE_REQUEST &&
              strstr(logText, "denied IOCTL") == NULL, "repeated denial is silent");
    }
    for (i = 0; i < 17; i++) {
        logText[0] = 0;
        check(Control(pdo, 0x00070000UL, &buf, 0, 0, &got) == STATUS_INVALID_DEVICE_REQUEST &&
              (strstr(logText, "unknown IOCTL 00070000") != NULL) == (i < 16),
              "unknown mapper IOCTL diagnostics stop after 16");
        abort = NewSrb(SRB_FUNCTION_ABORT_COMMAND);
        logText[0] = 0;
        (void)SendSrb(pdo, abort);
        check((strstr(logText, "ABORT_COMMAND") != NULL) == (i < 16),
              "mapper abort arrival diagnostics stop after 16");
        FreeSrb(abort);
    }

    checkMapperSubmitRef = 1;
    large = (PUCHAR)malloc(262656 + 2 * PAGE_SIZE);
    aligned = (PUCHAR)(((ULONG_PTR)large + PAGE_SIZE - 1) & ~((ULONG_PTR)PAGE_SIZE - 1));
    mapped = maps;
    was = submits;
    failMap = 1;
    for (i = 0; i < 17; i++) {
        probe = NewRead(262656, 1, 0);
        probe->Mdl.Va = probe->Mdl.Backing = (PVOID)aligned;
        probe->Mdl.ByteCount = 262656;
        probe->Srb.DataBuffer = aligned;
        logText[0] = 0;
        check(SendSrb(Unit(0), probe) == STATUS_INVALID_DEVICE_REQUEST &&
              probe->Srb.SrbStatus == RDCUUAS_SRB_INVALID_REQUEST &&
              maps == mapped && submits == was && Unit(0)->MapperOutstanding == 0,
              "oversize mapper SRB refused before mapping or submission");
        check((strstr(logText, "refused 262656 bytes above engine limit 262144") != NULL) == (i < 16),
              "mapper refusal diagnostics stop after 16");
        check((strstr(logText, "MDL flags 0000 unmapped VA offset 000 data offset 000 bytes 262656 depth 0") != NULL) == (i < 16),
              "first 16 incoming SRBs are traced even when refused by size");
        FreeSrb(probe);
    }
    failMap = 0;
    probe = NewRead(66048, 0, 0);
    probe->Srb.DataBuffer = large;
    logText[0] = 0;
    check(SendSrb(Unit(0), probe) == STATUS_PENDING && strstr(logText, "exceeds 64 KiB") != NULL,
          "exhausting the refusal log leaves a separate large-SRB diagnostic");
    sample = Newest();
    if (sample == NULL) {
        exit(1);
    }
    EngDone(sample, RDCUUAS_SRB_SUCCESS, 0, 66048, 0);
    FreeSrb(probe);

    t = NewRead(65537, 0, 0);
    t->Srb.DataBuffer = large;
    t->Srb.TimeOutValue = 0;
    t->Irp->Cancel = TRUE;
    logText[0] = 0;
    check(SendSrb(pdo, t) == STATUS_PENDING, "a command above the advertisement reaches the engine");
    r = Newest();
    if (r == NULL) {
        exit(1);
    }
    check(r->Length == 65537 && r->TimeoutS == 20 && strstr(logText, "exceeds 64 KiB") != NULL &&
          strstr(logText, "MDL flags 0000 no MDL") != NULL && strstr(logText, "bytes 65537 depth 0") != NULL,
          "oversize and no-MDL diagnostics with ordinary timeout");
    for (i = 0; i < 17; i++) {
        bytes = (i == 0) ? 65536 : (i == 1) ? 66048 : 262144;
        probe = NewRead(bytes, 1, 0);
        probe->Mdl.Va = aligned + 0x23;
        probe->Mdl.ByteCount = 262144 + 512;
        probe->Mdl.Backing = aligned + 0x23;
        probe->Mdl.MappedSystemVa = aligned + 0x23;
        probe->Srb.DataBuffer = aligned + 0x45;
        probe->Mdl.MdlFlags = (USHORT)((i == 0) ? MDL_MAPPED_TO_SYSTEM_VA :
                                      (i == 1) ? MDL_SOURCE_IS_NONPAGED_POOL : 0);
        mapped = maps;
        logText[0] = 0;
        check(SendSrb(pdo, probe) == STATUS_PENDING, "mapper boundary SRB reaches the engine");
        sample = Newest();
        if (sample == NULL || sample == r) {
            exit(1);
        }
        check(sample->Length == bytes && sample->Buffer == aligned + 0x45 &&
              maps == mapped + (i >= 2) && pdo->MapperOutstanding == 2,
              "mapper maps only an unmapped MDL and admits the full SRB");
        check((strstr(logText, "exceeds 64 KiB") != NULL) == (i > 0 && i < 16),
              "large mapper diagnostics stop after 16");
        check((strstr(logText, "MDL flags") != NULL) == (i < 15), "MDL diagnostics stop after 16");
        if (i < 15) {
            check(strstr(logText, i == 0 ? "MDL flags 0001 mapped" :
                                  i == 1 ? "MDL flags 0004 nonpaged" : "MDL flags 0000 unmapped") != NULL &&
                  strstr(logText, "VA offset 023 data offset 045") != NULL &&
                  strstr(logText, "depth 1") != NULL, "mapper logs incoming MDL, page offsets and existing queue depth");
        }
        EngDone(sample, RDCUUAS_SRB_SUCCESS, 0, bytes, 0);
        check(probe->Irp->Completed == 1 && pdo->MapperOutstanding == 1, "completion returns one admission");
        FreeSrb(probe);
    }
    probe = NewRead(512, 1, 0);
    failMap = 1;
    check(SendSrb(pdo, probe) == STATUS_DEVICE_BUSY && probe->Srb.SrbStatus == RDCUUAS_SRB_BUSY &&
          pdo->MapperOutstanding == 1, "a simulated NULL mapping returns BUSY and releases its admission");
    failMap = 0;
    FreeSrb(probe);
    probe = NewRead(512, 0, 0);
    failAlloc = 1;
    check(SendSrb(pdo, probe) == STATUS_DEVICE_BUSY && probe->Srb.SrbStatus == RDCUUAS_SRB_BUSY &&
          pdo->MapperOutstanding == 1, "command allocation failure returns BUSY and releases its admission");
    failAlloc = 0;
    FreeSrb(probe);
    pdo->MapperDeadlines = 15;
    blocks = allocated - 1;
    holdMapperAbort = 1;
    was = aborts;
    secondsToRun = 39;
    RunThreads();
    check(aborts == was && t->Irp->Completed == 0, "no mapper abort before the total age");
    secondsToRun = 1;
    logText[0] = 0;
    RunThreads();
    check(aborts == was + 1 && t->Irp->Completed == 0 && lastVictim == r &&
          mapperAbortCtl != NULL && strstr(logText, "reached 40 s, abort") != NULL,
          "at the deadline log and ask once while retaining the IRP");
    secondsToRun = 2;
    RunThreads();
    check(aborts == was + 1 && t->Irp->Completed == 0, "no repeated abort or early completion");
    logText[0] = 0;
    EngDone(r, RDCUUAS_SRB_ABORTED, 0, 0, 0);
    check(t->Irp->Completed == 1 && strstr(logText, "Cancel 1") != NULL &&
          Newest() == NULL, "engine handback completes exactly once with cancellation logged");
    if (mapperAbortCtl != NULL) {
        mapperAbortCtl->Complete(mapperAbortCtl);
    }
    mapperAbortCtl = NULL;
    holdMapperAbort = 0;
    check(allocated == blocks, "abort handback released the last reference");
    FreeSrb(t);
    free(large);

    irp = PowerIrp(SystemPowerState, PowerSystemSleeping3);
    (void)Send(fdoDev, irp);
    RunThreads();
    free(irp);
    irp = PowerIrp(SystemPowerState, PowerSystemWorking);
    (void)Send(fdoDev, irp);
    RunThreads();
    free(irp);
    for (i = 0; i < 17; i++) {
        t = NewRead(512, 1, 0);
        t->Srb.TimeOutValue = 0;
        logText[0] = 0;
        (void)SendSrb(pdo, t);
        r = Newest();
        if (r == NULL) {
            exit(1);
        }
        check(r->TimeoutS == (i == 0 ? 55UL : 20UL), "resume allowance is used once");
        check(strstr(logText, "MDL flags") == NULL, "MDL diagnostics stay at the cap");
        EngDone(r, RDCUUAS_SRB_SUCCESS, 0, 512, 0);
        check(strstr(logText, "completed, Cancel") == NULL, "ordinary mapper completions are silent");
        FreeSrb(t);
    }

    irp = PowerIrp(SystemPowerState, PowerSystemSleeping3);
    (void)Send(fdoDev, irp);
    RunThreads();
    free(irp);
    resumeAnswer = RDCUCL_E_GONE;
    irp = PowerIrp(SystemPowerState, PowerSystemWorking);
    (void)Send(fdoDev, irp);
    RunThreads();
    free(irp);
    resumeAnswer = RDCUCL_OK;

    blocks = allocated;
    t = NewRead(512, 1, 0);
    t->Srb.TimeOutValue = 0;
    (void)SendSrb(pdo, t);
    r = Newest();
    check(r != NULL && r->TimeoutS == 20, "a failed wake clears the resume allowance");
    was = aborts;
    mapperAbortAnswer = RDCUCL_E_GONE;
    secondsToRun = 41;
    logText[0] = 0;
    RunThreads();
    mapperAbortAnswer = RDCUCL_OK;
    check(aborts == was + 1 && strstr(logText, "reached 40 s, abort") == NULL &&
          t->Irp->Completed == 0 && ((UAS_CMD *)r->Context)->Refs == 1,
          "a failed deadline abort stays quiet at the cap and releases both tick references");
    EngDone(r, RDCUUAS_SRB_TIMEOUT, 0, 0, 0);
    check(t->Irp->Completed == 1 && allocated == blocks &&
          strstr(logText, "Cancel 0") != NULL, "timed-out handback completes once and frees the command");
    FreeSrb(t);

    for (i = 0; i < 15; i++) {
        ULONG result = i == 0 ? RDCUUAS_SRB_SUCCESS : i == 1 ? RDCUUAS_SRB_TIMEOUT : RDCUUAS_SRB_ABORTED;

        t = NewRead(512, 1, 0);
        t->Irp->Cancel = (BOOLEAN)(i == 0);
        (void)SendSrb(pdo, t);
        logText[0] = 0;
        EngDone(Newest(), result, 0, 0, 0);
        check((strstr(logText, i == 0 ? "Cancel 1" : "Cancel 0") != NULL) == (i < 14),
              "cancelled, timed-out and aborted completion diagnostics stop after 16");
        FreeSrb(t);
    }

    t = NewRead(512, 1, 0);
    completeMapperSubmit = 1;
    (void)SendSrb(pdo, t);
    completeMapperSubmit = 0;
    check(t->Irp->Completed == 1 && allocated == blocks, "inline submit handback releases the command");
    FreeSrb(t);

#if !defined(_WIN64)
    /* Seed the IOS slot so an erroneous mapper STOP call is observable. */
    check(RdcuClWhCreate(&RdcuMsClass, NULL, &Fdo()->MsHost) == RDCUCL_OK,
          "a stopped IOS host for the mapper STOP guard");
#endif
    check(Pnp(fdoDev, IRP_MN_STOP_DEVICE) == STATUS_SUCCESS, "mapper STOP");
#if !defined(_WIN64)
    check(Fdo()->MsHost != NULL, "mapper STOP skips the IOS unbind");
    UasFvUnbind(Fdo());
#endif
    RegSet(0, "RdcUsbUasMapper", REG_DWORD, 4, 0);
    limitFound = 1;
    limitType = REG_DWORD;
    limitLength = 4;
    limitValue = 131072;
    logText[0] = 0;
    check(Pnp(fdoDev, IRP_MN_START_DEVICE) == STATUS_SUCCESS && Fdo()->Mapper && Unit(1) == pdo &&
          strstr(logText, "changed RdcUsbUasMapper 0 ignored") != NULL, "restart keeps the mapper family");
    check(Fdo()->MaxTransfer == 131072 && noteValues[0] == 131072, "mapper honors a smaller device limit");
    check(Pnp(fdoDev, IRP_MN_STOP_DEVICE) == STATUS_SUCCESS, "stop after mapper device-limit read");
    policyBytes = 98304;
    check(Pnp(fdoDev, IRP_MN_START_DEVICE) == STATUS_SUCCESS && Fdo()->MaxTransfer == 98304 &&
          noteValues[0] == 98304 && noteValues[1] == UAS_BR_TELE_SRC_BUS,
          "a mapper device override cannot raise the bus limit");
    check(Pnp(fdoDev, IRP_MN_STOP_DEVICE) == STATUS_SUCCESS, "stop after mapper bus-limit read");
    policyBytes = 2097152;
    limitFound = 0;
    pipeCeiling = 32768;
    check(Pnp(fdoDev, IRP_MN_START_DEVICE) == STATUS_SUCCESS && Fdo()->MaxTransfer == 32768 &&
          noteValues[0] == 32768, "mapper honors a smaller pipe limit");
    probe = NewRead(33280, 1, 0);
    probe->Mdl.ByteCount = 33280;
    mapped = maps;
    failMap = 1;
    check(SendSrb(pdo, probe) == STATUS_INVALID_DEVICE_REQUEST &&
          probe->Srb.SrbStatus == RDCUUAS_SRB_INVALID_REQUEST && maps == mapped,
          "PDO refuses above the smaller engine limit even below the advertisement");
    failMap = 0;
    FreeSrb(probe);
    pipeCeiling = RDCUUAS_COMMAND_MAX;
    t = NewRead(512, 1, 0);
    (void)SendSrb(pdo, t);
    holdMapperAbort = 1;
    secondsToRun = 40;
    RunThreads();
    holdMapperAbort = 0;
    check(mapperAbortCtl != NULL && t->Irp->Completed == 0 &&
          ((UAS_CMD *)mapperAbortCtl->Context)->Refs == 2,
          "the tick returned while the original command and its abort remain outstanding");
    blocks = allocated;
    devices = devicesAlive;
    firstChild = Unit(0)->Self;
    secondChild = pdo->Self;
#if !defined(_WIN64)
    gone = sideGone;
#endif
    check(Pnp(fdoDev, IRP_MN_REMOVE_DEVICE) == STATUS_SUCCESS, "mapper REMOVE with an abort held");
    check(t->Irp->Completed == 1 && t->Srb.SrbStatus == RDCUUAS_SRB_NO_DEVICE &&
          mapperAbortCtl == NULL && allocated < blocks && devicesAlive == devices - 1,
          "parent REMOVE drains the victim and the abort and leaves the children for their own REMOVE");
    check(Pnp(firstChild, IRP_MN_REMOVE_DEVICE) == STATUS_SUCCESS &&
          Pnp(secondChild, IRP_MN_REMOVE_DEVICE) == STATUS_SUCCESS && devicesAlive == devices - 3,
          "both mapper children can be removed after the parent");
    FreeSrb(t);
    checkMapperSubmitRef = 0;
#if !defined(_WIN64)
    check(sideGone == gone, "mapper REMOVE skips the IOS Gone callback");
    sideOffered = 0;
    UasFvBegin(&driver, NULL);
#endif

    RegSet(0, "RdcUsbUasMapper", REG_DWORD, 2, 1);
    check(driverExt.AddDevice(&driver, &busPdo) == STATUS_SUCCESS, "new VMM function added");
    fdoDev = lastSource;
    check(Pnp(fdoDev, IRP_MN_START_DEVICE) == STATUS_SUCCESS && !Fdo()->Mapper &&
          Fdo()->UnitCount == 0, "malformed mapper value leaves own-IOS selected");
    check(Pnp(fdoDev, IRP_MN_STOP_DEVICE) == STATUS_SUCCESS, "own-IOS STOP");
    RegSet(0, "RdcUsbUasMapper", REG_DWORD, 4, 1);
    check(Pnp(fdoDev, IRP_MN_START_DEVICE) == STATUS_SUCCESS && !Fdo()->Mapper &&
          Fdo()->UnitCount == 0, "a later mapper setting cannot switch an own-IOS parent");
    check(!Fdo()->Host->InlineRetire, "without a published IOS side the adapter stays queued");
    check(Fdo()->MaxTransfer == 65536, "own-IOS engine stays at 64 KiB");
    check(Pnp(fdoDev, IRP_MN_REMOVE_DEVICE) == STATUS_SUCCESS, "own-IOS parent removed");
#if !defined(_WIN64)
    RegSet(0, "RdcUsbUasMapper", REG_DWORD, 4, 0);
    sideOffered = 1;
    for (sideNtkern = 0; sideNtkern < 2; sideNtkern++) {
        UasFvBegin(&driver, NULL);
        check(driverExt.AddDevice(&driver, &busPdo) == STATUS_SUCCESS, "IOS-host function added");
        fdoDev = lastSource;
        check(Pnp(fdoDev, IRP_MN_START_DEVICE) == STATUS_SUCCESS && !Fdo()->Mapper,
              "IOS-host function starts on its own IOS side");
        check(Fdo()->Host->InlineRetire == (sideNtkern && RDCU_AW_INLINE_RETIRE),
              "only the native IOS host can opt in when compiled in");
        check(Pnp(fdoDev, IRP_MN_REMOVE_DEVICE) == STATUS_SUCCESS, "IOS-host parent removed");
    }
    sideNtkern = sideOffered = sideAsyncEnabled = 0;
    UasFvBegin(&driver, NULL);
    RegSet(0, "RdcUsbUasMapper", REG_DWORD, 4, 1);
#endif
    platVmm = 0;
    check(driverExt.AddDevice(&driver, &busPdo) == STATUS_SUCCESS, "NT function added");
    fdoDev = lastSource;
    logText[0] = 0;
    check(Pnp(fdoDev, IRP_MN_START_DEVICE) == STATUS_SUCCESS && !Fdo()->Mapper &&
          Fdo()->MaxTransfer == 2097152 && !Fdo()->Host->InlineRetire &&
          strstr(logText, "RdcUsbUasMapper ignored on NT") != NULL, "NT ignores the mapper value and keeps its engine limit");
    check(Pnp(fdoDev, IRP_MN_REMOVE_DEVICE) == STATUS_SUCCESS, "NT parent removed");
    regCount = 0;
    policyStatus = STATUS_NOT_SUPPORTED;
    policyBytes = 1048576;
}

static void TestWaitSignal(void)
{
    KEVENT event;
    ULONGLONG before = fakeNow;

    KeInitializeEvent(&event, SynchronizationEvent, TRUE);
    unsatisfiedWait = 1;
    UasFeWaitSignal(&event);
    check(!event.Signalled && fakeNow - before == 10000,
          "an anomalous wait retries after one millisecond and takes the signal");
}

/* Two function devices and the storage front end's NT side side by side
   (questions 926 and 928): each takes a number no other device holds, the
   name decides, and a number given back is taken again; with no number to
   be had the start goes on and the units answer no address. */
static void TestPortNumbers(void)
{
    union { SCSI_ADDRESS s; UCHAR b[64]; } u;
    PDEVICE_OBJECT a;
    PDEVICE_OBJECT b;
    ULONG_PTR got;

    /* the storage front end's NT side holds 3 (rdcumsnp.c, by name) */
    takenNames[2] = "\\Device\\ScsiPort3";
    InfoUnits(1);
    check(driverExt.AddDevice(&driver, &busPdo) == STATUS_SUCCESS, "a function device A");
    a = lastSource;
    check(Pnp(a, IRP_MN_START_DEVICE) == STATUS_SUCCESS, "A starts");
    check(((UAS_FDO *)a->DeviceExtension)->PortNumber == 2 && NamedDevice("\\Device\\ScsiPort2") != NULL,
          "A takes 2, given back by the earlier device's removal");
    check(configCounts.ScsiPort == 3, "a count already past the number not changed");
    check(driverExt.AddDevice(&driver, &busPdo) == STATUS_SUCCESS, "a function device B");
    b = lastSource;
    check(Pnp(b, IRP_MN_START_DEVICE) == STATUS_SUCCESS, "B starts");
    check(((UAS_FDO *)b->DeviceExtension)->PortNumber == 4 && NamedDevice("\\Device\\ScsiPort4") != NULL,
          "B takes 4: not A's 2, not the storage side's 3");
    check(configCounts.ScsiPort == 5, "the count raised past B's number");
    memset(&u, 0, sizeof(u));
    check(Control(((UAS_FDO *)b->DeviceExtension)->Units[0], IOCTL_SCSI_GET_ADDRESS, &u, 0, sizeof(SCSI_ADDRESS),
                  &got) == STATUS_SUCCESS && u.s.PortNumber == 4, "B's unit answers B's number");
    check(Pnp(a, IRP_MN_REMOVE_DEVICE) == STATUS_SUCCESS && NamedDevice("\\Device\\ScsiPort2") == NULL,
          "A's number given back at its removal");
    check(NamedDevice("\\Device\\ScsiPort4") != NULL, "B's number still held");
    check(Pnp(b, IRP_MN_REMOVE_DEVICE) == STATUS_SUCCESS && NamedDevice("\\Device\\ScsiPort4") == NULL,
          "B's number given back at its removal");

    /* no name can be made: the start goes on, no address */
    failNamed = 1;
    check(driverExt.AddDevice(&driver, &busPdo) == STATUS_SUCCESS, "a function device C");
    a = lastSource;
    logText[0] = 0;
    check(Pnp(a, IRP_MN_START_DEVICE) == STATUS_SUCCESS, "C starts with no port number");
    failNamed = 0;
    check(((UAS_FDO *)a->DeviceExtension)->PortDev == NULL && strstr(logText, "no SCSI port number") != NULL,
          "no number held, the reason logged");
    check(Control(((UAS_FDO *)a->DeviceExtension)->Units[0], IOCTL_SCSI_GET_ADDRESS, &u, 0, sizeof(SCSI_ADDRESS),
                  &got) == STATUS_INVALID_DEVICE_REQUEST, "its unit answers no address");
    check(((UAS_FDO *)a->DeviceExtension)->Units[0]->Self->Name[0] == 0 &&
          ((UAS_FDO *)a->DeviceExtension)->Units[0]->Self->Characteristics == 0 &&
          strstr(logText, "rdcuaspd: unit 0: no name") != NULL, "no name to be had: a unit made with none, logged");
    check(Pnp(a, IRP_MN_REMOVE_DEVICE) == STATUS_SUCCESS, "C removed");
    takenNames[2] = NULL;
}

/* The holder's requests, the count raised by one exchange against another
   start's raise, and the numbers' bounds (questions 926 and 927). */
static void TestPortLimits(void)
{
    PDEVICE_OBJECT d;
    PDEVICE_OBJECT e;
    PDEVICE_OBJECT holder;
    PIRP irp;
    int i;

    InfoUnits(1);
    /* another start raises the count to 9 between this one's read of 2 and
       its exchange: the count is not lowered to 3 */
    configCounts.ScsiPort = 2;
    raceTo = 9;
    exchanges = 0;
    check(driverExt.AddDevice(&driver, &busPdo) == STATUS_SUCCESS, "a function device D");
    d = lastSource;
    check(Pnp(d, IRP_MN_START_DEVICE) == STATUS_SUCCESS && ((UAS_FDO *)d->DeviceExtension)->PortNumber == 2,
          "D takes 2");
    check(configCounts.ScsiPort == 9 && exchanges == 1, "a count raised past D's number meanwhile left as raised");
    raceTo = 0;

    /* the holder: a power request lets the next go, nothing reaches the
       function device's handling */
    holder = ((UAS_FDO *)d->DeviceExtension)->PortDev;
    nextPower = 0;
    irp = NewIrp(IRP_MJ_POWER, IRP_MN_SET_POWER);
    check(holder != NULL && Send(holder, irp) == STATUS_INVALID_DEVICE_REQUEST && irp->Completed == 1 &&
          nextPower == 1, "the holder's power request refused, the next power request let go once");
    free(irp);
    irp = NewIrp(IRP_MJ_PNP, IRP_MN_REMOVE_DEVICE);
    check(holder != NULL && Send(holder, irp) == STATUS_INVALID_DEVICE_REQUEST && irp->Completed == 1 &&
          !holder->Deleted && nextPower == 1, "the holder's Plug and Play request refused, the holder kept");
    free(irp);
    check(Pnp(d, IRP_MN_REMOVE_DEVICE) == STATUS_SUCCESS, "D removed");

    /* 0 to 62 held elsewhere: 63, the last, is taken */
    for (i = 2; i < 63; i++) {
        sprintf(takenStore[i], "\\Device\\ScsiPort%d", i);
        takenNames[i] = takenStore[i];
    }
    configCounts.ScsiPort = 63;
    check(driverExt.AddDevice(&driver, &busPdo) == STATUS_SUCCESS, "a function device E");
    e = lastSource;
    check(Pnp(e, IRP_MN_START_DEVICE) == STATUS_SUCCESS && ((UAS_FDO *)e->DeviceExtension)->PortNumber == 63 &&
          NamedDevice("\\Device\\ScsiPort63") != NULL, "the last number, 63, taken");
    check(configCounts.ScsiPort == 64, "the count raised to 64");
    /* every number held: none taken, 64 never tried */
    check(driverExt.AddDevice(&driver, &busPdo) == STATUS_SUCCESS, "a function device F");
    d = lastSource;
    lastTried[0] = 0;
    check(Pnp(d, IRP_MN_START_DEVICE) == STATUS_SUCCESS && ((UAS_FDO *)d->DeviceExtension)->PortDev == NULL,
          "F starts with no number, every one held");
    check(strcmp(lastTried, "\\Device\\ScsiPort63") == 0, "the search ends at 63, 64 not tried");
    check(configCounts.ScsiPort == 64, "the count unchanged with no number taken");
    check(Pnp(d, IRP_MN_REMOVE_DEVICE) == STATUS_SUCCESS, "F removed");
    check(Pnp(e, IRP_MN_REMOVE_DEVICE) == STATUS_SUCCESS && NamedDevice("\\Device\\ScsiPort63") == NULL,
          "E removed, 63 given back");
    for (i = 2; i < 63; i++) {
        takenNames[i] = NULL;
    }
}

/* On 9x at either level and on NT below WDM 1.10, the end event and the
   pause stand in for both thread wait forms. */
static void TestEventJoin(int vmm, int lowWdm)
{
    TTHREAD *t;
    long devs;

    platVmm = vmm;
    wdm100 = lowWdm;
    check(driverExt.AddDevice(&driver, &busPdo) == STATUS_SUCCESS, "a function device on the event route");
    fdoDev = lastSource;
    devs = devicesAlive;
    InfoUnits(1);
    check(Pnp(fdoDev, IRP_MN_START_DEVICE) == STATUS_SUCCESS, "the start on the event route");
    t = &threads[threadCount - 1];
    check(!Fdo()->JoinThread && t->Refs == 1 && !t->Ended, "on the event route the thread made, its object referenced, no join on it to come");
    objectWaits = 0;
    handleWaits = 0;
    pauses = 0;
    lastPause = 0;
    pauseAfterEnd = 0;
    Reset();
    if (vmm) earlyWait = &Fdo()->Ended;
    check(Pnp(fdoDev, IRP_MN_STOP_DEVICE) == STATUS_SUCCESS, "the stop on the event route returns");
    if (vmm) {
        check(earlyWait == NULL && t->Ended && pauses == 1,
              "an early end wait retries before the UAS worker is released");
        earlyWait = NULL;
    }
    check(t->Ended && t->Refs == 0, "on the event route the thread ended by its event, its object let go");
    check(objectWaits == 0 && pauses == 1 && lastPause == -100000 && pauseAfterEnd,
          "on the event route a pause of 10 ms after the thread's end in place of the wait on its object");
    check(strstr(trail, "pause hoststop") != NULL, "the join before the engine is detached");

    /* the thread's object not referenced: its handle kept, closed unwaited */
    failObRef = 1;
    check(Pnp(fdoDev, IRP_MN_START_DEVICE) == STATUS_SUCCESS, "the restart on the event route");
    failObRef = 0;
    t = &threads[threadCount - 1];
    check(t->HandleOpen && !t->Ended, "the thread's handle kept");
    pauseAfterEnd = 0;
    if (!vmm) {
        check(Pnp(Unit(0)->Self, IRP_MN_REMOVE_DEVICE) == STATUS_SUCCESS,
              "on NT the unit's removal precedes the function's");
    }
    check(Pnp(fdoDev, IRP_MN_REMOVE_DEVICE) == STATUS_SUCCESS, "the removal on the event route returns");
    check(t->Ended && !t->HandleOpen, "on the event route the thread ended by its event, its handle closed");
    check(handleWaits == 0 && objectWaits == 0 && pauses == 2 && lastPause == -100000 && pauseAfterEnd,
          "on the event route a pause of 10 ms in place of the wait on the thread's handle");
    check(devicesAlive == devs - 1, "the function device deleted on the event route");
    wdm100 = 0;
    platVmm = 0;
}

/* ------------------------------------------------------------------ */
/* The bus's records (record 0037, sections 17.5 and 17.6)            */
/* ------------------------------------------------------------------ */

/* n seconds pass on the thread: each ends its wait for work by its
   timeout and makes its pass; how many its waits took (none once its
   wait is no longer bounded). */
static int Seconds(int n)
{
    secondsToRun = n;
    RunThreads();
    n -= secondsToRun;
    secondsToRun = 0;
    return n;
}

static void TeleReset(void)
{
    teleSends = 0;
    teleStatus = STATUS_SUCCESS;
    teleBusRule = 1;
    teleTaken = 0;
    teleHold = 0;
    teleHeld = NULL;
    teleCancelEnds = 1;
    teleCancels = 0;
    timedWaits = 0;
    memset(&statsAnswer, 0, sizeof(statsAnswer));
    memset(&failsAnswer, 0, sizeof(failsAnswer));
}

static void FailNote(ULONG event)
{
    RDCUUAS_FAIL *e = &failsAnswer.Entry[failsAnswer.Count % RDCUUAS_FAIL_RECORDS];

    memset(e, 0, sizeof(*e));
    e->Event = event;
    e->Opcode = 0x28;
    e->Tag = 1;
    e->At = failsAnswer.Count + 1;
    failsAnswer.Count++;
}

static void TestTelemetry(void)
{
    long blocks;

    /* a started device: nothing sent in its first second, then the
       telemetry, then the bind's first ring even with none noted, then
       nothing while nothing changes */
    TeleReset();
    check(driverExt.AddDevice(&driver, &busPdo) == STATUS_SUCCESS, "a function device for the bus's records");
    fdoDev = lastSource;
    InfoUnits(1);
    check(Pnp(fdoDev, IRP_MN_START_DEVICE) == STATUS_SUCCESS, "the start");
    check(Fdo()->Tele != NULL && !Fdo()->Br.TeleOff, "the send's block made with the thread");
    statsAnswer.Counters[RDCUUAS_CTR_COMMANDS] = 5;
    statsAnswer.CommandBytes = 131072;
    /* woken for work in its first second: no pass yet */
    (void)KeSetEvent(&Fdo()->Wake, 0, FALSE);
    RunThreads();
    check(teleSends == 0 && !Fdo()->Wake.Signalled, "woken, nothing sent before a second has passed");
    Seconds(1);
    check(teleSends == 1 && teleLog[0][0] == UAS_BR_TELE_SIGNATURE && teleLog[0][3] == 1 &&
          teleLog[0][4] == 65536 && teleLog[0][10] == 5, "the telemetry first, the engine's counts in it");
    Seconds(1);
    check(teleSends == 2 && teleLog[1][0] == UAS_BR_FAIL_SIGNATURE && teleLog[1][1] == 2 && teleLog[1][3] == 0,
          "then the new instance's ring, empty, version 2");
    check(Seconds(3) == 3 && teleSends == 2 && failsReads != 0, "nothing more while nothing changes, a pass each second");
    /* a failure noted: on the next second */
    FailNote(RDCUUAS_FAIL_E_SENSE);
    Seconds(1);
    check(teleSends == 3 && teleLog[2][0] == UAS_BR_FAIL_SIGNATURE && teleLog[2][3] == 1 &&
          (teleLog[2][4] >> 24) == RDCUUAS_FAIL_E_SENSE && teleLog[2][36] == 1,
          "the failure sent, its second beside it");
    /* while the device is set below working, nothing */
    Fdo()->PowerLow = UAS_FE_LOW_DEVICE;
    statsAnswer.Counters[0]++;
    Seconds(2);
    check(teleSends == 3, "nothing sent while the device is below working");
    Fdo()->PowerLow = 0;
    Seconds(1);
    check(teleSends == 4 && teleLog[3][0] == UAS_BR_TELE_SIGNATURE && teleLog[3][3] == 2, "sent again once working");

    /* a restart: the telemetry again in full, the new ring sent once while
       empty (question 1099) */
    check(Pnp(fdoDev, IRP_MN_STOP_DEVICE) == STATUS_SUCCESS, "the stop");
    check(Fdo()->Tele == NULL, "the block freed with the thread");
    memset(&failsAnswer, 0, sizeof(failsAnswer));
    check(Pnp(fdoDev, IRP_MN_START_DEVICE) == STATUS_SUCCESS, "the restart");
    Seconds(2);
    check(teleSends == 6 && teleLog[4][0] == UAS_BR_TELE_SIGNATURE && teleLog[4][3] == 3 &&
          teleLog[5][0] == UAS_BR_FAIL_SIGNATURE && teleLog[5][3] == 0,
          "after the restart the telemetry, then the empty ring that replaces the earlier one");

    /* a send held below: cancelled after 5 s, its cancel completing it,
       tried again the next second */
    statsAnswer.Counters[0]++;
    teleHold = 1;
    Seconds(1);
    check(teleSends == 7 && teleCancels == 1 && timedWaits == 1 && teleHeld == NULL,
          "a held send cancelled after its 5 s, the cancel completing it");
    check(Fdo()->Tele != NULL && !Fdo()->Br.TeleOff, "a cancelled send is no refusal");
    Seconds(1);
    check(teleSends == 8 && teleLog[7][0] == UAS_BR_TELE_SIGNATURE && teleLog[7][3] == teleLog[6][3] + 1,
          "the telemetry sent again, the bus not having taken it");

    /* a send whose cancel never ends: given up after 5 s more, nothing
       sent again; the stop does not wait for it; its completion after the
       removal frees the block */
    statsAnswer.Counters[0]++;
    teleHold = 1;
    teleCancelEnds = 0;
    blocks = allocated;
    Seconds(1);
    check(teleSends == 9 && teleCancels == 2 && timedWaits == 3 && teleHeld != NULL,
          "a send whose cancel never ends waited for 5 s twice");
    check(Fdo()->Tele == NULL && Fdo()->Br.TeleOff && allocated == blocks, "given up to its completion, the block kept");
    statsAnswer.Counters[0]++;
    check(Seconds(3) == 0 && teleSends == 9, "nothing sent again, the thread's wait no longer bounded");
    check(Pnp(fdoDev, IRP_MN_STOP_DEVICE) == STATUS_SUCCESS, "the stop returns with the send outstanding");
    check(Pnp(fdoDev, IRP_MN_START_DEVICE) == STATUS_SUCCESS, "the restart");
    check(Fdo()->Tele == NULL, "no block made again for a bus given up");
    check(Pnp(fdoDev, IRP_MN_REMOVE_DEVICE) == STATUS_SUCCESS, "the removal");
    blocks = allocated;
    if (teleHeld != NULL) {
        PIRP h = teleHeld;

        teleHeld = NULL;
        h->IoStatus.Status = STATUS_SUCCESS;
        IofCompleteRequest(h, 0);
    }
    check(allocated == blocks - 1, "the block freed by its late completion");

    /* a bus that is not this project's: one telemetry, then nothing */
    TeleReset();
    check(driverExt.AddDevice(&driver, &busPdo) == STATUS_SUCCESS, "a function device on another bus");
    fdoDev = lastSource;
    check(Pnp(fdoDev, IRP_MN_START_DEVICE) == STATUS_SUCCESS, "its start");
    teleStatus = STATUS_INVALID_DEVICE_REQUEST;
    Seconds(1);
    check(teleSends == 1 && Fdo()->Br.TeleOff, "refused as unknown");
    FailNote(RDCUUAS_FAIL_E_SENSE);
    statsAnswer.Counters[0]++;
    check(Seconds(3) == 0 && teleSends == 1, "nothing sent again, the thread's wait no longer bounded");
    check(Pnp(fdoDev, IRP_MN_REMOVE_DEVICE) == STATUS_SUCCESS, "its removal");
}


#if !defined(_WIN64)
static void TestIosPieceRead(ULONG maxBytes)
{
    static UCHAR data[69632];
    RDCUMS_IP_IOR ior;
    RDCUMS_IP_CUR cursor;
    RDCUMS_IP_PIECE piece;
    unsigned int result;
    ULONG pieces = 0;
    ULONG blocks;
    ULONG nextLba = 0;
    ULONG lba;

    memset(&ior, 0, sizeof(ior));
    ior.Func = RDCUMS_IP_READ;
    ior.Count = sizeof(data) / 4096;
    ior.Buffer = data;
    check(RdcuMsIpBegin(&ior, 4096, &cursor) == RDCUMS_IP_GO, "begin the large IOS read");
    while ((result = RdcuMsIpNext(&ior, 4096, maxBytes, &cursor, &piece)) == RDCUMS_IP_GO) {
        blocks = ((ULONG)piece.Cdb[7] << 8) | piece.Cdb[8];
        lba = ((ULONG)piece.Cdb[2] << 24) | ((ULONG)piece.Cdb[3] << 16) |
              ((ULONG)piece.Cdb[4] << 8) | piece.Cdb[5];
        check(piece.Bytes != 0 && piece.Bytes <= 16384 && piece.Cdb[0] == 0x28 &&
              piece.Bytes == blocks * 4096 && lba == nextLba, "each READ fits the cap and follows the last");
        if (piece.Bytes == 0) {
            break;
        }
        nextLba += blocks;
        RdcuMsIpAdvance(&ior, 4096, &cursor, piece.Bytes);
        pieces++;
    }
    check(result == RDCUMS_IP_END && pieces == 5 && cursor.Done == sizeof(data) &&
          nextLba == ior.Count, "five IOS pieces cover the entire 68 KiB read");
}
#endif

static int policyForceUnasked;

ULONG TestPolicyValue(ULONG sent, const UAS_BR_POLICY *reply, PULONG source)
{
    if (policyForceUnasked) {
        *source = UAS_BR_TELE_SRC_UNASKED;
        return UAS_POLICY_FALLBACK_BYTES;
    }
    return UasPolicyValue(sent, reply, source);
}

static void CheckPolicyLog(const char *word, ULONG status, ULONG source)
{
    static const char prefix[] = "rdcuas: transfer policy ";
    const char *line = strstr(logText, prefix);
    char expected[100];

    sprintf(expected, "%s%s (status %08lx, source %lu)\n", prefix, word,
            (unsigned long)status, (unsigned long)source);
    check(line != NULL && strncmp(line, expected, strlen(expected)) == 0 &&
          strstr(line + sizeof(prefix) - 1, prefix) == NULL,
          "policy start logs the expected outcome and source once");
}

static void TestPolicy(void)
{
    static const NTSTATUS status[] = { STATUS_SUCCESS, STATUS_NOT_SUPPORTED,
        STATUS_INVALID_DEVICE_REQUEST, STATUS_INVALID_PARAMETER, STATUS_UNSUCCESSFUL,
        STATUS_SUCCESS, STATUS_SUCCESS, STATUS_SUCCESS, STATUS_SUCCESS, STATUS_SUCCESS,
        STATUS_SUCCESS, STATUS_NOT_SUPPORTED, STATUS_SUCCESS, STATUS_SUCCESS,
        STATUS_SUCCESS, STATUS_SUCCESS, STATUS_SUCCESS, STATUS_SUCCESS };
    static const ULONG source[] = { 1, 2, 2, 3, 4, 3, 5, 1, 1, 1, 5, 2, 4, 1, 1, 5, 5, 5 };
    static const ULONG logSource[] = {
        UAS_BR_TELE_SRC_BUS, UAS_BR_TELE_SRC_UNSUPPORTED, UAS_BR_TELE_SRC_UNSUPPORTED,
        UAS_BR_TELE_SRC_MALFORMED, UAS_BR_TELE_SRC_TRANSPORT, UAS_BR_TELE_SRC_MALFORMED,
        UAS_BR_TELE_SRC_BUS, UAS_BR_TELE_SRC_BUS, UAS_BR_TELE_SRC_BUS,
        UAS_BR_TELE_SRC_BUS, UAS_BR_TELE_SRC_BUS, UAS_BR_TELE_SRC_UNSUPPORTED,
        UAS_BR_TELE_SRC_TRANSPORT, UAS_BR_TELE_SRC_BUS, UAS_BR_TELE_SRC_BUS,
        UAS_BR_TELE_SRC_BUS, UAS_BR_TELE_SRC_BUS, UAS_BR_TELE_SRC_BUS
    };
    static const char * const outcome[] = {
        "not asked", "answered", "not supported", "refused or malformed", "not delivered"
    };
    UAS_WDM_POLICY unasked;
    static const ULONG why[] = { 0, 0, 0, 0, 0, 0, 1, 2, 3, 2, 1, 4, 0, 0, 0, 1, 1, 1 };
    static const ULONG expected[] = { 2097152, 65536, 65536, 65536, 65536, 65536,
        122880, 1048576, 1048576, 1048576, 69632, 65536, 65536, 32768,
        524288, 65536, 2097152, 999424 };
    static const ULONG limits[] = { 65535, 2097120, 1000000 };
    union { STORAGE_PROPERTY_QUERY q; STORAGE_ADAPTER_DESCRIPTOR a; UCHAR b[256]; } prop;
    ULONG_PTR got;
    ULONG i, j, bytes, expectedStatus;
    long blocks;
    PIRP late;
    UCHAR device[18] = { 0 };

    TeleReset();
    threadCount = 0;
    check(driverExt.AddDevice(&driver, &busPdo) == STATUS_SUCCESS, "policy test device");
    fdoDev = lastSource;
    for (i = 0; i < sizeof(source) / sizeof(source[0]); i++) {
        policyStatus = status[i];
        policyMalformed = (i == 5);
        policyHold = (i == 12);
        policyCancelEnds = 0;
        limitFound = (i >= 6 && i <= 11) || i >= 15;
        limitType = (i == 7) ? REG_BINARY : REG_DWORD;
        limitLength = (i == 9) ? 8 : 4;
        limitValue = (i == 8) ? 1 : ((i == 10) ? 67584 : 122880);
        if (i >= 15) {
            limitValue = limits[i - 15];
        }
        policyBytes = (i == 0) ? 2097152 : (i >= 14 ? 524288 : 1048576);
        pipeCeiling = (i == 13) ? 32768 : RDCUUAS_COMMAND_MAX;
        policyQueries = 0;
        selectedBytes = 0;
        noteWrites = 0;
        memset(noteValues, 0xCC, sizeof(noteValues));
        logText[0] = 0;
        check(Pnp(fdoDev, IRP_MN_START_DEVICE) == STATUS_SUCCESS, "policy start completes");
        expectedStatus = (i == 12) ? (ULONG)STATUS_IO_TIMEOUT : (ULONG)status[i];
        CheckPolicyLog(outcome[logSource[i]], expectedStatus, logSource[i]);
        bytes = expected[i];
        check(policyQueries == 1 && selectedBytes == bytes, "policy chosen once before select");
        check(Fdo()->MaxTransfer == bytes, "effective min of policy engine and adapter");
        memset(&prop, 0, sizeof(prop));
        prop.q.PropertyId = StorageAdapterProperty;
        check(Control(Unit(0), IOCTL_STORAGE_QUERY_PROPERTY, &prop, sizeof(prop.q), sizeof(prop), &got) == STATUS_SUCCESS,
              "policy adapter property query");
        check(prop.a.MaximumTransferLength == bytes && prop.a.MaximumPhysicalPages == bytes / PAGE_SIZE + 1,
              "MaximumTransferLength and physical pages follow the chosen pipe size");
        check(noteWrites == 5, "each of the five notes written once");
        check(lastRegDev == &busPdo && lastRegWhich == PLUGPLAY_REGKEY_DEVICE,
              "notes use the device own key");
        if (i == 12) { check(timedWaits == 2, "policy wait and cancel wait are each bounded"); }
        check(noteValues[0] == bytes, "CommandBytes is effective");
        check(noteValues[1] == source[i], "CommandSource after limit");
        check(noteValues[2] == expectedStatus, "CommandStatus is the request NTSTATUS");
        check(noteValues[3] == ((limitFound && limitLength == 4) ? limitValue : 0), "DeviceLimit is raw or zero");
        check(noteValues[4] == why[i], "DeviceLimitWhy explains the value");
        check(Fdo()->Br.PolicySource == source[i] && Fdo()->Br.CommandBytes == bytes, "telemetry source and bytes");
        check(Pnp(fdoDev, IRP_MN_STOP_DEVICE) == STATUS_SUCCESS, "policy stop");
        if (policyHeld != NULL) {
            late = policyHeld;
            policyHeld = NULL;
            blocks = allocated;
            /* Exercise the caller storage after the start and stop returned. */
            ((UAS_BR_POLICY *)IoGetCurrentIrpStackLocation(late)->Parameters.Others.Argument1)->CommandBytes = 2097152;
            late->IoStatus.Status = STATUS_SUCCESS;
            IofCompleteRequest(late, 0);
            check(allocated == blocks - 1, "late policy completion frees its independent block");
        }
    }
    check(Fdo()->Br.PolicyUnsupported == 3 && Fdo()->Br.PolicyMalformed == 2 && Fdo()->Br.PolicyTransport == 2,
          "policy failure counters accumulate across starts");
    UasBrBind(&Fdo()->Br);
    (void)UasBrBuild(&Fdo()->Br, &statsAnswer, &failsAnswer, &lunInfo);
    check(Fdo()->Br.Rec[UAS_BR_TELE_COMMAND_BYTES] == 999424 &&
          Fdo()->Br.Rec[UAS_BR_TELE_POLICY_SOURCE] == UAS_BR_TELE_SRC_DEVICE &&
          Fdo()->Br.Rec[UAS_BR_TELE_UNSUPPORTED] == 3 &&
          Fdo()->Br.Rec[UAS_BR_TELE_MALFORMED] == 2 &&
          Fdo()->Br.Rec[UAS_BR_TELE_TRANSPORT] == 2, "policy telemetry words");
    policyHold = 0;
    policyMalformed = 0;
    policyStatus = STATUS_SUCCESS;
    limitFound = 0;
    memset(&unasked, 0, sizeof(unasked));
    unasked.Lower = &busPdo;
    logText[0] = 0;
    policyForceUnasked = 1;
    failAlloc = 1;
    (void)UasWdmPolicy(&unasked, device, RDCUUAS_COMMAND_MAX);
    policyForceUnasked = 0;
    CheckPolicyLog(outcome[UAS_BR_TELE_SRC_UNASKED], (ULONG)STATUS_INSUFFICIENT_RESOURCES,
                   UAS_BR_TELE_SRC_UNASKED);
#if !defined(_WIN64)
    platVmm = 1;
    policyBytes = 2097152;
    check(Pnp(fdoDev, IRP_MN_START_DEVICE) == STATUS_SUCCESS, "VMM policy start");
    check(selectedBytes == 65536 && Fdo()->MaxTransfer == 65536 && noteValues[0] == 65536,
          "the I/O Supervisor path keeps 64 KiB despite the bus answer");
    check(Pnp(fdoDev, IRP_MN_STOP_DEVICE) == STATUS_SUCCESS, "VMM policy stop");

    sideOffered = 1;
    UasFvBegin(&driver, NULL);
    RegSet(0, "RdcUsbUasMaxPieceKB", REG_BINARY, 4, 16);
    RegSet(1, "RdcUsbUasMaxCommands", REG_DWORD, 4, 1);
    RegSet(2, "RdcUsbUasFixedTag", REG_BINARY, 4, 1);
    check(Pnp(fdoDev, IRP_MN_START_DEVICE) == STATUS_SUCCESS, "VMM field policy start");
    check(lastValueCopy[RDCUUAS_SET_MAX_COMMANDS] == 1 &&
          lastValueCopy[RDCUUAS_SET_FIXED_TAG] == 1 &&
          lastValueCopy[RDCUUAS_SET_MAX_PIECE_KB] == 16, "hardware settings reach the host");
    check(selectedBytes == 16384 && Fdo()->MaxTransfer == 16384 &&
          noteValues[0] == 16384 && xportSeen.MaxXfer == 16384, "16 KiB reaches own IOS");
    TestIosPieceRead(xportSeen.MaxXfer);
    check(Pnp(fdoDev, IRP_MN_STOP_DEVICE) == STATUS_SUCCESS, "VMM field policy stop");

    for (i = 0; i < 3; i++) {
        static const ULONG raw[] = { 1, 19, 0xFFFFFFFFUL };
        static const ULONG effective[] = { 4096, 16384, 65536 };

        RegSet(0, "RdcUsbUasMaxPieceKB", REG_DWORD, 4, raw[i]);
        check(Pnp(fdoDev, IRP_MN_START_DEVICE) == STATUS_SUCCESS, "VMM clamped policy start");
        check(selectedBytes == effective[i], "piece setting clamps and rounds down");
        check(Pnp(fdoDev, IRP_MN_STOP_DEVICE) == STATUS_SUCCESS, "VMM clamped policy stop");
    }
    sideNtkern = 1;
    UasFvBegin(&driver, NULL);
    machineCount = 1;
    RegValue(&machineValues[0], "RdcUsbUasMaxRequestKB", REG_BINARY, 4, 512);
    RegSet(0, "RdcUsbUasMaxPieceKB", REG_DWORD, 4, 16);
    check(Pnp(fdoDev, IRP_MN_START_DEVICE) == STATUS_SUCCESS, "native IOS machine request start");
    check(selectedBytes == 0x80000 && xportSeen.MaxXfer == 0x80000 &&
          xportSeen.IosPieceBytes == 0x4000, "the machine request and piece cap reach the unit separately");
    check(Fdo()->Mu.IosPieceBytes == xportSeen.IosPieceBytes,
          "the bridge checks the same piece cap the IOS side receives");
    check(Pnp(fdoDev, IRP_MN_STOP_DEVICE) == STATUS_SUCCESS, "native IOS machine request stop");
    RegSet(3, "RdcUsbUasMaxRequestKB", REG_DWORD, 4, 256);
    check(Pnp(fdoDev, IRP_MN_START_DEVICE) == STATUS_SUCCESS, "native IOS device request start");
    check(selectedBytes == 0x40000 && xportSeen.MaxXfer == 0x40000 &&
          xportSeen.IosPieceBytes == 0x4000, "the device request takes precedence over the machine request");
    check(Pnp(fdoDev, IRP_MN_STOP_DEVICE) == STATUS_SUCCESS, "native IOS device request stop");
    RegSet(3, "RdcUsbUasMaxRequestKB", REG_DWORD, 4, 257);
    RegSet(0, "RdcUsbUasMaxPieceKB", REG_DWORD, 4, 0);
    check(Pnp(fdoDev, IRP_MN_START_DEVICE) == STATUS_SUCCESS, "native IOS invalid request start");
    check(selectedBytes == 0x10000, "invalid device request resets to 64 KiB");
    check(Pnp(fdoDev, IRP_MN_STOP_DEVICE) == STATUS_SUCCESS, "native IOS invalid request stop");
    RegSet(3, "RdcUsbUasMaxRequestKB", REG_DWORD, 4, 256);
    policyStatus = STATUS_NOT_SUPPORTED;
    limitFound = 1;
    limitType = REG_DWORD;
    limitLength = 4;
    limitValue = 0x100000;
    check(Pnp(fdoDev, IRP_MN_START_DEVICE) == STATUS_SUCCESS, "native IOS starts without a bus grant");
    check(selectedBytes == 0x10000 && xportSeen.MaxXfer == 0x10000,
          "without a bus grant a device value cannot enable large requests");
    check(Pnp(fdoDev, IRP_MN_STOP_DEVICE) == STATUS_SUCCESS, "native IOS without bus grant stops");
    policyStatus = STATUS_SUCCESS;
    policyBytes = 0x20000;
    check(Pnp(fdoDev, IRP_MN_START_DEVICE) == STATUS_SUCCESS, "native IOS starts with a smaller bus grant");
    check(selectedBytes == 0x20000 && xportSeen.MaxXfer == 0x20000,
          "a larger device override cannot exceed the bus grant");
    check(Pnp(fdoDev, IRP_MN_STOP_DEVICE) == STATUS_SUCCESS, "native IOS with smaller bus grant stops");
    policyBytes = 0x200000;
    limitFound = 0;
    sideNtkern = 0;
    check(Pnp(fdoDev, IRP_MN_START_DEVICE) == STATUS_SUCCESS, "WINWDM request start");
    check(selectedBytes == 0x10000 && xportSeen.MaxXfer == 0x10000,
          "WINWDM ignores the native IOS request value");
    check(Pnp(fdoDev, IRP_MN_STOP_DEVICE) == STATUS_SUCCESS, "WINWDM request stop");
    machineCount = 0;
    sideOffered = 0;
    UasFvBegin(&driver, NULL);
    platVmm = 0;
    RegSet(0, "RdcUsbUasMaxPieceKB", REG_DWORD, 4, 16);
    check(Pnp(fdoDev, IRP_MN_START_DEVICE) == STATUS_SUCCESS, "NT field policy start");
    check(selectedBytes == 2097152, "NT keeps its command ceiling");
    check(Pnp(fdoDev, IRP_MN_STOP_DEVICE) == STATUS_SUCCESS, "NT field policy stop");
    regCount = 0;
#endif
    failNoteOpen = 1;
    noteWrites = 0;
    check(Pnp(fdoDev, IRP_MN_START_DEVICE) == STATUS_SUCCESS, "closed note key does not fail start");
    check(noteWrites == 0, "unopened note key writes nothing");
    failNoteOpen = 0;
    check(Pnp(fdoDev, IRP_MN_REMOVE_DEVICE) == STATUS_SUCCESS, "policy removal");
    policyStatus = STATUS_NOT_SUPPORTED;
    policyCancelEnds = 1;
    lunInfo.MaxTransfer = 131072;
    for (j = 0; j < 5; j++) { noteValues[j] = 0; }
}

#include "rdcunopt.h"
RDCU_TEST_MAIN_VOID(rdcuaswtBody)
{
    TestEntry();
    TestAdd();
    TestStartFailures();
    TestSettings();
    TestStart();
    TestRelations();
    TestUnitPnp();
    TestExecute();
    TestHold();
    TestAbort();
    TestResetsAndFlush();
    TestOtherSrbs();
    TestControl();
    TestPassThrough();
    TestOpticalTimeout();
    TestOpticalForms();
    TestOpticalDirectCancel();
    TestOpticalCancel();
    TestOpens();
    TestPower();
    TestPowerSleep();
    TestPowerStop();
    TestUnitClose();
    TestStopRestart();
    TestSerialStarts();
    TestRemoveAbsentUnit();
    TestLateSrb();
    TestKeptAndRemove();
    TestVmm();
    TestMapper();
    TestWaitSignal();
#if !defined(_WIN64)
    TestVmmSide();
#endif
    TestPortNumbers();
    TestPortLimits();
    TestEventJoin(1, 1);
    TestEventJoin(1, 0);
    TestEventJoin(0, 1);
    TestTelemetry();
    TestPolicy();
    TestDiskStop();
    TestOpticalRemoval();
    TestBackgroundPower();
    TestOpticalQueryVeto();
    TestOpticalSleepHandback();
    TestPdoRundown();
    check(hostsLive == 0, "no host left");

    printf("rdcuaswt: %d checks, %d failures\n", checks, failures);
    return failures != 0;
}
