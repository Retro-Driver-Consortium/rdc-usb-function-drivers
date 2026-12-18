/*
 * rdcuprwt.c - the host test of the printer Windows 98 front end (design
 * record 0040, section 4.2; question 943): src/class/printer/rdcuprwd.c
 * over a small kernel of the test's own (tests/host/prnwdm), with a WDM
 * host and a printer engine of the test's in place of rdcuclwh.c and
 * rdcupren.c, and a driver below of the test's.
 *
 * Read here: DriverEntry's table; AddDevice's device, its name, its flags
 * and its failures; the start passed down first and the engine bound after
 * it, the interface left to the match, the callbacks bound, the port number
 * assigned and the link made, and the failures (below, at the host's
 * create, at the engine's attach and bind, at the port) leaving no host; a
 * write and a read begun and ended by the engine's callback, one of each at
 * a time, each status mapped as usbprn.c ends them, a write or read of
 * nothing answered with no transfer, a cancel that ends one STATUS_CANCELLED,
 * a cancel that arrives as it ends benignly, a write or read cancelled
 * before its cancel routine is installed (never sent), and a cancellation
 * whose IRP ends and is replaced before its work item runs (the later
 * request is not cancelled); the controls, the three waiting ones made on
 * the control work item, the cancel routine returning with the cancel lock
 * released; a create's writer exclusivity and the FDO's deferred deletion;
 * the stop, the surprise removal and the removal; power's sleep flag; no
 * wait that would block, no spin lock left held, no memory left.
 *
 * Not read: a second thread, the stacks' own answers, the real host and
 * engine (their own suites), a real registry's keys.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wdm.h>
#include "rdcuclwh.h"
#include "rdcuclaw.h"
#include "rdcuclut.h"
#include "rdcupren.h"
#include "rdcuprwd.h"
#include "rdcuprrc.h"

static int platformNt;
static PDRIVER_OBJECT heldImage;
void RdcuClAwImage(PDRIVER_OBJECT driver) { heldImage = driver; }
void __stdcall RdcuPlatInit(const unsigned short *path, unsigned int bytes)
{ (void)path; (void)bytes; }
int __stdcall RdcuPlatIsNt(void) { return platformNt; }

NTSTATUS DriverEntry(PDRIVER_OBJECT Driver, PUNICODE_STRING Path);

static int checks;
static int failures;

static void check(int ok, const char *what)
{
    if (RaceOn) {
        RaceLock(1);
    }
    checks++;
    if (!ok) {
        failures++;
        printf("FAIL: %s\n", what);
    }
    if (RaceOn) {
        RaceUnlock(1);
    }
}

/* ------------------------------------------------------------------ */
/* What happened, in order                                            */
/* ------------------------------------------------------------------ */

static char trail[2048];

static void Note(const char *what)
{
    if (RaceOn) {
        RaceLock(1);
    }
    if (strlen(trail) + strlen(what) + 2 < sizeof(trail)) {
        strcat(trail, what);
        strcat(trail, " ");
    }
    if (RaceOn) {
        RaceUnlock(1);
    }
}

static void Forget(void)
{
    trail[0] = 0;
}

static int Sees(const char *what)
{
    return strstr(trail, what) != NULL;
}

static int Count(const char *s, const char *needle)
{
    int n = 0;
    const char *p = s;

    while ((p = strstr(p, needle)) != NULL) {
        n++;
        p += strlen(needle);
    }
    return n;
}

/* ------------------------------------------------------------------ */
/* The small kernel                                                   */
/* ------------------------------------------------------------------ */

static PIRP heldIrp;        /* a request the driver below answers later */
static PKEVENT assignLock, noHolds, earlyTarget;
static int captureNoHolds, targetReturned;
static int earlyEventWait;  /* one untimed wait returns before completion */
static int laterAnswers;    /* requests the driver below completed inside a wait */
static long allocated;      /* pool blocks and devices not freed */
static int heldAt[RACE_SLOTS];      /* spin locks each thread holds, the cancel lock too */
static KIRQL irqlAt[RACE_SLOTS];    /* each thread's IRQL */
#define heldLocks heldAt[0]
static int failCreate;
static int failAttach;
static int detached;
static int deleted;
static int powerStarts;
static int powerCalls;
static int workItems;
static WORK_QUEUE_ITEM *queued[8];   /* work items ExQueueWorkItem defers */
static int queuedCount;
static int holdWork;                /* the test keeps queued work items from running */
static KSPIN_LOCK cancelLock;       /* the I/O manager's cancel spin lock */
#define cancelSpin (cancelLock.Held)
static int linkAnswerOk = 1;
static WORK_QUEUE_ITEM raceItems[RACE_WORKERS];  /* a work item's routine and context, as queued */
static struct _DEVICE_OBJECT *extDev;   /* the device made last, and its extension's bounds */
static UCHAR *extLo, *extHi;
static int pauseAtZero;             /* a work item that lets the last hold go waits for the deletion */
static int lastHoldGone[RACE_SLOTS];    /* this thread's last decrement reached 0 */
static int raceWaits;               /* event waits entered during a race */
static int isWorkItem[RACE_SLOTS];  /* the thread runs a work item */
static int workGate;                /* work item threads wait for gate G_WORK */
#define G_WORK 12
static int releasedSinceWait[RACE_SLOTS];  /* the thread let a hold go since its last wait */
static int holdsWaitEntered;        /* a thread waits for the holds to end (NoHolds): a wait right after its own release */
static int IsDeleted(struct _DEVICE_OBJECT *d);

void KeInitializeSpinLock(KSPIN_LOCK *l)
{
    l->Held = 0;
    l->Owner = 0;
}

static void FlushWork(void)
{
    /* The real ExQueueWorkItem runs the item later, on a worker thread, at
       PASSIVE_LEVEL, outside every lock the caller holds; here, one thread,
       so the item is deferred and run once no spin lock is held and the
       thread is back at PASSIVE_LEVEL. */
    while (queuedCount > 0 && heldAt[0] == 0 && irqlAt[0] == 0 && !holdWork) {
        WORK_QUEUE_ITEM *w = queued[--queuedCount];
        w->Routine(w->Context);
    }
}

/* Takes l for the calling thread at DISPATCH_LEVEL, its IRQL before saved
   in *irql; with threads, waits while another thread holds it. */
static void TakeLock(KSPIN_LOCK *l, KIRQL *irql, const char *twice)
{
    int me = RaceSelf();
    long waited = 0;

    if (extDev != NULL && (UCHAR *)l >= extLo && (UCHAR *)l < extHi) {
        int gone;
        if (RaceOn) {
            RaceLock(0);
        }
        gone = extDev->Deleted;
        if (RaceOn) {
            RaceUnlock(0);
        }
        check(!gone, "a spin lock of a deleted device taken");
    }
    *irql = irqlAt[me];
    if (RaceOn) {
        for (;;) {
            int mine = 0;
            int got = 0;
            RaceLock(0);
            if (l->Held && l->Owner == me) {
                mine = 1;
            } else if (!l->Held) {
                l->Held = 1;
                l->Owner = me;
                got = 1;
            }
            RaceUnlock(0);
            if (mine) {
                check(0, twice);
                break;
            }
            if (got) {
                break;
            }
            if (waited++ >= RACE_GIVE_UP_MS) {
                RaceAbort("a spin lock never let go");
            }
            RacePause();
        }
    } else {
        check(!l->Held, twice);
        l->Held = 1;
        l->Owner = 0;
    }
    heldAt[me]++;
    irqlAt[me] = DISPATCH_LEVEL;
}

static void LetGo(KSPIN_LOCK *l, KIRQL irql, const char *what)
{
    int me = RaceSelf();
    int ok;

    if (RaceOn) {
        RaceLock(0);
    }
    ok = l->Held && l->Owner == me;
    l->Held = 0;
    if (RaceOn) {
        RaceUnlock(0);
    }
    check(ok, what);
    check(irqlAt[me] == DISPATCH_LEVEL, "a spin lock let go at another IRQL than its own");
    check(irql <= DISPATCH_LEVEL, "a spin lock let go to an IRQL above DISPATCH_LEVEL");
    heldAt[me]--;
    irqlAt[me] = irql;
    if (!RaceOn) {
        FlushWork();
    }
}

void KeAcquireSpinLock(KSPIN_LOCK *l, KIRQL *irql)
{
    TakeLock(l, irql, "a spin lock taken twice");
}

void KeReleaseSpinLock(KSPIN_LOCK *l, KIRQL irql)
{
    LetGo(l, irql, "a spin lock released that is not held");
}

void KeInitializeEvent(PKEVENT e, int type, BOOLEAN state)
{
    e->Type = type;
    e->Signalled = state;
    if (type == SynchronizationEvent && state) {
        assignLock = e;
    }
    if (captureNoHolds && type == NotificationEvent) {
        noHolds = e;
        captureNoHolds = 0;
    }
}

LONG KeSetEvent(PKEVENT e, LONG inc, BOOLEAN wait)
{
    LONG was;

    (void)inc;
    (void)wait;
    if (RaceOn) {
        RaceLock(0);
    }
    was = e->Signalled;
    e->Signalled = 1;
    if (RaceOn) {
        RaceUnlock(0);
    }
    if (RaceOn && pauseAtZero && isWorkItem[RaceSelf()] && lastHoldGone[RaceSelf()]) {
        /* a work item that let the device's last hold go (its decrement
           reached 0 just before this set of NoHolds) has made, by the front
           end's rule, its last access to the device: it waits here until the
           removal has deleted the device, so any access it makes after is
           seen ("a spin lock of a deleted device taken") */
        long w = 0;
        lastHoldGone[RaceSelf()] = 0;
        while (!IsDeleted(extDev)) {
            if (w++ >= RACE_GIVE_UP_MS) {
                RaceAbort("the device never deleted after its last hold");
            }
            RacePause();
        }
    } else if (RaceOn && pauseAtZero && isWorkItem[RaceSelf()]) {
        /* any other event a work item sets (NoHostUsers): it waits until the
           removal it let go on has let its holds go and waits for NoHolds,
           so the work item's own release that follows is the one that may
           reach 0 */
        long w = 0;
        for (;;) {
            int now;
            RaceLock(0);
            now = holdsWaitEntered;
            RaceUnlock(0);
            if (now || IsDeleted(extDev)) {
                break;
            }
            if (w++ >= RACE_GIVE_UP_MS) {
                RaceAbort("the removal never came to wait for the holds");
            }
            RacePause();
        }
    }
    return was;
}

void KeClearEvent(PKEVENT e)
{
    if (RaceOn) {
        RaceLock(0);
    }
    e->Signalled = 0;
    if (RaceOn) {
        RaceUnlock(0);
    }
}

NTSTATUS KeWaitForSingleObject(PVOID o, int reason, int mode, BOOLEAN alertable, PVOID timeout)
{
    PKEVENT e = (PKEVENT)o;
    int me = RaceSelf();
    long waited = 0;

    (void)reason;
    (void)mode;
    (void)alertable;
    (void)timeout;
    check(heldAt[me] == 0, "a wait with a spin lock held");
    check(irqlAt[me] < DISPATCH_LEVEL, "a wait at DISPATCH_LEVEL");
    if (RaceOn) {
        RaceLock(0);
        raceWaits++;
        if (releasedSinceWait[me]) {
            /* the front end waits right after letting its holds go only
               for NoHolds (WdRemove) */
            holdsWaitEntered = 1;
        }
        releasedSinceWait[me] = 0;
        RaceUnlock(0);
        for (;;) {
            int sig;
            RaceLock(0);
            sig = e->Signalled;
            if (sig && e->Type == SynchronizationEvent) {
                e->Signalled = 0;
            }
            RaceUnlock(0);
            if (sig) {
                return STATUS_SUCCESS;
            }
            if (waited++ >= RACE_GIVE_UP_MS) {
                RaceAbort("a wait that never ended");
            }
            RacePause();
        }
    }
    if (e == earlyTarget && timeout == NULL) {
        if (!targetReturned) {
            e->Signalled = 0;
            targetReturned = 1;
            return STATUS_UNSUCCESSFUL;
        }
        /* The owner gives up the port gate or the last hold on the retry. */
        e->Signalled = 1;
        earlyTarget = NULL;
    }
    if (earlyEventWait && timeout == NULL && !e->Signalled && heldIrp != NULL) {
        earlyEventWait = 0;
        return STATUS_UNSUCCESSFUL;
    }
    if (!e->Signalled && heldIrp != NULL) {
        /* the driver below answers while the driver waits, as from
           another processor */
        PIRP h = heldIrp;
        heldIrp = NULL;
        laterAnswers++;
        IofCompleteRequest(h, 0);
    }
    check(e->Signalled, "a wait that would block on one thread");
    if (e->Type == SynchronizationEvent) {
        e->Signalled = 0;
    }
    return STATUS_SUCCESS;
}

static void (*incHook)(void);       /* run once at the next InterlockedIncrement, on one thread */

LONG InterlockedIncrement(LONG *p)
{
    LONG v;
    void (*hook)(void) = incHook;

    if (hook != NULL && !RaceOn) {
        incHook = NULL;
        hook();
    }

    if (RaceOn) {
        RaceLock(0);
    }
    v = ++*p;
    if (RaceOn) {
        RaceUnlock(0);
    }
    return v;
}

LONG InterlockedDecrement(LONG *p)
{
    LONG v;

    if (RaceOn) {
        RaceLock(0);
    }
    v = --*p;
    if (RaceOn) {
        RaceUnlock(0);
    }
    if (RaceOn) {
        /* the front end counts only its device holds this way */
        lastHoldGone[RaceSelf()] = v == 0;
        releasedSinceWait[RaceSelf()] = 1;
    }
    return v;
}

PVOID ExAllocatePoolWithTag(int type, ULONG n, ULONG tag)
{
    (void)type;
    (void)tag;
    if (RaceOn) {
        RaceLock(0);
    }
    allocated++;
    if (RaceOn) {
        RaceUnlock(0);
    }
    return malloc(n);
}

void ExFreePool(PVOID p)
{
    check(p != NULL, "ExFreePool of NULL");
    if (RaceOn) {
        RaceLock(0);
    }
    allocated--;
    if (RaceOn) {
        RaceUnlock(0);
    }
    free(p);
}

void ExInitializeWorkItem(WORK_QUEUE_ITEM *w, void (*r)(void *), void *c)
{
    w->Routine = r;
    w->Context = c;
}

/* A work item's thread: it runs at PASSIVE_LEVEL with no lock held, and
   ends so. */
static void RaceWorkRun(void *Arg)
{
    WORK_QUEUE_ITEM *w = (WORK_QUEUE_ITEM *)Arg;
    int me = RaceSelf();

    irqlAt[me] = 0;
    heldAt[me] = 0;
    lastHoldGone[me] = 0;
    if (workGate) {
        (void)RaceGate(G_WORK);
    }
    isWorkItem[me] = 1;
    w->Routine(w->Context);
    isWorkItem[me] = 0;
    check(heldAt[me] == 0 && irqlAt[me] == 0, "a work item ends with no lock held, at PASSIVE_LEVEL");
}

void ExQueueWorkItem(WORK_QUEUE_ITEM *w, int queue)
{
    (void)queue;
    if (RaceOn) {
        int at;
        RaceLock(0);
        workItems++;
        at = RaceWorkCount < RACE_WORKERS ? RaceWorkCount++ : -1;
        if (at >= 0) {
            raceItems[at] = *w;
        }
        RaceUnlock(0);
        check(at >= 0, "too many work items in one race");
        if (at >= 0) {
            check(RaceSpawn(&RaceWorkThreads[at], &RaceWorkJobs[at], RaceWorkRun, &raceItems[at]),
                  "a work item's thread started");
        }
        return;
    }
    workItems++;
    check(queuedCount < 8, "too many work items queued");
    queued[queuedCount++] = w;
    FlushWork();
}

static PIRP stealOnInstall;         /* the IRP whose routine another processor selects as it is installed */
static PDRIVER_CANCEL stolen;       /* the routine it selected */

PDRIVER_CANCEL IoSetCancelRoutine(PIRP irp, PDRIVER_CANCEL r)
{
    PDRIVER_CANCEL old;

    /* an interlocked exchange */
    if (RaceOn) {
        RaceLock(0);
    }
    old = irp->CancelRoutine;
    irp->CancelRoutine = r;
    if (irp == stealOnInstall && r != NULL) {
        /* IoCancelIrp on another processor, at once after the install: Cancel
           set and the routine taken, not yet called */
        stealOnInstall = NULL;
        irp->Cancel = TRUE;
        stolen = r;
        irp->CancelRoutine = NULL;
    }
    if (RaceOn) {
        RaceUnlock(0);
    }
    return old;
}

void IoAcquireCancelSpinLock(KIRQL *irql)
{
    TakeLock(&cancelLock, irql, "the cancel spin lock taken twice");
}

void IoReleaseCancelSpinLock(KIRQL irql)
{
    LetGo(&cancelLock, irql, "the cancel spin lock released that is not held");
}
static DRIVER_EXTENSION driverExt;
static DRIVER_OBJECT driver;
static DEVICE_OBJECT pdo;           /* the bus's device, the top of its stack */
static DEVICE_OBJECT *fdo;          /* the front end's, made by AddDevice */

NTSTATUS IoCreateDevice(PDRIVER_OBJECT drv, ULONG extension, PUNICODE_STRING name, ULONG type,
                        ULONG characteristics, BOOLEAN exclusive, PDEVICE_OBJECT *out)
{
    DEVICE_OBJECT *d;

    check(drv == &driver, "IoCreateDevice: the driver");
    check(name != NULL && name->Buffer != NULL, "IoCreateDevice: the printer device is named");
    check(type == FILE_DEVICE_UNKNOWN, "IoCreateDevice: an unknown device");
    check(characteristics == 0 && !exclusive, "IoCreateDevice: no characteristics, not exclusive");
    if (failCreate) {
        *out = NULL;
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    d = (DEVICE_OBJECT *)calloc(1, sizeof(DEVICE_OBJECT));
    d->DeviceExtension = malloc(extension);
    memset(d->DeviceExtension, 0xA5, extension);     /* not zeroed, as the kit's is not promised */
    extDev = d;
    extLo = (UCHAR *)d->DeviceExtension;
    extHi = extLo + extension;
    d->DriverObject = drv;
    d->DeviceType = type;
    d->Flags = DO_DEVICE_INITIALIZING;
    d->StackSize = 1;
    allocated++;
    *out = d;
    fdo = d;        /* the test's handle on the device the front end made */
    return STATUS_SUCCESS;
}

PDEVICE_OBJECT IoAttachDeviceToDeviceStack(PDEVICE_OBJECT source, PDEVICE_OBJECT target)
{
    check(target == &pdo, "the stack attached to is the bus's device");
    if (failAttach) {
        return NULL;
    }
    source->AttachedTo = target;
    return target;
}

void IoDetachDevice(PDEVICE_OBJECT target)
{
    check(target == &pdo, "IoDetachDevice of the device below");
    detached++;
    Note("detach");
}

void IoDeleteDevice(PDEVICE_OBJECT d)
{
    int twice;

    if (RaceOn) {
        RaceLock(0);
    }
    twice = d->Deleted;
    d->Deleted = 1;
    deleted++;
    if (RaceOn) {
        RaceUnlock(0);
    }
    check(!twice, "a device deleted twice");
    Note("delete");
}

/* Whether d has been deleted, as another thread sees it. */
static int IsDeleted(PDEVICE_OBJECT d)
{
    int v;

    if (RaceOn) {
        RaceLock(0);
    }
    v = d->Deleted;
    if (RaceOn) {
        RaceUnlock(0);
    }
    return v;
}

static void FreeDevice(DEVICE_OBJECT *d)
{
    if (d != NULL) {
        free(d->DeviceExtension);
        free(d);
        allocated--;
    }
}

NTSTATUS IofCallDriver(PDEVICE_OBJECT d, PIRP irp)
{
    check(irp->Cur > 0, "a call with no stack location left");
    irp->Cur--;
    return d->Below(d, irp);
}

void IofCompleteRequest(PIRP irp, int boost)
{
    IO_STACK_LOCATION *sl;

    (void)boost;
    while (irp->Cur < PRNWDM_STACK) {
        sl = &irp->Stack[irp->Cur];
        irp->PendingReturned = (BOOLEAN)((sl->Control & SL_PENDING_RETURNED) != 0);
        irp->Cur++;
        if (sl->Routine != NULL) {
            PIO_COMPLETION_ROUTINE r = sl->Routine;
            sl->Routine = NULL;
            if (r(fdo, irp, sl->Context) == STATUS_MORE_PROCESSING_REQUIRED) {
                return;
            }
        } else if (irp->PendingReturned && irp->Cur < PRNWDM_STACK) {
            IoMarkIrpPending(irp);
        }
    }
    if (RaceOn) {
        RaceLock(0);
    }
    irp->Completed++;
    if (RaceOn) {
        RaceUnlock(0);
    }
}

/* How often irp has been completed, as another thread sees it. */
static int Completions(PIRP irp)
{
    int v;

    if (RaceOn) {
        RaceLock(0);
    }
    v = irp->Completed;
    if (RaceOn) {
        RaceUnlock(0);
    }
    return v;
}

void PoStartNextPowerIrp(PIRP irp)
{
    (void)irp;
    powerStarts++;
}

NTSTATUS PoCallDriver(PDEVICE_OBJECT d, PIRP irp)
{
    powerCalls++;
    return IofCallDriver(d, irp);
}

/* The link: its name and target, as the front end made them. */
static char linkName[64];
static char linkTarget[64];
static int linksMade;
static int linksDropped;

static void Wide(char *out, ULONG cap, const WCHAR *w, ULONG n)
{
    ULONG i;

    for (i = 0; i < n && i + 1 < cap; i++) {
        out[i] = (char)w[i];
    }
    out[i] = 0;
}

NTSTATUS IoCreateSymbolicLink(PUNICODE_STRING link, PUNICODE_STRING name)
{
    linksMade++;
    Wide(linkName, sizeof(linkName), link->Buffer, link->Length / sizeof(WCHAR));
    Wide(linkTarget, sizeof(linkTarget), name->Buffer, name->Length / sizeof(WCHAR));
    if (!linkAnswerOk) {
        return STATUS_UNSUCCESSFUL;
    }
    return STATUS_SUCCESS;
}

NTSTATUS IoDeleteSymbolicLink(PUNICODE_STRING link)
{
    linksDropped++;
    Wide(linkName, sizeof(linkName), link->Buffer, link->Length / sizeof(WCHAR));
    return STATUS_SUCCESS;
}

/* The registry: the Enum tree and the devnode's hardware key. */
#define FH_ROOT ((HANDLE)1)     /* \Registry\Machine\Enum\USB */
#define FH_ID   ((HANDLE)2)     /* the one id key under it */
#define FH_DEV  ((HANDLE)3)     /* the devnode's hardware key */

static ULONG instPort[8];       /* each instance's PortName, 0 = none */
static int instUnread[8];       /* its PortName cannot be read */
static int instCount;
static int failEnumRoot;
static int failOpenRel;
static ULONG devPort;           /* the devnode's own PortName, 0 = none */
static int devUnread;
static int failDevKey;
static ULONG writtenPort;       /* the PortName ZwSetValueKey wrote */
static int keysOpen;

void RtlInitUnicodeString(PUNICODE_STRING u, PCWSTR s)
{
    ULONG n = 0;

    while (s != NULL && s[n] != 0) {
        n++;
    }
    u->Buffer = (PWSTR)s;
    u->Length = (USHORT)(n * sizeof(WCHAR));
    u->MaximumLength = (USHORT)(n * sizeof(WCHAR));
}

static ULONG KeyIndex(PCWSTR name, ULONG bytes)
{
    ULONG n = bytes / sizeof(WCHAR);
    ULONG v = 0;
    ULONG i;

    for (i = 0; i < n && name[i] >= (WCHAR)'0' && name[i] <= (WCHAR)'9'; i++) {
        v = v * 10 + (ULONG)(name[i] - (WCHAR)'0');
    }
    return v;
}

NTSTATUS ZwOpenKey(HANDLE *h, ACCESS_MASK access, OBJECT_ATTRIBUTES *oa)
{
    (void)access;
    if (oa->RootDirectory == NULL) {
        if (failEnumRoot) {
            return STATUS_OBJECT_NAME_NOT_FOUND;
        }
        *h = FH_ROOT;
        keysOpen++;
        return STATUS_SUCCESS;
    }
    if (failOpenRel) {
        return STATUS_OBJECT_NAME_NOT_FOUND;
    }
    if (oa->RootDirectory == FH_ROOT) {
        *h = FH_ID;
        keysOpen++;
        return STATUS_SUCCESS;
    }
    if (oa->RootDirectory == FH_ID) {
        *h = (HANDLE)(100 + KeyIndex(oa->ObjectName->Buffer, oa->ObjectName->Length));
        keysOpen++;
        return STATUS_SUCCESS;
    }
    return STATUS_OBJECT_NAME_NOT_FOUND;
}

NTSTATUS IoOpenDeviceRegistryKey(PDEVICE_OBJECT d, ULONG which, ULONG access, HANDLE *key)
{
    (void)access;
    check(d == &pdo, "the key is the bus device's");
    check(which == PLUGPLAY_REGKEY_DEVICE, "the hardware key");
    if (failDevKey) {
        return STATUS_OBJECT_NAME_NOT_FOUND;
    }
    keysOpen++;
    *key = FH_DEV;
    return STATUS_SUCCESS;
}

NTSTATUS ZwQueryValueKey(HANDLE key, PUNICODE_STRING name, int cls, PVOID info, ULONG length, PULONG got)
{
    PKEY_VALUE_PARTIAL_INFORMATION v = (PKEY_VALUE_PARTIAL_INFORMATION)info;
    ULONG port;
    ULONG n;
    ULONG i;

    (void)name;
    (void)cls;
    if (key == FH_DEV) {
        if (devUnread) {
            return STATUS_UNSUCCESSFUL;
        }
        port = devPort;
    } else if ((ULONG)(ULONG_PTR)key >= 100 && (ULONG)(ULONG_PTR)key < 100 + 8) {
        i = (ULONG)(ULONG_PTR)key - 100;
        if (instUnread[i]) {
            return STATUS_UNSUCCESSFUL;
        }
        port = instPort[i];
    } else {
        return STATUS_OBJECT_NAME_NOT_FOUND;
    }
    if (port == 0) {
        return STATUS_OBJECT_NAME_NOT_FOUND;
    }
    /* "USBnnn" as a REG_SZ: 7 WCHARs, the number's three digits. */
    n = (ULONG)offsetof(KEY_VALUE_PARTIAL_INFORMATION, Data) + 7 * sizeof(WCHAR);
    if (length < n) {
        *got = n;
        return STATUS_BUFFER_OVERFLOW;
    }
    v->Type = REG_SZ;
    v->DataLength = 7 * sizeof(WCHAR);
    {
        char s[8];

        (void)RdcuPrPortName(port, s);
        for (i = 0; i < 7; i++) {
            ((WCHAR *)v->Data)[i] = (WCHAR)s[i];
        }
    }
    *got = n;
    return STATUS_SUCCESS;
}

NTSTATUS ZwSetValueKey(HANDLE key, PUNICODE_STRING name, ULONG index, ULONG type, PVOID data, ULONG len)
{
    char s[16];

    (void)index;
    (void)type;
    check(key == FH_DEV, "the value written is the devnode's");
    (void)name;
    (void)len;
    Wide(s, sizeof(s), (const WCHAR *)data, len / sizeof(WCHAR));
    writtenPort = RdcuPrParsePortName(s, strlen(s));
    return STATUS_SUCCESS;
}

NTSTATUS ZwEnumerateKey(HANDLE key, ULONG index, int cls, PVOID info, ULONG length, PULONG got)
{
    PKEY_BASIC_INFORMATION k = (PKEY_BASIC_INFORMATION)info;
    char name[16];
    ULONG i;

    (void)cls;
    (void)length;
    if (key == FH_ROOT) {
        if (index != 0) {
            return STATUS_NO_MORE_ENTRIES;
        }
        strcpy(name, "0000");
    } else if (key == FH_ID) {
        if (index >= (ULONG)instCount) {
            return STATUS_NO_MORE_ENTRIES;
        }
        sprintf(name, "%04u", (unsigned)index);
    } else {
        return STATUS_NO_MORE_ENTRIES;
    }
    for (i = 0; name[i] != 0; i++) {
        k->Name[i] = (WCHAR)name[i];
    }
    k->NameLength = i * sizeof(WCHAR);
    *got = (ULONG)(offsetof(KEY_BASIC_INFORMATION, Name) + k->NameLength);
    return STATUS_SUCCESS;
}

NTSTATUS ZwClose(HANDLE h)
{
    (void)h;
    keysOpen--;
    return STATUS_SUCCESS;
}

/* ------------------------------------------------------------------ */
/* The driver below                                                   */
/* ------------------------------------------------------------------ */

void RdcuClAwWaitSignal(void *object)
{
    while (KeWaitForSingleObject(object, Executive, KernelMode, FALSE, NULL) != STATUS_SUCCESS) {
    }
}

static NTSTATUS belowStatus;
static int belowPending;        /* answer STATUS_PENDING and complete later */
static int belowCalls;
static UCHAR belowMinor;
static UCHAR belowMajor;

static UCHAR belowSeq[16][2];       /* the major and minor of each request below, in order */
static int belowSeqN;

static NTSTATUS Below(PDEVICE_OBJECT d, PIRP irp)
{
    IO_STACK_LOCATION *sl = IoGetCurrentIrpStackLocation(irp);

    (void)d;
    if (RaceOn) {
        RaceLock(1);
    }
    if (belowSeqN < 16) {
        belowSeq[belowSeqN][0] = sl->MajorFunction;
        belowSeq[belowSeqN][1] = sl->MinorFunction;
        belowSeqN++;
    }
    if (RaceOn) {
        RaceUnlock(1);
    }
    belowCalls++;
    belowMinor = sl->MinorFunction;
    belowMajor = sl->MajorFunction;
    if (sl->MajorFunction == IRP_MJ_PNP || sl->MajorFunction == IRP_MJ_POWER ||
        sl->MajorFunction == IRP_MJ_SYSTEM_CONTROL) {
        irp->IoStatus.Status = belowStatus;
    }
    if (belowPending) {
        IoMarkIrpPending(irp);
        heldIrp = irp;
        return STATUS_PENDING;
    }
    IofCompleteRequest(irp, 0);
    return belowStatus;
}

/* ------------------------------------------------------------------ */
/* The printer engine and the WDM host of the test                    */
/* ------------------------------------------------------------------ */

struct RdcuClInst {
    int Tag;
};

static RDCUCL_INST prInst;
static RDCUPR_CALLBACKS prCb;
static int prBound;
static RDCUPR_INFO prInfo;
static UCHAR prStatusByte;
static BOOLEAN prStatusValid;
static ULONG prWriteLen;
static const UCHAR *prWriteBuf;
static ULONG prReadMax;
static UCHAR *prReadBuf;
static RDCUCL_STATUS prWriteAnswer;
static RDCUCL_STATUS prReadAnswer;
static RDCUCL_STATUS prDevIdAnswer;
static RDCUCL_STATUS prPortAnswer;
static RDCUCL_STATUS prSoftAnswer;
static RDCUCL_STATUS prAttachAnswer;
static RDCUCL_STATUS prBindAnswer;
static ULONG prDevIdGot;
static int writes, reads, cancels, softResets, portStatus, devIds, setTimeouts, getInfos, binds;
static ULONG prCancelWhich;
static ULONG prWriteMs, prReadMs;
static int prWriteInFlight, prReadInFlight;
static ULONG prWriteMoved, prReadMoved;
static RDCUCL_STATUS prWriteEnd, prReadEnd;
static int prAttachIfn;
static int pinProbe;            /* RdcuPrCancel ends the write and dispatches a replacement */
static NTSTATUS pinProbeStatus; /* what that replacement write answered */
static int prWriteSeq;          /* the writes the engine took, numbered from 1 */
static int prWriteLive;         /* the number of the write in flight, 0 none */
static int prCancelledSeq[8];   /* the write each RdcuPrCancel naming the write found in flight */
static int prCancelCount;
static void (*prWriteHook)(void);   /* run inside RdcuPrWrite until cleared */
static void (*prCancelHook)(void);  /* run inside RdcuPrCancel until cleared */
static void (*prPortHook)(void);    /* run inside RdcuPrPortStatus until cleared */
static int prCancelInside;      /* RdcuPrCancel calls running now */
static int prCancelInsideMax;   /* the most at once */
static int engineBadContext;    /* an engine call made with a spin lock held or above PASSIVE_LEVEL */

/* The engine's upward functions run in work or deferred context, never at
   DISPATCH_LEVEL and never under a lock of the caller (record 0040, section
   3.1; question 942). */
static void EngineCall(void)
{
    int me = RaceSelf();

    if (heldAt[me] != 0 || irqlAt[me] != 0) {
        if (RaceOn) {
            RaceLock(1);
        }
        engineBadContext++;
        if (RaceOn) {
            RaceUnlock(1);
        }
    }
}

void RdcuPrGetInfo(RDCUCL_INST *i, RDCUPR_INFO *o)
{
    (void)i;
    EngineCall();
    getInfos++;
    *o = prInfo;
}

RDCUCL_STATUS RdcuPrBind(RDCUCL_INST *i, const RDCUPR_CALLBACKS *cb)
{
    (void)i;
    EngineCall();
    binds++;
    if (cb == NULL) {
        prBound = 0;
        return RDCUCL_OK;
    }
    if (cb->Size != sizeof(*cb) || cb->WriteDone == NULL || cb->ReadDone == NULL || cb->Gone == NULL) {
        return RDCUCL_E_PARAM;
    }
    if (prBindAnswer != RDCUCL_OK) {
        return prBindAnswer;
    }
    prCb = *cb;
    prBound = 1;
    return RDCUCL_OK;
}

void RdcuPrSetTimeouts(RDCUCL_INST *i, ULONG w, ULONG r)
{
    (void)i;
    EngineCall();
    setTimeouts++;
    prWriteMs = w;
    prReadMs = r;
}

RDCUCL_STATUS RdcuPrWrite(RDCUCL_INST *i, const UCHAR *b, ULONG len)
{
    void (*hook)(void) = prWriteHook;

    (void)i;
    EngineCall();
    if (RaceOn) {
        RaceLock(0);
    }
    writes++;
    prWriteLen = len;
    prWriteBuf = b;
    if (prWriteAnswer == RDCUCL_OK) {
        check(!prWriteInFlight, "the engine takes one write at a time");
        prWriteInFlight = 1;
        prWriteLive = ++prWriteSeq;
    }
    if (RaceOn) {
        RaceUnlock(0);
    }
    if (hook != NULL) {
        hook();
    }
    return prWriteAnswer;
}

RDCUCL_STATUS RdcuPrRead(RDCUCL_INST *i, UCHAR *b, ULONG max)
{
    (void)i;
    EngineCall();
    reads++;
    prReadMax = max;
    prReadBuf = b;
    if (prReadAnswer == RDCUCL_OK) {
        prReadInFlight = 1;
    }
    return prReadAnswer;
}

static void PrEndWrite(void);

void RdcuPrCancel(RDCUCL_INST *i, ULONG which)
{
    void (*hook)(void) = prCancelHook;

    (void)i;
    EngineCall();
    if (RaceOn) {
        RaceLock(0);
    }
    cancels++;
    prCancelWhich |= which;
    if ((which & RDCUPR_WRITE) != 0 && prCancelCount < 8) {
        prCancelledSeq[prCancelCount++] = prWriteInFlight ? prWriteLive : 0;
    }
    if (++prCancelInside > prCancelInsideMax) {
        prCancelInsideMax = prCancelInside;
    }
    if (RaceOn) {
        RaceUnlock(0);
    }
    if (hook != NULL) {
        hook();
    }
    if (RaceOn) {
        RaceLock(0);
    }
    prCancelInside--;
    if (RaceOn) {
        RaceUnlock(0);
    }
    if (pinProbe) {
        static UCHAR pb[8];
        IRP p;

        /* The old write ends as the cancel is applied: its slot is cleared
           and a replacement dispatched before the apply returns must be
           refused (the pin), or the engine would cancel the replacement. */
        PrEndWrite();
        memset(&p, 0, sizeof(p));
        p.Cur = PRNWDM_STACK - 1;
        p.Stack[p.Cur].MajorFunction = IRP_MJ_WRITE;
        p.Stack[p.Cur].Parameters.Write.Length = 4;
        p.AssociatedIrp.SystemBuffer = pb;
        pinProbeStatus = driver.MajorFunction[IRP_MJ_WRITE](fdo, &p);
    }
}

RDCUCL_STATUS RdcuPrDeviceId(RDCUCL_INST *i, UCHAR *b, ULONG cap, ULONG *got)
{
    (void)i;
    (void)b;
    (void)cap;
    EngineCall();
    devIds++;
    *got = prDevIdGot;
    return prDevIdAnswer;
}

RDCUCL_STATUS RdcuPrPortStatus(RDCUCL_INST *i, UCHAR *s)
{
    (void)i;
    EngineCall();
    if (prPortHook != NULL) {
        prPortHook();
    }
    portStatus++;
    *s = prStatusByte;
    return prPortAnswer;
}

BOOLEAN RdcuPrLastStatus(RDCUCL_INST *i, UCHAR *s)
{
    (void)i;
    EngineCall();
    if (prStatusValid) {
        *s = prStatusByte;
    }
    return prStatusValid;
}

RDCUCL_STATUS RdcuPrSoftReset(RDCUCL_INST *i)
{
    (void)i;
    EngineCall();
    softResets++;
    return prSoftAnswer;
}

/* The engine ends its write or read, as from a completion or Work. */
static void PrEndWrite(void)
{
    int was;

    if (RaceOn) {
        RaceLock(0);
    }
    was = prWriteInFlight;
    prWriteInFlight = 0;
    prWriteLive = 0;
    if (RaceOn) {
        RaceUnlock(0);
    }
    if (was) {
        RDCUPR_CALLBACKS cb = prCb;

        cb.WriteDone(cb.Context, prWriteMoved, prWriteEnd);
    }
}

static void PrEndRead(void)
{
    if (prReadInFlight) {
        RDCUPR_CALLBACKS cb = prCb;

        prReadInFlight = 0;
        cb.ReadDone(cb.Context, prReadMoved, prReadEnd);
    }
}

static const RDCUCL_MATCH TMatch[] = {
    { RDCUCL_MATCH_CLASS | RDCUCL_MATCH_SUBCLASS, 0x07, 0x01, 0, 0, 0, 0 }
};

static RDCUCL_STATUS TAttach(RDCUCL_HOST *h, RDCUCL_DEV *d, ULONG n, RDCUCL_INST **i)
{
    (void)h;
    (void)d;
    prAttachIfn = (int)n;
    if (prAttachAnswer != RDCUCL_OK) {
        return prAttachAnswer;
    }
    *i = &prInst;
    return RDCUCL_OK;
}

static void TDetach(RDCUCL_INST *i)
{
    (void)i;
    if (prWriteInFlight) {
        prWriteInFlight = 0;
        prCb.WriteDone(prCb.Context, prWriteMoved, RDCUCL_E_GONE);
    }
    if (prReadInFlight) {
        prReadInFlight = 0;
        prCb.ReadDone(prCb.Context, prReadMoved, RDCUCL_E_GONE);
    }
    if (prBound) {
        prBound = 0;
        prCb.Gone(prCb.Context);
    }
}

static ULONG TWork(RDCUCL_INST *i, ULONG *nb)
{
    (void)i;
    (void)nb;
    return RDCUCL_WORK_IDLE;
}

static void TDeferred(RDCUCL_INST *i)
{
    (void)i;
}

static void TResetBegin(RDCUCL_INST *i)
{
    (void)i;
}

static RDCUCL_STATUS TResetRestore(RDCUCL_INST *i)
{
    (void)i;
    return RDCUCL_OK;
}

static void TResetEnd(RDCUCL_INST *i, RDCUCL_STATUS r)
{
    (void)i;
    (void)r;
}

static ULONG TSuspend(RDCUCL_INST *i)
{
    (void)i;
    return RDCUCL_SUSPEND_QUIET;
}

static RDCUCL_STATUS TResume(RDCUCL_INST *i, ULONG hint)
{
    (void)i;
    (void)hint;
    return RDCUCL_OK;
}

const RDCUCL_CLASS RdcuPrClass = {
    RDCUCL_CONTRACT_VERSION, "printer", TMatch, 1, NULL, 0,
    TAttach, TDetach, TWork, TDeferred, TResetBegin, TResetRestore, TResetEnd, TSuspend, TResume
};

struct RdcuClHost {
    int Magic;
    const RDCUCL_CLASS *Cls;
    RDCUCL_INST *Inst;
    int Started;
};

static RDCUCL_STATUS createAnswer;
static int creates, starts, stops, deletes;
static PDEVICE_OBJECT startLower;
static const ULONG *startMask;
static ULONG startIf;

RDCUCL_STATUS RdcuClWhCreate(const RDCUCL_CLASS *cls, const ULONG *v, RDCUCL_HOST **h)
{
    RDCUCL_HOST *x;

    creates++;
    Note("create");
    check(cls == &RdcuPrClass, "the host is made for the printer engine's table");
    check(v == NULL, "the printer engine has no settings");
    if (createAnswer != RDCUCL_OK) {
        return createAnswer;
    }
    x = (RDCUCL_HOST *)calloc(1, sizeof(*x));
    x->Magic = 0x5A;
    x->Cls = cls;
    allocated++;
    *h = x;
    return RDCUCL_OK;
}

RDCUCL_STATUS RdcuClWhStart(RDCUCL_HOST *h, struct _DEVICE_OBJECT *lower, const ULONG *mask, ULONG ifn)
{
    RDCUCL_STATUS s;

    starts++;
    Note("start");
    check(h->Magic == 0x5A && !h->Started, "a host made and not started");
    startLower = lower;
    startMask = mask;
    startIf = ifn;
    s = h->Cls->Attach(h, NULL, 0, &h->Inst);
    if (s != RDCUCL_OK) {
        return s;
    }
    h->Started = 1;
    return RDCUCL_OK;
}

void RdcuClWhStop(RDCUCL_HOST *h)
{
    stops++;
    Note("stop");
    check(h->Magic == 0x5A, "a stop of a host");
    if (h->Started) {
        h->Cls->Detach(h->Inst);
        h->Inst = NULL;
    }
    h->Started = 0;
}

void RdcuClWhDelete(RDCUCL_HOST *h)
{
    deletes++;
    Note("hostfreed");
    check(h->Magic == 0x5A && !h->Started, "a host deleted once stopped");
    h->Magic = 0;
    free(h);
    allocated--;
}

static int whCalls;                 /* functions run on the executor */
static RDCUCL_STATUS whCallAnswer;  /* An injected executor refusal. */

/* The executor, as rdcuclwh.h has it: the function run between two work
   entries, from a caller at PASSIVE_LEVEL with no lock held, once the
   instance runs. */
RDCUCL_STATUS RdcuClWhCall(RDCUCL_HOST *h, RDCUCL_WH_FN fn, PVOID context)
{
    int me = RaceSelf();

    check(h != NULL && h->Magic == 0x5A && fn != NULL, "RdcuClWhCall: a host and a function");
    check(heldAt[me] == 0 && irqlAt[me] == 0, "RdcuClWhCall: at PASSIVE_LEVEL with no lock held");
    if (RaceOn) {
        RaceLock(1);
    }
    whCalls++;
    if (RaceOn) {
        RaceUnlock(1);
    }
    if (!h->Started) {
        return RDCUCL_E_CANCELLED;
    }
    if (whCallAnswer != RDCUCL_OK) {
        return whCallAnswer;
    }
    fn(h->Inst, context);
    return RDCUCL_OK;
}

RDCUCL_INST *RdcuClWhInst(const RDCUCL_HOST *h)
{
    return h->Inst;
}

RDCUCL_DEV *RdcuClWhDev(const RDCUCL_HOST *h)
{
    (void)h;
    return NULL;
}

static char logText[4096];

BOOLEAN RdcuClLogLine(const char *text)
{
    if (strlen(logText) + strlen(text) + 2 < sizeof(logText)) {
        strcat(logText, text);
        strcat(logText, "\n");
    }
    return TRUE;
}

/* ------------------------------------------------------------------ */
/* Requests                                                           */
/* ------------------------------------------------------------------ */

static IRP irp;

static void InitIrp(PIRP p, UCHAR major)
{
    memset(p, 0, sizeof(*p));
    p->Cur = PRNWDM_STACK - 1;
    p->Stack[p->Cur].MajorFunction = major;
}

static NTSTATUS SendIrp(UCHAR major, UCHAR minor)
{
    check(heldIrp == NULL, "no request still held by the bus when the next is sent");
    InitIrp(&irp, major);
    irp.Stack[irp.Cur].MinorFunction = minor;
    return driver.MajorFunction[major](fdo, &irp);
}

static NTSTATUS Pnp(UCHAR minor)
{
    return SendIrp(IRP_MJ_PNP, minor);
}

/* IoCancelIrp, as the I/O manager makes it, in two halves so that a test
   can put other work between them. The first: the cancel spin lock taken at
   the caller's IRQL (callerIrql), that IRQL saved in CancelIrql, Cancel
   set, and the cancel routine taken from the IRP by an interlocked
   exchange; when there is none the lock is let go and NULL answered. From
   here on the routine is selected: no IoSetCancelRoutine can take it back. */
static PDRIVER_CANCEL CancelSelect(PIRP p, KIRQL callerIrql)
{
    int me = RaceSelf();
    PDRIVER_CANCEL r;
    KIRQL irql;

    irqlAt[me] = callerIrql;
    IoAcquireCancelSpinLock(&irql);
    p->CancelIrql = irql;
    if (RaceOn) {
        /* with threads, Cancel is set only together with a routine taken: a
           completer that took the routine first may be reading Cancel, and
           this cancel has then lost (the front end reads Cancel only once
           its routine is taken back or has run) */
        RaceLock(0);
        r = p->CancelRoutine;
        if (r != NULL) {
            p->CancelRoutine = NULL;
            p->Cancel = TRUE;
        }
        RaceUnlock(0);
    } else {
        p->Cancel = TRUE;
        r = IoSetCancelRoutine(p, NULL);
    }
    if (r == NULL) {
        IoReleaseCancelSpinLock(irql);
    }
    return r;
}

/* The second half: the selected routine called with the cancel lock held;
   it must return with the lock let go and its caller back at callerIrql.
   The thread is then back at PASSIVE_LEVEL, as the test's callers are. */
static void CancelEnter(PIRP p, PDRIVER_CANCEL r, KIRQL callerIrql)
{
    int me = RaceSelf();

    if (r != NULL) {
        r(fdo, p);
        check(heldAt[me] == 0, "the cancel routine returns with the cancel lock released");
        check(irqlAt[me] == callerIrql, "the cancel routine leaves its caller at the caller's own IRQL");
    }
    irqlAt[me] = 0;
    if (!RaceOn) {
        FlushWork();
    }
}

static void CancelIrpAt(PIRP p, KIRQL callerIrql)
{
    CancelEnter(p, CancelSelect(p, callerIrql), callerIrql);
}

static void CancelIrp(PIRP p)
{
    CancelIrpAt(p, 0);
}

/* ------------------------------------------------------------------ */
/* State, reset, and the device's life                                */
/* ------------------------------------------------------------------ */

static void Reset(void)
{
    /* the case before ends clean: nothing of it is cleared here unseen */
    check(heldLocks == 0 && cancelSpin == 0 && keysOpen == 0 && allocated == 0 && irqlAt[0] == 0,
          "a case ends with no lock, cancel lock, key or memory left, at PASSIVE_LEVEL");
    Forget();
    whCalls = 0;
    whCallAnswer = RDCUCL_OK;
    belowStatus = STATUS_SUCCESS;
    belowPending = 0;
    belowCalls = 0;
    createAnswer = RDCUCL_OK;
    creates = starts = stops = deletes = 0;
    startLower = NULL;
    startMask = (const ULONG *)0xFFFFFFFFUL;
    startIf = 0;
    prAttachAnswer = RDCUCL_OK;
    prBindAnswer = RDCUCL_OK;
    prBound = 0;
    prWriteAnswer = RDCUCL_OK;
    prReadAnswer = RDCUCL_OK;
    prDevIdAnswer = RDCUCL_OK;
    prPortAnswer = RDCUCL_OK;
    prSoftAnswer = RDCUCL_OK;
    prWriteInFlight = prReadInFlight = 0;
    prWriteMoved = prReadMoved = 0;
    prWriteEnd = prReadEnd = RDCUCL_OK;
    prAttachIfn = -1;
    pinProbe = 0;
    pinProbeStatus = 0;
    prWriteSeq = prWriteLive = 0;
    memset(prCancelledSeq, 0, sizeof(prCancelledSeq));
    prCancelCount = 0;
    prWriteHook = NULL;
    prCancelHook = NULL;
    prCancelInside = prCancelInsideMax = 0;
    prPortHook = NULL;
    pauseAtZero = 0;
    writes = reads = cancels = softResets = portStatus = devIds = setTimeouts = getInfos = binds = 0;
    prCancelWhich = 0;
    prWriteMs = prReadMs = 0;
    memset(&prInfo, 0, sizeof(prInfo));
    prStatusByte = 0;
    prStatusValid = FALSE;
    instPort[0] = instPort[1] = instPort[2] = instPort[3] = 0;
    instPort[4] = instPort[5] = instPort[6] = instPort[7] = 0;
    memset(instUnread, 0, sizeof(instUnread));
    instCount = 0;
    failEnumRoot = 0;
    failOpenRel = 0;
    devPort = 0;
    devUnread = 0;
    failDevKey = 0;
    writtenPort = 0;
    linksMade = linksDropped = 0;
    linkAnswerOk = 1;
    logText[0] = 0;
    workItems = 0;
    queuedCount = 0;
    heldIrp = NULL;
    laterAnswers = 0;
}

static NTSTATUS Add(void)
{
    NTSTATUS s;

    fdo = NULL;
    s = driver.DriverExtension->AddDevice(&driver, &pdo);
    return s;
}

/* A device made and started, its engine bound, the link made, ready for
   I/O. */
static void Started(void)
{
    Reset();
    check(Add() == STATUS_SUCCESS && fdo != NULL, "a device added");
    check(Pnp(IRP_MN_START_DEVICE) == STATUS_SUCCESS, "a device started");
}

static void Removed(void)
{
    DEVICE_OBJECT *d = fdo;

    check(Pnp(IRP_MN_REMOVE_DEVICE) == STATUS_SUCCESS, "a removal succeeds");
    check(d->Deleted, "the device is deleted at its removal");
    FreeDevice(d);
    fdo = NULL;
}

/* ------------------------------------------------------------------ */
/* The tests                                                          */
/* ------------------------------------------------------------------ */

static void TestDriverEntry(void)
{
    int i;

    memset(&driver, 0, sizeof(driver));
    driver.DriverExtension = &driverExt;
    check(DriverEntry(&driver, NULL) == STATUS_SUCCESS, "DriverEntry succeeds");
    check(heldImage == &driver, "the adapter knows the image before its first bind");
    check(driver.DriverExtension->AddDevice != NULL && driver.DriverUnload != NULL, "AddDevice and the unload set");
    check(driver.MajorFunction[IRP_MJ_PNP] != driver.MajorFunction[IRP_MJ_CREATE] &&
          driver.MajorFunction[IRP_MJ_POWER] != driver.MajorFunction[IRP_MJ_CREATE] &&
          driver.MajorFunction[IRP_MJ_SYSTEM_CONTROL] != driver.MajorFunction[IRP_MJ_CREATE] &&
          driver.MajorFunction[IRP_MJ_WRITE] != driver.MajorFunction[IRP_MJ_CREATE] &&
          driver.MajorFunction[IRP_MJ_READ] != driver.MajorFunction[IRP_MJ_CREATE] &&
          driver.MajorFunction[IRP_MJ_DEVICE_CONTROL] != driver.MajorFunction[IRP_MJ_CREATE],
          "PnP, power, system control, write, read and control have their own dispatch");
    for (i = 0; i <= IRP_MJ_MAXIMUM_FUNCTION; i++) {
        check(driver.MajorFunction[i] != NULL, "every major function has a dispatch");
    }
    driver.DriverUnload(&driver);
    pdo.Below = Below;
    pdo.StackSize = 1;
    pdo.Flags = DO_POWER_PAGABLE;
}

static void TestAddDevice(void)
{
    DEVICE_OBJECT *d;

    Reset();
    check(Add() == STATUS_SUCCESS && fdo != NULL, "a device added");
    d = fdo;
    check(d->Flags & DO_BUFFERED_IO, "the device is buffered");
    check(d->Flags & DO_POWER_PAGABLE, "the device below's power flag carried up");
    check(!(d->Flags & DO_DEVICE_INITIALIZING), "the initializing flag cleared");
    check(d->AttachedTo == &pdo, "the device attached on the bus's device");
    FreeDevice(d);

    failCreate = 1;
    check(Add() == STATUS_INSUFFICIENT_RESOURCES && fdo == NULL, "IoCreateDevice's failure returned");
    failCreate = 0;

    failAttach = 1;
    check(Add() == STATUS_NO_SUCH_DEVICE, "no stack to attach to");
    failAttach = 0;
    FreeDevice(fdo);
    fdo = NULL;
}

static void TestStart(void)
{
    Started();
    check(belowCalls == 1 && belowMajor == IRP_MJ_PNP && belowMinor == IRP_MN_START_DEVICE,
          "the start went down first");
    check(Sees("create start"), "the host made and started in order");
    check(startIf == RDCUCL_WH_IF_MATCH, "the interface is left to the match");
    check(prAttachIfn == 0, "the engine attached at the resolved interface");
    check(startMask == NULL && startLower == &pdo, "the start on the device below, every interface");
    check(prBound == 1 && prCb.Context == fdo->DeviceExtension, "the engine's callbacks bound");
    check(writtenPort == 1 && linksMade == 1, "the port number kept as PortName, the link made");
    check(strstr(linkName, "\\DosDevices\\USBPRN1") != NULL, "the link is USBPRN1, the lowest free");
    check(strstr(linkTarget, "\\Device\\UsbPrnF") != NULL, "the link names the device");
    Removed();
}

static void TestStartFailures(void)
{
    Reset();
    createAnswer = RDCUCL_E_NOMEM;
    check(Add() == STATUS_SUCCESS, "a device added");
    check(Pnp(IRP_MN_START_DEVICE) == STATUS_INSUFFICIENT_RESOURCES, "a host that cannot be made");
    check(creates == 1 && starts == 0, "nothing started");
    Removed();

    createAnswer = RDCUCL_OK;
    prAttachAnswer = RDCUCL_E_PARAM;
    check(Add() == STATUS_SUCCESS && Pnp(IRP_MN_START_DEVICE) == STATUS_UNSUCCESSFUL,
          "an engine that refuses the interface");
    check(Sees("create start") && deletes == 1, "the host freed after a refused attach");
    Removed();

    prAttachAnswer = RDCUCL_OK;
    prBindAnswer = RDCUCL_E_PARAM;
    check(Add() == STATUS_SUCCESS && Pnp(IRP_MN_START_DEVICE) == STATUS_UNSUCCESSFUL,
          "callbacks that cannot be bound");
    check(stops == 1 && deletes == 2, "the host stopped and freed");
    Removed();
}

static void TestWrite(void)
{
    static UCHAR buf[16];

    Started();
    /* a write of nothing */
    InitIrp(&irp, IRP_MJ_WRITE);
    irp.Stack[irp.Cur].Parameters.Write.Length = 0;
    check(driver.MajorFunction[IRP_MJ_WRITE](fdo, &irp) == STATUS_SUCCESS &&
          irp.IoStatus.Information == 0 && writes == 0,
          "a write of nothing succeeds with 0 bytes and no transfer");

    /* an accepted write ends OK */
    InitIrp(&irp, IRP_MJ_WRITE);
    irp.Stack[irp.Cur].Parameters.Write.Length = 5;
    irp.AssociatedIrp.SystemBuffer = buf;
    prWriteMoved = 5;
    check(driver.MajorFunction[IRP_MJ_WRITE](fdo, &irp) == STATUS_PENDING,
          "a write is pending on the engine");
    check(writes == 1 && prWriteLen == 5 && prWriteBuf == buf, "the write reaches the engine");
    PrEndWrite();
    check(irp.IoStatus.Status == STATUS_SUCCESS && irp.IoStatus.Information == 5 &&
          irp.Completed == 1, "the write ends success with its bytes");

    /* a write at its limit ends short */
    InitIrp(&irp, IRP_MJ_WRITE);
    irp.Stack[irp.Cur].Parameters.Write.Length = 8;
    irp.AssociatedIrp.SystemBuffer = buf;
    prWriteMoved = 3;
    prWriteEnd = RDCUCL_E_TIMEOUT;
    check(driver.MajorFunction[IRP_MJ_WRITE](fdo, &irp) == STATUS_PENDING, "a write accepted");
    PrEndWrite();
    check(irp.IoStatus.Status == STATUS_SUCCESS && irp.IoStatus.Information == 3,
          "a write at its limit is success, short");

    /* a failed transfer is success, short (the monitor reads the status) */
    InitIrp(&irp, IRP_MJ_WRITE);
    irp.Stack[irp.Cur].Parameters.Write.Length = 8;
    irp.AssociatedIrp.SystemBuffer = buf;
    prWriteMoved = 2;
    prWriteEnd = RDCUCL_E_STALL;
    check(driver.MajorFunction[IRP_MJ_WRITE](fdo, &irp) == STATUS_PENDING, "a write accepted");
    PrEndWrite();
    check(irp.IoStatus.Status == STATUS_SUCCESS && irp.IoStatus.Information == 2,
          "a failed write after its pipe reset is success, short");

    /* a cancel ends it STATUS_CANCELLED */
    InitIrp(&irp, IRP_MJ_WRITE);
    irp.Stack[irp.Cur].Parameters.Write.Length = 8;
    irp.AssociatedIrp.SystemBuffer = buf;
    prWriteMoved = 1;
    prWriteEnd = RDCUCL_E_CANCELLED;
    check(driver.MajorFunction[IRP_MJ_WRITE](fdo, &irp) == STATUS_PENDING, "a write accepted");
    CancelIrp(&irp);
    check(cancels == 1 && (prCancelWhich & RDCUPR_WRITE) != 0 && workItems >= 1,
          "a cancel asks the engine from a work item");
    PrEndWrite();
    check(irp.IoStatus.Status == STATUS_SUCCESS && irp.IoStatus.Information == 1,
          "a cancelled write preserves its accepted bytes");

    /* a cancel that arrives as the write ends benignly still cancels */
    InitIrp(&irp, IRP_MJ_WRITE);
    irp.Stack[irp.Cur].Parameters.Write.Length = 8;
    irp.AssociatedIrp.SystemBuffer = buf;
    prWriteMoved = 8;
    prWriteEnd = RDCUCL_OK;
    check(driver.MajorFunction[IRP_MJ_WRITE](fdo, &irp) == STATUS_PENDING, "a write accepted");
    CancelIrp(&irp);
    PrEndWrite();
    check(irp.IoStatus.Status == STATUS_SUCCESS, "a cancel at the end preserves accepted bytes");

    Removed();
}

static void TestWriteZeroEnds(void)
{
    UCHAR data[8];
    IRP w;
    Started();
    InitIrp(&w, IRP_MJ_WRITE);
    w.Stack[w.Cur].Parameters.Write.Length = 8;
    w.AssociatedIrp.SystemBuffer = data;
    prWriteMoved = 0;
    prWriteEnd = RDCUCL_E_STALL;
    check(driver.MajorFunction[IRP_MJ_WRITE](fdo, &w) == STATUS_PENDING,
          "a zero-progress failed transfer begins");
    PrEndWrite();
    check(w.IoStatus.Status == STATUS_SUCCESS && w.IoStatus.Information == 0,
          "a failed transport write with no progress returns short success");
    InitIrp(&w, IRP_MJ_WRITE);
    w.Stack[w.Cur].Parameters.Write.Length = 8;
    w.AssociatedIrp.SystemBuffer = data;
    prWriteEnd = RDCUCL_OK;
    check(driver.MajorFunction[IRP_MJ_WRITE](fdo, &w) == STATUS_PENDING,
          "a write which will meet a cancel begins");
    w.Cancel = TRUE;
    PrEndWrite();
    check(w.IoStatus.Status == STATUS_CANCELLED && w.IoStatus.Information == 0,
          "a cancel meeting a benign zero-progress end is still cancelled");
    InitIrp(&w, IRP_MJ_WRITE);
    w.Stack[w.Cur].Parameters.Write.Length = 8;
    w.AssociatedIrp.SystemBuffer = data;
    check(driver.MajorFunction[IRP_MJ_WRITE](fdo, &w) == STATUS_PENDING,
          "a write with no progress is present at removal");
    Removed();
    check(w.Completed == 1 && w.IoStatus.Status == STATUS_DEVICE_NOT_CONNECTED &&
          w.IoStatus.Information == 0, "a removed zero-progress write keeps its failure");
}

static void TestWriteRefused(void)
{
    static UCHAR buf[8];
    IRP first;

    Started();
    /* one write at a time; the first is an IRP of its own, since the second
       must not overwrite a request still in flight */
    InitIrp(&first, IRP_MJ_WRITE);
    first.Stack[first.Cur].Parameters.Write.Length = 4;
    first.AssociatedIrp.SystemBuffer = buf;
    check(driver.MajorFunction[IRP_MJ_WRITE](fdo, &first) == STATUS_PENDING, "a first write accepted");
    InitIrp(&irp, IRP_MJ_WRITE);
    irp.Stack[irp.Cur].Parameters.Write.Length = 4;
    irp.AssociatedIrp.SystemBuffer = buf;
    check(driver.MajorFunction[IRP_MJ_WRITE](fdo, &irp) == STATUS_DEVICE_BUSY && writes == 1,
          "a second write is refused busy");
    prWriteMoved = 4;
    PrEndWrite();
    check(first.Completed == 1 && first.IoStatus.Status == STATUS_SUCCESS,
          "the first write ends once");

    /* protocol 03 only */
    prWriteAnswer = RDCUPR_E_NO_DATA;
    InitIrp(&irp, IRP_MJ_WRITE);
    irp.Stack[irp.Cur].Parameters.Write.Length = 4;
    irp.AssociatedIrp.SystemBuffer = buf;
    (void)driver.MajorFunction[IRP_MJ_WRITE](fdo, &irp);
    check(irp.IoStatus.Status == STATUS_INVALID_DEVICE_REQUEST && irp.Completed == 1,
          "a write on protocol 03 only is refused");
    prWriteAnswer = RDCUCL_OK;

    /* asleep */
    prWriteAnswer = RDCUCL_OK;
    InitIrp(&irp, IRP_MJ_POWER);
    irp.Stack[irp.Cur].MinorFunction = IRP_MN_SET_POWER;
    irp.Stack[irp.Cur].Parameters.Power.Type = DevicePowerState;
    irp.Stack[irp.Cur].Parameters.Power.State.DeviceState = PowerDeviceD3;
    driver.MajorFunction[IRP_MJ_POWER](fdo, &irp);
    InitIrp(&irp, IRP_MJ_WRITE);
    irp.Stack[irp.Cur].Parameters.Write.Length = 4;
    irp.AssociatedIrp.SystemBuffer = buf;
    check(driver.MajorFunction[IRP_MJ_WRITE](fdo, &irp) == STATUS_CANCELLED && writes == 2,
          "a write while asleep is refused cancelled with no transfer");

    Removed();
}

static void TestRead(void)
{
    static UCHAR buf[16];

    Started();
    /* a read of nothing */
    InitIrp(&irp, IRP_MJ_READ);
    irp.Stack[irp.Cur].Parameters.Read.Length = 0;
    check(driver.MajorFunction[IRP_MJ_READ](fdo, &irp) == STATUS_SUCCESS &&
          irp.IoStatus.Information == 0 && reads == 0,
          "a read of nothing succeeds with 0 bytes and no transfer");

    /* no bulk IN pipe */
    prReadAnswer = RDCUPR_E_NO_IN;
    InitIrp(&irp, IRP_MJ_READ);
    irp.Stack[irp.Cur].Parameters.Read.Length = 4;
    irp.AssociatedIrp.SystemBuffer = buf;
    (void)driver.MajorFunction[IRP_MJ_READ](fdo, &irp);
    check(irp.IoStatus.Status == STATUS_INVALID_DEVICE_REQUEST && irp.Completed == 1,
          "a read with no bulk IN pipe is refused");
    prReadAnswer = RDCUCL_OK;

    /* an accepted read ends with what came */
    InitIrp(&irp, IRP_MJ_READ);
    irp.Stack[irp.Cur].Parameters.Read.Length = 16;
    irp.AssociatedIrp.SystemBuffer = buf;
    prReadMoved = 4;
    check(driver.MajorFunction[IRP_MJ_READ](fdo, &irp) == STATUS_PENDING, "a read is pending");
    check(reads == 2 && prReadMax == 16 && prReadBuf == buf, "the read reaches the engine");
    PrEndRead();
    check(irp.IoStatus.Status == STATUS_SUCCESS && irp.IoStatus.Information == 4,
          "the read ends success with what came");

    /* a failed read is its failure with 0 bytes */
    InitIrp(&irp, IRP_MJ_READ);
    irp.Stack[irp.Cur].Parameters.Read.Length = 16;
    irp.AssociatedIrp.SystemBuffer = buf;
    prReadMoved = 0;
    prReadEnd = RDCUCL_E_STALL;
    check(driver.MajorFunction[IRP_MJ_READ](fdo, &irp) == STATUS_PENDING, "a read accepted");
    PrEndRead();
    check(irp.IoStatus.Status == STATUS_DEVICE_DATA_ERROR && irp.IoStatus.Information == 0,
          "a failed read is its failure with 0 bytes");

    Removed();
}

static void TestCancelBeforeSubmit(void)
{
    static UCHAR buf[8];

    Started();
    /* a write cancelled before its cancel routine was installed ends
       STATUS_CANCELLED with no transfer and never reaches the engine */
    InitIrp(&irp, IRP_MJ_WRITE);
    irp.Stack[irp.Cur].Parameters.Write.Length = 4;
    irp.AssociatedIrp.SystemBuffer = buf;
    irp.Cancel = TRUE;
    check(driver.MajorFunction[IRP_MJ_WRITE](fdo, &irp) == STATUS_PENDING &&
          irp.Completed == 1 && irp.IoStatus.Status == STATUS_CANCELLED &&
          irp.IoStatus.Information == 0 && writes == 0 && irp.CancelRoutine == NULL,
          "a write cancelled before registration is not sent");

    InitIrp(&irp, IRP_MJ_READ);
    irp.Stack[irp.Cur].Parameters.Read.Length = 4;
    irp.AssociatedIrp.SystemBuffer = buf;
    irp.Cancel = TRUE;
    check(driver.MajorFunction[IRP_MJ_READ](fdo, &irp) == STATUS_PENDING &&
          irp.Completed == 1 && irp.IoStatus.Status == STATUS_CANCELLED &&
          irp.IoStatus.Information == 0 && reads == 0 && irp.CancelRoutine == NULL,
          "a read cancelled before registration is not begun");

    Removed();
}

static void TestCancelReplacement(void)
{
    static UCHAR buf[8];
    IRP wirp;
    IRP wirp2;

    Started();
    /* a write in flight, cancelled while its work item is kept queued (the
       worker threads busy) */
    memset(&wirp, 0, sizeof(wirp));
    wirp.Cur = PRNWDM_STACK - 1;
    wirp.Stack[wirp.Cur].MajorFunction = IRP_MJ_WRITE;
    wirp.Stack[wirp.Cur].Parameters.Write.Length = 4;
    wirp.AssociatedIrp.SystemBuffer = buf;
    prWriteMoved = 1;
    check(driver.MajorFunction[IRP_MJ_WRITE](fdo, &wirp) == STATUS_PENDING, "a write in flight");
    holdWork = 1;
    CancelIrp(&wirp);
    check(cancels == 0, "the cancel is still owed, not made");

    /* the cancelled write ends and another takes its slot before the work
       item runs; the old cancel must not end the new write */
    PrEndWrite();
    check(wirp.IoStatus.Status == STATUS_SUCCESS && wirp.Completed == 1,
          "the first write ends cancelled");
    memset(&wirp2, 0, sizeof(wirp2));
    wirp2.Cur = PRNWDM_STACK - 1;
    wirp2.Stack[wirp2.Cur].MajorFunction = IRP_MJ_WRITE;
    wirp2.Stack[wirp2.Cur].Parameters.Write.Length = 4;
    wirp2.AssociatedIrp.SystemBuffer = buf;
    prWriteMoved = 4;
    check(driver.MajorFunction[IRP_MJ_WRITE](fdo, &wirp2) == STATUS_PENDING,
          "a second write takes the slot");
    holdWork = 0;
    FlushWork();
    check(cancels == 0, "the old cancel does not reach the replacement write");

    PrEndWrite();
    check(wirp2.IoStatus.Status == STATUS_SUCCESS && wirp2.Completed == 1,
          "the second write ends success");

    Removed();
}

static void TestCancelApplyPin(void)
{
    static UCHAR buf[8];
    IRP wirp;

    Started();
    /* a write in flight, cancelled; while the cancel is applied the old
       write ends and a replacement is refused until the apply is done, so
       the replacement is never the one the engine cancels */
    memset(&wirp, 0, sizeof(wirp));
    wirp.Cur = PRNWDM_STACK - 1;
    wirp.Stack[wirp.Cur].MajorFunction = IRP_MJ_WRITE;
    wirp.Stack[wirp.Cur].Parameters.Write.Length = 4;
    wirp.AssociatedIrp.SystemBuffer = buf;
    prWriteMoved = 1;
    check(driver.MajorFunction[IRP_MJ_WRITE](fdo, &wirp) == STATUS_PENDING, "a write in flight");
    pinProbe = 1;
    CancelIrp(&wirp);
    pinProbe = 0;
    check(cancels == 1 && (prCancelWhich & RDCUPR_WRITE) != 0, "the cancel is applied");
    check(pinProbeStatus == STATUS_DEVICE_BUSY, "a replacement during the apply is refused");
    check(wirp.IoStatus.Status == STATUS_SUCCESS && wirp.Completed == 1,
          "the cancelled write ends cancelled");

    /* once the apply is done the next write takes the slot and ends */
    memset(&wirp, 0, sizeof(wirp));
    wirp.Cur = PRNWDM_STACK - 1;
    wirp.Stack[wirp.Cur].MajorFunction = IRP_MJ_WRITE;
    wirp.Stack[wirp.Cur].Parameters.Write.Length = 4;
    wirp.AssociatedIrp.SystemBuffer = buf;
    prWriteMoved = 4;
    check(driver.MajorFunction[IRP_MJ_WRITE](fdo, &wirp) == STATUS_PENDING,
          "a write takes the slot once the apply is done");
    PrEndWrite();
    check(wirp.IoStatus.Status == STATUS_SUCCESS && wirp.Completed == 1,
          "the later write ends success");

    Removed();
}

/* A write of 4 bytes from buf on its own IRP p, dispatched. */
static NTSTATUS SendWrite(PIRP p, UCHAR *buf)
{
    InitIrp(p, IRP_MJ_WRITE);
    p->Stack[p->Cur].Parameters.Write.Length = 4;
    p->AssociatedIrp.SystemBuffer = buf;
    return driver.MajorFunction[IRP_MJ_WRITE](fdo, p);
}

static void SendPower(int deviceState)
{
    InitIrp(&irp, IRP_MJ_POWER);
    irp.Stack[irp.Cur].MinorFunction = IRP_MN_SET_POWER;
    irp.Stack[irp.Cur].Parameters.Power.Type = DevicePowerState;
    irp.Stack[irp.Cur].Parameters.Power.State.DeviceState = deviceState;
    (void)driver.MajorFunction[IRP_MJ_POWER](fdo, &irp);
}

static void TestCancelIrql(void)
{
    static UCHAR buf[8];
    IRP w;

    /* IoCancelIrp may be called below DISPATCH_LEVEL: the routine lets the
       cancel lock go to the IRQL the I/O manager saved, so the caller comes
       back at its own IRQL (CancelEnter's check), at PASSIVE_LEVEL and at
       DISPATCH_LEVEL */
    Started();
    prWriteMoved = 1;
    prWriteEnd = RDCUCL_E_CANCELLED;
    check(SendWrite(&w, buf) == STATUS_PENDING, "a write in flight");
    CancelIrpAt(&w, 0);
    check(cancels == 1 && prCancelCount == 1 && prCancelledSeq[0] == 1,
          "a cancel at PASSIVE_LEVEL reaches the engine for the write it names");
    PrEndWrite();
    check(w.Completed == 1 && w.IoStatus.Status == STATUS_SUCCESS && w.IoStatus.Information == 1,
          "the write cancelled at PASSIVE_LEVEL ends once with its accepted byte count");

    check(SendWrite(&w, buf) == STATUS_PENDING, "a second write in flight");
    CancelIrpAt(&w, DISPATCH_LEVEL);
    check(cancels == 2 && prCancelCount == 2 && prCancelledSeq[1] == 2,
          "a cancel at DISPATCH_LEVEL reaches the engine for the write it names");
    PrEndWrite();
    check(w.Completed == 1 && w.IoStatus.Status == STATUS_SUCCESS,
          "the write cancelled at DISPATCH_LEVEL ends once with its accepted byte count");
    Removed();
}

static void TestCancelSelectedThenEnd(void)
{
    static UCHAR buf[8];
    IRP w;
    IRP x;
    PDRIVER_CANCEL r;

    /* The I/O manager has selected the cancel routine (taken it from the IRP,
       the cancel lock held) but not yet called it, and the engine ends the
       write: the IRP must wait for the routine, which reads its CancelIrql
       and the device, and the direction stays taken */
    Started();
    check(SendWrite(&w, buf) == STATUS_PENDING, "a write in flight");
    r = CancelSelect(&w, 0);
    check(r != NULL, "the cancel routine selected");
    prWriteMoved = 3;
    prWriteEnd = RDCUCL_OK;
    PrEndWrite();
    check(w.Completed == 0, "the write's end waits for its selected cancel routine");
    check(SendWrite(&x, buf) == STATUS_DEVICE_BUSY && writes == 1,
          "the direction stays taken until the write is completed");
    CancelEnter(&w, r, 0);
    check(w.Completed == 1 && w.IoStatus.Status == STATUS_SUCCESS && w.IoStatus.Information == 3,
          "the write is completed once its routine has run, cancelled, with its bytes");
    check(cancels == 0, "no engine cancel for a write that had ended");
    check(SendWrite(&x, buf) == STATUS_PENDING && writes == 2, "the next write is taken");
    prWriteEnd = RDCUCL_OK;
    PrEndWrite();
    check(x.Completed == 1 && x.IoStatus.Status == STATUS_SUCCESS, "the next write ends success");
    Removed();
}

static void TestCancelSelectedAtStart(void)
{
    static UCHAR buf[8];
    IRP w;
    KIRQL q;

    /* The routine is selected by another processor as the dispatch installs
       it: the write is never begun, and is completed only once the routine
       has run */
    Started();
    InitIrp(&w, IRP_MJ_WRITE);
    w.Stack[w.Cur].Parameters.Write.Length = 4;
    w.AssociatedIrp.SystemBuffer = buf;
    stealOnInstall = &w;
    stolen = NULL;
    check(driver.MajorFunction[IRP_MJ_WRITE](fdo, &w) == STATUS_PENDING && stolen != NULL,
          "a write whose routine is selected at its install is pending");
    check(w.Completed == 0 && writes == 0, "it is not begun, and waits for its routine");
    IoAcquireCancelSpinLock(&q);
    w.CancelIrql = q;
    CancelEnter(&w, stolen, 0);
    check(w.Completed == 1 && w.IoStatus.Status == STATUS_CANCELLED && w.IoStatus.Information == 0,
          "it is completed cancelled once its routine has run");
    check(cancels == 0 && writes == 0, "the engine never saw it");
    stealOnInstall = NULL;
    Removed();
}

static PIRP hookIrp;
static int hookSeen;

static void CancelInsideWrite(void)
{
    /* the IRP cancelled, its routine run to the end, while the dispatch is
       inside RdcuPrWrite */
    CancelIrp(hookIrp);
    hookSeen = cancels;
}

static void EndInsideWrite(void)
{
    /* the engine's callback before RdcuPrWrite has returned */
    PrEndWrite();
    hookSeen = hookIrp->Completed;
}

static void TestCancelDuringStart(void)
{
    static UCHAR buf[8];
    IRP w;

    Started();
    /* a cancel while the engine is taking the write is not lost: it is made
       once the engine has the write, for that write */
    hookIrp = &w;
    hookSeen = -1;
    prWriteHook = CancelInsideWrite;
    prWriteMoved = 2;
    prWriteEnd = RDCUCL_E_CANCELLED;
    check(SendWrite(&w, buf) == STATUS_PENDING, "a write cancelled while it is taken is pending");
    prWriteHook = NULL;
    check(hookSeen == 0, "no engine cancel before the engine has the write");
    check(cancels == 1 && prCancelCount == 1 && prCancelledSeq[0] == 1,
          "the cancel is made once the engine has the write, for that write");
    PrEndWrite();
    check(w.Completed == 1 && w.IoStatus.Status == STATUS_SUCCESS && w.IoStatus.Information == 2,
          "the write ends once with its accepted byte count");

    /* the engine's callback before RdcuPrWrite returns: recorded, and the IRP
       completed by the dispatch once the engine has returned */
    hookIrp = &w;
    hookSeen = -1;
    prWriteHook = EndInsideWrite;
    prWriteMoved = 4;
    prWriteEnd = RDCUCL_OK;
    check(SendWrite(&w, buf) == STATUS_PENDING, "a write that ends inside its own start is pending");
    prWriteHook = NULL;
    check(hookSeen == 0, "it is not completed inside RdcuPrWrite");
    check(w.Completed == 1 && w.IoStatus.Status == STATUS_SUCCESS && w.IoStatus.Information == 4,
          "it is completed once, success, with its bytes");
    Removed();
}

static IRP twoX, twoY, twoP;

/* A set of the device's power on an IRP of its own p, which may stay
   pending while the write and the read end. */
static NTSTATUS SendDevicePower(PIRP p, int deviceState)
{
    InitIrp(p, IRP_MJ_POWER);
    p->Stack[p->Cur].MinorFunction = IRP_MN_SET_POWER;
    p->Stack[p->Cur].Parameters.Power.Type = DevicePowerState;
    p->Stack[p->Cur].Parameters.Power.State.DeviceState = deviceState;
    return driver.MajorFunction[IRP_MJ_POWER](fdo, p);
}
static NTSTATUS twoYStatus;
static NTSTATUS twoPStatus;
static int twoPDown;
static int twoXSeen;

static void TwoSourcesInsideCancel(void)
{
    static UCHAR b[8];

    /* inside the work item's RdcuPrCancel for X: a sleep asks the work item
       to cancel again (its power request waiting for X); X ends; a
       replacement is sent */
    twoPStatus = SendDevicePower(&twoP, PowerDeviceD3);
    twoPDown = belowCalls;
    PrEndWrite();
    twoXSeen = twoX.Completed;
    twoYStatus = SendWrite(&twoY, b);
}

static void TestTwoCancelSources(void)
{
    static UCHAR buf[8];

    /* The IRP's cancel and a sleep both ask for the write's cancel: one work
       item makes RdcuPrCancel at a time, the write cannot end and be
       replaced while it does, and the replacement is never cancelled */
    Started();
    prWriteMoved = 1;
    prWriteEnd = RDCUCL_E_CANCELLED;
    check(SendWrite(&twoX, buf) == STATUS_PENDING, "a write X in flight");
    prCancelHook = TwoSourcesInsideCancel;
    twoXSeen = -1;
    twoYStatus = 0;
    belowCalls = 0;
    CancelIrp(&twoX);
    prCancelHook = NULL;
    check(cancels == 1 && prCancelCount == 1 && prCancelledSeq[0] == 1 && prCancelInsideMax == 1,
          "one RdcuPrCancel, for X, none beside it");
    check(twoXSeen == 0, "X ended inside the cancel is not completed until the cancel returns");
    check(twoYStatus == STATUS_CANCELLED && twoY.Completed == 1,
          "a replacement while asleep is refused cancelled");
    check(twoX.Completed == 1 && twoX.IoStatus.Status == STATUS_SUCCESS && twoX.IoStatus.Information == 1,
          "X ends once with its accepted byte count");
    check(twoPStatus == STATUS_PENDING && twoPDown == 0 && twoP.Completed == 1 && belowCalls == 1,
          "the sleep waited for X to end, then went down");
    SendPower(PowerDeviceD0);
    prWriteEnd = RDCUCL_OK;
    prWriteMoved = 4;
    check(SendWrite(&twoY, buf) == STATUS_PENDING && writes == 2, "the replacement is taken after X");
    check(cancels == 1, "the sleep's cancel, made after X ended, does not reach the replacement");
    PrEndWrite();
    check(twoY.Completed == 1 && twoY.IoStatus.Status == STATUS_SUCCESS && twoY.IoStatus.Information == 4,
          "the replacement ends success");
    Removed();
}

static void SendPowerOf(UCHAR minor, int type, int state)
{
    InitIrp(&irp, IRP_MJ_POWER);
    irp.Stack[irp.Cur].MinorFunction = minor;
    irp.Stack[irp.Cur].Parameters.Power.Type = (UCHAR)type;
    if (type == DevicePowerState) {
        irp.Stack[irp.Cur].Parameters.Power.State.DeviceState = state;
    } else {
        irp.Stack[irp.Cur].Parameters.Power.State.SystemState = state;
    }
    (void)driver.MajorFunction[IRP_MJ_POWER](fdo, &irp);
}

static void SleepNow(void)
{
    SendPower(PowerDeviceD3);
}

static void TestSleepAndPower(void)
{
    static UCHAR buf[8];
    IRP w;

    Started();
    /* a sleep that comes after the dispatch has found the device awake and
       before it takes the direction: the write is not begun */
    incHook = SleepNow;
    check(SendWrite(&w, buf) == STATUS_CANCELLED && w.Completed == 1 && writes == 0,
          "a write whose sleep comes between its checks is refused cancelled, never begun");
    incHook = NULL;

    /* a query, a wait-wake or another request does not wake I/O */
    SendPowerOf(IRP_MN_QUERY_POWER, DevicePowerState, PowerDeviceD0);
    check(SendWrite(&w, buf) == STATUS_CANCELLED && writes == 0,
          "a power query does not wake a sleeping device's I/O");
    /* the system working again while the device still sleeps: still asleep */
    SendPowerOf(IRP_MN_SET_POWER, SystemPowerState, PowerSystemWorking);
    check(SendWrite(&w, buf) == STATUS_CANCELLED && writes == 0,
          "the system working while the device sleeps keeps I/O asleep");
    SendPowerOf(IRP_MN_SET_POWER, DevicePowerState, PowerDeviceD0);
    prWriteMoved = 4;
    prWriteEnd = RDCUCL_OK;
    check(SendWrite(&w, buf) == STATUS_PENDING && writes == 1, "the device back in D0: a write is taken");
    PrEndWrite();
    check(w.Completed == 1 && w.IoStatus.Status == STATUS_SUCCESS, "the write ends success");

    /* the system asleep while the device is in D0: asleep until the system
       works again */
    SendPowerOf(IRP_MN_SET_POWER, SystemPowerState, PowerSystemSleeping3);
    check(SendWrite(&w, buf) == STATUS_CANCELLED && writes == 1, "a system sleep refuses writes");
    SendPowerOf(IRP_MN_SET_POWER, DevicePowerState, PowerDeviceD0);
    check(SendWrite(&w, buf) == STATUS_CANCELLED && writes == 1,
          "the device set to D0 while the system sleeps keeps I/O asleep");
    SendPowerOf(IRP_MN_SET_POWER, SystemPowerState, PowerSystemWorking);
    check(SendWrite(&w, buf) == STATUS_PENDING && writes == 2, "the system working again: a write is taken");
    PrEndWrite();
    Removed();
}

static void TestPowerOrder(void)
{
    static UCHAR buf[8];
    IRP w;
    IRP p;

    /* a sleep with a write in flight: the write is cancelled and the power
       request goes down only once it has ended */
    Started();
    prWriteMoved = 2;
    prWriteEnd = RDCUCL_E_CANCELLED;
    check(SendWrite(&w, buf) == STATUS_PENDING, "a write in flight");
    belowCalls = 0;
    check(SendDevicePower(&p, PowerDeviceD3) == STATUS_PENDING && belowCalls == 0 && p.Completed == 0,
          "a sleep with a write in flight waits, not passed down");
    check(cancels == 1 && prCancelledSeq[0] == 1, "the write in flight is cancelled for the sleep");
    PrEndWrite();
    check(w.Completed == 1 && w.IoStatus.Status == STATUS_SUCCESS, "the write returns its accepted bytes");
    check(p.Completed == 1 && belowCalls == 1, "the sleep goes down once the write has ended");

    /* a wake the stack below fails: I/O stays asleep */
    belowStatus = STATUS_UNSUCCESSFUL;
    check(SendDevicePower(&p, PowerDeviceD0) == STATUS_UNSUCCESSFUL, "a wake failed below");
    belowStatus = STATUS_SUCCESS;
    check(SendWrite(&w, buf) == STATUS_CANCELLED && writes == 1, "after a failed wake, writes are still refused");
    /* a wake that succeeds lets I/O in once it has completed */
    check(SendDevicePower(&p, PowerDeviceD0) == STATUS_SUCCESS, "a wake");
    prWriteEnd = RDCUCL_OK;
    check(SendWrite(&w, buf) == STATUS_PENDING && writes == 2, "after the wake, a write is taken");
    PrEndWrite();
    Removed();
}

static void TestExecutor(void)
{
    static UCHAR out[4];
    int w0, busy;

    /* the callbacks' bind and the three waiting controls are made on the
       instance's executor (record 0040, section 3.1) */
    Started();
    check(whCalls == 1 && binds == 1, "the bind made on the executor");
    w0 = whCalls;
    InitIrp(&irp, IRP_MJ_DEVICE_CONTROL);
    irp.Stack[irp.Cur].Parameters.DeviceIoControl.IoControlCode = IOCTL_USBPRINT_GET_LPT_STATUS;
    irp.Stack[irp.Cur].Parameters.DeviceIoControl.OutputBufferLength = 1;
    irp.AssociatedIrp.SystemBuffer = out;
    (void)driver.MajorFunction[IRP_MJ_DEVICE_CONTROL](fdo, &irp);
    check(whCalls == w0 + 1 && portStatus == 1 && irp.IoStatus.Status == STATUS_SUCCESS,
          "GET_LPT_STATUS made on the executor");
    InitIrp(&irp, IRP_MJ_DEVICE_CONTROL);
    irp.Stack[irp.Cur].Parameters.DeviceIoControl.IoControlCode = IOCTL_USBPRINT_SOFT_RESET;
    irp.AssociatedIrp.SystemBuffer = out;
    (void)driver.MajorFunction[IRP_MJ_DEVICE_CONTROL](fdo, &irp);
    check(whCalls == w0 + 2 && softResets == 1, "SOFT_RESET made on the executor");

    for (busy = 0; busy <= 1; busy++) {
        whCallAnswer = busy ? RDCUCL_E_BUSY : RDCUCL_E_CANCELLED;
        InitIrp(&irp, IRP_MJ_DEVICE_CONTROL);
        irp.Stack[irp.Cur].Parameters.DeviceIoControl.IoControlCode = IOCTL_USBPRINT_GET_1284_ID;
        irp.Stack[irp.Cur].Parameters.DeviceIoControl.OutputBufferLength = 4;
        irp.AssociatedIrp.SystemBuffer = out;
        (void)driver.MajorFunction[IRP_MJ_DEVICE_CONTROL](fdo, &irp);
        check(irp.Completed == 1 && irp.IoStatus.Status == (busy ? STATUS_DEVICE_BUSY : STATUS_DEVICE_NOT_READY) &&
              irp.IoStatus.Information == 0 && devIds == 0,
              busy ? "a control on the turn owner answers busy, the engine not called" :
                     "a control the executor refuses answers not ready, the engine not called");
    }
    whCallAnswer = RDCUCL_OK;
    Removed();

    /* a bind the executor refuses: the start fails, no host left */
    Reset();
    whCallAnswer = RDCUCL_E_CANCELLED;
    check(Add() == STATUS_SUCCESS, "a device added");
    check(Pnp(IRP_MN_START_DEVICE) != STATUS_SUCCESS && binds == 0 && stops == 1 && deletes == 1,
          "a bind the executor refuses fails the start, the host stopped and freed");
    whCallAnswer = RDCUCL_OK;
    Removed();
}

/* ------------------------------------------------------------------ */
/* Races on real threads (tests/host/rdcuprrc.h)                      */
/* ------------------------------------------------------------------ */

enum { G_SELECTED, G_ENTER, G_ENTERED, G_REMOVED, G_IN_CANCEL, G_LEAVE_CANCEL };

static IRP raceX, raceY, raceP;
static KIRQL raceIrql;

static void RaceCancellerPaused(void *Arg)
{
    PDRIVER_CANCEL r;

    (void)Arg;
    r = CancelSelect(&raceX, raceIrql);
    RaceOpen(G_SELECTED);
    (void)RaceGate(G_ENTER);
    CancelEnter(&raceX, r, raceIrql);
    RaceOpen(G_ENTERED);
}

static void RaceRemover(void *Arg)
{
    (void)Arg;
    check(Pnp(IRP_MN_REMOVE_DEVICE) == STATUS_SUCCESS, "the removal succeeds");
    RaceOpen(G_REMOVED);
}

/* How many event waits the race has entered so far. */
static int RaceWaitsNow(void)
{
    int v;

    RaceLock(0);
    v = raceWaits;
    RaceUnlock(0);
    return v;
}

static void RaceSelectedRoutine(KIRQL callerIrql)
{
    int waits0;
    static UCHAR buf[8];
    RACE_THREAD tc, tm;
    RACE_JOB jc, jm;
    DEVICE_OBJECT *d;
    int i;

    /* The canceller (thread C) selects the routine and stops before calling
       it, the cancel lock held at its IRQL; meanwhile the engine ends the
       write and a removal (thread M) begins. The write is not completed and
       the device not deleted until C calls the routine; then C comes back at
       its own IRQL, a work item completes the write and the removal ends. */
    Started();
    d = fdo;
    prWriteMoved = 2;
    prWriteEnd = RDCUCL_OK;
    check(SendWrite(&raceX, buf) == STATUS_PENDING, "race: a write in flight");
    check(RaceBegin(), "race: the threads' mutexes made");
    holdsWaitEntered = 0;
    memset(releasedSinceWait, 0, sizeof(releasedSinceWait));
    pauseAtZero = 1;
    raceIrql = callerIrql;
    check(RaceSpawn(&tc, &jc, RaceCancellerPaused, NULL), "race: the canceller started");
    check(RaceGate(G_SELECTED), "race: the canceller selected the routine");
    PrEndWrite();
    check(Completions(&raceX) == 0, "race: the write's end waits for the selected routine");
    waits0 = RaceWaitsNow();
    check(RaceSpawn(&tm, &jm, RaceRemover, NULL), "race: the remover started");
    /* the remover has reached a wait (its removal waits for what is
       still owed), or has ended */
    for (i = 0; i < RACE_GIVE_UP_MS && !RaceIsOpen(G_REMOVED) && RaceWaitsNow() == waits0; i++) {
        RacePause();
    }
    check(!IsDeleted(d) && !RaceIsOpen(G_REMOVED),
          "race: the removal waits while the selected routine has not run");
    RaceOpen(G_ENTER);
    RaceWaitThread(tc);
    RaceWaitThread(tm);
    RaceEnd();
    pauseAtZero = 0;
    check(!RaceGaveUp, "race: every gate opened");
    check(raceX.Completed == 1 && raceX.IoStatus.Status == STATUS_SUCCESS &&
          raceX.IoStatus.Information == 2, "race: the write completed once, cancelled, with its bytes");
    check(d->Deleted && cancels == 0, "race: the device deleted after, no engine cancel for an ended write");
    FreeDevice(d);
    fdo = NULL;
}

static void RaceHoldCancel(void)
{
    RaceOpen(G_IN_CANCEL);
    (void)RaceGate(G_LEAVE_CANCEL);
}

static void RaceCanceller(void *Arg)
{
    (void)Arg;
    CancelIrpAt(&raceX, raceIrql);
}

static void RaceTwoSources(void)
{
    static UCHAR buf[8];
    RACE_THREAD tc;
    RACE_JOB jc;
    NTSTATUS y;
    int i;

    /* The work item (its own thread) is inside RdcuPrCancel for X; a sleep
       asks for the cancel again, X ends and the system wakes; no second
       RdcuPrCancel runs beside it, X waits for it, a replacement is refused
       until X is completed, and the one taken after is never cancelled. */
    Started();
    prWriteMoved = 1;
    prWriteEnd = RDCUCL_E_CANCELLED;
    check(SendWrite(&raceX, buf) == STATUS_PENDING, "race: a write X in flight");
    check(RaceBegin(), "race: the threads' mutexes made");
    prCancelHook = RaceHoldCancel;
    raceIrql = 0;
    check(RaceSpawn(&tc, &jc, RaceCanceller, NULL), "race: the canceller started");
    check(RaceGate(G_IN_CANCEL), "race: the work item is inside RdcuPrCancel");
    check(SendDevicePower(&raceP, PowerDeviceD3) == STATUS_PENDING, "race: the sleep waits for X");
    for (i = 0; i < 50; i++) {
        RacePause();
    }
    PrEndWrite();
    check(Completions(&raceX) == 0 && Completions(&raceP) == 0,
          "race: X ended inside the cancel waits for it, and the sleep for X");
    check(SendWrite(&raceY, buf) == STATUS_CANCELLED, "race: a replacement while asleep is refused");
    RaceOpen(G_LEAVE_CANCEL);
    for (i = 0; i < RACE_GIVE_UP_MS && Completions(&raceX) == 0; i++) {
        RacePause();
    }
    RaceWaitThread(tc);
    RaceDrainWork();
    prCancelHook = NULL;
    check(raceX.Completed == 1 && raceX.IoStatus.Status == STATUS_SUCCESS, "race: X completed once with its accepted byte count");
    check(raceP.Completed == 1, "race: the sleep went down once X had ended");
    SendPower(PowerDeviceD0);
    y = SendWrite(&raceY, buf);
    check(y == STATUS_PENDING && writes == 2, "race: the replacement taken once X is completed");
    for (i = 0; i < 50; i++) {
        RacePause();
    }
    RaceDrainWork();
    RaceEnd();
    check(!RaceGaveUp, "race: every gate opened");
    check(cancels == 1 && prCancelCount == 1 && prCancelledSeq[0] == 1 && prCancelInsideMax == 1,
          "race: one RdcuPrCancel, for X, none beside it, none for the replacement");
    prWriteEnd = RDCUCL_OK;
    prWriteMoved = 4;
    PrEndWrite();
    check(raceY.Completed == 1 && raceY.IoStatus.Status == STATUS_SUCCESS, "race: the replacement ends success");
    Removed();
}

static void RaceStress(void)
{
    static UCHAR buf[8];
    RACE_THREAD tc;
    RACE_JOB jc;
    int n;
    int once = 0;
    int stale = 0;
    int i;

    /* A cancel from another thread and the engine's end on this one, started
       together, many times, at both IRQLs: each write completed exactly
       once, cancelled or success, with its bytes, and no RdcuPrCancel ever
       finds a later write in flight. Not a fixed order: a supplement to the
       gated races above. */
    Started();
    prWriteMoved = 4;
    prWriteEnd = RDCUCL_OK;
    for (n = 0; n < 200; n++) {
        if (SendWrite(&raceX, buf) != STATUS_PENDING) {
            once++;
            continue;
        }
        check(RaceBegin(), "stress: the threads' mutexes made");
        raceIrql = (KIRQL)((n & 1) ? DISPATCH_LEVEL : 0);
        check(RaceSpawn(&tc, &jc, RaceCanceller, NULL), "stress: the canceller started");
        PrEndWrite();
        RaceWaitThread(tc);
        RaceEnd();
        if (raceX.Completed != 1 || raceX.IoStatus.Information != 4 ||
            (raceX.IoStatus.Status != STATUS_CANCELLED && raceX.IoStatus.Status != STATUS_SUCCESS)) {
            once++;
        }
        for (i = 0; i < prCancelCount; i++) {
            if (prCancelledSeq[i] != 0 && prCancelledSeq[i] != n + 1) {
                stale++;
            }
        }
        prCancelCount = 0;
    }
    check(once == 0, "stress: every write completed exactly once, cancelled or success, with its bytes");
    check(stale == 0, "stress: no RdcuPrCancel found a later write in flight");
    check(!RaceGaveUp, "stress: no wait gave up");
    Removed();
}

enum { G_IN_CONTROL = 6, G_LEAVE_CONTROL };

static void RaceHoldControl(void)
{
    RaceOpen(G_IN_CONTROL);
    (void)RaceGate(G_LEAVE_CONTROL);
}

static void RaceControlRemove(void)
{
    int waits0;
    static UCHAR out[4];
    RACE_THREAD tm;
    RACE_JOB jm;
    DEVICE_OBJECT *d;
    IRP c;
    int i;

    /* The control work item (its own thread) is inside RdcuPrPortStatus when
       a removal (thread M) begins: the removal waits for it, and the work
       item touches the device no more once the last hold is let go (each
       work item pauses after it sets an event, so a removal that may go on
       deletes the device first; a lock of the deleted device taken after is
       a failure) */
    Started();
    d = fdo;
    check(RaceBegin(), "race: the threads' mutexes made");
    holdsWaitEntered = 0;
    memset(releasedSinceWait, 0, sizeof(releasedSinceWait));
    pauseAtZero = 1;
    prPortHook = RaceHoldControl;
    prStatusByte = 0x18;
    InitIrp(&c, IRP_MJ_DEVICE_CONTROL);
    c.Stack[c.Cur].Parameters.DeviceIoControl.IoControlCode = IOCTL_USBPRINT_GET_LPT_STATUS;
    c.Stack[c.Cur].Parameters.DeviceIoControl.OutputBufferLength = 1;
    c.AssociatedIrp.SystemBuffer = out;
    check(driver.MajorFunction[IRP_MJ_DEVICE_CONTROL](fdo, &c) == STATUS_PENDING, "race: a control queued");
    check(RaceGate(G_IN_CONTROL), "race: the control work item is inside the engine");
    waits0 = RaceWaitsNow();
    check(RaceSpawn(&tm, &jm, RaceRemover, NULL), "race: the remover started");
    /* the remover has reached a wait (its removal waits for what is
       still owed), or has ended */
    for (i = 0; i < RACE_GIVE_UP_MS && !RaceIsOpen(G_REMOVED) && RaceWaitsNow() == waits0; i++) {
        RacePause();
    }
    check(!IsDeleted(d), "race: the removal waits for the control work item");
    RaceOpen(G_LEAVE_CONTROL);
    RaceWaitThread(tm);
    RaceEnd();
    prPortHook = NULL;
    pauseAtZero = 0;
    check(!RaceGaveUp, "race: every gate opened");
    check(c.Completed == 1 && c.IoStatus.Status == STATUS_SUCCESS && out[0] == 0x18,
          "race: the control completed once with the status byte");
    check(d->Deleted, "race: the device deleted once the work item is done");
    FreeDevice(d);
    fdo = NULL;
}

static void RaceRemoveHeldSleep(void)
{
    static UCHAR buf[8];
    RACE_THREAD tm;
    RACE_JOB jm;
    DEVICE_OBJECT *d;
    IRP w;
    IRP p;
    int i;
    int powerAt = -1, removeAt = -1;

    /* A sleep held behind a write, the cancel work item kept back, and a
       removal: the write ends at the detach, the work item passes the sleep
       down, and only then the removal goes down (thread M) */
    Started();
    d = fdo;
    prWriteMoved = 1;
    prWriteEnd = RDCUCL_E_CANCELLED;
    check(SendWrite(&w, buf) == STATUS_PENDING, "race: a write in flight");
    check(SendDevicePower(&p, PowerDeviceD3) == STATUS_PENDING, "race: a sleep held behind it");
    check(RaceBegin(), "race: the threads' mutexes made");
    holdsWaitEntered = 0;
    memset(releasedSinceWait, 0, sizeof(releasedSinceWait));
    belowSeqN = 0;
    workGate = 1;
    check(RaceSpawn(&tm, &jm, RaceRemover, NULL), "race: the remover started");
    for (i = 0; i < RACE_GIVE_UP_MS; i++) {
        int held;
        RaceLock(0);
        held = holdsWaitEntered;
        RaceUnlock(0);
        if (held || RaceIsOpen(G_REMOVED)) {
            break;
        }
        RacePause();
    }
    RaceOpen(G_WORK);
    RaceWaitThread(tm);
    RaceEnd();
    workGate = 0;
    for (i = 0; i < belowSeqN; i++) {
        if (belowSeq[i][0] == IRP_MJ_POWER && powerAt < 0) {
            powerAt = i;
        }
        if (belowSeq[i][0] == IRP_MJ_PNP && belowSeq[i][1] == IRP_MN_REMOVE_DEVICE && removeAt < 0) {
            removeAt = i;
        }
    }
    check(powerAt >= 0 && removeAt > powerAt, "race: the held sleep goes down before the removal");
    check(p.Completed == 1 && w.Completed == 1 && w.IoStatus.Status == STATUS_SUCCESS,
          "race: the sleep and the write each completed once");
    check(d->Deleted, "race: the device deleted");
    FreeDevice(d);
    fdo = NULL;
}

static void TestRaces(void)
{
    RaceSelectedRoutine(0);
    RaceSelectedRoutine(DISPATCH_LEVEL);
    RaceTwoSources();
    RaceStress();
    RaceControlRemove();
    RaceRemoveHeldSleep();
}

static void TestControlBeforeStart(void)
{
    static UCHAR out[4];

    /* a host whose bind failed is not published: a control answers not
       ready, and nothing of it is leaked (the removal that follows ends) */
    Reset();
    prBindAnswer = RDCUCL_E_PARAM;
    check(Add() == STATUS_SUCCESS, "a device added");
    check(Pnp(IRP_MN_START_DEVICE) == STATUS_UNSUCCESSFUL, "the start fails at the bind");
    InitIrp(&irp, IRP_MJ_DEVICE_CONTROL);
    irp.Stack[irp.Cur].Parameters.DeviceIoControl.IoControlCode = IOCTL_USBPRINT_GET_LPT_STATUS;
    irp.Stack[irp.Cur].Parameters.DeviceIoControl.OutputBufferLength = 1;
    irp.AssociatedIrp.SystemBuffer = out;
    check(driver.MajorFunction[IRP_MJ_DEVICE_CONTROL](fdo, &irp) == STATUS_PENDING &&
          irp.Completed == 1 && irp.IoStatus.Status == STATUS_DEVICE_NOT_READY,
          "a control before a successful start answers not ready");
    Removed();
}

static void TestControl(void)
{
    static UCHAR out[256];
    static UP_TIMEOUTS to;
    ULONG code;
    int w0;

    Started();
    prStatusByte = 0x18;
    prStatusValid = TRUE;
    prInfo.Vendor = 0x1234;
    prInfo.Product = 0x5678;
    prInfo.Interface = 0;
    prInfo.Alternate = 1;
    prInfo.Protocol = RDCUPR_PROTO_BIDI;
    prInfo.Flags = RDCUPR_F_BIDI | RDCUPR_F_STATUS_VALID;
    prInfo.OutSize = 16384;
    prInfo.InSize = 16384;
    strcpy(prInfo.Description, "USB printer");
    w0 = workItems;

    /* GET_LPT_STATUS runs on the control work item and answers it */
    code = IOCTL_USBPRINT_GET_LPT_STATUS;
    InitIrp(&irp, IRP_MJ_DEVICE_CONTROL);
    irp.Stack[irp.Cur].Parameters.DeviceIoControl.IoControlCode = code;
    irp.Stack[irp.Cur].Parameters.DeviceIoControl.OutputBufferLength = 1;
    irp.AssociatedIrp.SystemBuffer = out;
    check(driver.MajorFunction[IRP_MJ_DEVICE_CONTROL](fdo, &irp) == STATUS_PENDING &&
          irp.Completed == 1 && irp.IoStatus.Status == STATUS_SUCCESS &&
          irp.IoStatus.Information == 1 && out[0] == 0x18 && portStatus == 1 &&
          workItems > w0,
          "GET_LPT_STATUS reads the status byte on the control work item");

    /* GET_1284_ID */
    code = IOCTL_USBPRINT_GET_1284_ID;
    prDevIdGot = 5;
    InitIrp(&irp, IRP_MJ_DEVICE_CONTROL);
    irp.Stack[irp.Cur].Parameters.DeviceIoControl.IoControlCode = code;
    irp.Stack[irp.Cur].Parameters.DeviceIoControl.OutputBufferLength = 256;
    irp.AssociatedIrp.SystemBuffer = out;
    check(driver.MajorFunction[IRP_MJ_DEVICE_CONTROL](fdo, &irp) == STATUS_PENDING &&
          irp.Completed == 1 && irp.IoStatus.Status == STATUS_SUCCESS &&
          irp.IoStatus.Information == 5 && devIds == 1, "GET_1284_ID answers the id");

    /* SOFT_RESET */
    code = IOCTL_USBPRINT_SOFT_RESET;
    InitIrp(&irp, IRP_MJ_DEVICE_CONTROL);
    irp.Stack[irp.Cur].Parameters.DeviceIoControl.IoControlCode = code;
    irp.AssociatedIrp.SystemBuffer = out;
    check(driver.MajorFunction[IRP_MJ_DEVICE_CONTROL](fdo, &irp) == STATUS_PENDING &&
          irp.Completed == 1 && irp.IoStatus.Status == STATUS_SUCCESS &&
          softResets == 1, "SOFT_RESET reaches the engine");

    /* the vendor requests are not supported */
    code = IOCTL_USBPRINT_VENDOR_GET_COMMAND;
    InitIrp(&irp, IRP_MJ_DEVICE_CONTROL);
    irp.Stack[irp.Cur].Parameters.DeviceIoControl.IoControlCode = code;
    irp.AssociatedIrp.SystemBuffer = out;
    check(driver.MajorFunction[IRP_MJ_DEVICE_CONTROL](fdo, &irp) == STATUS_NOT_SUPPORTED,
          "a vendor request is not supported");

    /* SET_TIMEOUTS */
    code = IOCTL_USBPRN_SET_TIMEOUTS;
    to.WriteMs = 5000;
    to.ReadMs = 2000;
    InitIrp(&irp, IRP_MJ_DEVICE_CONTROL);
    irp.Stack[irp.Cur].Parameters.DeviceIoControl.IoControlCode = code;
    irp.Stack[irp.Cur].Parameters.DeviceIoControl.InputBufferLength = sizeof(to);
    irp.AssociatedIrp.SystemBuffer = &to;
    check(driver.MajorFunction[IRP_MJ_DEVICE_CONTROL](fdo, &irp) == STATUS_SUCCESS &&
          setTimeouts == 2 && prWriteMs == 5000 && prReadMs == 2000,
          "SET_TIMEOUTS reaches the engine and is kept");

    /* GET_INFO */
    code = IOCTL_USBPRN_GET_INFO;
    InitIrp(&irp, IRP_MJ_DEVICE_CONTROL);
    irp.Stack[irp.Cur].Parameters.DeviceIoControl.IoControlCode = code;
    irp.Stack[irp.Cur].Parameters.DeviceIoControl.OutputBufferLength = sizeof(UP_INFO);
    irp.AssociatedIrp.SystemBuffer = out;
    check(driver.MajorFunction[IRP_MJ_DEVICE_CONTROL](fdo, &irp) == STATUS_SUCCESS &&
          irp.IoStatus.Information == sizeof(UP_INFO), "GET_INFO answers the form");
    check(((UP_INFO *)out)->Version == 1 && ((UP_INFO *)out)->Vid == 0x1234 &&
          ((UP_INFO *)out)->Pid == 0x5678 && ((UP_INFO *)out)->PortNumber == 1 &&
          ((UP_INFO *)out)->WriteMs == 5000 && ((UP_INFO *)out)->ReadMs == 2000,
          "GET_INFO's fields");

    /* an unknown control */
    InitIrp(&irp, IRP_MJ_DEVICE_CONTROL);
    irp.Stack[irp.Cur].Parameters.DeviceIoControl.IoControlCode = 0xDEAD;
    irp.AssociatedIrp.SystemBuffer = out;
    check(driver.MajorFunction[IRP_MJ_DEVICE_CONTROL](fdo, &irp) == STATUS_INVALID_DEVICE_REQUEST,
          "an unknown control is refused");

    Removed();
}

static void TestGatewayData(void)
{
    UCHAR data[16];
    IRP second;
    ULONG codes[2];
    int i;
    codes[0] = IOCTL_USBPRN_WRITE_DATA;
    codes[1] = IOCTL_USBPRN_READ_DATA;
    check(((codes[0] >> 14) & 3) == 2 && ((codes[1] >> 14) & 3) == 1,
          "gateway data controls require direction access");
    Started();
    for (i = 0; i < 2; i++) {
        InitIrp(&irp, IRP_MJ_DEVICE_CONTROL);
        irp.Stack[irp.Cur].Parameters.DeviceIoControl.IoControlCode = codes[i];
        irp.Stack[irp.Cur].Parameters.DeviceIoControl.InputBufferLength = 8;
        irp.Stack[irp.Cur].Parameters.DeviceIoControl.OutputBufferLength = 8;
        irp.AssociatedIrp.SystemBuffer = data;
        prWriteMoved = prReadMoved = 3;
        check(driver.MajorFunction[IRP_MJ_DEVICE_CONTROL](fdo, &irp) == STATUS_PENDING,
              "gateway data begins on the engine");
        InitIrp(&second, IRP_MJ_DEVICE_CONTROL);
        second.Stack[second.Cur] = irp.Stack[irp.Cur];
        second.AssociatedIrp.SystemBuffer = data;
        check(driver.MajorFunction[IRP_MJ_DEVICE_CONTROL](fdo, &second) == STATUS_DEVICE_BUSY,
              "gateway overlap in one direction refused");
        if (i == 0) { CancelIrp(&irp); PrEndWrite(); } else PrEndRead();
        check(irp.Completed == 1 && irp.IoStatus.Status == STATUS_SUCCESS &&
              irp.IoStatus.Information == 3,
              "gateway data returns count, including progress before deadline cancel");
    }
    InitIrp(&irp, IRP_MJ_DEVICE_CONTROL);
    irp.Stack[irp.Cur].Parameters.DeviceIoControl.IoControlCode = codes[0];
    irp.Stack[irp.Cur].Parameters.DeviceIoControl.InputBufferLength = 8;
    irp.Stack[irp.Cur].Parameters.DeviceIoControl.OutputBufferLength = 7;
    check(driver.MajorFunction[IRP_MJ_DEVICE_CONTROL](fdo, &irp) == STATUS_INVALID_PARAMETER,
          "buffered write requires capacity for the reported bytes");
    /* a completed request has no current stack location to write to */
    InitIrp(&irp, IRP_MJ_DEVICE_CONTROL);
    irp.Stack[irp.Cur].Parameters.DeviceIoControl.OutputBufferLength = RDCUPR_DATA_MAX + 1;
    irp.Stack[irp.Cur].Parameters.DeviceIoControl.IoControlCode = codes[1];
    check(driver.MajorFunction[IRP_MJ_DEVICE_CONTROL](fdo, &irp) == STATUS_INVALID_PARAMETER,
          "oversize data control refused before submission");
    InitIrp(&irp, IRP_MJ_DEVICE_CONTROL);
    irp.Stack[irp.Cur].Parameters.DeviceIoControl.IoControlCode = codes[0];
    check(driver.MajorFunction[IRP_MJ_DEVICE_CONTROL](fdo, &irp) == STATUS_SUCCESS &&
          irp.IoStatus.Information == 0, "empty gateway write sends nothing");
    Removed();
}

static void TestNtPorts(void)
{
    UCHAR data[8];
    IRP w;
    UP_TIMEOUTS limits;
    platformNt = 1;
    Reset();
    failEnumRoot = failDevKey = 1;
    check(Add() == STATUS_SUCCESS && Pnp(IRP_MN_START_DEVICE) == STATUS_SUCCESS,
          "NT starts without the 9x Enum tree or a writable hardware key");
    check(strcmp(linkName, "\\DosDevices\\USBPRN1") == 0 && writtenPort == 0,
          "NT publishes the first live port without a persistent PortName");
    check(setTimeouts == 1 && prWriteMs == 20000 && prReadMs == RDCUPR_READ_MS,
          "NT default inactivity limits reach the core on bind");
    prWriteMoved = 0;
    prWriteEnd = RDCUCL_E_TIMEOUT;
    check(SendWrite(&w, data) == STATUS_PENDING, "NT timeout write begins");
    PrEndWrite();
    check(w.IoStatus.Status == STATUS_IO_TIMEOUT && w.IoStatus.Information == 0,
          "NT zero-progress timeout is an error for the local monitor");
    prWriteMoved = 2;
    check(SendWrite(&w, data) == STATUS_PENDING, "NT partial timeout write begins");
    PrEndWrite();
    check(w.IoStatus.Status == STATUS_SUCCESS && w.IoStatus.Information == 2,
          "NT partial timeout preserves accepted bytes");
    prWriteMoved = 0;
    prWriteEnd = RDCUCL_E_STALL;
    check(SendWrite(&w, data) == STATUS_PENDING, "NT failed write begins");
    PrEndWrite();
    check(w.IoStatus.Status == STATUS_DEVICE_DATA_ERROR && w.IoStatus.Information == 0,
          "NT zero-progress transport failure is an error");
    limits.WriteMs = 3210;
    limits.ReadMs = 654;
    InitIrp(&irp, IRP_MJ_DEVICE_CONTROL);
    irp.Stack[irp.Cur].Parameters.DeviceIoControl.IoControlCode = IOCTL_USBPRN_SET_TIMEOUTS;
    irp.Stack[irp.Cur].Parameters.DeviceIoControl.InputBufferLength = sizeof(limits);
    irp.AssociatedIrp.SystemBuffer = &limits;
    check(driver.MajorFunction[IRP_MJ_DEVICE_CONTROL](fdo, &irp) == STATUS_SUCCESS,
          "a caller may change NT inactivity limits");
    check(Pnp(IRP_MN_STOP_DEVICE) == STATUS_SUCCESS && Pnp(IRP_MN_START_DEVICE) == STATUS_SUCCESS,
          "the NT printer stops and starts again");
    check(setTimeouts == 3 && prWriteMs == 3210 && prReadMs == 654,
          "a rebind restores stored limits before publishing the host");
    Removed();
    Reset();
    linkAnswerOk = 0;
    check(Add() == STATUS_SUCCESS && Pnp(IRP_MN_START_DEVICE) != STATUS_SUCCESS,
          "an NT named-link collision fails the start");
    check(linksDropped == 0, "an NT named-link collision leaves the other link alone");
    Removed();
    check(linksDropped == 0, "removal after an NT link collision deletes no other link");
    Started();
    check(strcmp(linkName, "\\DosDevices\\USBPRN1") == 0,
          "failed NT start releases its live port reservation");
    Removed();
    platformNt = 0;
}

static void TestCreateClose(void)
{
    FILE_OBJECT fo;
    ACCESS_STATE as;
    DEVICE_OBJECT *d;

    Started();
    memset(&fo, 0, sizeof(fo));
    memset(&as, 0, sizeof(as));

    /* an open that does not write, then one that does */
    as.DesiredAccess = 0;
    InitIrp(&irp, IRP_MJ_CREATE);
    irp.Stack[irp.Cur].Parameters.Create.SecurityContext = &as;
    irp.Stack[irp.Cur].FileObject = &fo;
    check(driver.MajorFunction[IRP_MJ_CREATE](fdo, &irp) == STATUS_SUCCESS, "a first open");
    as.DesiredAccess = FILE_WRITE_DATA;
    InitIrp(&irp, IRP_MJ_CREATE);
    irp.Stack[irp.Cur].Parameters.Create.SecurityContext = &as;
    irp.Stack[irp.Cur].FileObject = &fo;
    check(driver.MajorFunction[IRP_MJ_CREATE](fdo, &irp) == STATUS_SUCCESS, "a writer open");

    /* a second writer is refused */
    InitIrp(&irp, IRP_MJ_CREATE);
    irp.Stack[irp.Cur].Parameters.Create.SecurityContext = &as;
    irp.Stack[irp.Cur].FileObject = &fo;
    check(driver.MajorFunction[IRP_MJ_CREATE](fdo, &irp) == STATUS_SHARING_VIOLATION,
          "a second writer is refused");

    /* the writer's close, then the other's: the device stays */
    InitIrp(&irp, IRP_MJ_CLOSE);
    irp.Stack[irp.Cur].FileObject = &fo;
    fo.FsContext2 = (PVOID)1;
    check(driver.MajorFunction[IRP_MJ_CLOSE](fdo, &irp) == STATUS_SUCCESS, "the writer closes");
    InitIrp(&irp, IRP_MJ_CLOSE);
    irp.Stack[irp.Cur].FileObject = &fo;
    fo.FsContext2 = (PVOID)0;
    check(driver.MajorFunction[IRP_MJ_CLOSE](fdo, &irp) == STATUS_SUCCESS, "the other closes");

    /* a removal with a handle still open deletes at its last close */
    as.DesiredAccess = 0;
    InitIrp(&irp, IRP_MJ_CREATE);
    irp.Stack[irp.Cur].Parameters.Create.SecurityContext = &as;
    irp.Stack[irp.Cur].FileObject = &fo;
    check(driver.MajorFunction[IRP_MJ_CREATE](fdo, &irp) == STATUS_SUCCESS, "an open kept");
    d = fdo;
    check(Pnp(IRP_MN_REMOVE_DEVICE) == STATUS_SUCCESS && !d->Deleted,
          "a removal with a handle open defers the deletion");
    InitIrp(&irp, IRP_MJ_CLOSE);
    irp.Stack[irp.Cur].FileObject = &fo;
    fo.FsContext2 = (PVOID)0;
    check(driver.MajorFunction[IRP_MJ_CLOSE](fdo, &irp) == STATUS_SUCCESS && d->Deleted,
          "the last close deletes the device");
    FreeDevice(d);
    fdo = NULL;
}

static void TestEarlyStartWait(void)
{
    NTSTATUS s;

    Reset();
    check(Add() == STATUS_SUCCESS, "early start wait: a device added");
    belowPending = 1;
    earlyEventWait = 1;
    s = Pnp(IRP_MN_START_DEVICE);
    check(s == STATUS_SUCCESS && !earlyEventWait && laterAnswers == 1 && heldIrp == NULL,
          "early start wait: the printer waits for the lower completion");
    /* The altered copy can leave a completion pointing at a dead stack event. */
    heldIrp = NULL;
    belowPending = 0;
    earlyEventWait = 0;
    Removed();
}

static void TestEarlyRundownWaits(void)
{
    NTSTATUS status;

    Reset();
    captureNoHolds = 1;
    check(Add() == STATUS_SUCCESS && noHolds != NULL && assignLock != NULL,
          "early printer waits: the device and both events are set up");
    targetReturned = 0;
    earlyTarget = assignLock;
    status = Pnp(IRP_MN_START_DEVICE);
    check(status == STATUS_SUCCESS && targetReturned && earlyTarget == NULL && writtenPort == 1,
          "early printer assignment wait: acquire the gate before assigning a port");

    targetReturned = 0;
    earlyTarget = noHolds;
    status = Pnp(IRP_MN_REMOVE_DEVICE);
    check(status == STATUS_SUCCESS && targetReturned && earlyTarget == NULL && fdo->Deleted,
          "early printer removal wait: wait for the last hold before removing the device");
    earlyTarget = noHolds = NULL;
    FreeDevice(fdo);
    fdo = NULL;
}

static void TestStopAndRemove(void)
{
    Started();
    check(Pnp(IRP_MN_STOP_DEVICE) == STATUS_SUCCESS, "a stop succeeds");
    check(Sees("stop") && !Sees("delete"), "the stop detaches without deleting");
    check(linksDropped == 1, "the link dropped at the stop");
    check(Pnp(IRP_MN_START_DEVICE) == STATUS_SUCCESS, "the device starts again");
    check(writtenPort == 1 && linksMade == 2, "the port reused after the stop");
    Removed();
}

static void TestDetachEndsIo(void)
{
    static UCHAR buf[8];
    IRP wirp;
    DEVICE_OBJECT *d;

    Started();
    /* The write's IRP is its own: the removal below is sent through the
       test's one shared IRP, whose InitIrp would wipe a write still in
       flight. */
    memset(&wirp, 0, sizeof(wirp));
    wirp.Cur = PRNWDM_STACK - 1;
    wirp.Stack[wirp.Cur].MajorFunction = IRP_MJ_WRITE;
    wirp.Stack[wirp.Cur].Parameters.Write.Length = 4;
    wirp.AssociatedIrp.SystemBuffer = buf;
    prWriteMoved = 1;
    check(driver.MajorFunction[IRP_MJ_WRITE](fdo, &wirp) == STATUS_PENDING, "a write in flight");
    d = fdo;
    check(Pnp(IRP_MN_REMOVE_DEVICE) == STATUS_SUCCESS, "a removal with a write in flight");
    check(wirp.IoStatus.Status == STATUS_SUCCESS && wirp.IoStatus.Information == 1,
          "the write preserves accepted bytes at the removal");
    check(Count(logText, "printer gone") == 1, "Gone told once");
    FreeDevice(d);
    fdo = NULL;
}

static void TestPower(void)
{
    Started();
    InitIrp(&irp, IRP_MJ_POWER);
    irp.Stack[irp.Cur].MinorFunction = IRP_MN_SET_POWER;
    irp.Stack[irp.Cur].Parameters.Power.Type = DevicePowerState;
    irp.Stack[irp.Cur].Parameters.Power.State.DeviceState = PowerDeviceD3;
    check(driver.MajorFunction[IRP_MJ_POWER](fdo, &irp) == STATUS_SUCCESS && powerStarts >= 1 &&
          powerCalls >= 1, "a sleep power request passes down");
    Removed();
}

#include "rdcunopt.h"
RDCU_TEST_MAIN_VOID(rdcuprwtBody)
{
    /* a broken copy may fault: what it printed before is kept */
    setvbuf(stdout, NULL, _IONBF, 0);
    TestDriverEntry();
    TestAddDevice();
    TestStart();
    TestStartFailures();
    TestEarlyStartWait();
    TestEarlyRundownWaits();
    TestWrite();
    TestWriteRefused();
    TestWriteZeroEnds();
    TestRead();
    TestCancelBeforeSubmit();
    TestCancelReplacement();
    TestCancelApplyPin();
    TestCancelIrql();
    TestCancelSelectedThenEnd();
    TestCancelSelectedAtStart();
    TestCancelDuringStart();
    TestTwoCancelSources();
    TestSleepAndPower();
    TestPowerOrder();
    TestExecutor();
    TestRaces();
    TestControlBeforeStart();
    TestControl();
    TestGatewayData();
    TestNtPorts();
    TestCreateClose();
    TestStopAndRemove();
    TestDetachEndsIo();
    TestPower();

    check(heldLocks == 0 && cancelSpin == 0 && allocated == 0 && keysOpen == 0,
          "no lock, cancel lock, memory or key left");
    check(irqlAt[0] == 0, "the test's thread back at PASSIVE_LEVEL");
    check(engineBadContext == 0,
          "every engine call made at PASSIVE_LEVEL with no lock of the front end held");
    if (failures != 0) {
        printf("rdcuprwt: %d checks, %d failures\n", checks, failures);
        return 1;
    }
    printf("rdcuprwt: %d checks, 0 failures\n", checks);
    return 0;
}
