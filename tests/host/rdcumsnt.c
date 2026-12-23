/*
 * rdcumsnt.c - the host test of the storage upper side on Windows NT 3.1 to
 * 4.0, the virtual SCSI port (design record 0029, section 11; question
 * 665): src/basic/storage/rdcumsnp.c and the slot layer built for it
 * (rdcumsns.c, which includes rdcumssl.c unchanged), with the SRB part
 * (rdcumsfs.c) and src/common/rdcuclut.c, over a small kernel of the
 * test's own (tests/host/msntk), with a unit core and a WDM host of the
 * test's in place of rdcumsco.c and rdcuclwh.c.
 *
 * The slot executor's thread is driven a turn at a time. RdcuMsNtTurn is
 * called by the test, and by the kernel's wait where a device control
 * waits for it. An instance's executor is the test running the side's
 * class table's entries with that host named as the executor (onExec);
 * a wait for a call carried to an instance runs that instance's Work when
 * the side has woken it. The unit core's calls check that they are made
 * on their instance's executor and, but for the four a notice may make,
 * outside its entries.
 *
 * Read here: the side's beginning and its failures; the class table; the
 * port device's requests; the SRB functions and their refusals; SRBs to
 * empty slots and to units, through the slot layer and the SRB part, with
 * their data, sense and statuses; the inquiry data from a snapshot, the
 * slots frozen; the capabilities, the address, a rescan; the pass-through
 * and its ranges; units arriving, their partitions counted and their
 * media work made on their executors; a media change marking the class
 * drivers' mounted volumes; the detach; a notice outside an entry; a unit
 * no instance has; no memory left; the reader's separate wrapper, its
 * Attach, Detach and Work under the slot layer gate, its other entries
 * preserved and an unknown table returned unchanged (record 0022,
 * section 15; question 1230). Not read: two threads at once (the
 * side's thread itself), the real unit core and WDM host (their own suites), NT's
 * class drivers. The UAS case carries a command through rdcuasmu.c with
 * the slot gate held, models recovery on a separate engine executor and
 * engine Detach completing it, then reads refusal of a later command and
 * the unit leaving notice before the unit host is released.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ntddk.h>
#include <srb.h>
#include <ntddscsi.h>
#include <ntdddisk.h>
#include <ctype.h>
#include "rdcumsnp.h"
#include "rdcumsnl.h"
#include "rdcumssc.h"
#include "rdcumswd.h"
#include "rdcuclsv.h"
#include "rdcuasmu.h"
#include "rdcuclut.h"

static int checks;
static int failures;

static void check(int ok, const char *what)
{
    checks++;
    if (!ok) {
        failures++;
        printf("FAIL: %s\n", what);
    }
}

static char logText[16384];

BOOLEAN RdcuClLogLine(const char *text)
{
    if (strlen(logText) + strlen(text) + 2 < sizeof(logText)) {
        strcat(logText, text);
        strcat(logText, "\n");
    }
    return TRUE;
}

/* ------------------------------------------------------------------ */
/* The WDM host's part and the executors                              */
/* ------------------------------------------------------------------ */

struct RdcuClHost {
    int Woken;
    const RDCUCL_CLASS *Base;
    RDCUCL_INST *Inst;
    int UnitsToArrive;
    RDCUCL_STATUS AttachAnswer;
};

static RDCUCL_HOST hostA, hostB, hostC;
static DEVICE_OBJECT functionA, functionB, functionC, storageHost;
static FILE_OBJECT storageHostFile;
static IRP storageHostIrp;
static IO_STATUS_BLOCK *storageHostStatus;
static PVOID storageHostOutput;
static int storageService, storageQueries, storagePublishes, storageWithdrawals;
static PDEVICE_OBJECT storageOwners[8];
#define TEST_STORAGE_IOCTL 0x00222438UL

typedef NTSTATUS (NTAPI *STORAGE_UPDATE)(PDEVICE_OBJECT, PDEVICE_OBJECT, UCHAR, UCHAR, UCHAR, BOOLEAN);

PVOID RdcuMsWdFdo(PVOID Fe)
{
    check(Fe == &hostA || Fe == &hostB || Fe == &hostC, "publish for the bound function");
    return Fe == &hostA ? &functionA : Fe == &hostB ? &functionB : &functionC;
}
static int rawDiskRescans;

void RdcuMsWdRescan(PVOID Fe)
{
    check(Fe != NULL, "invalidate the parent of the raw disk");
    rawDiskRescans++;
}

static RDCUCL_HOST *onExec;         /* the executor the test runs as; NULL: the side's or a caller's thread */
static int inCore;                  /* inside an entry of the unit core */
static int inNotice;                /* inside a notice the unit core makes */
#define TEST_START_MS 1000UL
static ULONG clockMs = TEST_START_MS;
static int inTurn;
static int carried;                 /* calls made on an executor the test ran from a wait */

void RdcuClWakeWork(RDCUCL_HOST *host)
{
    host->Woken = 1;
}

ULONG RdcuClClockMs(void)
{
    return clockMs;
}

static const RDCUCL_CLASS *NtCls(void)
{
    return RdcuMsNtSide.Class(&RdcuMsClass);
}

static void Turn(void);
static ULONG lastWorkAnswer;        /* what the last work entry RunOthers ran answered */

/* What another thread would do while this one waits: a woken instance's
   Work on its executor, else a turn of the side's thread. 0: nothing. */
static int RunOthers(void)
{
    RDCUCL_HOST *hs[3];
    RDCUCL_HOST *was = onExec;
    ULONG nb = 0;
    int i;

    hs[0] = &hostA;
    hs[1] = &hostB;
    hs[2] = &hostC;
    for (i = 0; i < 3; i++) {
        if (hs[i]->Woken && hs[i]->Inst != NULL) {
            hs[i]->Woken = 0;
            onExec = hs[i];
            carried++;
            lastWorkAnswer = RdcuMsNtSide.Class(hs[i]->Base != NULL ? hs[i]->Base : &RdcuMsClass)->Work(hs[i]->Inst, &nb);
            onExec = was;
            return 1;
        }
    }
    if (!inTurn) {
        inTurn = 1;
        onExec = NULL;
        RdcuMsNtTurn();
        onExec = was;
        inTurn = 0;
        return 1;
    }
    return 0;
}

/* ------------------------------------------------------------------ */
/* The small kernel                                                   */
/* ------------------------------------------------------------------ */

static long pool;                   /* pool blocks not freed */
static ULONG lastAllocationSize;
static long devices;                /* devices not deleted */
static int heldLocks;
static int failAlloc;               /* the n-th allocation from now fails (1: the next) */
static int failCreate;
static int failThread;
static int takenPorts;              /* \Device\ScsiPort0 to n - 1 are taken */
static KIRQL irqlNow;
static PDEVICE_OBJECT madeDev;
static WCHAR linkName[64];
static WCHAR linkTarget[64];
static int linksMade;
static int linksDeleted;
static PKSTART_ROUTINE threadRoutine, scanRoutine;
static PVOID scanContext;
static void CheckScanContext(void);
static int dosOccupied[26], dosOwned[26], dosCreated, dosCreateFails, dosDeleteFails;
static PDEVICE_OBJECT letterDevices[26];
static FILE_OBJECT letterFiles[26], partitionFiles[64][4];
static DEVICE_OBJECT partitions[64][4];
static DEVICE_OBJECT letterFilter;
typedef struct TestDosLink {
    unsigned Letter;
    int Handles;
    int References;
} TEST_DOS_LINK;
static TEST_DOS_LINK ownedLinks[26], foreignLinks[26];
static int letterPins, partitionOpens, dosDeletes, dosTargetOpens;
static int dosReplacedOnDelete, dosReferenceFails, dosRoutinesMissing;
static unsigned dosLookups;
static NTSTATUS dosTargetStatus[26];
static NTSTATUS dosLookupStatus[26];
static PFILE_OBJECT lastPartitionFile;
static void (*duringDosDelete)(void);
static void (*duringSideStart)(void);
static int inScanThread, scanExits, failScanThread;
static int closes;
static PDEVICE_OBJECT rawDisks, checkGoneDisk;
static void CheckUnlinkedDisk(PDEVICE_OBJECT Disk);
static int expectEjectThread, inEjectThread, ejectThreadStarts, failEjectThread;
static PKEVENT slotGate, ejectReady, volumeDone;
static void (*beforeEjectSlotTurn)(void);
static PIO_STATUS_BLOCK volumeIos;
static IRP volumeIrp;
static DEVICE_OBJECT volumeStack;
static int ejectDelay, ejectRemoves, volumeOpens, volumeCloses, volumeWaits;
static ULONG ejectWrites;
static int ejectFlushes, ejectRawPartition;
static NTSTATUS ejectLayoutStatus, ejectOpenStatus, ejectAddressStatus;
static int ejectAddressBuildFails;
static int volumesExpected;
#define TEST_LOCK_VOLUME     0x00090018UL
#define TEST_UNLOCK_VOLUME   0x0009001CUL
#define TEST_DISMOUNT_VOLUME 0x00090020UL

typedef struct TestVolume {
    const char *Name;
    FILE_OBJECT File;
    int Opened, Locked, Dismounts, Flushes, Locks, Refuse, DismountRefused;
    NTSTATUS WriteOpenStatus, ReadOpenStatus;
    int ReadAttempts, Unlocks;
} TEST_VOLUME;

static TEST_VOLUME volumes[2];

enum { LayoutNormal, LayoutShortReply, LayoutLongReply, LayoutNumberZero, LayoutUnnumbered,
       LayoutUnsupported, LayoutEmpty, LayoutWhole, LayoutWholeFat, LayoutWholeHuge,
       LayoutWholeOffset, LayoutWholeHidden, LayoutWholeBoot, LayoutWholeZeroLength,
       LayoutWholeNegativeLength, LayoutWholeMultiple, LayoutWholeFat12, LayoutNumberedFat12,
       LayoutAfterPlaceholder, LayoutFromFirstScan };
static int layoutReply;

static void CheckEjectContext(void)
{
    check(inEjectThread && onExec == NULL && !inTurn && !inScanThread &&
          irqlNow == PASSIVE_LEVEL && heldLocks == 0 && slotGate->Signalled,
          "volume work runs on its own passive system thread outside the slot gate");
}

void KeInitializeSpinLock(KSPIN_LOCK *l)
{
    l->Held = 0;
}

void KeAcquireSpinLock(KSPIN_LOCK *l, KIRQL *irql)
{
    check(irqlNow <= DISPATCH_LEVEL, "a spin lock taken above dispatch level");
    check(!l->Held, "a spin lock taken twice");
    l->Held = 1;
    heldLocks++;
    *irql = irqlNow;
    irqlNow = DISPATCH_LEVEL;
}

void KeReleaseSpinLock(KSPIN_LOCK *l, KIRQL irql)
{
    check(irqlNow == DISPATCH_LEVEL, "a spin lock released outside dispatch level");
    check(l->Held, "a spin lock released that is not held");
    l->Held = 0;
    heldLocks--;
    irqlNow = irql;
}

static PKEVENT diskDone;
static PIO_STATUS_BLOCK diskIos;
static NTSTATUS diskStatus;
static int diskPending, diskWaits;
static void CompleteDisk(void);
static void (*duringDiskWait)(void);

void KeInitializeEvent(PKEVENT e, int type, BOOLEAN state)
{
    e->Type = type;
    e->Signalled = state;
    if (type == SynchronizationEvent && state) {
        slotGate = e;
    }
}

LONG KeSetEvent(PKEVENT e, LONG inc, BOOLEAN wait)
{
    LONG was = e->Signalled;

    (void)inc;
    (void)wait;
    e->Signalled = 1;
    return was;
}

NTSTATUS KeWaitForSingleObject(PVOID o, int reason, int mode, BOOLEAN alertable, PLARGE_INTEGER timeout)
{
    PKEVENT e = (PKEVENT)o;
    int rounds = 0;

    (void)reason;
    (void)mode;
    (void)alertable;
    (void)timeout;
    check(irqlNow == PASSIVE_LEVEL, "a blocking wait above passive level");
    check(heldLocks == 0, "a wait with a spin lock held");
    if (e == volumeDone) {
        CheckEjectContext();
        volumeWaits++;
        volumeDone = NULL;
        (void)KeSetEvent(e, IO_NO_INCREMENT, FALSE);
    }
    if (!e->Signalled && ejectReady != NULL && ejectReady->Signalled && !inEjectThread) {
        check(ejectThreadStarts != 0, "volume work was handed to a system thread");
        ejectReady->Signalled = 0;
        inEjectThread = 1;
        RdcuMsNtEjectTurn();
        inEjectThread = 0;
    }
    if (e == diskDone && diskPending) {
        diskWaits++;
        if (duringDiskWait != NULL) {
            duringDiskWait();
        }
        CompleteDisk();
    }
    if (!e->Signalled && inEjectThread && beforeEjectSlotTurn != NULL) {
        beforeEjectSlotTurn();
    }
    while (!e->Signalled && rounds < 50 && RunOthers()) {
        rounds++;
    }
    check(e->Signalled, "a wait that nothing ends");
    if (e->Type == SynchronizationEvent) {
        e->Signalled = 0;
    }
    return STATUS_SUCCESS;
}

static int multiWaits;

NTSTATUS KeWaitForMultipleObjects(ULONG count, PVOID objs[], int type, int reason, int mode, BOOLEAN alertable,
                                  PLARGE_INTEGER timeout, PVOID blocks)
{
    ULONG i;

    (void)reason;
    (void)mode;
    (void)alertable;
    (void)timeout;
    (void)blocks;
    multiWaits++;
    check(irqlNow == PASSIVE_LEVEL, "a blocking wait above passive level");
    check(heldLocks == 0, "a wait with a spin lock held");
    check(type == WaitAny && count == 2, "the detach waits for either of two objects");
    for (i = 0; i < count; i++) {
        PKEVENT e = (PKEVENT)objs[i];
        if (e->Signalled) {
            if (e->Type == SynchronizationEvent) {
                e->Signalled = 0;
            }
            return (NTSTATUS)(STATUS_WAIT_0 + i);
        }
    }
    check(0, "a wait for either of two objects that nothing ends");
    return STATUS_WAIT_0;
}

KIRQL KeGetCurrentIrql(void)
{
    return irqlNow;
}

PVOID ExAllocatePoolWithTag(int type, ULONG n, ULONG tag)
{
    PVOID p;

    (void)type;
    (void)tag;
    if (failAlloc > 0 && --failAlloc == 0) {
        return NULL;
    }
    lastAllocationSize = n;
    p = malloc(n);
    memset(p, 0xA5, n);
    pool++;
    return p;
}

void ExFreePool(PVOID p)
{
    free(p);
    pool--;
}

static int WEqual(const WCHAR *a, const char *b)
{
    while (*a != 0 && *b != 0 && *a == (WCHAR)*b) {
        a++;
        b++;
    }
    return *a == 0 && *b == 0;
}

static int WEqualStr(PUNICODE_STRING s, const char *b)
{
    USHORT i;

    for (i = 0; i < s->Length / sizeof(WCHAR); i++) {
        if (b[i] == 0 || s->Buffer[i] != (WCHAR)b[i]) {
            return 0;
        }
    }
    return b[i] == 0;
}

NTSTATUS IoCreateDevice(PDRIVER_OBJECT drv, ULONG extension, PUNICODE_STRING name, ULONG type,
                        ULONG characteristics, BOOLEAN exclusive, PDEVICE_OBJECT *out)
{
    PDEVICE_OBJECT d;
    char taken[32];
    int i;
    USHORT k;

    (void)characteristics;
    (void)exclusive;
    for (i = 0; i < takenPorts; i++) {
        sprintf(taken, "\\Device\\ScsiPort%d", i);
        if (name != NULL && WEqualStr(name, taken)) {
            return STATUS_OBJECT_NAME_COLLISION;
        }
    }
    if (failCreate) {
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    d = (PDEVICE_OBJECT)calloc(1, sizeof(*d));
    d->DriverObject = drv;
    d->DeviceType = type;
    d->Flags = DO_DEVICE_INITIALIZING;
    for (k = 0; name != NULL && k < name->Length / sizeof(WCHAR) && k < 63; k++) {
        d->Name[k] = name->Buffer[k];
    }
    devices++;
    if (extension != 0) {
        d->DeviceExtension = calloc(1, extension);
        d->NextDevice = rawDisks;
        rawDisks = d;
    } else {
        madeDev = d;
    }
    *out = d;
    return STATUS_SUCCESS;
}

static void FreeRawDisk(PDEVICE_OBJECT Disk)
{
    PDEVICE_OBJECT *at;

    for (at = &rawDisks; *at != Disk; at = &(*at)->NextDevice) {
    }
    *at = Disk->NextDevice;
    free(Disk->DeviceExtension);
    free(Disk);
}

void IoDeleteDevice(PDEVICE_OBJECT d)
{
    check(!d->Deleted, "each device is deleted once");
    if (d == checkGoneDisk) {
        checkGoneDisk = NULL;
        CheckUnlinkedDisk(d);
    }
    d->Deleted = 1;
    devices--;
    if (d->DeviceExtension != NULL && d->References == 0) {
        FreeRawDisk(d);
    }
}

void ObReferenceObject(PVOID Object)
{
    PDEVICE_OBJECT d = (PDEVICE_OBJECT)Object;

    check(d->DeviceExtension != NULL && !d->Deleted, "reference a published raw disk");
    d->References++;
}

static const char aliasLinkPath[] = "\\Device\\RdcUsbDiskClassImage";
static const char aliasHardwarePath[] = "\\Registry\\Machine\\Hardware\\RdcUsbDiskClassAlias";
static const char aliasServicesPath[] =
    "\\Registry\\Machine\\System\\CurrentControlSet\\Services\\RdcUsbDiskClassAlias";
/* Record 0098: Disk (NT 4.0) keeps the alias under Services, Scsidisk
   (NT 3.1 to 3.51) under the HARDWARE hive. */
#define aliasKeyPath (loadKey == DiskKey ? aliasServicesPath : aliasHardwarePath)
static int aliasLink, aliasKey, aliasHandle, aliasValues, aliasClass, aliasLoads;
static int aliasMode, aliasDeletes, aliasLinkDeletes, aliasLoaded;
static int aliasOldLink, aliasOldKey, aliasHiddenDisk;
static int aliasBadImage;
/* The CD class alias (record 0029, section 11.3). */
static const char cdAliasLinkPath[] = "\\Device\\RdcUsbCdClassImage";
static int cdAutorun, cdAutorunOdd, cdAutorunFails, cdAliasAutorun;     /* the service's value, -1 absent; the alias's */
static int cdAliasKey, cdAliasHandle, cdAliasValues, cdAliasLink, cdAliasDeletes, cdAliasLinkDeletes;

static int AliasName(PUNICODE_STRING Name, const char *Base)
{
    char next[96];
    int suffix;

    if (WEqualStr(Name, Base)) {
        return 1;
    }
    for (suffix = 1; suffix <= 10; suffix++) {
        sprintf(next, "%s%d", Base, suffix);
        if (WEqualStr(Name, next)) {
            return suffix + 1;
        }
    }
    return 0;
}
enum { AliasOk, AliasKeyFailure, AliasKeyExists, AliasValueFailure, AliasLinkExists,
       AliasLoadFailure, AliasPull, AliasPullBeforeCreate, AliasNoDisk, AliasCleanupFailure };
static void Attach(RDCUCL_HOST *h, int units, RDCUCL_STATUS answer, RDCUCL_STATUS want);
static void Detach(RDCUCL_HOST *h);

static int CdAliasWant(void);

NTSTATUS IoCreateSymbolicLink(PUNICODE_STRING link, PUNICODE_STRING target)
{
    USHORT k;
    int name = AliasName(link, aliasLinkPath), cdName = AliasName(link, cdAliasLinkPath);

    if (cdName) {
        CheckScanContext();
        check(cdAliasKey == cdName && cdAliasHandle && cdAliasValues == CdAliasWant() &&
              WEqualStr(target, "\\SystemRoot\\System32\\Drivers"), "alias the inbox driver directory for the CD class");
        if (cdAliasLink == cdName) {
            return STATUS_OBJECT_NAME_COLLISION;
        }
        cdAliasLink = cdName;
        return STATUS_SUCCESS;
    }
    if (name) {
        CheckScanContext();
        check(aliasKey == name && aliasHandle && aliasValues == aliasClass &&
              WEqualStr(target, "\\SystemRoot\\System32\\Drivers"), "alias the inbox driver directory");
        if (aliasLink == name || aliasOldLink == name || aliasMode == AliasLinkExists) {
            return STATUS_OBJECT_NAME_COLLISION;
        }
        aliasLink = name;
        if (aliasMode == AliasPull) {
            Detach(&hostA);
        }
        return STATUS_SUCCESS;
    }
    memset(linkName, 0, sizeof(linkName));
    memset(linkTarget, 0, sizeof(linkTarget));
    for (k = 0; k < link->Length / sizeof(WCHAR) && k < 63; k++) {
        linkName[k] = link->Buffer[k];
    }
    for (k = 0; k < target->Length / sizeof(WCHAR) && k < 63; k++) {
        linkTarget[k] = target->Buffer[k];
    }
    linksMade++;
    return STATUS_SUCCESS;
}

NTSTATUS IoDeleteSymbolicLink(PUNICODE_STRING link)
{
    int name = AliasName(link, aliasLinkPath);

    if (AliasName(link, cdAliasLinkPath)) {
        CheckScanContext();
        check(cdAliasLink == AliasName(link, cdAliasLinkPath) && cdAliasHandle,
              "only delete the CD image alias of the failed load");
        cdAliasLinkDeletes++;
        cdAliasLink = 0;
        return STATUS_SUCCESS;
    }

    if (name) {
        CheckScanContext();
        check(aliasLink == name && aliasKey && aliasHandle && !aliasLoaded,
              "only delete the unloaded image alias we created");
        aliasLinkDeletes++;
        if (aliasMode == AliasCleanupFailure) {
            aliasOldLink = aliasLink;
            return STATUS_IO_DEVICE_ERROR;
        }
        aliasLink = 0;
        return STATUS_SUCCESS;
    }
    check(link->Length != 14 * sizeof(WCHAR), "temporary letters are deleted through their handles");
    linksDeleted++;
    return STATUS_SUCCESS;
}

void RtlInitUnicodeString(PUNICODE_STRING s, const WCHAR *text)
{
    USHORT n = 0;

    while (text[n] != 0) {
        n++;
    }
    s->Buffer = (PWSTR)text;
    s->Length = (USHORT)(n * sizeof(WCHAR));
    s->MaximumLength = (USHORT)(s->Length + sizeof(WCHAR));
}

static int lastBoost;
static int nextPowerCalls;

void PoStartNextPowerIrp(PIRP irp)
{
    check(irp->Stack[1].MajorFunction == IRP_MJ_POWER && irp->Completed == 0,
          "start the next power IRP before completing the current one");
    nextPowerCalls++;
}

void IofCompleteRequest(PIRP irp, int boost)
{
    irp->Completed++;
    lastBoost = boost;
}

PVOID MmMapLockedPages(PMDL mdl, int mode)
{
    (void)mode;
    return mdl->Mapped;
}

NTSTATUS PsCreateSystemThread(PHANDLE h, ULONG access, PVOID attributes, HANDLE process, PVOID client,
                              PKSTART_ROUTINE routine, PVOID context)
{
    (void)access;
    (void)attributes;
    (void)process;
    (void)client;
    if (failThread) {
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    if (expectEjectThread && !inEjectThread) {
        check(!inScanThread && !inTurn && onExec == NULL && context != NULL && irqlNow == PASSIVE_LEVEL &&
              !heldLocks && slotGate->Signalled, "start the volume thread outside the slot executor");
        if (failEjectThread) {
            return STATUS_INSUFFICIENT_RESOURCES;
        }
        check(ejectReady == NULL, "start just one dedicated volume thread");
        ejectReady = (PKEVENT)context;
        ejectThreadStarts++;
        *h = (HANDLE)&ejectReady;
        return STATUS_SUCCESS;
    }
    if (threadRoutine != NULL && routine != threadRoutine) {
        check(scanRoutine == NULL && !inScanThread && irqlNow == PASSIVE_LEVEL &&
              onExec == NULL && !heldLocks && slotGate->Signalled,
              "start one independent passive rescan thread outside the gate");
        if (failScanThread) {
            return STATUS_INSUFFICIENT_RESOURCES;
        }
        scanRoutine = routine;
        scanContext = context;
        *h = (HANDLE)&scanRoutine;
        return STATUS_SUCCESS;
    }
    threadRoutine = routine;
    if (duringSideStart != NULL) {
        duringSideStart();
    }
    *h = (HANDLE)&threadRoutine;
    return STATUS_SUCCESS;
}

static ULONG hostStart;
static ULONG hostStartType = REG_DWORD;
enum { HostKey = 1, VersionKey, DiskKey, ScsiKey, CdKey, CdfsKey };
static int keyOpen, keyFails, keyReads;
static ULONG hostStartLength = sizeof(ULONG);
static NTSTATUS hostStartStatus = STATUS_SUCCESS;
static const WCHAR *ntVersion = L"4.0";
static NTSTATUS versionOpenStatus, versionValueStatus;
static unsigned versionReads;
static ULONG versionType;
static int versionOdd, versionEmpty;
enum { NativeNormal, NativeShortHeader, NativePastBuffer, NativeShortData };
static int nativeReply;
static ULONG serviceStart, serviceType = 1;
static int serviceMissing, serviceRead, expectedServiceKey;
static int loadCount, loadKey, loadMakesDisk;
static NTSTATUS loadStatus;
static const WCHAR *nativeImagePath, *nativeObjectName;

/* The CD class (record 0029, section 11.3; task 5.11): its devices
   \Device\CdRomN, numbered by the configuration's count; its service;
   and its alias, which claims the targets the test names. */
#define TEST_CDROMS 16
#define TEST_CD_ALIASES 9
typedef struct TestCd {
    DEVICE_OBJECT Dev;              /* the class's device */
    DEVICE_OBJECT Fs;               /* a CD file system's volume over it */
    FILE_OBJECT File;
    UCHAR Port, Target;
    int Mounted;                    /* the open answers the volume */
    NTSTATUS AddressStatus;
    ULONG AddressBytes;
} TEST_CD;
static TEST_CD cdroms[TEST_CDROMS];
static int cdCount;
static DRIVER_OBJECT cdNativeDriver, cdAtapiDriver, cdOtherDriver, cdAliasDrivers[TEST_CD_ALIASES];
static WCHAR cdAliasNames[TEST_CD_ALIASES][48];
static int cdLoads, cdAliasLoads, cdOpens, cdAddressReads, cdLoadKey, cdServiceOpens;
static int cdServiceMissing, cdClassRunning, cdAliasFail, cdPullOnLoad, cdPullOnAlias, cdPullOnAddress, cdAliasRetained;
static ULONG cdServiceStart, cdServiceType;
static int cdfsLoads;                           /* the CD file system's service */
static ULONG cdfsType;
static int cdfsMissing, cdPullOnCdfs;
static NTSTATUS cdfsStatus;
static NTSTATUS cdLoadStatus;
static ULONG cdLoadTargets, cdAliasTargets;     /* a bit for each target a load claims */
static ULONG cdAliasKept;                       /* a bit for each alias number retained */
static const WCHAR *cdImagePath, *cdObjectName;
static const char cdAliasHardwarePath[] = "\\Registry\\Machine\\Hardware\\RdcUsbCdClassAlias";
static const char cdAliasServicesPath[] =
    "\\Registry\\Machine\\System\\CurrentControlSet\\Services\\RdcUsbCdClassAlias";
static const char cdromKey[] = "\\Registry\\Machine\\System\\CurrentControlSet\\Services\\Cdrom";
static const char cdfsKey[] = "\\Registry\\Machine\\System\\CurrentControlSet\\Services\\Cdfs";
static const char scsicdrmKey[] = "\\Registry\\Machine\\System\\CurrentControlSet\\Services\\Scsicdrm";
#define cdAliasKeyPath (WEqual(ntVersion, "4.0") ? cdAliasServicesPath : cdAliasHardwarePath)

/* The values a CD alias holds: NT 4.0's takes the service's Autorun too */
static int CdAliasWant(void)
{
    return 4 + (WEqual(ntVersion, "4.0") && cdAutorun >= 0 && !cdAutorunOdd && !cdAutorunFails);
}

static void CdMake(PDRIVER_OBJECT Driver, UCHAR Port, UCHAR Target)
{
    TEST_CD *c;

    check(cdCount < TEST_CDROMS, "room for another CD class device");
    if (cdCount >= TEST_CDROMS) {
        return;
    }
    c = &cdroms[cdCount++];
    memset(c, 0, sizeof(*c));
    c->Dev.DeviceType = FILE_DEVICE_CD_ROM;
    c->Dev.DriverObject = Driver;
    c->Fs.DeviceType = FILE_DEVICE_CD_ROM_FILE_SYSTEM;
    c->File.DeviceObject = &c->Dev;
    c->Port = Port;
    c->Target = Target;
    c->AddressBytes = sizeof(SCSI_ADDRESS);
}

static void CdClaim(PDRIVER_OBJECT Driver, ULONG Targets)
{
    UCHAR t;

    for (t = 0; t < 8; t++) {
        if (Targets & (1UL << t)) {
            CdMake(Driver, 2, t);
        }
    }
}

static TEST_CD *CdOfFile(PVOID File)
{
    int i;

    for (i = 0; i < TEST_CDROMS; i++) {
        if (File == &cdroms[i].File) {
            return &cdroms[i];
        }
    }
    return NULL;
}

static TEST_CD *CdOfDevice(PDEVICE_OBJECT Device)
{
    int i;

    for (i = 0; i < TEST_CDROMS; i++) {
        if (Device == &cdroms[i].Dev || Device == &cdroms[i].Fs) {
            return &cdroms[i];
        }
    }
    return NULL;
}

static void CdReset(void)
{
    memset(cdroms, 0, sizeof(cdroms));
    cdCount = 0;
    cdLoads = cdAliasLoads = cdOpens = cdAddressReads = cdLoadKey = cdServiceOpens = 0;
    cdServiceMissing = cdClassRunning = cdAliasFail = cdPullOnLoad = cdPullOnAlias = cdPullOnAddress = cdAliasRetained = 0;
    cdfsLoads = 0;
    cdfsType = 2;
    cdfsMissing = cdPullOnCdfs = 0;
    cdfsStatus = STATUS_SUCCESS;
    cdAutorun = cdAliasAutorun = -1;
    cdAutorunOdd = cdAutorunFails = 0;
    cdServiceStart = 1;
    cdServiceType = 1;
    cdLoadStatus = STATUS_SUCCESS;
    cdLoadTargets = cdAliasTargets = 0;
    cdAliasKey = cdAliasHandle = cdAliasValues = cdAliasLink = cdAliasDeletes = cdAliasLinkDeletes = 0;
    cdAliasKept = 0;
    cdImagePath = cdObjectName = NULL;
    RtlInitUnicodeString(&cdNativeDriver.DriverName, L"\\Driver\\Cdrom");
    RtlInitUnicodeString(&cdAtapiDriver.DriverName, L"\\Driver\\Cdrom");
    RtlInitUnicodeString(&cdOtherDriver.DriverName, L"\\Driver\\OtherCd");
}

static int WStarts(PUNICODE_STRING s, const char *b)
{
    USHORT i;

    for (i = 0; b[i] != 0; i++) {
        if (i >= s->Length / sizeof(WCHAR) || s->Buffer[i] != (WCHAR)b[i]) {
            return 0;
        }
    }
    return 1;
}

static TEST_DOS_LINK *DosObject(PVOID Pointer)
{
    unsigned i;

    for (i = 2; i < 26; i++) {
        if (Pointer == &ownedLinks[i] || Pointer == &foreignLinks[i]) {
            return Pointer;
        }
    }
    return NULL;
}

static NTSTATUS CreateDosLink(PHANDLE Handle, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attrs,
                              PUNICODE_STRING Target)
{
    unsigned letter = Attrs->ObjectName->Buffer[12] - L'A';
    NTSTATUS st;

    CheckScanContext();
    check(letter >= 2 && letter < 26 && Access == DELETE &&
          Attrs->Attributes == (OBJ_CASE_INSENSITIVE | OBJ_PERMANENT),
          "claim a permanent DOS link with delete access");
    if (letter < 2 || letter >= 26) return STATUS_INVALID_PARAMETER;
    if (dosOwned[letter] || dosOccupied[letter]) return STATUS_OBJECT_NAME_COLLISION;
    if (dosCreateFails) return STATUS_IO_DEVICE_ERROR;
    check(lastPartitionFile != NULL && lastPartitionFile->References > 0,
          "claim a letter with its partition open");
    check(!ownedLinks[letter].References && !ownedLinks[letter].Handles,
          "each DOS link gets a fresh object");
    letterDevices[letter] = lastPartitionFile->DeviceObject;
    dosOwned[letter] = 1;
    dosCreated++;
    ownedLinks[letter].Letter = letter;
    ownedLinks[letter].Handles++;
    *Handle = &ownedLinks[letter];
    st = IoCreateSymbolicLink(Attrs->ObjectName, Target);
    return st;
}

static NTSTATUS OpenDosLink(PHANDLE Handle, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attrs)
{
    unsigned letter = Attrs->ObjectName->Buffer[12] - L'A';
    TEST_DOS_LINK *object;

    CheckScanContext();
    check(letter >= 2 && letter < 26 && Access == DELETE && Attrs->Attributes == OBJ_CASE_INSENSITIVE,
          "open the DOS link itself for deletion");
    if (letter < 2 || letter >= 26) return STATUS_INVALID_PARAMETER;
    if (dosLookupStatus[letter] != STATUS_SUCCESS) return dosLookupStatus[letter];
    if (!dosOwned[letter] && !dosOccupied[letter]) return STATUS_OBJECT_NAME_NOT_FOUND;
    object = dosOwned[letter] ? &ownedLinks[letter] : &foreignLinks[letter];
    object->Letter = letter;
    object->Handles++;
    *Handle = object;
    return STATUS_SUCCESS;
}

static NTSTATUS MakeDosLinkTemporary(HANDLE Handle)
{
    TEST_DOS_LINK *object = DosObject(Handle);
    unsigned letter = object->Letter;

    CheckScanContext();
    check(object->Handles > 0 && object == &ownedLinks[letter], "delete only the created DOS link object");
    dosDeletes++;
    if (dosDeleteFails) return STATUS_IO_DEVICE_ERROR;
    if (dosReplacedOnDelete) {
        dosReplacedOnDelete = 0;
        dosOccupied[letter] = 1;
    }
    dosOwned[letter] = 0;
    if (duringDosDelete != NULL) duringDosDelete();
    return STATUS_SUCCESS;
}

BOOLEAN RdcuMsNtLinkRoutines(NT_LINK_ROUTINES *Routines)
{
    CheckScanContext();
    dosLookups++;
    if (dosRoutinesMissing) return FALSE;
    Routines->Create = CreateDosLink;
    Routines->Open = OpenDosLink;
    Routines->MakeTemporary = MakeDosLinkTemporary;
    return TRUE;
}

static TEST_VOLUME *VolumeHandle(HANDLE Handle)
{
    if (Handle == &volumes[0]) {
        return &volumes[0];
    }
    return Handle == &volumes[1] ? &volumes[1] : NULL;
}

NTSTATUS ZwCreateFile(PHANDLE Handle, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attrs, PIO_STATUS_BLOCK Ios,
                      PLARGE_INTEGER AllocationSize, ULONG Attributes, ULONG Share, ULONG Disposition,
                      ULONG Options, PVOID Ea, ULONG EaLength)
{
    TEST_VOLUME *v = NULL;
    NTSTATUS st;
    unsigned i;

    CheckEjectContext();
    check((Access == (SYNCHRONIZE | FILE_READ_DATA | FILE_WRITE_DATA) ||
           Access == (SYNCHRONIZE | FILE_READ_DATA)) &&
          Share == (FILE_SHARE_READ | FILE_SHARE_WRITE) && Disposition == FILE_OPEN &&
          Options == FILE_SYNCHRONOUS_IO_NONALERT && Attrs->Attributes == OBJ_CASE_INSENSITIVE &&
          Ios != NULL && AllocationSize == NULL && Attributes == 0 && Ea == NULL && EaLength == 0,
          "open a named partition volume synchronously with read and write sharing");
    for (i = 0; i < sizeof(volumes) / sizeof(volumes[0]); i++) {
        if (volumes[i].Name != NULL && WEqualStr(Attrs->ObjectName, volumes[i].Name)) {
            v = &volumes[i];
            break;
        }
    }
    volumeOpens++;
    if (v == NULL) {
        check(((layoutReply == LayoutNumberZero || layoutReply == LayoutUnnumbered) &&
               (WEqualStr(Attrs->ObjectName, "\\Device\\Harddisk0\\Partition2") ||
                WEqualStr(Attrs->ObjectName, "\\Device\\Harddisk0\\Partition3") ||
                WEqualStr(Attrs->ObjectName, "\\Device\\Harddisk0\\Partition4"))) ||
              (ejectAddressStatus == STATUS_IO_DEVICE_ERROR &&
               (WEqualStr(Attrs->ObjectName, "\\Device\\Harddisk2\\Partition1") ||
                WEqualStr(Attrs->ObjectName, "\\Device\\Harddisk2\\Partition3"))),
              "probe only expected missing partition paths");
        return STATUS_OBJECT_NAME_NOT_FOUND;
    }
    if (Access & FILE_WRITE_DATA) {
        st = v->WriteOpenStatus;
    } else {
        v->ReadAttempts++;
        st = v->ReadOpenStatus;
    }
    if (!NT_SUCCESS(st)) {
        return st;
    }
    check(!v->Opened, "keep only one open handle per volume");
    v->Opened = 1;
    *Handle = v;
    return STATUS_SUCCESS;
}

NTSTATUS KeDelayExecutionThread(int mode, BOOLEAN alertable, PLARGE_INTEGER delay)
{
    CheckEjectContext();
    check(mode == KernelMode && !alertable && delay->QuadPart == -5000000L, "retry locks after 500 ms");
    ejectDelay++;
    return STATUS_SUCCESS;
}

NTSTATUS ObReferenceObjectByHandle(HANDLE Handle, ACCESS_MASK Access, PVOID Type,
                                   int Mode, PVOID *Object, PVOID Information)
{
    TEST_DOS_LINK *link = DosObject(Handle);
    TEST_VOLUME *v = VolumeHandle(Handle);

    if (v != NULL) {
        CheckEjectContext();
        check(v->Opened && !v->File.References && Access == 0 &&
              Type == NULL && Mode == KernelMode && Information == NULL,
              "reference the file object of the opened volume");
        v->File.References++;
        *Object = &v->File;
        return STATUS_SUCCESS;
    }
    CheckScanContext();
    check(link != NULL && link->Handles > 0 && Access == 0 && Type == NULL &&
          Mode == KernelMode && Information == NULL, "reference the opened link");
    if (dosReferenceFails) return STATUS_IO_DEVICE_ERROR;
    link->References++;
    letterPins++;
    *Object = link;
    return STATUS_SUCCESS;
}

NTSTATUS ZwClose(HANDLE h)
{
    TEST_DOS_LINK *link = DosObject(h);
    TEST_VOLUME *v = VolumeHandle(h);

    if (v != NULL) {
        CheckEjectContext();
        check(v->Opened && !v->File.References, "close the volume after dropping its file reference");
        v->Opened = v->Locked = 0;
        volumeCloses++;
        return STATUS_SUCCESS;
    }

    if (link != NULL) {
        CheckScanContext();
        check(link->Handles > 0, "close each link handle once");
        link->Handles--;
        return STATUS_SUCCESS;
    }
    if (h == &cdAliasHandle) {
        check(cdAliasHandle, "close the CD alias key handle once");
        cdAliasHandle = 0;
        return STATUS_SUCCESS;
    }
    if (h == &aliasHandle) {
        check(aliasHandle, "close the alias key handle once");
        aliasHandle = 0;
        return STATUS_SUCCESS;
    }
    if (h == &keyOpen) {
        check(keyOpen != 0, "the registry key closed once");
        keyOpen = 0;
        return STATUS_SUCCESS;
    }
    closes++;
    return STATUS_SUCCESS;
}

NTSTATUS ZwCreateKey(PHANDLE Key, ULONG Access, POBJECT_ATTRIBUTES Attrs, ULONG Title,
                     PUNICODE_STRING Class, ULONG Options, PULONG Disposition)
{
    UNICODE_STRING prefix = *Attrs->ObjectName, system;
    int name = AliasName(Attrs->ObjectName, aliasKeyPath);

    CheckScanContext();
    if (AliasName(Attrs->ObjectName, cdAliasHardwarePath) || AliasName(Attrs->ObjectName, cdAliasServicesPath)) {
        int n = AliasName(Attrs->ObjectName, cdAliasKeyPath);

        check(n != 0, "the CD alias key where the disk class's of the version stands (record 0098)");
        check(!cdAliasHandle && !keyOpen && Attrs->Attributes == OBJ_CASE_INSENSITIVE &&
              Access == (KEY_SET_VALUE | DELETE) && !Title && Class == NULL && Options == REG_OPTION_VOLATILE,
              "only create an RDC volatile CD alias key");
        *Key = &cdAliasHandle;
        cdAliasHandle = 1;
        if (n == 0 || (cdAliasKept & (1UL << n))) {
            *Disposition = REG_OPENED_EXISTING_KEY;
        } else {
            *Disposition = REG_CREATED_NEW_KEY;
            cdAliasKey = n;
            cdAliasValues = 0;
        }
        return STATUS_SUCCESS;
    }
    RtlInitUnicodeString(&system, L"\\Registry\\Machine\\System\\");
    if (prefix.Length >= system.Length) {
        prefix.Length = system.Length;
        check(loadKey == DiskKey || !RtlEqualUnicodeString(&prefix, &system, TRUE),
              "no Scsidisk alias key is made under the System hive (NT 3.50 and 3.51 loader)");
    }
    check(loadKey != DiskKey || !AliasName(Attrs->ObjectName, aliasHardwarePath),
          "no Disk alias key is made under the HARDWARE hive (NT 4.0 load answers C0000034h)");
    check(!aliasHandle && !keyOpen && name && !aliasLoaded &&
          Attrs->Attributes == OBJ_CASE_INSENSITIVE && Access == (KEY_SET_VALUE | DELETE) &&
          !Title && Class == NULL && Options == REG_OPTION_VOLATILE, "only create an RDC volatile alias key");
    if (aliasMode == AliasKeyFailure) {
        return STATUS_IO_DEVICE_ERROR;
    }
    *Key = &aliasHandle;
    aliasHandle = 1;
    if (aliasMode == AliasKeyExists || aliasKey == name || aliasOldKey == name) {
        *Disposition = REG_OPENED_EXISTING_KEY;
    } else {
        *Disposition = REG_CREATED_NEW_KEY;
        aliasKey = name;
        aliasValues = 0;
        aliasClass = loadKey == DiskKey ? 5 : 4;
    }
    return STATUS_SUCCESS;
}

NTSTATUS ZwDeleteKey(HANDLE Key)
{
    CheckScanContext();
    if (Key == &cdAliasHandle) {
        check(cdAliasHandle && cdAliasKey, "only delete the CD alias key of the failed load");
        cdAliasDeletes++;
        cdAliasKey = 0;
        return STATUS_SUCCESS;
    }
    check(Key == &aliasHandle && aliasHandle && aliasKey, "only delete the alias key we created");
    aliasDeletes++;
    if (aliasLoaded) {
        check(0, "the loaded class must keep its volatile service key");
        return (NTSTATUS)0xC0000121L;
    }
    if (aliasMode == AliasCleanupFailure) {
        aliasOldKey = aliasKey;
        return STATUS_IO_DEVICE_ERROR;
    }
    aliasKey = 0;
    return STATUS_SUCCESS;
}

NTSTATUS ZwSetValueKey(HANDLE Key, PUNICODE_STRING Name, ULONG Title, ULONG Type, PVOID Data, ULONG Bytes)
{
    static const char *const fields[] = { "Type", "Start", "ErrorControl", "ImagePath", "ObjectName" };
    static const ULONG numbers[] = { 1, 3, 0 };
    UNICODE_STRING text;
    const char *expected = NULL;
    char image[64];

    CheckScanContext();
    if (Key == &cdAliasHandle) {
        if (cdAliasValues == 4) {
            check(CdAliasWant() == 5 - cdAutorunFails && !Title && WEqualStr(Name, "Autorun") && Type == REG_DWORD &&
                  Bytes == sizeof(ULONG), "only an Autorun value the service has goes to the NT 4.0 alias");
            if (cdAutorunFails) {
                return STATUS_INSUFFICIENT_RESOURCES;
            }
            cdAliasAutorun = (int)*(PULONG)Data;
            cdAliasValues++;
            return STATUS_SUCCESS;
        }
        check(cdAliasHandle && cdAliasKey && !Title && cdAliasValues < 4 && WEqualStr(Name, fields[cdAliasValues]),
              "prepare each CD alias loader value in order, no ObjectName");
        if (cdAliasValues < 3) {
            check(Type == REG_DWORD && Bytes == sizeof(ULONG) && *(PULONG)Data == numbers[cdAliasValues],
                  "the CD alias a demand-start kernel service with ignorable boot errors");
        } else {
            const char *base = WEqual(ntVersion, "4.0") ? "\\cdrom.sys" : "\\scsicdrm.sys";

            if (cdAliasKey == 1) {
                sprintf(image, "%s%s", cdAliasLinkPath, base);
            } else {
                sprintf(image, "%s%d%s", cdAliasLinkPath, cdAliasKey - 1, base);
            }
            RtlInitUnicodeString(&text, (const WCHAR *)Data);
            check(Type == REG_SZ && Bytes == text.MaximumLength && WEqualStr(&text, image),
                  "the CD alias keeps the inbox basename");
        }
        cdAliasValues++;
        return STATUS_SUCCESS;
    }
    check(Key == &aliasHandle && aliasHandle && aliasKey && !Title, "write only to the created alias key");
    check(aliasValues < 5 && WEqualStr(Name, fields[aliasValues]), "prepare each loader value in order");
    if (aliasValues < 3) {
        check(Type == REG_DWORD && Bytes == sizeof(ULONG) && *(PULONG)Data == numbers[aliasValues],
              "alias a demand-start kernel service with ignorable boot errors");
    } else if (aliasValues < 5) {
        if (aliasValues == 3) {
            const char *base = loadKey == DiskKey ? "\\disk.sys" : "\\scsidisk.sys";

            if (aliasKey == 1) {
                sprintf(image, "%s%s", aliasLinkPath, base);
            } else {
                sprintf(image, "%s%d%s", aliasLinkPath, aliasKey - 1, base);
            }
            expected = image;
        } else {
            expected = loadKey == DiskKey ? "\\Driver\\Disk" : "\\Driver\\Scsidisk";
        }
        RtlInitUnicodeString(&text, (const WCHAR *)Data);
        check(Type == REG_SZ && Bytes == text.MaximumLength && WEqualStr(&text, expected),
              "preserve the inbox basename and original owner");
    }
    aliasValues++;
    return aliasMode == AliasValueFailure && aliasValues == 4 ? STATUS_IO_DEVICE_ERROR : STATUS_SUCCESS;
}

NTSTATUS ZwOpenKey(PHANDLE Key, ULONG Access, POBJECT_ATTRIBUTES Attrs)
{
    PUNICODE_STRING name = Attrs->ObjectName;
    int kind = 0;

    check(!keyOpen && irqlNow == PASSIVE_LEVEL && !heldLocks, "registry key opened at passive level without a lock");
    check(Access == KEY_QUERY_VALUE && Attrs->Attributes == OBJ_CASE_INSENSITIVE, "read-only registry key");
    if (WEqualStr(name, "\\Registry\\Machine\\System\\CurrentControlSet\\Services\\wdmhost") ||
        WEqualStr(name, "\\REGISTRY\\Machine\\System\\ControlSet001\\Services\\WDMHOST")) {
        keyReads++;
        if (keyFails) {
            return STATUS_OBJECT_NAME_NOT_FOUND;
        }
        kind = HostKey;
    } else {
        CheckScanContext();
        if (WEqualStr(name, "\\Registry\\Machine\\Software\\Microsoft\\Windows NT\\CurrentVersion")) {
            versionReads++;
            if (versionOpenStatus != STATUS_SUCCESS) {
                return versionOpenStatus;
            }
            kind = VersionKey;
        } else if (WEqualStr(name, cdfsKey)) {
            if (cdfsMissing) {
                return STATUS_OBJECT_NAME_NOT_FOUND;
            }
            kind = CdfsKey;
        } else if (WEqualStr(name, cdromKey) || WEqualStr(name, scsicdrmKey)) {
            cdServiceOpens++;
            check(WEqualStr(name, WEqual(ntVersion, "4.0") ? cdromKey : scsicdrmKey),
                  "open the CD class service of the installed version");
            if (cdServiceMissing) {
                return STATUS_OBJECT_NAME_NOT_FOUND;
            }
            kind = CdKey;
        } else {
            check(WEqualStr(name, "\\Registry\\Machine\\System\\CurrentControlSet\\Services\\Disk") ||
                  WEqualStr(name, "\\Registry\\Machine\\System\\CurrentControlSet\\Services\\Scsidisk"),
                  "open only a native disk class service");
            serviceRead++;
            if (serviceMissing) {
                return STATUS_OBJECT_NAME_NOT_FOUND;
            }
            kind = WEqualStr(name, "\\Registry\\Machine\\System\\CurrentControlSet\\Services\\Disk") ?
                   DiskKey : ScsiKey;
            if (expectedServiceKey) {
                check(kind == expectedServiceKey, "read the selected native service key");
            }
        }
    }
    keyOpen = kind;
    *Key = &keyOpen;
    return STATUS_SUCCESS;
}

NTSTATUS ZwQueryValueKey(HANDLE Key, PUNICODE_STRING Name, int Class, PVOID Data, ULONG Size, PULONG Got)
{
    PKEY_VALUE_PARTIAL_INFORMATION value = (PKEY_VALUE_PARTIAL_INFORMATION)Data;
    ULONG header = FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data), number;
    UNICODE_STRING version;

    check(Key == &keyOpen && keyOpen && Class == 2, "query an open key for partial information");
    if (keyOpen == CdfsKey) {
        check(WEqualStr(Name, "Type"), "only the CD file system's Type is asked, not its Start");
        value->Type = REG_DWORD;
        value->DataLength = sizeof(cdfsType);
        memcpy(value->Data, &cdfsType, sizeof(cdfsType));
        *Got = header + value->DataLength;
        return STATUS_SUCCESS;
    }
    if (keyOpen == CdKey) {
        if (WEqualStr(Name, "ImagePath") || WEqualStr(Name, "ObjectName")) {
            const WCHAR *setting = WEqualStr(Name, "ImagePath") ? cdImagePath : cdObjectName;

            if (setting == NULL) {
                return STATUS_OBJECT_NAME_NOT_FOUND;
            }
            RtlInitUnicodeString(&version, setting);
            value->Type = REG_SZ;
            value->DataLength = version.MaximumLength;
            check(Size >= header + value->DataLength, "the CD class path fits the value buffer");
            memcpy(value->Data, version.Buffer, value->DataLength);
        } else {
            check(WEqualStr(Name, "Start") || WEqualStr(Name, "Type") || WEqualStr(Name, "Autorun"),
                  "validate the CD class service");
            number = WEqualStr(Name, "Start") ? cdServiceStart : cdServiceType;
            if (WEqualStr(Name, "Autorun")) {
                check(WEqual(ntVersion, "4.0"), "Scsicdrm has no Autorun to ask for");
                if (cdAutorun < 0) {
                    return STATUS_OBJECT_NAME_NOT_FOUND;
                }
                number = (ULONG)cdAutorun;
                if (cdAutorunOdd) {
                    value->Type = REG_SZ;
                    value->DataLength = sizeof(number);
                    memcpy(value->Data, &number, sizeof(number));
                    *Got = header + value->DataLength;
                    return STATUS_SUCCESS;
                }
            }
            value->Type = REG_DWORD;
            value->DataLength = sizeof(number);
            memcpy(value->Data, &number, sizeof(number));
        }
        *Got = header + value->DataLength;
        return STATUS_SUCCESS;
    }
    if (keyOpen == VersionKey) {
        check(WEqualStr(Name, "CurrentVersion"), "read the installed NT version");
        if (versionValueStatus != STATUS_SUCCESS) {
            return versionValueStatus;
        }
        RtlInitUnicodeString(&version, ntVersion);
        value->Type = versionType;
        value->DataLength = versionEmpty ? 0 : version.Length + sizeof(WCHAR) - versionOdd;
        check(Size >= header + value->DataLength, "version fits the value buffer");
        memcpy(value->Data, version.Buffer, value->DataLength);
    } else if (keyOpen == HostKey) {
        check(WEqualStr(Name, "Start") && Size >= header + sizeof(hostStart), "read the host start value");
        if (hostStartStatus != STATUS_SUCCESS) {
            return hostStartStatus;
        }
        value->Type = hostStartType;
        value->DataLength = hostStartLength;
        memcpy(value->Data, &hostStart, sizeof(hostStart));
    } else if (WEqualStr(Name, "ImagePath") || WEqualStr(Name, "ObjectName")) {
        const WCHAR *setting = WEqualStr(Name, "ImagePath") ? nativeImagePath : nativeObjectName;

        if (setting == NULL) {
            return STATUS_OBJECT_NAME_NOT_FOUND;
        }
        RtlInitUnicodeString(&version, setting);
        value->Type = WEqualStr(Name, "ImagePath") ? REG_EXPAND_SZ : REG_SZ;
        value->DataLength = version.MaximumLength;
        if (WEqualStr(Name, "ImagePath")) {
            if (aliasBadImage == 1) {
                value->Type = REG_DWORD;
            } else if (aliasBadImage == 2) {
                value->DataLength = 0;
            } else if (aliasBadImage == 3) {
                value->DataLength--;
            }
        }
        check(Size >= header + value->DataLength, "native path fits the value buffer");
        memcpy(value->Data, version.Buffer, value->DataLength);
    } else {
        check(WEqualStr(Name, "Start") || WEqualStr(Name, "Type"), "validate the native class service");
        number = WEqualStr(Name, "Start") ? serviceStart : serviceType;
        value->Type = REG_DWORD;
        value->DataLength = sizeof(number);
        if (Size < header + sizeof(number)) {
            return STATUS_BUFFER_OVERFLOW;
        }
        memcpy(value->Data, &number, sizeof(number));
    }
    *Got = header + value->DataLength;
    if (keyOpen == VersionKey) {
        switch (nativeReply) {
        case NativeShortHeader: *Got = header - 1; break;
        case NativePastBuffer: *Got = Size + 1; break;
        case NativeShortData: (*Got)--; break;
        }
    }
    return STATUS_SUCCESS;
}

BOOLEAN RtlEqualUnicodeString(PUNICODE_STRING First, PUNICODE_STRING Second, BOOLEAN IgnoreCase)
{
    unsigned i;

    if (First->Length != Second->Length) {
        return FALSE;
    }
    for (i = 0; i < First->Length / sizeof(WCHAR); i++) {
        WCHAR a = First->Buffer[i], b = Second->Buffer[i];

        if ((IgnoreCase ? tolower(a) : a) != (IgnoreCase ? tolower(b) : b)) {
            return FALSE;
        }
    }
    return TRUE;
}

static DRIVER_OBJECT diskDriver, ideDriver;
static DEVICE_OBJECT nativeDisk, ideDisk, surplusDisk, newDisk, upperDisk;
static FILE_OBJECT nativeFile, ideFile, surplusFile, newFile;
static DEVICE_OBJECT numberedDisk, numberedFs;
static VPB numberedVpb;
static FILE_OBJECT numberedFile;
static IRP diskIrp;
static int diskAt, appearedAt, openedDiskAt, diskOpens, diskSends, diskBuildFails, diskAppear, diskAppearsAt;
static int diskPullOnOpen, diskPullOnCompletion, ideAt, surplusAt;
static int ideCloses, surplusCloses, diskChangeOnOpen;
static void RescanInquiry(void);
static void ScanStickSlots(void);
static NTSTATUS ReadGeometryCapacity(UCHAR Target);
static void ChangeScanDisk(void);
static FILE_OBJECT *diskRequestFile;
static ULONG diskCode;
static PVOID diskOutput;
static int layoutPort, addressReads, layoutReads, layoutInvalid;
static UCHAR addressPath, addressTarget, addressLun;
static ULONG addressLength, addressBytes;
static NTSTATUS addressStatus;
static int pullDuringLayout, failLayoutAlloc;
enum { PartRefresh, PartWrongStart, PartWrongLength, PartWrongNumber, PartWrongOwner,
       PartWrongType, PartUnrecognized, PartShort, PartPull, PartPullBeforeOpen,
       PartNewMedium, PartNewMediumBeforeOpen, PartEarlyAttach,
       PartGeometryShort, PartGeometryPull, PartAbsent };
static int partReply, partReads, partFsReads, partOpens, partZeroNumber;
static ULONG nativePartStart, nativeCapacity;
static int modelStick, emptyReader, geometryReads, geometryPull, geometryShort, geometryCurrent;
static int geometryFails;
#define STICK_START 63UL
#define STICK_LENGTH 1032129UL
#define STICK_LAST 1032191UL
#define PLACEHOLDER_LAST (2048UL * 25 - 1)

NTSTATUS ZwLoadDriver(PUNICODE_STRING Name)
{
    CheckScanContext();
    check(!keyOpen, "the registry handle is closed before loading the class");
    if (AliasName(Name, cdAliasHardwarePath) || AliasName(Name, cdAliasServicesPath)) {
        int n = AliasName(Name, cdAliasKeyPath);
        char narrow[48];
        unsigned i;

        check(n != 0 && cdAliasLink == n && cdAliasKey == n && cdAliasHandle && cdAliasValues == CdAliasWant(),
              "load only a complete CD alias");
        cdAliasLoads++;
        if (cdPullOnAlias) {
            cdPullOnAlias = 0;
            Detach(&hostA);
        }
        if (cdAliasFail || cdAliasRetained >= TEST_CD_ALIASES) {
            return STATUS_NO_SUCH_DEVICE;
        }
        if (n == 1) {
            strcpy(narrow, "\\Driver\\RdcUsbCdClassAlias");
        } else {
            sprintf(narrow, "\\Driver\\RdcUsbCdClassAlias%d", n - 1);
        }
        for (i = 0; i <= strlen(narrow); i++) {
            cdAliasNames[cdAliasRetained][i] = (WCHAR)narrow[i];
        }
        RtlInitUnicodeString(&cdAliasDrivers[cdAliasRetained].DriverName, cdAliasNames[cdAliasRetained]);
        CdClaim(&cdAliasDrivers[cdAliasRetained], cdAliasTargets);
        cdAliasRetained++;
        cdAliasKept |= 1UL << n;
        return STATUS_SUCCESS;
    }
    if (WEqualStr(Name, cdfsKey)) {
        cdfsLoads++;
        check(cdCount > 0, "the CD file system is loaded for a CD device that is there");
        check(cdfsLoads > 1 || strstr(logText, "CD file system not loaded") != NULL ||
              strstr(logText, "assigned to CdRom") == NULL, "the CD file system is loaded before the first CD letter");
        if (cdPullOnCdfs) {
            cdPullOnCdfs = 0;
            Detach(&hostA);
        }
        return cdfsStatus;
    }
    if (WEqualStr(Name, cdromKey) || WEqualStr(Name, scsicdrmKey)) {
        cdLoads++;
        cdLoadKey = WEqualStr(Name, cdromKey) ? 1 : 2;
        if (cdPullOnLoad) {
            cdPullOnLoad = 0;
            Detach(&hostA);
        }
        if (cdClassRunning) {
            return STATUS_IMAGE_ALREADY_LOADED;
        }
        if (cdLoadStatus == STATUS_SUCCESS) {
            cdClassRunning = 1;
            RtlInitUnicodeString(&cdNativeDriver.DriverName, cdLoadKey == 1 ? L"\\Driver\\Cdrom" : L"\\Driver\\Scsicdrm");
            CdClaim(&cdNativeDriver, cdLoadTargets);
        }
        return cdLoadStatus;
    }
    if (AliasName(Name, aliasKeyPath)) {
        check(aliasLink == aliasKey && aliasKey == AliasName(Name, aliasKeyPath) &&
              aliasHandle && aliasValues == aliasClass, "load only a complete alias");
        aliasLoads++;
        if (aliasLoaded) {
            return STATUS_IMAGE_ALREADY_LOADED;
        }
        if (aliasMode == AliasLoadFailure || aliasMode == AliasCleanupFailure) {
            return STATUS_IO_DEVICE_ERROR;
        }
        aliasLoaded = 1;
        diskAt = 1;
        aliasHiddenDisk = aliasMode == AliasNoDisk;
        if (loadKey == ScsiKey) {
            static WCHAR owner[48];
            char narrow[48];
            unsigned i;

            if (aliasKey == 1) {
                strcpy(narrow, "\\Driver\\RdcUsbDiskClassAlias");
            } else {
                sprintf(narrow, "\\Driver\\RdcUsbDiskClassAlias%d", aliasKey - 1);
            }
            for (i = 0; i <= strlen(narrow); i++) {
                owner[i] = (WCHAR)narrow[i];
            }
            RtlInitUnicodeString(&diskDriver.DriverName, owner);
        }
        return STATUS_SUCCESS;
    }
    loadCount++;
    if (WEqualStr(Name, "\\Registry\\Machine\\System\\CurrentControlSet\\Services\\Disk")) {
        loadKey = DiskKey;
    } else if (WEqualStr(Name, "\\Registry\\Machine\\System\\CurrentControlSet\\Services\\Scsidisk")) {
        loadKey = ScsiKey;
    } else {
        check(0, "load the native disk class service path");
    }
    if (loadMakesDisk) {
        diskAt = 1;
    }
    if (aliasMode == AliasPullBeforeCreate) {
        Detach(&hostA);
    }
    return loadStatus;
}


NTSTATUS PsTerminateSystemThread(NTSTATUS Status)
{
    check(inScanThread && Status == STATUS_SUCCESS, "the rescan thread exits explicitly");
    scanExits++;
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI StorageUpdate(PDEVICE_OBJECT Function, PDEVICE_OBJECT Port,
    UCHAR Path, UCHAR Target, UCHAR Lun, BOOLEAN Publish)
{
    check(irqlNow == PASSIVE_LEVEL && !heldLocks && slotGate && !slotGate->Signalled,
          "publish while holding the slot gate without a spin lock");
    check(Port == madeDev && Path == 0 && Lun == 0 && Target < 8, "publish a slot's full SCSI address");
    if (Target >= 8) return STATUS_INVALID_PARAMETER;
    check(storageOwners[Target] == (Publish ? NULL : Function), "release only the slot this function owns");
    storageOwners[Target] = Publish ? Function : NULL;
    if (Publish) ++storagePublishes;
    else ++storageWithdrawals;
    return STATUS_SUCCESS;
}

static void CheckScanContext(void)
{
    check(inScanThread && irqlNow == PASSIVE_LEVEL && heldLocks == 0 && slotGate->Signalled && onExec == NULL,
          "native disk access on its own passive thread outside the slot gate and spin locks");
}

static void CheckNativeDiskContext(void)
{
    if (inEjectThread) {
        CheckEjectContext();
    } else {
        CheckScanContext();
    }
}

NTSTATUS IoGetDeviceObjectPointer(PUNICODE_STRING Name, ULONG Access, PFILE_OBJECT *File, PDEVICE_OBJECT *Device)
{
    char path[64];
    int n;

    if (WEqualStr(Name, "\\Device\\WdmHost")) {
        ++storageQueries;
        if (!storageService) return STATUS_OBJECT_NAME_NOT_FOUND;
        check(Access == FILE_READ_ATTRIBUTES && irqlNow == PASSIVE_LEVEL && !heldLocks,
              "discover the optional service from the host control device");
        storageHostFile.DeviceObject = &storageHost;
        storageHostFile.References++;
        *File = &storageHostFile;
        *Device = &storageHost;
        return STATUS_SUCCESS;
    }
    CheckNativeDiskContext();
    check(Access == FILE_READ_ATTRIBUTES, "open the disk without requiring a filesystem mount");
    if (WStarts(Name, "\\Device\\CdRom")) {
        TEST_CD *c;

        for (n = 0; n < 64; n++) {
            sprintf(path, "\\Device\\CdRom%d", n);
            if (WEqualStr(Name, path)) {
                break;
            }
        }
        check(n < 64 && n <= cdCount, "only CD names up to the first absent one opened");
        cdOpens++;
        if (n >= cdCount) {
            return STATUS_OBJECT_NAME_NOT_FOUND;
        }
        c = &cdroms[n];
        c->File.References++;
        *File = &c->File;
        *Device = c->Mounted ? &c->Fs : &c->Dev;
        lastPartitionFile = *File;
        return STATUS_SUCCESS;
    }
    if (Name->Length == 14 * sizeof(WCHAR)) {
        unsigned letter = Name->Buffer[12] - L'A';

        if (letter < 2 || letter >= 26) {
            return STATUS_INVALID_PARAMETER;
        }
        dosTargetOpens++;
        if (dosTargetStatus[letter] != STATUS_SUCCESS) {
            return dosTargetStatus[letter];
        }
        if (!dosOwned[letter] && !dosOccupied[letter]) {
            return STATUS_OBJECT_NAME_NOT_FOUND;
        }
        *File = &letterFiles[letter];
        (*File)->DeviceObject = letterDevices[letter];
        (*File)->References++;
        partitionOpens++;
        *Device = &letterFilter;
        return STATUS_SUCCESS;
    }
    for (n = 0; n < 64; n++) {
        unsigned part;

        if (n != appearedAt && n != diskAt) {
            continue;
        }
        for (part = 1; part <= (layoutReply == LayoutAfterPlaceholder ? 24U : 3U); part++) {
            sprintf(path, "\\Device\\Harddisk%d\\Partition%u", n, part);
            if (!WEqualStr(Name, path)) {
                continue;
            }
            if (layoutReply == LayoutAfterPlaceholder) {
                partOpens++;
                if (part != 1 || partReply == PartAbsent) {
                    return STATUS_OBJECT_NAME_NOT_FOUND;
                }
                numberedDisk.DriverObject = partReply == PartWrongOwner ? &ideDriver : &diskDriver;
                numberedFile.DeviceObject = &numberedDisk;
                *File = &numberedFile;
            } else {
                partitions[n][part].DriverObject = &diskDriver;
                partitionFiles[n][part].DeviceObject = &partitions[n][part];
                *File = &partitionFiles[n][part];
                partitionOpens++;
            }
            *Device = (*File)->DeviceObject;
            if (*File == &numberedFile && numberedDisk.Vpb != NULL &&
                (numberedDisk.Vpb->Flags & VPB_MOUNTED) != 0) {
                *Device = &numberedFs;
            }
            (*File)->References++;
            lastPartitionFile = *File;
            return STATUS_SUCCESS;
        }
    }
    for (n = 0; n < 64; n++) {
        sprintf(path, "\\Device\\Harddisk%d\\Partition0", n);
        if (WEqualStr(Name, path)) {
            break;
        }
    }
    check(n < 64, "only bounded disk names opened");
    diskOpens++;
    if (diskChangeOnOpen) {
        diskChangeOnOpen = 0;
        ChangeScanDisk();
    }
    if (inEjectThread && n == 0 && ejectOpenStatus != STATUS_SUCCESS) {
        return ejectOpenStatus;
    }
    if (n == diskAt && aliasHiddenDisk) {
        return STATUS_IO_DEVICE_ERROR;
    }
    if (n == diskAt) {
        openedDiskAt = n;
        if (diskPullOnOpen) {
            diskPullOnOpen = 0;
            Detach(&hostA);
        }
        *File = &nativeFile;
        *Device = &upperDisk;
    } else if (n == ideAt) {
        *File = &ideFile;
        *Device = &ideDisk;
    } else if (n == surplusAt) {
        *File = &surplusFile;
        *Device = &surplusDisk;
    } else if (n == appearedAt) {
        *File = &newFile;
        *Device = &newDisk;
    } else {
        return STATUS_OBJECT_NAME_NOT_FOUND;
    }
    (*File)->References++;
    lastPartitionFile = *File;
    return STATUS_SUCCESS;
}

void ObDereferenceObject(PVOID Object)
{
    PFILE_OBJECT File = (PFILE_OBJECT)Object;
    TEST_DOS_LINK *link = DosObject(Object);
    PDEVICE_OBJECT d;

    if (Object == NULL) {
        check(0, "dereference requires an object");
        return;
    }
    for (d = rawDisks; d != NULL; d = d->NextDevice) {
        if (Object == d) {
            check(d->References > 0, "release the held raw disk reference");
            if (--d->References == 0 && d->Deleted) {
                FreeRawDisk(d);
            }
            return;
        }
    }
    if (File == &volumes[0].File || File == &volumes[1].File) {
        CheckEjectContext();
        check(File->References == 1, "release the held volume file reference");
        File->References--;
        return;
    }
    if (CdOfFile(Object) != NULL) {
        CheckScanContext();
        check(File->References > 0, "release the CD device's file reference once");
        File->References--;
        return;
    }
    if (File != &storageHostFile) CheckNativeDiskContext();
    if (link != NULL) {
        check(link->References > 0, "release only a held DOS link object reference");
        link->References--;
        letterPins--;
        return;
    }
    if (File != &storageHostFile && File != &ideFile && File != &surplusFile &&
        File != &nativeFile && File != &newFile && File != &numberedFile) {
        partitionOpens--;
    }
    check(File->References > 0, "release the disk file reference once");
    ideCloses += File == &ideFile;
    surplusCloses += File == &surplusFile;
    File->References--;
}

static PFILE_OBJECT DiskFile(PDEVICE_OBJECT Device)
{
    if (Device == &upperDisk) {
        return &nativeFile;
    }
    if (Device == &newDisk) {
        return &newFile;
    }
    return Device == &surplusDisk ? &surplusFile : NULL;
}

PDEVICE_OBJECT IoGetRelatedDeviceObject(PFILE_OBJECT File)
{
    CheckEjectContext();
    check((File == &volumes[0].File || File == &volumes[1].File) && File->References == 1,
          "get the file system stack from the referenced volume file");
    return &volumeStack;
}

static PIRP BuildVolumeIrp(UCHAR Major, ULONG Code, PKEVENT Done, PIO_STATUS_BLOCK Ios)
{
    CheckEjectContext();
    check(!Done->Signalled && !volumeDone, "each volume IRP has its own pending completion");
    memset(&volumeIrp, 0, sizeof(volumeIrp));
    volumeIrp.CurrentLocation = 2;
    IoGetNextIrpStackLocation(&volumeIrp)->MajorFunction = Major;
    IoGetNextIrpStackLocation(&volumeIrp)->Parameters.DeviceIoControl.IoControlCode = Code;
    volumeDone = Done;
    volumeIos = Ios;
    return &volumeIrp;
}

PIRP IoBuildSynchronousFsdRequest(ULONG Major, PDEVICE_OBJECT Device, PVOID Buffer, ULONG Length,
                                 PLARGE_INTEGER Offset, PKEVENT Done, PIO_STATUS_BLOCK Ios)
{
    check(Major == IRP_MJ_FLUSH_BUFFERS && Device == &volumeStack && !Buffer && !Length && !Offset,
          "build a synchronous flush to the volume's file system stack");
    return BuildVolumeIrp((UCHAR)Major, 0, Done, Ios);
}

PIRP IoBuildDeviceIoControlRequest(ULONG Code, PDEVICE_OBJECT Device, PVOID In, ULONG InLen, PVOID Out,
                                  ULONG OutLen, BOOLEAN Internal, PKEVENT Done, PIO_STATUS_BLOCK Ios)
{
    if (Device == &volumeStack) {
        check((Code == TEST_LOCK_VOLUME || Code == TEST_DISMOUNT_VOLUME || Code == TEST_UNLOCK_VOLUME) &&
              In == NULL && InLen == 0 && Out == NULL && OutLen == 0 && !Internal,
              "build a bufferless volume lock, dismount or unlock");
        return BuildVolumeIrp(IRP_MJ_DEVICE_CONTROL, Code, Done, Ios);
    }
    if (Device == &storageHost) {
        check(Code == TEST_STORAGE_IOCTL && Internal && In != NULL && InLen == sizeof(PDEVICE_OBJECT) &&
              *(PDEVICE_OBJECT *)In == madeDev && OutLen == sizeof(STORAGE_UPDATE) && Out != NULL,
              "discover version 1 for the recorded port by kernel internal control");
        memset(&storageHostIrp, 0, sizeof(storageHostIrp));
        storageHostIrp.CurrentLocation = 2;
        storageHostStatus = Ios;
        storageHostOutput = Out;
        return &storageHostIrp;
    }
    CheckNativeDiskContext();
    check(In == NULL && InLen == 0 && !Internal && !Done->Signalled, "build a native disk IOCTL");
    if (CdOfDevice(Device) != NULL) {
        TEST_CD *c = CdOfDevice(Device);

        check(Device == &c->Dev && Code == IOCTL_SCSI_GET_ADDRESS && Out != NULL &&
              OutLen == sizeof(SCSI_ADDRESS) && c->File.References == 1,
              "ask the CD class device itself, open, for its SCSI address");
    } else if (Code == IOCTL_DISK_FIND_NEW_DEVICES || Code == IOCTL_SCSI_RESCAN_BUS) {
        PFILE_OBJECT file = DiskFile(Device);
        check(file != NULL && file->References == 1 && Out == NULL && OutLen == 0,
              "build the bufferless rescan on the referenced class disk");
        if (diskBuildFails) {
            return NULL;
        }
    } else if (Code == IOCTL_DISK_GET_DRIVE_GEOMETRY) {
        PFILE_OBJECT file = DiskFile(Device);

        check((Device == &newDisk || Device == &upperDisk) && file->References == 1 &&
              Out != NULL && OutLen == sizeof(DISK_GEOMETRY),
              "build a read-only geometry refresh on the whole disk");
    } else if (Code == IOCTL_DISK_GET_PARTITION_INFO) {
        check((Device == &numberedDisk || Device == &numberedFs) && numberedFile.References == 1 &&
              Out != NULL && OutLen == sizeof(PARTITION_INFORMATION),
              "build the read-only numbered partition refresh");
    } else {
        check((Device == &newDisk || Device == &upperDisk) && Out != NULL &&
              (Code == IOCTL_SCSI_GET_ADDRESS ? OutLen == sizeof(SCSI_ADDRESS) :
               Code == IOCTL_DISK_GET_DRIVE_LAYOUT && OutLen >= sizeof(DRIVE_LAYOUT_INFORMATION)),
              "build a bounded native disk address or layout request");
        if (inEjectThread && Code == IOCTL_SCSI_GET_ADDRESS && Device == &newDisk &&
            ejectAddressBuildFails) {
            return NULL;
        }
    }
    memset(&diskIrp, 0, sizeof(diskIrp));
    diskIrp.CurrentLocation = 2;
    diskDone = Done;
    diskIos = Ios;
    diskIos->Status = STATUS_PENDING;
    diskCode = Code;
    diskOutput = Out;
    return &diskIrp;
}

static void CompleteDisk(void)
{
    CheckScanContext();
    check(diskRequestFile->References == 1, "the native disk remains referenced until the request completes");
    if (diskPullOnCompletion) {
        diskPullOnCompletion = 0;
        Detach(&hostA);
    }
    RescanInquiry();
    if (layoutReply == LayoutFromFirstScan) {
        ScanStickSlots();
    }
    diskIos->Status = diskStatus;
    if (diskAppear) {
        appearedAt = diskAppearsAt >= 0 ? diskAppearsAt : (ideAt == 0 ? 3 : 0);
    }
    (void)KeSetEvent(diskDone, IO_NO_INCREMENT, FALSE);
}

NTSTATUS IoCallDriver(PDEVICE_OBJECT Device, PIRP Irp)
{
    PIO_STACK_LOCATION sp = IoGetNextIrpStackLocation(Irp);

    if (Device == &volumeStack) {
        TEST_VOLUME *v = sp->FileObject == &volumes[0].File ? &volumes[0] : &volumes[1];

        CheckEjectContext();
        check(Irp == &volumeIrp && v->Opened && v->File.References == 1 && sp->FileObject == &v->File,
              "send the built IRP with its referenced file object");
        volumeIos->Status = STATUS_SUCCESS;
        if (sp->MajorFunction == IRP_MJ_FLUSH_BUFFERS) {
            v->Flushes++;
        } else {
            check(sp->MajorFunction == IRP_MJ_FILE_SYSTEM_CONTROL && sp->MinorFunction == IRP_MN_USER_FS_REQUEST,
                  "send a user FS request, patched from the device control IRP");
            if (sp->Parameters.DeviceIoControl.IoControlCode == TEST_LOCK_VOLUME) {
                v->Locks++;
                check(v->Flushes == v->Locks, "flush the same volume before every lock attempt");
                v->Locked = v->Locks > v->Refuse;
                if (!v->Locked) {
                    volumeIos->Status = STATUS_ACCESS_DENIED;
                }
            } else if (sp->Parameters.DeviceIoControl.IoControlCode == TEST_UNLOCK_VOLUME) {
                check(v->Locked && v->Dismounts == 1 && ejectFlushes > 0,
                      "unlock the still-open volume after dismount and cache flush");
                v->Unlocks++;
                v->Locked = 0;
            } else {
                check(volumes[0].Locked + volumes[1].Locked == volumesExpected,
                      "dismount only after every opened volume is locked");
                v->Dismounts++;
                if (v->DismountRefused) {
                    volumeIos->Status = STATUS_NOT_SUPPORTED;
                }
            }
        }
        return STATUS_PENDING;
    }
    if (Device == &storageHost) {
        check(Irp == &storageHostIrp && sp->FileObject == &storageHostFile && storageHostFile.References == 1,
              "query a referenced host control device");
        if (storageService == 1) return STATUS_INVALID_DEVICE_REQUEST;
        *(STORAGE_UPDATE *)storageHostOutput = StorageUpdate;
        storageHostStatus->Information = sizeof(STORAGE_UPDATE);
        return STATUS_SUCCESS;
    }
    CheckNativeDiskContext();
    check(Irp == &diskIrp, "send the built request");
    if (CdOfDevice(Device) != NULL) {
        TEST_CD *c = CdOfDevice(Device);
        PSCSI_ADDRESS a = (PSCSI_ADDRESS)diskOutput;

        check(Device == &c->Dev && diskCode == IOCTL_SCSI_GET_ADDRESS && sp->FileObject == &c->File,
              "the CD device's address asked with its file");
        cdAddressReads++;
        if (cdPullOnAddress) {
            cdPullOnAddress = 0;
            Detach(&hostA);
        }
        a->Length = sizeof(*a);
        a->PortNumber = c->Port;
        a->PathId = 0;
        a->TargetId = c->Target;
        a->Lun = 0;
        diskIos->Information = c->AddressBytes;
        return c->AddressStatus;
    }
    if (diskCode == IOCTL_DISK_GET_DRIVE_GEOMETRY) {
        NTSTATUS st;
        IO_STATUS_BLOCK *geometryIos = diskIos;

        check((Device == &newDisk || Device == &upperDisk) && sp->FileObject == DiskFile(Device),
              "refresh geometry on the addressed disk with its file");
        geometryReads++;
        st = geometryFails ? STATUS_IO_DEVICE_ERROR : ReadGeometryCapacity(addressTarget);
        geometryCurrent = NT_SUCCESS(st);
        geometryIos->Information = geometryCurrent ? sizeof(DISK_GEOMETRY) - geometryShort : 0;
        if (geometryPull) {
            Detach(&hostA);
        }
        return st;
    }
    if (diskCode == IOCTL_DISK_GET_PARTITION_INFO) {
        PPARTITION_INFORMATION part = (PPARTITION_INFORMATION)diskOutput;

        check((Device == &numberedDisk || Device == &numberedFs) &&
              sp->FileObject == &numberedFile && numberedFile.References == 1,
              "refresh the same referenced numbered partition");
        if (Device == &numberedFs) {
            partFsReads++;
            return STATUS_INVALID_PARAMETER;
        }
        partReads++;
        nativePartStart = STICK_START;
        part->PartitionNumber = partZeroNumber ? 0 : 1;
        if (partReply == PartWrongNumber) {
            part->PartitionNumber = 2;
        }
        part->StartingOffset.QuadPart = 512 * (STICK_START + (partReply == PartWrongStart));
        part->PartitionLength.QuadPart = 512 * (STICK_LENGTH - (partReply == PartWrongLength));
        part->PartitionType = (UCHAR)(partReply == PartWrongType ? PARTITION_IFS : PARTITION_HUGE);
        part->RecognizedPartition = (BOOLEAN)(partReply != PartUnrecognized);
        diskIos->Information = sizeof(*part) - (partReply == PartShort);
        if (partReply == PartPull || partReply == PartNewMedium) {
            Detach(&hostA);
            if (partReply == PartNewMedium) {
                Attach(&hostA, 1, RDCUCL_OK, RDCUCL_OK);
            }
        }
        return STATUS_SUCCESS;
    }
    if (diskCode == IOCTL_SCSI_GET_ADDRESS) {
        PSCSI_ADDRESS a = (PSCSI_ADDRESS)diskOutput;

        check(sp->FileObject == (Device == &newDisk ? &newFile : &nativeFile), "address request keeps its file");
        addressReads++;
        a->Length = addressLength;
        a->PortNumber = (UCHAR)layoutPort;
        a->PathId = addressPath;
        a->TargetId = addressTarget;
        a->Lun = addressLun;
        diskIos->Information = addressBytes;
        if (failLayoutAlloc) {
            failAlloc = 1;
            failLayoutAlloc = 0;
        }
        return inEjectThread && Device == &newDisk && ejectAddressStatus != STATUS_SUCCESS ?
               ejectAddressStatus : addressStatus;
    }
    if (diskCode == IOCTL_DISK_GET_DRIVE_LAYOUT) {
        PDRIVE_LAYOUT_INFORMATION layout = (PDRIVE_LAYOUT_INFORMATION)diskOutput;
        PPARTITION_INFORMATION e = layout->PartitionEntry;
        PFILE_OBJECT file = DiskFile(Device);
        UNICODE_STRING version;

        check(file != NULL && sp->FileObject == file, "layout request keeps its file");
        layoutReads++;
        RtlInitUnicodeString(&version, ntVersion);
        /* Model the stale-geometry replug unless the layout can answer independently. */
        if (!geometryFails && !geometryCurrent && file != NULL &&
            WEqualStr(&file->DeviceObject->DriverObject->DriverName, "\\Driver\\Scsidisk") &&
            (WEqualStr(&version, "3.1") || WEqualStr(&version, "3.10"))) {
            diskIos->Information = 0;
            return STATUS_INVALID_PARAMETER;
        }
        memset(e, 0, 4 * sizeof(*e));
        layout->PartitionCount = layoutInvalid ? 5 : 4;
        e[0].PartitionNumber = 1;
        e[0].RecognizedPartition = TRUE;
        e[0].PartitionType = PARTITION_FAT_16;
        e[1].PartitionNumber = 2;
        e[1].RecognizedPartition = TRUE;
        e[1].PartitionType = 0x05;
        e[2].PartitionNumber = 3;
        e[2].RecognizedPartition = TRUE;
        e[2].PartitionType = PARTITION_IFS;
        e[3].PartitionNumber = 4;
        e[3].PartitionType = PARTITION_HUGE;
        if (inEjectThread) {
            e[3].PartitionType = PARTITION_ENTRY_UNUSED;
            if (ejectRawPartition) {
                e[2].PartitionType = PARTITION_ENTRY_UNUSED;
                e[3].PartitionType = 0x83;
            }
            if (ejectLayoutStatus != STATUS_SUCCESS) {
                return ejectLayoutStatus;
            }
        }
        diskIos->Information = FIELD_OFFSET(DRIVE_LAYOUT_INFORMATION, PartitionEntry) + 4 * sizeof(*e);
        switch (layoutReply) {
        case LayoutFromFirstScan:
        case LayoutAfterPlaceholder:
            if (nativeCapacity != STICK_LAST ||
                (layoutReply == LayoutFromFirstScan && nativePartStart != STICK_START)) {
                memset(e, 0, 4 * sizeof(*e));
                break;
            }
            layout->PartitionCount = 1;
            diskIos->Information = FIELD_OFFSET(DRIVE_LAYOUT_INFORMATION, PartitionEntry) + sizeof(*e);
            memset(e, 0, sizeof(*e));
            e[0].PartitionNumber = nativePartStart == STICK_START ? 1 : 0;
            e[0].StartingOffset.QuadPart = 512 * STICK_START;
            e[0].PartitionLength.QuadPart = 512 * STICK_LENGTH;
            e[0].PartitionType = PARTITION_HUGE;
            e[0].RecognizedPartition = TRUE;
            break;
        case LayoutShortReply:
            diskIos->Information = FIELD_OFFSET(DRIVE_LAYOUT_INFORMATION, PartitionEntry) - 1;
            break;
        case LayoutLongReply:
            diskIos->Information += 128 * sizeof(*e);
            break;
        case LayoutNumberZero:
            e[0].PartitionNumber = 0;
            break;
        case LayoutUnnumbered:
            e[1].PartitionNumber = 0;
            e[2].PartitionNumber = 0;
            e[2].StartingOffset.QuadPart = 512 * STICK_START;
            e[2].PartitionLength.QuadPart = 512 * STICK_LENGTH;
            break;
        case LayoutUnsupported:
            e[0].PartitionType = e[2].PartitionType = 0x83;
            break;
        case LayoutEmpty:
            layout->PartitionCount = 0;
            diskIos->Information = FIELD_OFFSET(DRIVE_LAYOUT_INFORMATION, PartitionEntry);
            break;
        case LayoutWhole:
        case LayoutWholeFat:
        case LayoutWholeHuge:
        case LayoutWholeOffset:
        case LayoutWholeHidden:
        case LayoutWholeBoot:
        case LayoutWholeZeroLength:
        case LayoutWholeNegativeLength:
        case LayoutWholeMultiple:
        case LayoutWholeFat12:
        case LayoutNumberedFat12:
            layout->PartitionCount = layoutReply == LayoutWholeMultiple ? 2 : 1;
            memset(e, 0, 2 * sizeof(*e));
            e[0].PartitionLength.QuadPart = 512 * 2880;
            switch (layoutReply) {
            case LayoutWholeFat:
            case LayoutWholeHuge:
            case LayoutNumberedFat12:
                e[0].PartitionNumber = 1;
                e[0].RecognizedPartition = TRUE;
                break;
            }
            switch (layoutReply) {
            case LayoutWholeFat: e[0].PartitionType = PARTITION_FAT_16; break;
            case LayoutWholeHuge: e[0].PartitionType = PARTITION_HUGE; break;
            case LayoutWholeOffset: e[0].StartingOffset.QuadPart = 512; break;
            case LayoutWholeHidden: e[0].HiddenSectors = 1; break;
            case LayoutWholeBoot: e[0].BootIndicator = TRUE; break;
            case LayoutWholeZeroLength: e[0].PartitionLength.QuadPart = 0; break;
            case LayoutWholeNegativeLength: e[0].PartitionLength.QuadPart = -512; break;
            case LayoutWholeFat12:
            case LayoutNumberedFat12: e[0].PartitionType = PARTITION_FAT_12; break;
            }
            diskIos->Information = FIELD_OFFSET(DRIVE_LAYOUT_INFORMATION, PartitionEntry) +
                                   layout->PartitionCount * sizeof(*e);
            break;
        }
        if (pullDuringLayout) {
            Detach(&hostA);
            if (partReply == PartNewMediumBeforeOpen) {
                Attach(&hostA, 1, RDCUCL_OK, RDCUCL_OK);
            }
        }
        return STATUS_SUCCESS;
    }
    diskRequestFile = DiskFile(Device);
    check(diskCode == IOCTL_DISK_FIND_NEW_DEVICES && diskRequestFile != NULL && sp->FileObject == diskRequestFile,
          "send the scan to the class disk stack with the referenced file object");
    if (diskRequestFile == NULL) {
        diskRequestFile = &nativeFile;
    }
    diskSends++;
    if (diskPending) {
        return STATUS_PENDING;
    }
    CompleteDisk();
    return diskStatus;
}

/* ------------------------------------------------------------------ */
/* The unit core of the test                                          */
/* ------------------------------------------------------------------ */

struct _RDCUMS_UNIT {
    RDCUCL_HOST *Host;
    RDCUMS_INST *Inst;
    UCHAR Number;
    UCHAR Ready;
    UCHAR Prepared;
    UCHAR Type;
    UCHAR InsertNext;           /* the reader gets a card on its next poll */
    UCHAR ChangeNext;           /* its next media work tells of a new medium */
    UCHAR Gone;                 /* its requests are answered as of a device gone */
    UCHAR Attention;
    ULONG LastLba;
    ULONG Identity;
    UCHAR Blocks[8][512];
    ULONG Executes;
    ULONG Quiet;
    ULONG Polls;
    ULONG PollMs;
    ULONG Works;
    ULONG Flushes;
    ULONG Writes;
    ULONG WritesAtFlush;
    const IRP *LaterWrite;
    RDCUCL_STATUS FlushStatus;
};

struct RdcuClInst {
    RDCUCL_HOST *Host;
    int Count;
    RDCUMS_UNIT Units[2];
};

static int attaches;
static int detaches;
static int coreWorks;

static void OnExecutor(RDCUMS_UNIT *u, int request, const char *what)
{
    char m[128];

    sprintf(m, "%s made on its instance's executor", what);
    check(u->Host == onExec, m);
    if (request) {
        sprintf(m, "%s made outside the unit core's entries and notices", what);
        check(!inCore && !inNotice, m);
    }
}

void RdcuMsUnitInfo(RDCUMS_UNIT *Unit, RDCUMS_UNIT_INFO *Out)
{
    OnExecutor(Unit, 0, "RdcuMsUnitInfo");
    memset(Out, 0, sizeof(*Out));
    Out->Inst = Unit->Inst;
    Out->Host = Unit->Host;
    Out->Number = Unit->Number;
    Out->Type = Unit->Type;
    Out->Removable = 0x80;
    Out->MediumReady = Unit->Ready;
    Out->Prepared = Unit->Prepared;
    Out->BlockSize = 512;
    Out->LastLba = Unit->LastLba;
    Out->LastLbaLow = Unit->LastLba;
    Out->MediumGen = 1;
    Out->MaxXfer = 65536;
    Out->Identity = Unit->Identity;
    Out->Protocol = 0x50;
#if defined(RDCUMS_WD_UAS)
    if (Unit->Host->Base == &RdcuMsUwClass) {
        Out->Protocol = RDCUMS_PROTOCOL_UAS;
        Out->MaxXfer = 0x200000UL;
    }
#endif
    Out->Gone = Unit->Gone;
    memcpy(Out->Inquiry, "\0\x80\x02\x02\x1f\0\0\0RDCTEST UNITDISK        1.00", 36);
}

static void Answer(RDCUMS_REQ *Req, UCHAR Status, ULONG Moved)
{
    Req->Status = Status;
    Req->ScsiStatus = 0;
    Req->SenseLength = 0;
    Req->Transferred = Moved;
}

void RdcuMsExecute(RDCUMS_INST *Inst, RDCUMS_REQ *Req)
{
    RDCUMS_UNIT *u = Req->Unit;
    ULONG lba, n;

    OnExecutor(u, 1, "RdcuMsExecute");
    check(Inst == u->Inst, "RdcuMsExecute given the unit's instance");
    check(Req->SenseRoom >= 18 && Req->Sense != NULL, "RdcuMsExecute given a sense buffer of 18 bytes or more");
    u->Executes++;
    if (Req->Flags & RDCUMS_RQ_QUIET) {
        u->Quiet++;
    }
    if (u->Gone) {
        Answer(Req, RDCUMS_S_NO_DEVICE, 0);
        return;
    }
    if (u->Attention && !(Req->Flags & RDCUMS_RQ_QUIET)) {
        u->Attention = 0;
        Answer(Req, RDCUMS_S_ERROR | RDCUMS_S_SENSE_VALID, 0);
        memset(Req->Sense, 0, 18);
        Req->Sense[0] = 0x70;
        Req->Sense[2] = 0x06;
        Req->Sense[7] = 10;
        Req->Sense[12] = 0x28;
        Req->ScsiStatus = 2;
        Req->SenseLength = 18;
        return;
    }
    lba = ((ULONG)Req->Cdb[2] << 24) | ((ULONG)Req->Cdb[3] << 16) | ((ULONG)Req->Cdb[4] << 8) | Req->Cdb[5];
    n = ((ULONG)Req->Cdb[7] << 8) | Req->Cdb[8];
    switch (Req->Cdb[0]) {
    case 0x25:
        if (Req->DataLength < 8 || Req->Direction != RDCUMS_DIR_IN) {
            Answer(Req, RDCUMS_S_ERROR, 0);
            return;
        }
        ((UCHAR *)Req->Data)[0] = (UCHAR)(u->LastLba >> 24);
        ((UCHAR *)Req->Data)[1] = (UCHAR)(u->LastLba >> 16);
        ((UCHAR *)Req->Data)[2] = (UCHAR)(u->LastLba >> 8);
        ((UCHAR *)Req->Data)[3] = (UCHAR)u->LastLba;
        memcpy((UCHAR *)Req->Data + 4, "\0\0\x02\0", 4);
        Answer(Req, RDCUMS_S_SUCCESS, 8);
        return;
    case 0x28:      /* READ(10) */
        if (lba + n > 8 || Req->DataLength < n * 512 || Req->Direction != RDCUMS_DIR_IN) {
            Answer(Req, RDCUMS_S_ERROR, 0);
            return;
        }
        memcpy(Req->Data, u->Blocks[lba], n * 512);
        Answer(Req, RDCUMS_S_SUCCESS, n * 512);
        return;
    case 0x2A:      /* WRITE(10) */
        if (lba + n > 8 || Req->DataLength < n * 512 || Req->Direction != RDCUMS_DIR_OUT) {
            Answer(Req, RDCUMS_S_ERROR, 0);
            return;
        }
        memcpy(u->Blocks[lba], Req->Data, n * 512);
        u->Writes++;
        Answer(Req, RDCUMS_S_SUCCESS, n * 512);
        return;
    case 0xC1:      /* the test's: a check condition with sense data */
        memset(Req->Sense, 0, 18);
        Req->Sense[0] = 0x70;
        Req->Sense[2] = 0x03;
        Req->Sense[7] = 10;
        Req->Sense[12] = 0x11;
        Req->Status = RDCUMS_S_ERROR | RDCUMS_S_SENSE_VALID;
        Req->ScsiStatus = 0x02;
        Req->SenseLength = 18;
        Req->Transferred = 0;
        return;
    case 0xC3:      /* the test's: 100 bytes moved, then a check condition */
        memset(Req->Data, 0x5D, 100);
        memset(Req->Sense, 0, 18);
        Req->Sense[0] = 0x70;
        Req->Sense[2] = 0x03;
        Req->Sense[7] = 10;
        Req->Status = RDCUMS_S_ERROR | RDCUMS_S_SENSE_VALID;
        Req->ScsiStatus = 0x02;
        Req->SenseLength = 18;
        Req->Transferred = 100;
        return;
    case 0xC2:      /* the test's: a short read that ended good */
        memset(Req->Data, 0x5C, 100);
        Answer(Req, RDCUMS_S_SUCCESS, 100);
        return;
    default:
        Answer(Req, RDCUMS_S_SUCCESS, 0);
        return;
    }
}

#if defined(RDCUMS_WD_UAS)
static int interleave, engineOpen, engineUsers, engineRecovery, engineDetached, engineCompleted;
static RDCUCL_HOST engineHost;
static RDCUUAS_MU engineMu;
static RDCUMS_XPORT engineXport;
static RDCUUAS_REQ *engineRequest;
static int unitLock;

PVOID RdcuClMemAlloc(ULONG size) { return ExAllocatePoolWithTag(NonPagedPool, size, 0); }
void RdcuClMemFree(PVOID p) { ExFreePool(p); }
RDCUCL_TOKEN RdcuClLock(RDCUCL_HOST *host)
{
    check(host == &hostC && !unitLock, "completion uses the live unit host lock");
    unitLock = 1;
    return NULL;
}
void RdcuClUnlock(RDCUCL_HOST *host, RDCUCL_TOKEN token)
{
    (void)host; (void)token;
    check(unitLock, "unit host lock released once");
    unitLock = 0;
}
void RdcuClEventInit(RDCUCL_HOST *host, RDCUCL_EVENT *ev, ULONG kind)
{ (void)host; (void)kind; memset(ev, 0, sizeof(*ev)); }
void RdcuClEventSet(RDCUCL_HOST *host, RDCUCL_EVENT *ev)
{ (void)host; ev->Storage[0] = ev; }
static RDCUCL_INST *EngineEnter(PVOID ctx)
{
    (void)ctx;
    if (!engineOpen) return NULL;
    engineUsers++;
    return (RDCUCL_INST *)&engineHost;
}
static void EngineLeave(PVOID ctx) { (void)ctx; engineUsers--; }
RDCUCL_STATUS RdcuUasQualification(RDCUCL_INST *inst, ULONG Generation, RDCUUAS_REQ *Control)
{
    (void)inst;
    (void)Generation;
    (void)Control;
    return RDCUCL_E_REFUSED;
}

ULONG RdcuUasWakeGeneration(RDCUCL_INST *inst, ULONG lun)
{
    (void)inst;
    (void)lun;
    return 0;
}

RDCUCL_STATUS RdcuUasSubmit(RDCUCL_INST *inst, RDCUUAS_REQ *req)
{
    check(inst == (RDCUCL_INST *)&engineHost && engineUsers == 1, "submit counted on distinct engine host");
    check(engineRequest == NULL, "one unit command outstanding");
    engineRequest = req;
    return RDCUCL_OK;
}
ULONG RdcuClEventWait(RDCUCL_HOST *host, RDCUCL_EVENT *ev, ULONG ms)
{
    RDCUCL_HOST *was = onExec;
    RDCUUAS_REQ *req;
    (void)ms;
    check(host == &hostC && onExec == &hostC && engineRequest != NULL,
          "unit command waits on its own executor");
    check(slotGate != NULL && !slotGate->Signalled && engineUsers == 0,
          "holder carries the command with the NT gate held, no engine call held across wait");
    /* A separate executor can run recovery while the unit executor waits.
       Then engine Detach supplies the last completion before unit Detach. */
    onExec = &engineHost;
    check(onExec != host && !slotGate->Signalled, "engine recovery runs independently of the held NT gate");
    engineRecovery++;
    engineOpen = 0;
    check(engineUsers == 0, "stop closes admission with no submit outstanding");
    req = engineRequest;
    engineRequest = NULL;
    engineDetached = 1;
    req->SrbStatus = RDCUUAS_SRB_NO_DEVICE;
    req->Complete(req);
    engineCompleted++;
    onExec = was;
    check(ev->Storage[0] != NULL, "engine Detach completes the waiting unit command");
    return RDCUCL_WAIT_SIGNALLED;
}
#endif

RDCUCL_STATUS RdcuMsFlush(RDCUMS_UNIT *Unit)
{
    OnExecutor(Unit, 1, "RdcuMsFlush");
    if (inEjectThread) {
        unsigned i;

        ejectFlushes++;
        for (i = 0; i < sizeof(volumes) / sizeof(volumes[0]); i++) {
            check(!volumes[i].Opened || (volumes[i].Locked && volumes[i].Dismounts == 1),
                  "flush the device cache with every opened volume dismounted and locked");
        }
    }
    Unit->Flushes++;
    Unit->WritesAtFlush = Unit->Writes;
    if (Unit->LaterWrite != NULL) {
        check(!Unit->LaterWrite->Completed, "the later write on another LUN waits its turn");
    }
#if defined(RDCUMS_WD_UAS)
    if (interleave) {
        RDCUMS_XCMD cmd;
        memset(&cmd, 0, sizeof(cmd));
        cmd.CdbLength = 10;
        cmd.Cdb[0] = 0x35;
        engineXport.Command(engineXport.Context, &cmd);
        check(cmd.Status == RDCUMS_S_NO_DEVICE && engineDetached && engineCompleted == 1,
              "waiting command answered by engine Detach before unit Detach");
        engineXport.Command(engineXport.Context, &cmd);
        check(cmd.Status == RDCUMS_S_NO_DEVICE && engineRequest == NULL,
              "later command refused after engine admission closes");
    }
#endif
    return Unit->FlushStatus;
}

RDCUCL_STATUS RdcuMsPrepare(RDCUMS_UNIT *Unit)
{
    OnExecutor(Unit, 1, "RdcuMsPrepare");
    return RDCUCL_OK;
}

RDCUCL_STATUS RdcuMsRemove(RDCUMS_UNIT *Unit)
{
    OnExecutor(Unit, 1, "RdcuMsRemove");
    if (inEjectThread) {
        check(volumes[0].Locked && volumes[1].Locked,
              "the slot executor removes while the eject thread still holds both volume locks");
        ejectWrites = Unit->Writes;
        ejectRemoves++;
        /* The core prepares the unit and leaves it standing until detach. */
        Unit->Prepared = 1;
    }
    return RDCUCL_OK;
}

void RdcuMsSetPoll(RDCUMS_UNIT *Unit, ULONG Ms, ULONG Flags)
{
    (void)Flags;
    OnExecutor(Unit, 0, "RdcuMsSetPoll");
    Unit->PollMs = Ms;
    Unit->Polls++;
}

void RdcuMsSetAttention(RDCUMS_UNIT *Unit)
{
    OnExecutor(Unit, 0, "RdcuMsSetAttention");
    if (modelStick) {
        Unit->Attention = 1;
    }
}

void RdcuMsKeepSense(RDCUMS_UNIT *Unit, const UCHAR *Sense)
{
    (void)Sense;
    OnExecutor(Unit, 0, "RdcuMsKeepSense");
}

void RdcuMsUnitWork(RDCUMS_UNIT *Unit)
{
    OnExecutor(Unit, 1, "RdcuMsUnitWork");
    Unit->Works++;
    if (Unit->InsertNext && Unit->PollMs != 0) {
        Unit->InsertNext = 0;
        Unit->Ready = 1;
        Unit->ChangeNext = 1;
    }
    if (Unit->ChangeNext) {
        Unit->ChangeNext = 0;
        if (Unit->Host == &hostA && Unit->Number == 0) {
            geometryCurrent = 0;
        }
        inNotice = 1;
        RdcuMsNtSide.Changed(Unit->Host, Unit);
        inNotice = 0;
    }
}

static UCHAR attachType;
static ULONG attachIdentity;             /* added to a unit's identity: one no slot has held */

static RDCUCL_STATUS CoreAttach(RDCUCL_HOST *host, RDCUCL_DEV *dev, ULONG ifn, RDCUCL_INST **inst)
{
    RDCUCL_INST *i;
    int k;

    (void)dev;
    (void)ifn;
    check(onExec == host, "Attach on its instance's executor");
    check(slotGate != NULL && !slotGate->Signalled, "Attach: slot layer gate held");
    i = (RDCUCL_INST *)calloc(1, sizeof(*i));
    i->Host = host;
    inCore = 1;
    for (k = 0; k < host->UnitsToArrive && k < 2; k++) {
        RDCUMS_UNIT *u = &i->Units[k];
        u->Host = host;
        u->Inst = i;
        u->Number = (UCHAR)k;
        u->Type = attachType;
        u->Ready = (UCHAR)!emptyReader;
        u->LastLba = modelStick ? STICK_LAST : 7;
        if (modelStick) {
            UCHAR *entry = u->Blocks[0] + 446;
            entry[4] = 0x06;
            entry[8] = (UCHAR)STICK_START;
            entry[12] = (UCHAR)(STICK_LENGTH & 0xFF);
            entry[13] = (UCHAR)((STICK_LENGTH >> 8) & 0xFF);
            entry[14] = (UCHAR)(STICK_LENGTH >> 16);
            u->Blocks[0][510] = 0x55;
            u->Blocks[0][511] = 0xAA;
        }
        u->Identity = (ULONG)(((host == &hostA) ? 0x100 : (host == &hostB) ? 0x200 : 0x300) + k) + attachIdentity;
        i->Count++;
        inNotice = 1;
        RdcuMsNtSide.Arrived(host, u);
        inNotice = 0;
    }
    if (host->AttachAnswer != RDCUCL_OK) {
        for (k = 0; k < i->Count; k++) {
            inNotice = 1;
            RdcuMsNtSide.Left(host, &i->Units[k]);
            inNotice = 0;
        }
        inCore = 0;
        free(i);
        return host->AttachAnswer;
    }
    inCore = 0;
    *inst = i;
    host->Inst = i;
    return RDCUCL_OK;
}

static RDCUCL_INST *keepDetached;

static void CoreDetach(RDCUCL_INST *inst)
{
    int k;

    check(onExec == inst->Host, "Detach on its instance's executor");
    check(slotGate != NULL && !slotGate->Signalled, "Detach: slot layer gate held");
    inCore = 1;
    for (k = 0; k < inst->Count; k++) {
        inNotice = 1;
        RdcuMsNtSide.Left(inst->Host, &inst->Units[k]);
        inNotice = 0;
    }
    inCore = 0;
    inst->Host->Inst = NULL;
    if (inst != keepDetached) {
        free(inst);
    }
}

static int workNotices;              /* TWork makes a medium change notice of its first unit */

static ULONG CoreWork(RDCUCL_INST *inst, ULONG *nb)
{
    (void)nb;
    check(onExec == inst->Host, "Work on its instance's executor");
    check(slotGate != NULL && !slotGate->Signalled, "Work: slot layer gate held");
    if (workNotices && inst->Count > 0) {
        inCore = 1;
        inNotice = 1;
        RdcuMsNtSide.Changed(inst->Host, &inst->Units[0]);
        inNotice = 0;
        inCore = 0;
    }
    return RDCUCL_WORK_IDLE;
}

/* Separate entries make routing to the wrong base observable. */
static int readerAttaches, readerDetaches, readerWorks;

static RDCUCL_STATUS TAttach(RDCUCL_HOST *host, RDCUCL_DEV *dev, ULONG ifn, RDCUCL_INST **inst)
{
    attaches++;
    return CoreAttach(host, dev, ifn, inst);
}

static void TDetach(RDCUCL_INST *inst)
{
    detaches++;
    CoreDetach(inst);
}

static ULONG TWork(RDCUCL_INST *inst, ULONG *nb)
{
    coreWorks++;
    return CoreWork(inst, nb);
}

static RDCUCL_STATUS RAttach(RDCUCL_HOST *host, RDCUCL_DEV *dev, ULONG ifn, RDCUCL_INST **inst)
{
    readerAttaches++;
    return CoreAttach(host, dev, ifn, inst);
}

static void RDetach(RDCUCL_INST *inst)
{
    readerDetaches++;
    CoreDetach(inst);
}

static ULONG RWork(RDCUCL_INST *inst, ULONG *nb)
{
    readerWorks++;
    return CoreWork(inst, nb);
}

static void RResetBegin(RDCUCL_INST *inst) { (void)inst; }
static RDCUCL_STATUS RResetRestore(RDCUCL_INST *inst) { (void)inst; return RDCUCL_OK; }
static void RResetEnd(RDCUCL_INST *inst, RDCUCL_STATUS result) { (void)inst; (void)result; }
static ULONG RSuspend(RDCUCL_INST *inst) { (void)inst; return RDCUCL_SUSPEND_QUIET; }
static RDCUCL_STATUS RResume(RDCUCL_INST *inst, ULONG hint) { (void)inst; (void)hint; return RDCUCL_OK; }

static void TResetBegin(RDCUCL_INST *inst)
{
    (void)inst;
}

static RDCUCL_STATUS TResetRestore(RDCUCL_INST *inst)
{
    (void)inst;
    return RDCUCL_OK;
}

static void TResetEnd(RDCUCL_INST *inst, RDCUCL_STATUS result)
{
    (void)inst;
    (void)result;
}

static const RDCUCL_MATCH TMatch[1] = { { RDCUCL_MATCH_CLASS, 0x08, 0, 0, 0, 0, 0 } };
static const RDCUCL_SETTING TSettings[1] = { { "RdcUsbStorageMaxTransferKB", 0, 0, 0xFFFFFFFFUL } };
const RDCUCL_CLASS RdcuMsClass = {
    RDCUCL_CONTRACT_VERSION, "storage", TMatch, 1, TSettings, 1,
    TAttach, TDetach, TWork, NULL, TResetBegin, TResetRestore, TResetEnd, NULL, NULL
};

static const RDCUCL_MATCH RMatch[] = {
    { RDCUCL_MATCH_CLASS | RDCUCL_MATCH_VENDOR | RDCUCL_MATCH_PRODUCT, 0xFF, 0, 0, 0, 0x0BDA, 0x0129 }
};
const RDCUCL_CLASS RdcuRtsxClass = {
    RDCUCL_CONTRACT_VERSION, "reader", RMatch, 1, NULL, 0,
    RAttach, RDetach, RWork, NULL, RResetBegin, RResetRestore, RResetEnd, RSuspend, RResume
};

#if defined(RDCUMS_WD_UAS)
static int uasAttaches, uasDetaches, uasWorks;
static RDCUCL_STATUS UAttach(RDCUCL_HOST *h, RDCUCL_DEV *d, ULONG n, RDCUCL_INST **i)
{
    uasAttaches++;
    return CoreAttach(h, d, n, i);
}
static void UDetach(RDCUCL_INST *i)
{
    uasDetaches++;
    CoreDetach(i);
}
static ULONG UWork(RDCUCL_INST *i, ULONG *n)
{
    uasWorks++;
    return CoreWork(i, n);
}
const RDCUCL_CLASS RdcuMsUwClass = {
    RDCUCL_CONTRACT_VERSION, "uas-units", NULL, 0, NULL, 0,
    UAttach, UDetach, UWork, NULL, NULL, NULL, NULL, NULL, NULL
};
#endif

/* ------------------------------------------------------------------ */
/* Requests                                                           */
/* ------------------------------------------------------------------ */

static PDEVICE_OBJECT port;
static DRIVER_OBJECT driver;
static DRIVER_OBJECT classDriver;
static DEVICE_OBJECT classDev, cdDev, tapeDev, deadDev;
static VPB mounted;
static IRP irp;
static SCSI_REQUEST_BLOCK srb;
static UCHAR senseBuf[32];
static UCHAR dataBuf[4096];
static MDL mdl;

/* A request on dev, the side's answer; *taken whether it was the side's. */
static NTSTATUS Send(PDEVICE_OBJECT dev, UCHAR major, int *taken)
{
    long s;

    irp.CurrentLocation = 2;
    irp.StackCount = 3;
    irp.Stack[1].MajorFunction = major;
    irp.Stack[1].DeviceObject = dev;
    *taken = -1;
    s = RdcuMsNtSide.Request(dev, &irp, taken);
    return (NTSTATUS)s;
}

static void NewIrp(void)
{
    memset(&irp, 0, sizeof(irp));
    irp.IoStatus.Status = 0x12345;
    irp.IoStatus.Information = 0xABCD;
}

/* An SRB for target t, function f, CDB of n bytes, data of len bytes in
   the MDL at its start, the flags given, an 18-byte sense buffer; the
   class driver's device classDev above. */
static void NewSrb(UCHAR f, UCHAR t, const UCHAR *cdb, UCHAR n, ULONG len, ULONG flags)
{
    NewIrp();
    memset(&srb, 0, sizeof(srb));
    memset(senseBuf, 0xEE, sizeof(senseBuf));
    srb.Length = sizeof(srb);
    srb.Function = f;
    srb.TargetId = t;
    srb.CdbLength = n;
    if (cdb != NULL) {
        memcpy(srb.Cdb, cdb, n > 16 ? 16 : n);
    }
    srb.DataTransferLength = len;
    srb.SrbFlags = flags;
    srb.SenseInfoBuffer = senseBuf;
    srb.SenseInfoBufferLength = 18;
    srb.TimeOutValue = 10;
    mdl.StartVa = dataBuf;
    mdl.ByteOffset = 0;
    mdl.ByteCount = sizeof(dataBuf);
    mdl.Mapped = dataBuf;
    irp.MdlAddress = (len != 0) ? &mdl : NULL;
    srb.DataBuffer = (len != 0) ? dataBuf : NULL;
    irp.Stack[1].Parameters.Scsi.Srb = &srb;
    irp.Stack[2].DeviceObject = &classDev;
}

static NTSTATUS SendSrbIrp(PIRP request)
{
    int taken;
    NTSTATUS s;

    request->CurrentLocation = 2;
    request->StackCount = 3;
    request->Stack[1].MajorFunction = IRP_MJ_SCSI;
    request->Stack[1].DeviceObject = port;
    s = (NTSTATUS)RdcuMsNtSide.Request(port, request, &taken);
    check(taken == 1, "an SRB on the port is the side's");
    return s;
}

static NTSTATUS SendSrb(void)
{
    return SendSrbIrp(&irp);
}

/* An SRB queued, then answered at the side's next turn. */
static NTSTATUS SrbTurn(void)
{
    NTSTATUS s = SendSrb();

    check(s == STATUS_PENDING && irp.Pending && srb.SrbStatus == SRB_STATUS_PENDING && irp.Completed == 0,
          "an SRB to a slot is pending, marked so, until the side's turn");
    Turn();
    check(irp.Completed == 1, "the SRB is completed once at the side's turn");
    return irp.IoStatus.Status;
}

static NTSTATUS Ioctl(ULONG code, PVOID buf, ULONG in, ULONG out)
{
    int taken;
    NTSTATUS s;

    NewIrp();
    irp.AssociatedIrp.SystemBuffer = buf;
    irp.Stack[1].Parameters.DeviceIoControl.IoControlCode = code;
    irp.Stack[1].Parameters.DeviceIoControl.InputBufferLength = in;
    irp.Stack[1].Parameters.DeviceIoControl.OutputBufferLength = out;
    s = Send(port, IRP_MJ_DEVICE_CONTROL, &taken);
    check(taken == 1 && irp.Completed == 1 && irp.IoStatus.Status == s,
          "a device control on the port is the side's, completed once with its status");
    return s;
}

static void Attach(RDCUCL_HOST *h, int units, RDCUCL_STATUS answer, RDCUCL_STATUS want)
{
    RDCUCL_INST *inst = NULL;
    RDCUCL_STATUS s;

    h->Base = &RdcuMsClass;
    h->UnitsToArrive = units;
    h->AttachAnswer = answer;
    onExec = h;
    s = NtCls()->Attach(h, NULL, 0, &inst);
    onExec = NULL;
    check(s == want, "the class table's Attach answers the unit core's");
    if (s == RDCUCL_OK && h == &hostA) {
        geometryCurrent = 0;
    }
}

static void Detach(RDCUCL_HOST *h)
{
    onExec = h;
    NtCls()->Detach(h->Inst);
    onExec = NULL;
    if (h == &hostA) {
        geometryCurrent = 0;
    }
}

static void RescanInquiry(void)
{
    UCHAR inquiry[512];

    check(Ioctl(IOCTL_SCSI_GET_INQUIRY_DATA, inquiry, 0, sizeof(inquiry)) == STATUS_SUCCESS,
          "Disk can ask the port for inquiry data while the rescan is in flight");
}

static ULONG ReadCapacity(UCHAR Target)
{
    static const UCHAR cap[10] = { 0x25 };

    NewSrb(SRB_FUNCTION_EXECUTE_SCSI, Target, cap, sizeof(cap), 8, SRB_FLAGS_DATA_IN);
    if (SrbTurn() != STATUS_SUCCESS || srb.DataTransferLength != 8) {
        return 0;
    }
    return ((ULONG)dataBuf[0] << 24) | ((ULONG)dataBuf[1] << 16) |
           ((ULONG)dataBuf[2] << 8) | dataBuf[3];
}

static NTSTATUS ReadGeometryCapacity(UCHAR Target)
{
    nativeCapacity = ReadCapacity(Target);
    if (nativeCapacity == 0 && (senseBuf[2] & 0x0F) == 0x06 && senseBuf[12] == 0x28) {
        nativeCapacity = ReadCapacity(Target);
    }
    check(nativeCapacity == (modelStick ? STICK_LAST : 7), "the refreshed disk geometry uses the real capacity");
    return nativeCapacity == 0 ? STATUS_IO_DEVICE_ERROR : STATUS_SUCCESS;
}

static void ScanStickSlots(void)
{
    static const UCHAR tur[6] = { 0 };
    static const UCHAR read[10] = { 0x28, 0, 0, 0, 0, 0, 0, 0, 1, 0 };
    UCHAR target;
    ULONG last, start, executes;

    for (target = 0; target < 4; target++) {
        executes = hostA.Inst->Units[0].Executes;
        NewSrb(SRB_FUNCTION_EXECUTE_SCSI, target, tur, sizeof(tur), 0, 0);
        check(SrbTurn() == STATUS_SUCCESS, "Disk tests the slot's readiness during the rescan");
        check(hostA.Inst->Units[0].Executes == executes + (target == 0),
              "only the populated slot sends TEST UNIT READY to the unit");
        last = ReadCapacity(target);
        check(last == (target == 0 ? STICK_LAST : PLACEHOLDER_LAST),
              "Disk reads real capacity on slot 0 and synthetic capacity on each empty slot");
        NewSrb(SRB_FUNCTION_EXECUTE_SCSI, target, read, sizeof(read), 512, SRB_FLAGS_DATA_IN);
        check(SrbTurn() == STATUS_SUCCESS && dataBuf[450] == 0x06 &&
              dataBuf[510] == 0x55 && dataBuf[511] == 0xAA, "Disk reads an MBR during the rescan");
        start = (ULONG)dataBuf[454] | ((ULONG)dataBuf[455] << 8);
        check(start == (target == 0 ? STICK_START : 2048),
              "Disk reads the real LBA 63 partition and synthetic empty-slot partitions");
        if (target == 0) {
            nativeCapacity = last;
            nativePartStart = start;
        }
    }
}

/* A turn of the side's thread, as the thread makes it. */
static void Turn(void)
{
    inTurn = 1;
    RdcuMsNtTurn();
    inTurn = 0;
}

static int Has(const char *what)
{
    return strstr(logText, what) != NULL;
}

/* ------------------------------------------------------------------ */
/* The tests                                                          */
/* ------------------------------------------------------------------ */

static void TestBegin(void)
{
    const RDCUCL_CLASS *c;
    long s;

    check(strcmp(RdcuMsNtSide.Name, "nt") == 0 && RdcuMsNtSide.Pinned == 1, "the NT side's name, and it pins the image");
    check(RdcuMsNtSide.Arrived != NULL && RdcuMsNtSide.Left != NULL && RdcuMsNtSide.Changed != NULL &&
          RdcuMsNtSide.Begin != NULL && RdcuMsNtSide.Request != NULL && RdcuMsNtSide.Class != NULL,
          "every entry of the NT side's table");

    /* IoCreateDevice's failure other than a name taken */
    failCreate = 1;
    s = RdcuMsNtSide.Begin(&driver, NULL);
    check(s == STATUS_INSUFFICIENT_RESOURCES && devices == 0 && threadRoutine == NULL,
          "Begin: IoCreateDevice's failure returned, no thread made");
    failCreate = 0;

    /* every name taken */
    takenPorts = 64;
    s = RdcuMsNtSide.Begin(&driver, NULL);
    check(s == STATUS_OBJECT_NAME_COLLISION && devices == 0, "Begin: every port number taken");

    /* no thread: the port and its link undone */
    takenPorts = 2;
    failThread = 1;
    s = RdcuMsNtSide.Begin(&driver, NULL);
    check(s == STATUS_INSUFFICIENT_RESOURCES && devices == 0 && linksDeleted == linksMade && linksMade == 1,
          "Begin: no thread, the port device and its link undone");
    free(madeDev);
    failThread = 0;
    linksMade = linksDeleted = 0;

    logText[0] = 0;
    s = RdcuMsNtSide.Begin(&driver, NULL);
    check(s == STATUS_SUCCESS, "Begin succeeds");
    port = madeDev;
    check(port != NULL && WEqual(port->Name, "\\Device\\ScsiPort2"), "the port is the first free number, ScsiPort2");
    check(port->DeviceType == FILE_DEVICE_CONTROLLER, "the port is a controller device");
    check((port->Flags & DO_DIRECT_IO) != 0 && (port->Flags & DO_DEVICE_INITIALIZING) == 0 &&
          port->AlignmentRequirement == FILE_WORD_ALIGNMENT,
          "the port: direct I/O, word alignment, its initializing flag cleared");
    check(linksMade == 1 && WEqual(linkName, "\\DosDevices\\Scsi2:") && WEqual(linkTarget, "\\Device\\ScsiPort2"),
          "the port's link, \\DosDevices\\Scsi2:");
    check(threadRoutine != NULL && closes == 1, "the side's thread made, its handle closed");
    check(Has("rdcumsnp: SCSI port 2 created, 8 slot(s)") &&
          Has("no WDMHOST service in the storage registry path"), "Begin logs a directly loaded port");

    c = NtCls();
    check(c != NULL && c != &RdcuMsClass, "the side's class table is its own");
    check(c->Version == RdcuMsClass.Version && c->Name == RdcuMsClass.Name && c->Match == RdcuMsClass.Match &&
          c->MatchCount == RdcuMsClass.MatchCount && c->Settings == RdcuMsClass.Settings &&
          c->SettingCount == RdcuMsClass.SettingCount, "the class table: the unit core's match and settings");
    check(c->Deferred == RdcuMsClass.Deferred && c->ResetBegin == RdcuMsClass.ResetBegin &&
          c->ResetRestore == RdcuMsClass.ResetRestore && c->ResetEnd == RdcuMsClass.ResetEnd &&
          c->Suspend == RdcuMsClass.Suspend && c->Resume == RdcuMsClass.Resume,
          "the class table: the unit core's reset, deferred and power entries as they are");
    check(c->Attach != RdcuMsClass.Attach && c->Detach != RdcuMsClass.Detach && c->Work != RdcuMsClass.Work,
          "the class table: Attach, Detach and Work the side's");
}

static void TestRequests(void)
{
    static const UCHAR majors[3] = { IRP_MJ_CREATE, IRP_MJ_CLOSE, IRP_MJ_CLEANUP };
    DEVICE_OBJECT other;
    int taken;
    int i;
    NTSTATUS s;

    for (i = 0; i < 3; i++) {
        NewIrp();
        s = Send(port, majors[i], &taken);
        check(taken == 1 && s == STATUS_SUCCESS && irp.IoStatus.Status == STATUS_SUCCESS &&
              irp.IoStatus.Information == 0 && irp.Completed == 1, "an open, close or cleanup of the port succeeds");
    }
    NewIrp();
    s = Send(port, IRP_MJ_READ, &taken);
    check(taken == 1 && s == STATUS_INVALID_DEVICE_REQUEST && irp.Completed == 1, "another request on the port refused");
    NewIrp();
    memset(&other, 0, sizeof(other));
    s = Send(&other, IRP_MJ_CREATE, &taken);
    check(taken == 0 && irp.Completed == 0 && irp.IoStatus.Status == 0x12345,
          "a request on another device is not the side's, left untouched");
}

static void TestSrbFunctions(void)
{
    static const UCHAR ok[] = {
        SRB_FUNCTION_RELEASE_QUEUE, SRB_FUNCTION_FLUSH_QUEUE,
        SRB_FUNCTION_ABORT_COMMAND, SRB_FUNCTION_RESET_BUS, SRB_FUNCTION_RESET_DEVICE,
        SRB_FUNCTION_RELEASE_RECOVERY, SRB_FUNCTION_TERMINATE_IO
    };
    int i;
    NTSTATUS s;

    NewSrb(SRB_FUNCTION_EXECUTE_SCSI, 0, NULL, 6, 0, 0);
    irp.Stack[1].Parameters.Scsi.Srb = NULL;
    s = SendSrb();
    check(s == STATUS_INVALID_PARAMETER && irp.IoStatus.Status == STATUS_INVALID_PARAMETER && irp.Completed == 1,
          "a SCSI request with no SRB refused");

    NewSrb(SRB_FUNCTION_EXECUTE_SCSI, 8, NULL, 6, 0, 0);
    s = SendSrb();
    check(s == STATUS_DEVICE_DOES_NOT_EXIST && srb.SrbStatus == SRB_STATUS_SELECTION_TIMEOUT && irp.Completed == 1,
          "an SRB for a target past the slots: selection timeout");
    NewSrb(SRB_FUNCTION_EXECUTE_SCSI, 0, NULL, 6, 0, 0);
    srb.PathId = 1;
    s = SendSrb();
    check(s == STATUS_DEVICE_DOES_NOT_EXIST && srb.SrbStatus == SRB_STATUS_SELECTION_TIMEOUT, "an SRB for path 1");
    NewSrb(SRB_FUNCTION_EXECUTE_SCSI, 0, NULL, 6, 0, 0);
    srb.Lun = 1;
    s = SendSrb();
    check(s == STATUS_DEVICE_DOES_NOT_EXIST && srb.SrbStatus == SRB_STATUS_SELECTION_TIMEOUT, "an SRB for LUN 1");

    NewSrb(SRB_FUNCTION_CLAIM_DEVICE, 0, NULL, 0, 0, 0);
    s = SendSrb();
    check(s == STATUS_SUCCESS && srb.SrbStatus == SRB_STATUS_SUCCESS && srb.DataBuffer == (PVOID)port &&
          irp.Completed == 1, "a claim succeeds and gives the port device");
    NewSrb(SRB_FUNCTION_CLAIM_DEVICE, 0, NULL, 0, 0, 0);
    s = SendSrb();
    check(s == STATUS_DEVICE_BUSY && srb.SrbStatus == SRB_STATUS_BUSY, "a second claim of a slot: busy");
    NewSrb(SRB_FUNCTION_RELEASE_DEVICE, 0, NULL, 0, 0, 0);
    s = SendSrb();
    check(s == STATUS_SUCCESS && srb.SrbStatus == SRB_STATUS_SUCCESS, "a release succeeds");
    NewSrb(SRB_FUNCTION_CLAIM_DEVICE, 0, NULL, 0, 0, 0);
    s = SendSrb();
    check(s == STATUS_SUCCESS, "a claim after the release succeeds");
    NewSrb(SRB_FUNCTION_ATTACH_DEVICE, 1, NULL, 0, 0, 0);
    s = SendSrb();
    check(s == STATUS_SUCCESS && srb.DataBuffer == (PVOID)port, "an attach of slot 1 claims it");
    NewSrb(SRB_FUNCTION_REMOVE_DEVICE, 1, NULL, 0, 0, 0);
    s = SendSrb();
    check(s == STATUS_SUCCESS, "a removal of slot 1 releases it");

    for (i = 0; i < (int)sizeof(ok); i++) {
        NewSrb(ok[i], 2, NULL, 0, 0, 0);
        s = SendSrb();
        check(s == STATUS_SUCCESS && srb.SrbStatus == SRB_STATUS_SUCCESS && irp.Completed == 1 && !irp.Pending,
              "the queue, abort, reset and terminate functions answered at once");
    }
    NewSrb(SRB_FUNCTION_IO_CONTROL, 2, NULL, 0, 0, 0);
    s = SendSrb();
    check(s == STATUS_INVALID_DEVICE_REQUEST && srb.SrbStatus == SRB_STATUS_INVALID_REQUEST,
          "another function refused");
}

static void TestCacheSrbs(void)
{
    static const UCHAR write10[10] = { 0x2A, 0, 0, 0, 0, 0, 0, 0, 1, 0 };
    static const UCHAR functions[] = { SRB_FUNCTION_FLUSH, SRB_FUNCTION_SHUTDOWN };
    RDCUMS_UNIT *u;
    IRP pendingWrite, cache;
    SCSI_REQUEST_BLOCK writeSrb, cacheSrb;
    ULONG writes, flushes;
    unsigned i;
    NTSTATUS s;

    Attach(&hostA, 1, RDCUCL_OK, RDCUCL_OK);
    u = &hostA.Inst->Units[0];
    for (i = 0; i < sizeof(functions); i++) {
        writes = u->Writes;
        flushes = u->Flushes;

        NewSrb(SRB_FUNCTION_EXECUTE_SCSI, 0, write10, 10, 512, SRB_FLAGS_DATA_OUT);
        pendingWrite = irp;
        writeSrb = srb;
        pendingWrite.Stack[1].Parameters.Scsi.Srb = &writeSrb;
        check(SendSrbIrp(&pendingWrite) == STATUS_PENDING && pendingWrite.Pending,
              "the earlier write is accepted");

        NewSrb(functions[i], 0, NULL, 0, 0, 0);
        cache = irp;
        cacheSrb = srb;
        cache.Stack[1].Parameters.Scsi.Srb = &cacheSrb;
        irqlNow = DISPATCH_LEVEL;
        s = SendSrbIrp(&cache);
        check(irqlNow == DISPATCH_LEVEL, "cache dispatch preserves the caller's IRQL");
        irqlNow = PASSIVE_LEVEL;
        check(s == STATUS_PENDING && cache.Pending && cacheSrb.SrbStatus == SRB_STATUS_PENDING,
              "cache SRB pends at dispatch level");

        NewSrb(SRB_FUNCTION_EXECUTE_SCSI, 0, write10, 10, 512, SRB_FLAGS_DATA_OUT);
        check(SendSrb() == STATUS_PENDING && irp.Pending, "a later write is still accepted");
        check(!pendingWrite.Completed && !cache.Completed && !irp.Completed &&
              u->Writes == writes && u->Flushes == flushes, "the side has yet to run any request");

        Turn();
        check(u->WritesAtFlush == writes + 1 && u->Writes == writes + 2 && u->Flushes == flushes + 1,
              "the unit flush runs once, after the first write and before the later write");
        check(pendingWrite.Completed == 1 && writeSrb.SrbStatus == SRB_STATUS_SUCCESS &&
              irp.Completed == 1 && srb.SrbStatus == SRB_STATUS_SUCCESS,
              "both writes complete successfully once");
        check(cache.Completed == 1 && cacheSrb.SrbStatus == SRB_STATUS_SUCCESS &&
              cache.IoStatus.Status == STATUS_SUCCESS && cache.IoStatus.Information == 0,
              "the cache SRB completes successfully once after its flush");
    }

    writes = u->Writes;
    NewSrb(SRB_FUNCTION_EXECUTE_SCSI, 0, write10, 10, 512, SRB_FLAGS_DATA_OUT);
    check(SrbTurn() == STATUS_SUCCESS && u->Writes == writes + 1,
          "a write submitted after the shutdown SRB completed still reaches the unit");

    u->FlushStatus = RDCUCL_E_IO;
    RdcuClUtLevel = RDCUCL_UT_ERR;
    logText[0] = 0;
    NewSrb(SRB_FUNCTION_FLUSH, 0, NULL, 0, 0, 0);
    check(SrbTurn() == STATUS_IO_DEVICE_ERROR && srb.SrbStatus == SRB_STATUS_ERROR &&
          Has("disk 0 cache flush failed"), "a failed device flush fails the SRB and logs at error level");

    NewSrb(SRB_FUNCTION_SHUTDOWN, 0, NULL, 0, 0, 0);
    failAlloc = 1;
    check(SendSrb() == STATUS_INSUFFICIENT_RESOURCES && irp.Completed == 1 && !irp.Pending,
          "a cache SRB that cannot be queued fails at once");
    u->FlushStatus = RDCUCL_E_GONE;
    logText[0] = 0;
    NewSrb(SRB_FUNCTION_FLUSH, 0, NULL, 0, 0, 0);
    check(SrbTurn() == STATUS_DEVICE_DOES_NOT_EXIST && srb.SrbStatus == SRB_STATUS_SELECTION_TIMEOUT &&
          !Has("cache flush failed"), "a device lost during the flush reports removal without an error log");

    RdcuClUtLevel = RDCUCL_UT_INFO;
    logText[0] = 0;
    NewSrb(SRB_FUNCTION_FLUSH, 0, NULL, 0, 0, 0);
    flushes = u->Flushes;
    check(SendSrb() == STATUS_PENDING && irp.Pending && !irp.Completed && u->Flushes == flushes,
          "the flush is still pending when removal starts");
    Detach(&hostA);
    check(hostA.Inst == NULL && !irp.Completed, "removal finishes before the queued flush runs");
    Turn();
    check(irp.Completed == 1 && irp.IoStatus.Status == STATUS_DEVICE_DOES_NOT_EXIST &&
          irp.IoStatus.Information == 0 && srb.SrbStatus == SRB_STATUS_SELECTION_TIMEOUT &&
          Has("disk 0 cache flush failed for SRB function 08, status 0a"),
          "the pending flush completes once with device-gone and an informational diagnostic");
}

static void TestCacheTwoUnits(void)
{
    static const UCHAR write10[10] = { 0x2A, 0, 0, 0, 0, 0, 0, 0, 1, 0 };
    RDCUMS_UNIT *u0, *u1;
    IRP first, cache;
    SCSI_REQUEST_BLOCK firstSrb, cacheSrb;

    Attach(&hostA, 2, RDCUCL_OK, RDCUCL_OK);
    u0 = &hostA.Inst->Units[0];
    u1 = &hostA.Inst->Units[1];

    NewSrb(SRB_FUNCTION_EXECUTE_SCSI, 1, write10, 10, 512, SRB_FLAGS_DATA_OUT);
    first = irp;
    firstSrb = srb;
    first.Stack[1].Parameters.Scsi.Srb = &firstSrb;
    check(SendSrbIrp(&first) == STATUS_PENDING, "the write to the second unit is queued");

    NewSrb(SRB_FUNCTION_FLUSH, 1, NULL, 0, 0, 0);
    cache = irp;
    cacheSrb = srb;
    cache.Stack[1].Parameters.Scsi.Srb = &cacheSrb;
    check(SendSrbIrp(&cache) == STATUS_PENDING, "the flush to the second unit is queued");

    NewSrb(SRB_FUNCTION_EXECUTE_SCSI, 0, write10, 10, 512, SRB_FLAGS_DATA_OUT);
    check(SendSrb() == STATUS_PENDING, "the later write to the first unit is queued");
    u1->LaterWrite = &irp;
    u1->FlushStatus = RDCUCL_E_IO;
    Turn();
    check(u1->WritesAtFlush == 1 && u1->Writes == 1 && u1->Flushes == 1 &&
          first.Completed == 1 && firstSrb.SrbStatus == SRB_STATUS_SUCCESS,
          "the flush runs on the second unit after its earlier write");
    check(cache.Completed == 1 && cacheSrb.SrbStatus == SRB_STATUS_ERROR &&
          u0->Flushes == 0 && u0->Writes == 1 && irp.Completed == 1 && srb.SrbStatus == SRB_STATUS_SUCCESS,
          "a failed flush on the second unit leaves the later write to the first unit successful");
    Detach(&hostA);
}

static void TestProbeCache(void)
{
    static const UCHAR functions[] = { SRB_FUNCTION_FLUSH, SRB_FUNCTION_SHUTDOWN };
    RDCUMS_UNIT *u;
    unsigned i;
    NTSTATUS s;
    long livePool;

    check(RdcuMsNtSide.Begin(&driver, NULL) == STATUS_SUCCESS, "the read-only probe port starts");
    port = madeDev;
    check(WEqual(linkName, "\\DosDevices\\RdcMsProbe0:"), "the port has the probe link");
    Attach(&hostA, 1, RDCUCL_OK, RDCUCL_OK);
    u = &hostA.Inst->Units[0];
    livePool = pool;
    for (i = 0; i < sizeof(functions); i++) {
        NewSrb(functions[i], 0, NULL, 0, 0, 0);
        irqlNow = DISPATCH_LEVEL;
        s = SendSrb();
        irqlNow = PASSIVE_LEVEL;
        check(s == STATUS_SUCCESS && srb.SrbStatus == SRB_STATUS_SUCCESS && !irp.Pending &&
              irp.Completed == 1 && irp.IoStatus.Status == STATUS_SUCCESS && irp.IoStatus.Information == 0,
              "the read-only probe answers the cache SRB immediately");
        Turn();
        check(u->Flushes == 0 && pool == livePool && irp.Completed == 1,
              "the probe neither queues nor sends a device flush");
    }
    Detach(&hostA);
}

static void TestSrbRefused(void)
{
    static const UCHAR read10[10] = { 0x28, 0, 0, 0, 0, 0, 0, 0, 1, 0 };
    static const UCHAR cdb16[16] = { 0x28, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0 };
    NTSTATUS s;
    long was = pool;

    NewSrb(SRB_FUNCTION_EXECUTE_SCSI, 2, read10, 0, 0, 0);
    s = SendSrb();
    check(s == STATUS_INVALID_DEVICE_REQUEST && srb.SrbStatus == SRB_STATUS_INVALID_REQUEST && irp.Completed == 1 &&
          !irp.Pending, "an SRB with a CDB of 0 bytes refused, nothing queued");
    NewSrb(SRB_FUNCTION_EXECUTE_SCSI, 2, cdb16, 17, 0, 0);
    s = SendSrb();
    check(s == STATUS_INVALID_DEVICE_REQUEST && srb.SrbStatus == SRB_STATUS_INVALID_REQUEST,
          "an SRB with a CDB of 17 bytes refused");
    NewSrb(SRB_FUNCTION_EXECUTE_SCSI, 2, read10, 10, 512, 0);
    s = SendSrb();
    check(s == STATUS_INVALID_DEVICE_REQUEST && srb.SrbStatus == SRB_STATUS_INVALID_REQUEST && !irp.Pending,
          "data whose direction the flags do not say refused (question 591)");
    NewSrb(SRB_FUNCTION_EXECUTE_SCSI, 2, read10, 10, 512, SRB_FLAGS_DATA_IN | SRB_FLAGS_DATA_OUT);
    s = SendSrb();
    check(s == STATUS_INVALID_DEVICE_REQUEST && srb.SrbStatus == SRB_STATUS_INVALID_REQUEST,
          "data with both direction flags refused");
    NewSrb(SRB_FUNCTION_EXECUTE_SCSI, 2, read10, 10, 512, SRB_FLAGS_DATA_IN);
    srb.DataBuffer = dataBuf + sizeof(dataBuf) - 256;
    s = SendSrb();
    check(s == STATUS_INVALID_DEVICE_REQUEST && srb.SrbStatus == SRB_STATUS_INVALID_REQUEST,
          "data running past its MDL refused");
    NewSrb(SRB_FUNCTION_EXECUTE_SCSI, 2, read10, 10, 512, SRB_FLAGS_DATA_IN);
    srb.DataBuffer = dataBuf - 16;
    s = SendSrb();
    check(s == STATUS_INVALID_DEVICE_REQUEST && srb.SrbStatus == SRB_STATUS_INVALID_REQUEST,
          "data before its MDL refused");
    NewSrb(SRB_FUNCTION_EXECUTE_SCSI, 2, read10, 10, 512, SRB_FLAGS_DATA_IN);
    mdl.Mapped = NULL;
    s = SendSrb();
    check(s == STATUS_INSUFFICIENT_RESOURCES && srb.SrbStatus == SRB_STATUS_ERROR,
          "an MDL that cannot be mapped: an error, no resources");
    NewSrb(SRB_FUNCTION_EXECUTE_SCSI, 2, read10, 10, 512, SRB_FLAGS_DATA_IN);
    failAlloc = 1;
    s = SendSrb();
    check(s == STATUS_INSUFFICIENT_RESOURCES && srb.SrbStatus == SRB_STATUS_ERROR, "no memory for the request");
    failAlloc = 0;
    check(pool == was, "no memory left by a refused SRB");
}

static void TestEmptySlots(void)
{
    static const UCHAR tur[6] = { 0, 0, 0, 0, 0, 0 };
    static const UCHAR inq[6] = { 0x12, 0, 0, 0, 36, 0 };
    static const UCHAR cap[10] = { 0x25, 0, 0, 0, 0, 0, 0, 0, 0, 0 };
    NTSTATUS s;

    NewSrb(SRB_FUNCTION_EXECUTE_SCSI, 3, tur, 6, 0, 0);
    s = SrbTurn();
    check(s == STATUS_IO_DEVICE_ERROR && srb.SrbStatus == (SRB_STATUS_ERROR | SRB_STATUS_AUTOSENSE_VALID) &&
          srb.ScsiStatus == 0x02, "TEST UNIT READY to an empty slot: a check condition");
    check(srb.SenseInfoBufferLength == 18 && (senseBuf[2] & 0x0F) == 0x02 && senseBuf[12] == 0x3A &&
          senseBuf[18] == 0xEE, "its sense, NOT READY, MEDIUM NOT PRESENT, copied to the SRB's 18 bytes and no further");
    check(irp.IoStatus.Information == 0 && lastBoost == IO_DISK_INCREMENT, "no bytes, completed with the disk's boost");

    NewSrb(SRB_FUNCTION_EXECUTE_SCSI, 3, tur, 6, 0, 0);
    srb.SenseInfoBufferLength = 8;
    s = SrbTurn();
    check(srb.SenseInfoBufferLength == 8 && senseBuf[8] == 0xEE && (srb.SrbStatus & SRB_STATUS_AUTOSENSE_VALID),
          "a sense buffer of 8 bytes: 8 copied, its length 8");
    NewSrb(SRB_FUNCTION_EXECUTE_SCSI, 3, tur, 6, 0, SRB_FLAGS_DISABLE_AUTOSENSE);
    s = SrbTurn();
    check(srb.SenseInfoBufferLength == 0 && senseBuf[0] == 0xEE && srb.SrbStatus == SRB_STATUS_ERROR,
          "autosense disabled: no sense copied, its length 0 (question 592)");

    NewSrb(SRB_FUNCTION_EXECUTE_SCSI, 3, inq, 6, 36, SRB_FLAGS_DATA_IN);
    s = SrbTurn();
    check(s == STATUS_SUCCESS && srb.SrbStatus == SRB_STATUS_SUCCESS && srb.DataTransferLength == 36 &&
          irp.IoStatus.Information == 36, "INQUIRY to an empty slot answered by the slot, 36 bytes");
    check(dataBuf[0] == 0x00 && (dataBuf[1] & 0x80) != 0, "an empty slot is a removable disk");

    NewSrb(SRB_FUNCTION_EXECUTE_SCSI, 3, cap, 10, 8, SRB_FLAGS_DATA_IN);
    s = SrbTurn();
    check(s == STATUS_IO_DEVICE_ERROR && senseBuf[12] == 0x3A,
          "READ CAPACITY to an empty slot before the class drivers asked for the slots: no medium");
}

static void TestUnits(void)
{
    static const UCHAR read10[10] = { 0x28, 0, 0, 0, 0, 3, 0, 0, 1, 0 };
    static const UCHAR write10[10] = { 0x2A, 0, 0, 0, 0, 5, 0, 0, 1, 0 };
    static const UCHAR inq[6] = { 0x12, 0, 0, 0, 36, 0 };
    static const UCHAR sense[6] = { 0xC1, 0, 0, 0, 0, 0 };
    static const UCHAR shortRead[10] = { 0xC2, 0, 0, 0, 0, 0, 0, 0, 1, 0 };
    RDCUMS_UNIT *a, *b;
    NTSTATUS s;
    int was;

    logText[0] = 0;
    Attach(&hostA, 1, RDCUCL_OK, RDCUCL_OK);
    a = &hostA.Inst->Units[0];
    check(attaches == 1 && a->Quiet >= 1, "an attach: the unit's partitions read with quiet requests");
    check(Has("msc 0 lun 0: slot 0, type 0, 'RDCTEST  UNITDISK        '"),
          "the unit placed in slot 0, its line naming the device's number 0");
    Attach(&hostB, 1, RDCUCL_OK, RDCUCL_OK);
    b = &hostB.Inst->Units[0];
    check(Has("msc 1 lun 0: slot 1, type 0"), "a second device's unit in slot 1, the device's number 1");

    memset(a->Blocks[3], 0x3A, 512);
    NewSrb(SRB_FUNCTION_EXECUTE_SCSI, 0, read10, 10, 512, SRB_FLAGS_DATA_IN);
    was = carried;
    s = SrbTurn();
    check(s == STATUS_SUCCESS && srb.SrbStatus == SRB_STATUS_SUCCESS && srb.DataTransferLength == 512 &&
          irp.IoStatus.Information == 512 && dataBuf[0] == 0x3A && dataBuf[511] == 0x3A,
          "READ(10) of slot 0: the unit's block, 512 bytes");
    check(carried > was, "the unit core's calls carried to the instance's executor from the side's turn");
    check(srb.SenseInfoBufferLength == 0 && senseBuf[0] == 0xEE, "a good SRB: no sense, its length 0");

    NewSrb(SRB_FUNCTION_EXECUTE_SCSI, 1, write10, 10, 512, SRB_FLAGS_DATA_OUT);
    memset(dataBuf, 0x5B, 512);
    s = SrbTurn();
    check(s == STATUS_SUCCESS && b->Blocks[5][0] == 0x5B && b->Blocks[5][511] == 0x5B &&
          irp.IoStatus.Information == 512, "WRITE(10) of slot 1 reaches the second device's unit");

    NewSrb(SRB_FUNCTION_EXECUTE_SCSI, 0, inq, 6, 36, SRB_FLAGS_DATA_IN);
    s = SrbTurn();
    check(s == STATUS_SUCCESS && memcmp(dataBuf + 8, "RDCTEST UNITDISK", 16) == 0,
          "INQUIRY of slot 0 answered with the unit's data");

    NewSrb(SRB_FUNCTION_EXECUTE_SCSI, 0, sense, 6, 0, 0);
    s = SrbTurn();
    check(s == STATUS_IO_DEVICE_ERROR && srb.SrbStatus == (SRB_STATUS_ERROR | SRB_STATUS_AUTOSENSE_VALID) &&
          srb.ScsiStatus == 0x02 && srb.SenseInfoBufferLength == 18 && senseBuf[2] == 0x03 && senseBuf[12] == 0x11,
          "a check condition of the unit: its sense copied, the autosense bit");

    NewSrb(SRB_FUNCTION_EXECUTE_SCSI, 0, shortRead, 10, 512, SRB_FLAGS_DATA_IN);
    s = SrbTurn();
    check(s == STATUS_SUCCESS && srb.SrbStatus == SRB_STATUS_SUCCESS && srb.DataTransferLength == 100 &&
          irp.IoStatus.Information == 100, "a short read that ended good: success, the bytes moved (question 590)");

    a->Gone = 1;
    NewSrb(SRB_FUNCTION_EXECUTE_SCSI, 0, read10, 10, 512, SRB_FLAGS_DATA_IN);
    s = SrbTurn();
    check(s == STATUS_DEVICE_DOES_NOT_EXIST && srb.SrbStatus == SRB_STATUS_SELECTION_TIMEOUT,
          "a device gone: selection timeout, no such device");
    a->Gone = 0;

    /* media work, and a notice from inside it */
    a->Works = 0;
    b->Works = 0;
    logText[0] = 0;
    a->ChangeNext = 1;
    Turn();
    check(a->Works == 1 && b->Works == 1, "each unit's media work made at a turn");
    check(Has("slot 0: medium in") && !Has("outside its attach"),
          "a medium change from inside the media work: the slot counted again, the notice held");

    /* a notice from the core's own Work: passed on under the hold the work
       entry took, no wait; a work entry with a call given makes it alone
       and asks to be called again at once */
    {
        ULONG nb = 0;
        RDCUCL_HOST *was = onExec;
        int works = coreWorks;

        logText[0] = 0;
        workNotices = 1;
        onExec = &hostB;
        check(NtCls()->Work(hostB.Inst, &nb) == RDCUCL_WORK_IDLE && coreWorks == works + 1,
              "the work entry with no call given runs the core's Work");
        onExec = was;
        workNotices = 0;
        check(!Has("outside its attach"), "a notice from the core's Work passed on under the work entry's hold");
    }

    /* a notice outside the instance's entries */
    logText[0] = 0;
    onExec = &hostB;
    RdcuMsNtSide.Changed(&hostB, b);
    onExec = NULL;
    check(Has("rdcumsnp: a notice of device 1 outside its attach, detach and media work"),
          "a notice outside the instance's entries named in the log");

    /* the calls carried from elsewhere */
    lastWorkAnswer = RDCUCL_WORK_IDLE;
    check(RdcuMsNtFlush(b) == RDCUCL_OK && b->Flushes == 1, "a flush carried to the second device's executor");
    check(lastWorkAnswer == RDCUCL_WORK_PASS_DONE, "the work entry that made a carried call asks to be called again");
    check(RdcuMsNtPrepare(b) == RDCUCL_OK && RdcuMsNtRemove(b) == RDCUCL_OK, "a preparation and a removal carried");
}

static void TestStray(void)
{
    RDCUMS_UNIT stray;
    RDCUMS_UNIT_INFO ui;
    RDCUMS_REQ q;
    UCHAR sense[18];

    memset(&stray, 0, sizeof(stray));
    memset(&q, 0, sizeof(q));
    RdcuMsNtUnitInfo(&stray, &ui);
    check(ui.Gone == 1 && ui.Inst == NULL, "a unit no instance has reads as gone");
    q.Unit = &stray;
    q.Sense = sense;
    q.SenseRoom = 18;
    q.Transferred = 77;
    RdcuMsNtExecute(NULL, &q);
    check(q.Status == RDCUMS_S_NO_DEVICE && q.Transferred == 0, "a request to it: no device");
    check(RdcuMsNtFlush(&stray) == RDCUCL_E_GONE && RdcuMsNtPrepare(&stray) == RDCUCL_E_GONE &&
          RdcuMsNtRemove(&stray) == RDCUCL_E_GONE, "its flush, preparation and removal: gone");
    RdcuMsNtSetPoll(&stray, 1, 0);
    RdcuMsNtSetAttention(&stray);
    RdcuMsNtKeepSense(&stray, sense);
    RdcuMsNtUnitWork(&stray);
    check(1, "its poll, attention, kept sense and work made nowhere");
}

static void TestInquiryData(void)
{
    static UCHAR buf[512];
    static const UCHAR cap[10] = { 0x25, 0, 0, 0, 0, 0, 0, 0, 0, 0 };
    PSCSI_ADAPTER_BUS_INFO info = (PSCSI_ADAPTER_BUS_INFO)buf;
    PSCSI_INQUIRY_DATA d;
    ULONG first = (sizeof(SCSI_ADAPTER_BUS_INFO) + 3) & ~3UL;
    ULONG entry = (FIELD_OFFSET(SCSI_INQUIRY_DATA, InquiryData) + 36 + 3) & ~3UL;
    ULONG need = first + entry * 8;
    NTSTATUS s;
    ULONG i;
    long was = pool;

    s = Ioctl(IOCTL_SCSI_GET_INQUIRY_DATA, buf, 0, need - 1);
    check(s == STATUS_BUFFER_TOO_SMALL && irp.IoStatus.Information == 0, "the inquiry data into too small a buffer");
    irqlNow = 2;
    s = Ioctl(IOCTL_SCSI_GET_INQUIRY_DATA, buf, 0, need);
    check(s == STATUS_INVALID_DEVICE_REQUEST, "the inquiry data asked above PASSIVE_LEVEL refused");
    irqlNow = 0;
    memset(buf, 0xCC, sizeof(buf));
    s = Ioctl(IOCTL_SCSI_GET_INQUIRY_DATA, buf, 0, sizeof(buf));
    check(s == STATUS_SUCCESS && irp.IoStatus.Information == need, "the inquiry data of the eight slots");
    check(info->NumberOfBuses == 1 && info->BusData[0].NumberOfLogicalUnits == 8 &&
          info->BusData[0].InitiatorBusId == 7 && info->BusData[0].InquiryDataOffset == first,
          "one bus, eight logical units, the initiator 7, the first entry's offset");
    for (i = 0; i < 8; i++) {
        d = (PSCSI_INQUIRY_DATA)(buf + first + i * entry);
        check(d->PathId == 0 && d->TargetId == (UCHAR)i && d->Lun == 0 && d->InquiryDataLength == 36,
              "each slot's entry: path 0, its target, LUN 0, 36 bytes");
        check(d->NextInquiryDataOffset == ((i + 1 < 8) ? first + (i + 1) * entry : 0), "each entry's next offset");
        check(d->DeviceClaimed == (BOOLEAN)(i == 0), "slot 0 claimed, the others not");
        /* record 0029, section 11.3: the slots past the disk slots answer
           that no unit is there until a unit that is not a disk takes one */
        check(d->InquiryData[0] == (i < 4 ? 0x00 : 0x7F), "the disk slots a disk, the others no unit");
    }
    d = (PSCSI_INQUIRY_DATA)(buf + first);
    check(memcmp(d->InquiryData + 8, "RDCTEST UNITDISK", 16) == 0, "slot 0's entry: its unit's INQUIRY data");
    check(pool == was, "the snapshot's memory freed");

    /* the slots are frozen from the inquiry on: an empty slot shows the placeholder */
    NewSrb(SRB_FUNCTION_EXECUTE_SCSI, 3, cap, 10, 8, SRB_FLAGS_DATA_IN);
    s = SrbTurn();
    check(s == STATUS_SUCCESS && srb.DataTransferLength == 8 && dataBuf[6] == 0x02 && dataBuf[7] == 0x00,
          "after the inquiry, READ CAPACITY of an empty slot answered by its placeholder");

    /* the placeholder ends a minute after the freeze */
    clockMs += 61000;
    logText[0] = 0;
    NewSrb(SRB_FUNCTION_EXECUTE_SCSI, 3, cap, 10, 8, SRB_FLAGS_DATA_IN);
    s = SrbTurn();
    check(s == STATUS_IO_DEVICE_ERROR && Has("slot 3: placeholder done (time)"),
          "the placeholder ends a minute after the freeze, then no medium");
}

static void TestControls(void)
{
    UCHAR buf[64];
    PVOID *ptr = (PVOID *)buf;
    PIO_SCSI_CAPABILITIES caps = (PIO_SCSI_CAPABILITIES)buf;
    PSCSI_ADDRESS a = (PSCSI_ADDRESS)buf;
    NTSTATUS s;

    s = Ioctl(IOCTL_SCSI_GET_CAPABILITIES, buf, 0, sizeof(PVOID));
    check(s == STATUS_SUCCESS && irp.IoStatus.Information == sizeof(PVOID) && *ptr != NULL &&
          ((PIO_SCSI_CAPABILITIES)*ptr)->MaximumTransferLength == 0x100000,
          "the capabilities by pointer, 1 MB a transfer");
    memset(buf, 0, sizeof(buf));
    s = Ioctl(IOCTL_SCSI_GET_CAPABILITIES, buf, 0, sizeof(buf));
    check(s == STATUS_SUCCESS && irp.IoStatus.Information == sizeof(IO_SCSI_CAPABILITIES) &&
          caps->Length == sizeof(IO_SCSI_CAPABILITIES) && caps->MaximumTransferLength == 0x100000 &&
          caps->MaximumPhysicalPages == 0x100000 / PAGE_SIZE + 1 && caps->AlignmentMask == 1 &&
          caps->AdapterUsesPio == TRUE && caps->TaggedQueuing == FALSE, "the capabilities copied");
    s = Ioctl(IOCTL_SCSI_GET_CAPABILITIES, buf, 0, 6);
    check(s == STATUS_BUFFER_TOO_SMALL, "the capabilities into too small a buffer");
    memset(buf, 0xCC, sizeof(buf));
    s = Ioctl(IOCTL_SCSI_GET_ADDRESS, buf, 0, sizeof(SCSI_ADDRESS));
    check(s == STATUS_SUCCESS && a->PortNumber == 2 && a->PathId == 0 && a->TargetId == 0 && a->Lun == 0 &&
          a->Length == sizeof(SCSI_ADDRESS) && irp.IoStatus.Information == sizeof(SCSI_ADDRESS),
          "the address: port 2");
    s = Ioctl(IOCTL_SCSI_GET_ADDRESS, buf, 0, 2);
    check(s == STATUS_BUFFER_TOO_SMALL, "the address into too small a buffer");
    s = Ioctl(IOCTL_SCSI_RESCAN_BUS, buf, 0, 0);
    check(s == STATUS_SUCCESS, "a rescan succeeds");
    s = Ioctl(IOCTL_SCSI_MINIPORT, buf, 0, 0);
    check(s == STATUS_INVALID_DEVICE_REQUEST, "another device control refused");
}

static void TestPassThrough(void)
{
    static UCHAR buf[sizeof(SCSI_PASS_THROUGH) + 32 + 1024];
    PSCSI_PASS_THROUGH pt = (PSCSI_PASS_THROUGH)buf;
    ULONG senseOff = sizeof(SCSI_PASS_THROUGH);
    ULONG dataOff = sizeof(SCSI_PASS_THROUGH) + 32;
    NTSTATUS s;

    memset(buf, 0, sizeof(buf));
    pt->Length = sizeof(SCSI_PASS_THROUGH);
    pt->TargetId = 1;
    pt->CdbLength = 10;
    pt->Cdb[0] = 0x28;
    pt->Cdb[5] = 5;
    pt->Cdb[8] = 1;
    pt->DataIn = SCSI_IOCTL_DATA_IN;
    pt->DataTransferLength = 512;
    pt->DataBufferOffset = dataOff;
    pt->SenseInfoOffset = senseOff;
    pt->SenseInfoLength = 18;
    s = Ioctl(IOCTL_SCSI_PASS_THROUGH, buf, sizeof(buf), sizeof(buf));
    check(s == STATUS_SUCCESS && pt->ScsiStatus == 0 && pt->DataTransferLength == 512 && pt->SenseInfoLength == 0 &&
          buf[dataOff] == 0x5B && buf[dataOff + 511] == 0x5B && irp.IoStatus.Information == dataOff + 512,
          "a pass-through READ(10) of slot 1: the block read, its length");

    pt->Cdb[0] = 0xC1;
    pt->DataTransferLength = 0;
    pt->SenseInfoLength = 18;
    s = Ioctl(IOCTL_SCSI_PASS_THROUGH, buf, sizeof(buf), sizeof(buf));
    check(s == STATUS_SUCCESS && pt->ScsiStatus == 0x02 && pt->SenseInfoLength == 18 && buf[senseOff + 12] == 0x11 &&
          irp.IoStatus.Information == senseOff + 18, "a pass-through check condition: its sense copied and counted");

    /* the sense written over the structure: the checked values used */
    pt->Cdb[0] = 0xC3;
    pt->DataTransferLength = 512;
    pt->DataBufferOffset = dataOff;
    pt->DataIn = SCSI_IOCTL_DATA_IN;
    pt->SenseInfoOffset = (ULONG)FIELD_OFFSET(SCSI_PASS_THROUGH, DataTransferLength);
    pt->SenseInfoLength = 18;
    s = Ioctl(IOCTL_SCSI_PASS_THROUGH, buf, sizeof(buf), sizeof(buf));
    check(s == STATUS_SUCCESS && irp.IoStatus.Information == dataOff + 100 && buf[dataOff] == 0x5D,
          "sense written over the structure: the length from the values checked");

    /* the buffer's two sides: data out within what was given, data in and
       the sense within what is taken back, the rest of the output cleared */
    memset(buf, 0xEE, sizeof(buf));
    memset(buf, 0, sizeof(SCSI_PASS_THROUGH));
    pt->Length = sizeof(SCSI_PASS_THROUGH);
    pt->TargetId = 1;
    pt->CdbLength = 10;
    pt->Cdb[0] = 0x28;
    pt->Cdb[5] = 5;
    pt->Cdb[8] = 1;
    pt->DataIn = SCSI_IOCTL_DATA_IN;
    pt->DataTransferLength = 512;
    pt->DataBufferOffset = dataOff;
    pt->SenseInfoOffset = senseOff;
    pt->SenseInfoLength = 18;
    s = Ioctl(IOCTL_SCSI_PASS_THROUGH, buf, sizeof(SCSI_PASS_THROUGH), sizeof(buf));
    check(s == STATUS_SUCCESS && buf[dataOff] == 0x5B && buf[senseOff] == 0 && buf[senseOff + 31] == 0 &&
          buf[dataOff + 512] == 0, "data in past the input: read, the output bytes nobody wrote cleared");
    pt->DataIn = SCSI_IOCTL_DATA_OUT;
    pt->DataTransferLength = 512;
    pt->SenseInfoLength = 18;
    s = Ioctl(IOCTL_SCSI_PASS_THROUGH, buf, sizeof(SCSI_PASS_THROUGH), sizeof(buf));
    check(s == STATUS_INVALID_PARAMETER, "data out past what the program gave refused");
    pt->DataIn = SCSI_IOCTL_DATA_IN;
    pt->DataTransferLength = 0;
    pt->SenseInfoLength = 18;
    s = Ioctl(IOCTL_SCSI_PASS_THROUGH, buf, sizeof(buf), sizeof(SCSI_PASS_THROUGH));
    check(s == STATUS_INVALID_PARAMETER, "a sense past what the program takes back refused");

    memset(buf, 0, sizeof(SCSI_PASS_THROUGH));
    pt->Length = sizeof(SCSI_PASS_THROUGH);
    pt->TargetId = 1;
    pt->CdbLength = 10;
    pt->Cdb[0] = 0x28;
    pt->DataIn = SCSI_IOCTL_DATA_IN;
    pt->DataTransferLength = 0x200;
    pt->DataBufferOffset = 0xFFFFFF00UL;
    s = Ioctl(IOCTL_SCSI_PASS_THROUGH, buf, sizeof(buf), sizeof(buf));
    check(s == STATUS_INVALID_PARAMETER, "a data offset whose sum with the length wraps refused");
    pt->DataBufferOffset = 4;
    s = Ioctl(IOCTL_SCSI_PASS_THROUGH, buf, sizeof(buf), sizeof(buf));
    check(s == STATUS_INVALID_PARAMETER, "data beginning inside the structure refused");
    pt->DataBufferOffset = dataOff;
    pt->SenseInfoOffset = 0xFFFFFFF0UL;
    pt->SenseInfoLength = 18;
    s = Ioctl(IOCTL_SCSI_PASS_THROUGH, buf, sizeof(buf), sizeof(buf));
    check(s == STATUS_INVALID_PARAMETER, "a sense offset whose sum with the length wraps refused");
    pt->SenseInfoOffset = senseOff;
    pt->DataIn = SCSI_IOCTL_DATA_UNSPECIFIED;
    s = Ioctl(IOCTL_SCSI_PASS_THROUGH, buf, sizeof(buf), sizeof(buf));
    check(s == STATUS_INVALID_PARAMETER, "data whose direction is not said refused");
    pt->DataIn = SCSI_IOCTL_DATA_IN;
    pt->CdbLength = 0;
    s = Ioctl(IOCTL_SCSI_PASS_THROUGH, buf, sizeof(buf), sizeof(buf));
    check(s == STATUS_INVALID_PARAMETER, "a pass-through CDB of 0 bytes refused");
    pt->CdbLength = 17;
    s = Ioctl(IOCTL_SCSI_PASS_THROUGH, buf, sizeof(buf), sizeof(buf));
    check(s == STATUS_INVALID_PARAMETER, "a pass-through CDB of 17 bytes refused");
    pt->CdbLength = 10;
    pt->TargetId = 8;
    s = Ioctl(IOCTL_SCSI_PASS_THROUGH, buf, sizeof(buf), sizeof(buf));
    check(s == STATUS_INVALID_PARAMETER, "a pass-through to a target past the slots refused");
    pt->TargetId = 1;
    pt->Length = 8;
    s = Ioctl(IOCTL_SCSI_PASS_THROUGH, buf, sizeof(buf), sizeof(buf));
    check(s == STATUS_INVALID_PARAMETER, "a pass-through of another length refused");
    pt->Length = sizeof(SCSI_PASS_THROUGH);
    s = Ioctl(IOCTL_SCSI_PASS_THROUGH, buf, sizeof(SCSI_PASS_THROUGH) - 1, 0);
    check(s == STATUS_INVALID_PARAMETER, "a pass-through shorter than its structure refused");
    irqlNow = 2;
    s = Ioctl(IOCTL_SCSI_PASS_THROUGH, buf, sizeof(buf), sizeof(buf));
    check(s == STATUS_INVALID_DEVICE_REQUEST, "a pass-through above PASSIVE_LEVEL refused");
    irqlNow = 0;
}

static void TestMediaChange(void)
{
    static const UCHAR read10[10] = { 0x28, 0, 0, 0, 0, 0, 0, 0, 1, 0 };
    NTSTATUS s;

    /* the class driver's partition device on slot 0, mounted; a CD's and a
       deleted device's beside it */
    memset(&classDev, 0, sizeof(classDev));
    memset(&cdDev, 0, sizeof(cdDev));
    memset(&tapeDev, 0, sizeof(tapeDev));
    memset(&deadDev, 0, sizeof(deadDev));
    mounted.Flags = VPB_MOUNTED;
    classDev.DeviceType = FILE_DEVICE_DISK;
    classDev.DriverObject = &classDriver;
    classDev.Vpb = &mounted;
    cdDev.DeviceType = 0x00000002UL;    /* FILE_DEVICE_CD_ROM */
    cdDev.DriverObject = &classDriver;
    cdDev.Vpb = &mounted;
    tapeDev.DeviceType = 0x1F;          /* FILE_DEVICE_TAPE */
    tapeDev.DriverObject = &classDriver;
    tapeDev.Vpb = &mounted;
    deadDev.DeviceType = FILE_DEVICE_DISK;
    deadDev.DriverObject = &classDriver;
    deadDev.Vpb = &mounted;
    classDriver.DeviceObject = &classDev;
    classDev.NextDevice = &cdDev;
    cdDev.NextDevice = &tapeDev;
    tapeDev.NextDevice = &deadDev;

    NewSrb(SRB_FUNCTION_EXECUTE_SCSI, 0, read10, 10, 512, SRB_FLAGS_DATA_IN);
    s = SrbTurn();
    check(s == STATUS_SUCCESS, "a read of slot 0 from the class driver's device");
    NewSrb(SRB_FUNCTION_EXECUTE_SCSI, 0, read10, 10, 512, SRB_FLAGS_DATA_IN);
    irp.Stack[2].DeviceObject = &cdDev;
    s = SrbTurn();
    NewSrb(SRB_FUNCTION_EXECUTE_SCSI, 0, read10, 10, 512, SRB_FLAGS_DATA_IN);
    irp.Stack[2].DeviceObject = &deadDev;
    s = SrbTurn();
    NewSrb(SRB_FUNCTION_EXECUTE_SCSI, 0, read10, 10, 512, SRB_FLAGS_DATA_IN);
    irp.Stack[2].DeviceObject = &tapeDev;
    s = SrbTurn();
    tapeDev.NextDevice = NULL;          /* deadDev deleted by its driver */

    logText[0] = 0;
    Detach(&hostA);
    check(detaches == 1 && Has("slot 0: device removed"), "the detach: slot 0 let go and told");
    check((classDev.Flags & DO_VERIFY_VOLUME) != 0, "the mounted volume of slot 0 marked for verification");
    check((cdDev.Flags & DO_VERIFY_VOLUME) != 0, "the CD class's mounted device marked as the disk class's");
    check((tapeDev.Flags & DO_VERIFY_VOLUME) == 0, "a device neither a disk's nor a CD's not remembered");
    check((deadDev.Flags & DO_VERIFY_VOLUME) == 0, "a device no longer on its driver's list not marked");
    check(Has("slot 0: medium changed, 2 mounted volume(s) marked for verification"), "the media change's line");

    NewSrb(SRB_FUNCTION_EXECUTE_SCSI, 0, read10, 10, 512, SRB_FLAGS_DATA_IN);
    s = SrbTurn();
    check(s == STATUS_IO_DEVICE_ERROR && senseBuf[12] == 0x3A, "slot 0 after the detach: no medium");
}

static void TestAttachFails(void)
{
    long was = pool;

    logText[0] = 0;
    Attach(&hostC, 1, RDCUCL_E_GONE, RDCUCL_E_GONE);
    check(pool == was, "an attach that fails leaves no memory");
    check(Has("slot 0: device removed"), "its unit's slot let go again");
}

/* Record 0022, section 15, question 1230: the reader's own entries,
   with the same gate and notice rules as the storage table. */
static void TestReaderClass(void)
{
    const RDCUCL_CLASS *c = RdcuMsNtSide.Class(&RdcuRtsxClass);
    RDCUCL_CLASS unknown;
    RDCUCL_INST *inst = NULL;
    RDCUCL_STATUS answer;
    ULONG nb = 0;
    long before = pool;
    int a = attaches, d = detaches, w = coreWorks;

    memset(&unknown, 0, sizeof(unknown));
    check(RdcuMsNtSide.Class(&unknown) == &unknown, "unknown class: returned unchanged");
    check(NtCls() != c && NtCls()->Attach != RdcuMsClass.Attach, "storage and reader: distinct wrappers");
    check(c != NULL && c != &RdcuRtsxClass, "reader: side wraps its class table");
    check(c->Version == RdcuRtsxClass.Version && c->Name == RdcuRtsxClass.Name && c->Match == RMatch &&
          c->MatchCount == 1 && c->Settings == NULL && c->SettingCount == 0,
          "reader: metadata, match rows and settings preserved");
    check(c->Deferred == RdcuRtsxClass.Deferred && c->ResetBegin == RResetBegin &&
          c->ResetRestore == RResetRestore && c->ResetEnd == RResetEnd && c->Suspend == RSuspend && c->Resume == RResume,
          "reader: deferred, reset and power entries preserved");
    check(c->Attach != RAttach && c->Detach != RDetach && c->Work != RWork, "reader: Attach, Detach and Work wrapped");
    /* An unfilled wrapper must fail a check without calling a null entry. */
    if (c->Attach == NULL || c->Detach == NULL || c->Work == NULL) {
        check(0, "reader: wrapper entries filled at Begin");
        return;
    }
    hostC.Base = &RdcuRtsxClass;
    hostC.UnitsToArrive = 1;
    hostC.AttachAnswer = RDCUCL_OK;
    logText[0] = 0;
    onExec = &hostC;
    answer = c->Attach(&hostC, NULL, 0, &inst);
    onExec = NULL;
    check(answer == RDCUCL_OK && readerAttaches == 1 && attaches == a, "reader Attach: only reader entry run");
    check(inst != NULL && inst->Units[0].Quiet > 0 && !Has("outside its attach"),
          "reader Attach: notice and partition calls under the slot layer hold");
    if (inst == NULL) {
        return;
    }
    workNotices = 1;
    logText[0] = 0;
    onExec = &hostC;
    check(c->Work(inst, &nb) == RDCUCL_WORK_IDLE && readerWorks == 1 && coreWorks == w,
          "reader Work: only reader entry run");
    onExec = NULL;
    workNotices = 0;
    check(!Has("outside its attach"), "reader Work: notice under the instance hold");
    check(RdcuMsNtFlush(&inst->Units[0]) == RDCUCL_OK && lastWorkAnswer == RDCUCL_WORK_PASS_DONE,
          "reader executor: carried call served under the slot layer hold");
    logText[0] = 0;
    onExec = &hostC;
    c->Detach(inst);
    onExec = NULL;
    check(readerDetaches == 1 && detaches == d && hostC.Inst == NULL, "reader Detach: only reader entry run");
    check(!Has("outside its attach") && pool == before, "reader Detach: notice held, no record left");
}

#if defined(RDCUMS_WD_UAS)
static void TestUasClass(void)
{
    const RDCUCL_CLASS *c = RdcuMsNtSide.Class(&RdcuMsUwClass);
    RDCUCL_CLASS unknown;
    RDCUCL_INST *inst = NULL;
    RDCUCL_STATUS answer;
    ULONG nb = 0;
    long before = pool;
    int a = attaches, d = detaches, w = coreWorks;

    memset(&unknown, 0, sizeof(unknown));
    check(RdcuMsNtSide.Class(&unknown) == &unknown, "unknown class: returned unchanged");
    check(NtCls() != c && NtCls()->Attach != RdcuMsClass.Attach, "storage and UAS: distinct wrappers");
    check(c != NULL && c != &RdcuMsUwClass, "UAS: side wraps its class table");
    check(c->Version == RdcuMsUwClass.Version && c->Name == RdcuMsUwClass.Name && c->Match == NULL &&
          c->MatchCount == 0 && c->Settings == NULL && c->SettingCount == 0,
          "UAS: metadata, match rows and settings preserved");
    check(c->Deferred == RdcuMsUwClass.Deferred && c->ResetBegin == NULL &&
          c->ResetRestore == NULL && c->ResetEnd == NULL && c->Suspend == NULL && c->Resume == NULL,
          "UAS: deferred, reset and power entries preserved");
    check(c->Attach != UAttach && c->Detach != UDetach && c->Work != UWork, "UAS: Attach, Detach and Work wrapped");
    /* An unfilled wrapper must fail a check without calling a null entry. */
    if (c->Attach == NULL || c->Detach == NULL || c->Work == NULL) {
        check(0, "UAS: wrapper entries filled at Begin");
        return;
    }
    hostC.Base = &RdcuMsUwClass;
    hostC.UnitsToArrive = 1;
    hostC.AttachAnswer = RDCUCL_OK;
    logText[0] = 0;
    onExec = &hostC;
    answer = c->Attach(&hostC, NULL, 0, &inst);
    onExec = NULL;
    check(answer == RDCUCL_OK && uasAttaches == 1 && attaches == a, "UAS Attach: only UAS entry run");
    check(inst != NULL && inst->Units[0].Quiet > 0 && !Has("outside its attach"),
          "UAS Attach: notice and partition calls under the slot layer hold");
    if (inst == NULL) {
        return;
    }
    {
        IO_SCSI_CAPABILITIES caps;
        PIO_SCSI_CAPABILITIES cached = NULL;

        answer = Ioctl(IOCTL_SCSI_GET_CAPABILITIES, (PUCHAR)&caps, 0, sizeof(caps));
        check(answer == STATUS_SUCCESS && caps.MaximumTransferLength == 0x200000UL &&
              caps.MaximumPhysicalPages == 513, "UAS port capabilities use the negotiated size and page bound");
        answer = Ioctl(IOCTL_SCSI_GET_CAPABILITIES, (PUCHAR)&cached, 0, sizeof(cached));
        check(answer == STATUS_SUCCESS && cached != NULL &&
              cached->MaximumTransferLength == caps.MaximumTransferLength &&
              cached->MaximumPhysicalPages == caps.MaximumPhysicalPages,
              "UAS class drivers can request a persistent capability pointer");
    }
    workNotices = 1;
    logText[0] = 0;
    onExec = &hostC;
    check(c->Work(inst, &nb) == RDCUCL_WORK_IDLE && uasWorks == 1 && coreWorks == w,
          "UAS Work: only UAS entry run");
    onExec = NULL;
    workNotices = 0;
    check(!Has("outside its attach"), "UAS Work: notice under the instance hold");
    check(RdcuMsNtFlush(&inst->Units[0]) == RDCUCL_OK && lastWorkAnswer == RDCUCL_WORK_PASS_DONE,
          "UAS executor: carried call served under the slot layer hold");
    {
        RDCUUAS_LUN_INFO info;
        long commandPool = pool;
        memset(&info, 0, sizeof(info));
        info.Count = 1;
        info.MaxTransfer = 65536;
        engineOpen = 1;
        engineUsers = engineRecovery = engineDetached = engineCompleted = 0;
        engineRequest = NULL;
        RdcuUasMuInit(&engineMu, &hostC, EngineEnter, EngineLeave, NULL, &info, &engineXport);
        interleave = 1;
        (void)KeWaitForSingleObject(slotGate, Executive, KernelMode, FALSE, NULL);
        check(RdcuMsNtFlush(&inst->Units[0]) == RDCUCL_OK && lastWorkAnswer == RDCUCL_WORK_PASS_DONE,
              "held NT gate carries a command through the UAS transport");
        (void)KeSetEvent(slotGate, IO_NO_INCREMENT, FALSE);
        interleave = 0;
        check(engineRecovery == 1 && engineCompleted == 1 && pool == commandPool,
              "recovery and engine stop finish the last completion before unit detach and host deletion");
    }
    logText[0] = 0;
    onExec = &hostC;
    c->Detach(inst);
    onExec = NULL;
    check(uasDetaches == 1 && detaches == d && hostC.Inst == NULL, "UAS Detach: only UAS entry run");
    check(engineCompleted == 1 && engineRequest == NULL && Has("device removed"),
          "unit leaving notice follows the engine completion before the unit host is released");
    check(!Has("outside its attach") && pool == before, "UAS Detach: notice held, no record left");
}

#endif

static void BeginScanPortAt(ULONG start, const WCHAR *registryPath)
{
    UNICODE_STRING path;

    if (port != NULL) {
        IoDeleteDevice(port);
        free(port);
    }
    ejectReady = NULL;
    hostStart = start;
    logText[0] = 0;
    diskAt = 2;
    diskAppearsAt = -1;
    appearedAt = openedDiskAt = ideAt = surplusAt = -1;
    ideCloses = surplusCloses = 0;
    RtlInitUnicodeString(&diskDriver.DriverName, L"\\Driver\\Disk");
    RtlInitUnicodeString(&ideDriver.DriverName, L"\\Driver\\Atdisk");
    nativeDisk.DriverObject = surplusDisk.DriverObject = newDisk.DriverObject = &diskDriver;
    ideDisk.DriverObject = upperDisk.DriverObject = &ideDriver;
    nativeFile.DeviceObject = &nativeDisk;
    ideFile.DeviceObject = &ideDisk;
    surplusFile.DeviceObject = &surplusDisk;
    newFile.DeviceObject = &newDisk;
    RtlInitUnicodeString(&path, registryPath);
    check(RdcuMsNtSide.Begin(&driver, &path) == STATUS_SUCCESS && !keyOpen, "begin a hosted port");
    port = madeDev;
    diskSends = diskOpens = diskPending = diskWaits = diskAppear = diskBuildFails = 0;
    diskPullOnOpen = diskPullOnCompletion = 0;
    diskStatus = STATUS_SUCCESS;
    serviceRead = loadCount = serviceMissing = loadMakesDisk = layoutReads = layoutInvalid = pullDuringLayout = 0;
    aliasLink = aliasKey = aliasHandle = aliasValues = aliasLoads = aliasClass = 0;
    aliasDeletes = aliasLinkDeletes = 0;
    aliasMode = AliasOk;
    aliasOldLink = aliasOldKey = aliasLoaded = aliasHiddenDisk = aliasBadImage = 0;
    nativeImagePath = nativeObjectName = NULL;
    serviceStart = 0;
    serviceType = 1;
    ntVersion = L"4.0";
    loadStatus = addressStatus = STATUS_SUCCESS;
    versionOpenStatus = versionValueStatus = STATUS_SUCCESS;
    versionReads = 0;
    versionType = REG_SZ;
    versionOdd = versionEmpty = expectedServiceKey = 0;
    nativeReply = NativeNormal;
    layoutPort = -1;
    addressReads = 0;
    layoutReply = LayoutNormal;
    partReply = PartRefresh;
    partReads = partFsReads = partOpens = partZeroNumber = 0;
    numberedDisk.Vpb = NULL;
    numberedDisk.Flags = 0;
    numberedDisk.DeviceType = FILE_DEVICE_DISK;
    numberedFs.DeviceType = FILE_DEVICE_DISK_FILE_SYSTEM;
    nativePartStart = nativeCapacity = 0;
    modelStick = emptyReader = geometryReads = geometryPull = geometryShort = geometryCurrent = 0;
    geometryFails = 0;
    failLayoutAlloc = 0;
    addressPath = addressTarget = addressLun = 0;
    addressLength = addressBytes = sizeof(SCSI_ADDRESS);
    memset(ownedLinks, 0, sizeof(ownedLinks));
    memset(foreignLinks, 0, sizeof(foreignLinks));
    memset(dosLookupStatus, 0, sizeof(dosLookupStatus));
    memset(dosTargetStatus, 0, sizeof(dosTargetStatus));
    letterPins = dosDeletes = dosTargetOpens = 0;
    dosReplacedOnDelete = dosReferenceFails = dosRoutinesMissing = 0;
    dosLookups = 0;
    lastPartitionFile = NULL;
    dosCreated = dosCreateFails = dosDeleteFails = 0;
    duringDosDelete = NULL;
    memset(dosOccupied, 0, sizeof(dosOccupied));
    memset(dosOwned, 0, sizeof(dosOwned));
    CdReset();
}

static void RunScan(void)
{
    PKSTART_ROUTINE run;
    int exits = scanExits;
    unsigned letter;

    RdcuMsNtTurn();
    run = scanRoutine;
    RdcuMsNtTurn();
    check(run != NULL && onExec == NULL, "the slot executor launched a separate rescan thread");
    scanRoutine = NULL;
    if (run != NULL) {
        inScanThread = 1;
        run(scanContext);
        inScanThread = 0;
        check(scanExits == exits + 1, "the rescan thread terminated");
        check(!nativeFile.References && !ideFile.References && !surplusFile.References && !newFile.References &&
              !numberedFile.References && !partitionOpens,
              "no native disk file reference left after the rescan thread");
        for (letter = 0; letter < TEST_CDROMS; letter++) {
            check(!cdroms[letter].File.References, "no CD device file reference left after the rescan thread");
        }
        for (letter = 2; letter < 26; letter++) {
            check(!ownedLinks[letter].Handles && !foreignLinks[letter].Handles,
                  "no DOS link handle left after the rescan thread");
        }
    }
    diskDone = NULL;
    diskIos = NULL;
}

static void AttachDuringSideStart(void)
{
    duringSideStart = NULL;
    Attach(&hostA, 1, RDCUCL_OK, RDCUCL_OK);
}

static void ChangeScanDisk(void)
{
    onExec = &hostA;
    RdcuMsNtSide.Changed(&hostA, &hostA.Inst->Units[0]);
    onExec = NULL;
}

static void BeginScanPort(ULONG start)
{
    BeginScanPortAt(start, L"\\Registry\\Machine\\System\\CurrentControlSet\\Services\\wdmhost\\Drivers\\rdcumsc");
}

static void NoticeDuringDiskWait(void)
{
    if (hostB.Inst == NULL) {
        Attach(&hostB, 1, RDCUCL_OK, RDCUCL_OK);
    }
    ChangeScanDisk();
    ChangeScanDisk();
    RdcuMsNtTurn();
    check(scanRoutine == NULL, "the notices cannot start another scan before the IRP completes");
}

static void TestRescan(void)
{
    int reads = keyReads;

    BeginScanPort(0);
    Attach(&hostA, 1, RDCUCL_OK, RDCUCL_OK);
    RdcuMsNtTurn();
    check(keyReads == reads + 1 && scanRoutine == NULL && diskSends == 0 && diskOpens == 0,
          "a boot-start hosted port leaves discovery to the boot class scan");
    Detach(&hostA);

    BeginScanPortAt(3, L"\\Registry\\Machine\\System\\CurrentControlSet\\Services\\rdcumsc");
    Attach(&hostA, 1, RDCUCL_OK, RDCUCL_OK);
    RdcuMsNtTurn();
    check(scanRoutine == NULL && dosLookups == 0,
          "direct loading leaves late-scan link discovery off");
    Detach(&hostA);

    keyFails = 1;
    BeginScanPort(3);
    Attach(&hostA, 1, RDCUCL_OK, RDCUCL_OK);
    RdcuMsNtTurn();
    check(scanRoutine == NULL && diskOpens == 0, "an unreadable host start does not risk a second boot scan");
    Detach(&hostA);
    keyFails = 0;

    hostStartType = 1;
    BeginScanPort(3);
    hostStartType = REG_DWORD;
    Attach(&hostA, 1, RDCUCL_OK, RDCUCL_OK);
    RdcuMsNtTurn();
    check(scanRoutine == NULL && diskOpens == 0 && Has("host Start is not a DWORD (type 1, bytes 4)") &&
          !Has("cannot read the host start type"), "a non-DWORD host start has its own diagnostic");
    Detach(&hostA);

    hostStartStatus = STATUS_BUFFER_OVERFLOW;
    BeginScanPort(3);
    Attach(&hostA, 1, RDCUCL_OK, RDCUCL_OK);
    RdcuMsNtTurn();
    check(scanRoutine == NULL && Has("host Start is not a DWORD (value too large)"),
          "an overflowed host Start is separately diagnosed and takes the boot route");
    Detach(&hostA);
    hostStartStatus = STATUS_SUCCESS;

    hostStartLength = 2;
    BeginScanPort(3);
    Attach(&hostA, 1, RDCUCL_OK, RDCUCL_OK);
    RdcuMsNtTurn();
    check(scanRoutine == NULL && Has("host Start is not a DWORD (type 4, bytes 2)"),
          "a short DWORD host Start is rejected");
    Detach(&hostA);
    hostStartLength = sizeof(ULONG);

    BeginScanPort(3);
    RdcuMsNtTurn();
    check(scanRoutine == NULL && diskOpens == 0 && Has("host Start 3") &&
          Has("host registry key \\Registry\\Machine\\System\\CurrentControlSet\\Services\\wdmhost"),
          "a late port reports its host and waits for a disk arrival");
    Attach(&hostA, 1, RDCUCL_OK, RDCUCL_OK);
    Attach(&hostB, 1, RDCUCL_OK, RDCUCL_OK);
    check(diskSends == 0 && diskOpens == 0, "arrivals do not call Disk inline");
    diskPending = diskAppear = 1;
    RunScan();
    check(diskSends == 1 && openedDiskAt == 2 && diskWaits == 1 && diskOpens == 129 &&
          Has("disk rescan issued for SCSI port 2, status 00000000") && Has("Harddisk0 Partition0 appeared"),
          "one successful synchronous scan tries lower names and observes a new disk after completion");
    Detach(&hostB);
    Detach(&hostA);
    Attach(&hostA, 1, RDCUCL_OK, RDCUCL_OK);
    RunScan();
    check(diskSends == 2, "a replug gets another scan even after success");
    Detach(&hostA);

    BeginScanPort(3);
    Attach(&hostA, 1, RDCUCL_OK, RDCUCL_OK);
    diskPending = 1;
    duringDiskWait = NoticeDuringDiskWait;
    RunScan();
    check(diskSends == 1 && diskWaits == 1 && hostB.Inst != NULL,
          "arrival and change notices during a successful wait defer the next IOCTL");
    diskPending = 1;
    RunScan();
    duringDiskWait = NULL;
    RunScan();
    RdcuMsNtTurn();
    check(diskSends == 3 && diskWaits == 3 && scanRoutine == NULL,
          "notices during the follow-up coalesce into one further pass");
    ChangeScanDisk();
    RunScan();
    check(diskSends == 4, "a notice delivered after the scan completes re-arms the scan");
    Detach(&hostB);
    Detach(&hostA);

    BeginScanPort(3);
    diskAt = -1;
    ideAt = 0;
    serviceMissing = 1;
    diskChangeOnOpen = 1;
    Attach(&hostA, 1, RDCUCL_OK, RDCUCL_OK);
    RunScan();
    check(diskOpens == 64 && diskSends == 0 && ideCloses == 1 &&
          Has("Harddisk0 Partition0 skipped, owner \\Driver\\Atdisk") &&
          Has("no SCSI class disk to rescan") && !port->Deleted,
          "an IDE-only host logs its disk owner, exhausts the lookup and leaves the port in place");
    logText[0] = 0;
    RunScan();
    check(diskOpens == 128 && diskSends == 0 && ideCloses == 2 &&
          !Has("Partition0 skipped") && !Has("no SCSI class disk to rescan"),
          "the in-flight media notice retries without repeating the same lookup diagnostics");
    RtlInitUnicodeString(&diskDriver.DriverName, L"\\Driver\\Scsidisk");
    diskAt = 1;
    surplusAt = 2;
    diskAppear = 1;
    ChangeScanDisk();
    RunScan();
    check(openedDiskAt == 1 && diskSends == 1 && ideCloses == 4 && surplusCloses == 2 &&
          Has("Harddisk3 Partition0 appeared"), "a new notice retries, skipping Atdisk and releasing a surplus class disk");
    Detach(&hostA);

    BeginScanPort(3);
    diskAt = -1;
    ideAt = 0;
    ideDriver.DriverName.Buffer = NULL;
    ideDriver.DriverName.Length = 0;
    serviceMissing = 1;
    diskChangeOnOpen = 1;
    Attach(&hostA, 1, RDCUCL_OK, RDCUCL_OK);
    RunScan();
    check(Has("Partition0 skipped, owner (unnamed)"), "an empty owner has a useful diagnostic");
    diskChangeOnOpen = 1;
    RunScan();
    diskAt = 1;
    RunScan();
    check(diskSends == 1, "a notice during a follow-up that fails before dispatch survives the failure");
    ChangeScanDisk();
    RunScan();
    check(diskSends == 2, "the next notice still queues a new pass");
    Detach(&hostA);

    duringSideStart = AttachDuringSideStart;
    BeginScanPort(3);
    hostA.Inst->Units[0].Prepared = 1;
    RunScan();
    check(diskOpens == 0 && diskSends == 0, "a Begin-time arrival queues a scan but an unready slot blocks lookup");
    hostA.Inst->Units[0].Prepared = 0;
    ChangeScanDisk();
    failScanThread = 1;
    RdcuMsNtTurn();
    check(scanRoutine == NULL && Has("cannot start the disk rescan thread"), "thread creation failure is logged");
    logText[0] = 0;
    ChangeScanDisk();
    RdcuMsNtTurn();
    check(scanRoutine == NULL && !Has("cannot start the disk rescan thread"), "a repeated thread failure stays quiet");
    failScanThread = 0;
    ChangeScanDisk();
    RunScan();
    check(diskSends == 1, "a media change retries after an unready slot and thread creation failure");
    Detach(&hostA);

    BeginScanPort(3);
    diskPending = 1;
    diskStatus = STATUS_IO_DEVICE_ERROR;
    Attach(&hostA, 1, RDCUCL_OK, RDCUCL_OK);
    RunScan();
    check(diskSends == 1 && diskWaits == 1 && diskOpens == 64 && Has("status c0000185") && !port->Deleted,
          "a failed pending request is logged without a follow-up lookup or port removal");
    Detach(&hostA);

    BeginScanPort(3);
    diskStatus = STATUS_INVALID_DEVICE_REQUEST;
    Attach(&hostA, 1, RDCUCL_OK, RDCUCL_OK);
    RunScan();
    check(diskSends == 1 && diskWaits == 0 && Has("status c0000010"), "an immediate Disk refusal is logged");
    Detach(&hostA);

    BeginScanPort(3);
    diskBuildFails = 1;
    Attach(&hostA, 1, RDCUCL_OK, RDCUCL_OK);
    RunScan();
    check(diskSends == 0 && Has("cannot allocate the disk rescan"), "a failed request allocation releases the disk");
    logText[0] = 0;
    ChangeScanDisk();
    RunScan();
    check(diskSends == 0 && !Has("cannot allocate the disk rescan"), "a repeated allocation failure stays quiet");
    diskBuildFails = 0;
    ChangeScanDisk();
    RunScan();
    check(diskSends == 1, "a media change retries after request allocation failure");
    Detach(&hostA);

    BeginScanPort(3);
    Attach(&hostA, 1, RDCUCL_OK, RDCUCL_OK);
    Detach(&hostA);
    RunScan();
    check(diskOpens == 0 && diskSends == 0, "removal before the worker avoids the lookup");
    Attach(&hostA, 1, RDCUCL_OK, RDCUCL_OK);
    diskPullOnOpen = 1;
    RunScan();
    check(diskOpens == 64 && diskSends == 0 && hostA.Inst == NULL,
          "removal during lookup cancels dispatch and releases the native disk");
    Attach(&hostA, 1, RDCUCL_OK, RDCUCL_OK);
    diskPullOnCompletion = diskPending = 1;
    RunScan();
    check(diskSends == 1 && diskWaits == 1 && hostA.Inst == NULL && Has("status 00000000"),
          "removal while Disk is handling the request leaves the completion and port valid");
    Attach(&hostA, 1, RDCUCL_OK, RDCUCL_OK);
    RunScan();
    check(diskSends == 2, "a replacement disk also gets a scan after a pull during dispatch");
    Detach(&hostA);
}

static void BeginIdeScan(void)
{
    /* The registry path in the provider-backed NT 4.0 reading. */
    BeginScanPortAt(3, L"\\REGISTRY\\Machine\\System\\ControlSet001\\Services\\WDMHOST\\Drivers\\rdcumsc");
    diskAt = -1;
    ideAt = 0;
}

static void TestClassVersion(void)
{
    static const WCHAR *const scsidiskVersions[] = {
        L"3.51", L"3.5", L"3.50", L"3.1", L"3.10"
    };
    static const struct {
        const WCHAR *Version;
        const char *Diagnostic;
    } unsupported[] = {
        { L"3.510", "unsupported NT version for disk class load: 3.510\n" },
        { L"3.", "unsupported NT version for disk class load: 3.\n" },
        { L"4.00", "unsupported NT version for disk class load: 4.00\n" },
        { L"5.0", "unsupported NT version for disk class load: 5.0\n" },
        { L"", "unsupported NT version for disk class load: (empty)\n" }
    };
    unsigned i;
    int mode;

    for (i = 0; i < sizeof(scsidiskVersions) / sizeof(scsidiskVersions[0]); i++) {
        BeginIdeScan();
        ntVersion = scsidiskVersions[i];
        expectedServiceKey = ScsiKey;
        Attach(&hostA, 1, RDCUCL_OK, RDCUCL_OK);
        RunScan();
        check(!keyOpen && serviceRead == 2 && loadCount == 1 && loadKey == ScsiKey &&
              aliasLoads == 0 && diskOpens == 128 && diskSends == 0 &&
              Has("class Scsidisk load status 00000000"),
              "a supported NT 3.x version reads Start and Type and loads Scsidisk");
        Detach(&hostA);
    }

    for (i = 0; i < sizeof(unsupported) / sizeof(unsupported[0]); i++) {
        BeginIdeScan();
        ntVersion = unsupported[i].Version;
        Attach(&hostA, 1, RDCUCL_OK, RDCUCL_OK);
        RunScan();
        check(!keyOpen && serviceRead == 0 && loadCount == 0 && Has(unsupported[i].Diagnostic),
              "an unsupported NT version is reported without opening or loading the class service");
        Detach(&hostA);
    }

    for (mode = NativeShortHeader; mode <= NativeShortData; mode++) {
        BeginIdeScan();
        nativeReply = mode;
        Attach(&hostA, 1, RDCUCL_OK, RDCUCL_OK);
        RunScan();
        check(!keyOpen && serviceRead == 0 && loadCount == 0 &&
              Has("cannot read the NT version for disk class load (c000000d)"),
              "a malformed partial-information reply cannot select a class");
        Detach(&hostA);
    }

    for (mode = 0; mode < 5; mode++) {
        const char *diagnostic;

        BeginIdeScan();
        if (mode == 0) {
            versionValueStatus = STATUS_OBJECT_NAME_NOT_FOUND;
            diagnostic = "cannot read the NT version for disk class load (c0000034)";
        } else if (mode == 1) {
            versionType = REG_DWORD;
            diagnostic = "malformed CurrentVersion for disk class load";
        } else if (mode == 2) {
            versionOdd = 1;
            diagnostic = "malformed CurrentVersion for disk class load";
        } else if (mode == 3) {
            versionEmpty = 1;
            diagnostic = "malformed CurrentVersion for disk class load (type 1, bytes 0)";
        } else {
            ntVersion = L"3.2";
            diagnostic = "unsupported NT version for disk class load: 3.2";
        }
        Attach(&hostA, 1, RDCUCL_OK, RDCUCL_OK);
        RunScan();
        check(!keyOpen && serviceRead == 0 && loadCount == 0 && Has(diagnostic),
              "an unusable NT version is reported with its own diagnostic");
        logText[0] = 0;
        Attach(&hostB, 1, RDCUCL_OK, RDCUCL_OK);
        RunScan();
        check(!keyOpen && serviceRead == 0 && loadCount == 0 && !Has(diagnostic),
              "an unusable NT version is reported once per port");
        Detach(&hostB);
        Detach(&hostA);
    }
}

static void TestClassHiveWait(void)
{
    static const char armed[] = "Software hive not loaded; storage class load retried every 2 s for the first 120 s";
    static const char slowed[] = "Software hive still not loaded after 120 s; "
                                 "storage class load retried every 30 s while a disk or CD drive is present";
    static const char cancelled[] = "storage class load wait cancelled, no disk or CD drive present";
    const char *logged;
    ULONG savedClock = clockMs;
    unsigned i;

    BeginIdeScan();
    ntVersion = L"3.51";
    versionOpenStatus = STATUS_OBJECT_PATH_NOT_FOUND;
    loadMakesDisk = 1;
    RtlInitUnicodeString(&diskDriver.DriverName, L"\\Driver\\Scsidisk");
    Attach(&hostA, 1, RDCUCL_OK, RDCUCL_OK);
    RunScan();
    clockMs += 1999UL;
    Turn();
    check(scanRoutine == NULL && versionReads == 1 && loadCount == 0,
          "the hive retry is not due before two seconds");
    clockMs++;
    for (i = 0; i < 3; i++) {
        RunScan();
        check(versionReads == i + 2 && loadCount == 0 && diskSends == 0,
              "a due retry reads the version once while the hive is missing");
        clockMs += 2000UL;
    }
    versionOpenStatus = STATUS_SUCCESS;
    RunScan();
    clockMs += 2000UL;
    Turn();
    check(versionReads == 5 && loadCount == 1 && loadKey == ScsiKey && aliasLoads == 0 &&
          diskSends == 1 && scanRoutine == NULL && Has("class Scsidisk load status 00000000"),
          "the available hive yields one native class load and one disk rescan");
    logged = strstr(logText, armed);
    check(logged != NULL && strstr(logged + 1, armed) == NULL && !Has(slowed),
          "the successful wait was armed once");
    Detach(&hostA);

    BeginIdeScan();
    clockMs = 0xffffffffUL - 1000UL;
    versionOpenStatus = STATUS_OBJECT_NAME_NOT_FOUND;
    Attach(&hostA, 1, RDCUCL_OK, RDCUCL_OK);
    RunScan();
    for (i = 1; i < 60; i++) {
        clockMs += 2000UL;
        RunScan();
        check(versionReads == i + 1 && !Has(slowed),
              "the hive retry stays on the two-second cadence for the first 120 seconds");
    }
    clockMs += 2000UL;
    RunScan();
    check(versionReads == 61 && Has(slowed),
          "the 120-second retry switches to the slow cadence across clock wrap");
    for (i = 0; i < 3; i++) {
        clockMs += 2000UL;
        Turn();
        check(scanRoutine == NULL, "the fast cadence stops after 120 seconds");
        clockMs += 27999UL;
        Turn();
        check(scanRoutine == NULL && versionReads == 61 + i,
              "the slow retry is not due before 30 seconds");
        clockMs++;
        RunScan();
        check(versionReads == 62 + i && loadCount == 0,
              "the missing hive is still retried every 30 seconds");
    }
    logged = strstr(logText, slowed);
    check(logged != NULL && strstr(logged + 1, slowed) == NULL,
          "the change to the slow cadence is logged once");
    Detach(&hostA);
    RunScan();
    clockMs += 30000UL;
    Turn();
    check(scanRoutine == NULL && versionReads == 64 && Has(cancelled),
          "removing the last disk ends the slow hive wait");
    clockMs = savedClock;

    BeginIdeScan();
    versionOpenStatus = STATUS_OBJECT_NAME_NOT_FOUND;
    Attach(&hostA, 1, RDCUCL_OK, RDCUCL_OK);
    RunScan();
    Detach(&hostA);
    clockMs += 2000UL;
    RunScan();
    clockMs += 2000UL;
    Turn();
    logged = strstr(logText, cancelled);
    check(scanRoutine == NULL && versionReads == 1 && loadCount == 0 &&
          logged != NULL && strstr(logged + 1, cancelled) == NULL,
          "the last disk leaving cancels the wait without another version read");
    versionOpenStatus = STATUS_SUCCESS;
    loadMakesDisk = 1;
    Attach(&hostA, 1, RDCUCL_OK, RDCUCL_OK);
    RunScan();
    check(versionReads == 2 && loadCount == 1 && diskSends == 1,
          "a later arrival gets a fresh class load attempt");
    Detach(&hostA);

    BeginIdeScan();
    versionOpenStatus = STATUS_OBJECT_NAME_NOT_FOUND;
    Attach(&hostA, 1, RDCUCL_OK, RDCUCL_OK);
    RunScan();
    diskAt = 1;
    versionOpenStatus = STATUS_SUCCESS;
    clockMs += 2000UL;
    RunScan();
    clockMs += 2000UL;
    Turn();
    check(scanRoutine == NULL && versionReads == 2 && loadCount == 0 && diskSends == 1,
          "finding an existing class disk ends the hive wait without loading the class");
    Detach(&hostA);

    for (i = 0; i < 3; i++) {
        BeginIdeScan();
        if (i == 0) {
            versionValueStatus = STATUS_OBJECT_NAME_NOT_FOUND;
        } else if (i == 1) {
            versionValueStatus = STATUS_OBJECT_PATH_NOT_FOUND;
        } else {
            versionOpenStatus = STATUS_ACCESS_DENIED;
        }
        Attach(&hostA, 1, RDCUCL_OK, RDCUCL_OK);
        RunScan();
        clockMs += 2000UL;
        Turn();
        check(scanRoutine == NULL && !keyOpen && versionReads == 1 && loadCount == 0 &&
              Has("cannot read the NT version for disk class load") && !Has(armed),
              "a missing version value or denied key open does not arm a hive wait");
        Detach(&hostA);
    }
}

static void BeginNativeDiskScan(const WCHAR *Version, const WCHAR *Owner)
{
    BeginScanPort(3);
    ntVersion = Version;
    RtlInitUnicodeString(&diskDriver.DriverName, Owner);
    diskAt = 0;
    diskAppear = 1;
    diskAppearsAt = 1;
    layoutPort = 2;
    layoutReply = LayoutAfterPlaceholder;
    nativeCapacity = STICK_LAST;
    partZeroNumber = 1;
    modelStick = 1;
}

static void TestNativeDiskVersion(void)
{
    static const struct {
        const WCHAR *Version;
        const WCHAR *Owner;
        BOOLEAN Nt31;
    } cases[] = {
        { L"3.1", L"\\Driver\\Scsidisk", TRUE },
        { L"3.10", L"\\Driver\\Scsidisk", TRUE },
        { L"3.50", L"\\Driver\\Scsidisk", FALSE },
        { L"3.51", L"\\Driver\\Scsidisk", FALSE },
        { L"4.0", L"\\Driver\\Disk", FALSE }
    };
    static const char refreshFailure[] = "cannot refresh Harddisk1 geometry (c0000185), bytes 0";
    const char *logged;
    unsigned i;
    int pull;

    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        BeginNativeDiskScan(cases[i].Version, cases[i].Owner);
        Attach(&hostA, 1, RDCUCL_OK, RDCUCL_OK);
        RunScan();
        check(versionReads == 1 && !loadCount && !serviceRead && diskSends == 1,
              "a native disk rescan reads the version without loading the class");
        check(geometryReads == cases[i].Nt31 && layoutReads == 1 && partReads == 1 &&
              dosOwned[2] == cases[i].Nt31,
              "with a native disk present only NT 3.1 refreshes geometry and accepts a zero partition number");
        ChangeScanDisk();
        RunScan();
        check(versionReads == 1 && diskSends == 2 && !loadCount,
              "the next scan uses the known version without loading the class");
        Detach(&hostA);
        RunScan();
    }

    for (pull = 0; pull < 2; pull++) {
        BeginNativeDiskScan(L"3.1", L"\\Driver\\Scsidisk");
        geometryFails = 1;
        geometryPull = pull;
        Attach(&hostA, 1, RDCUCL_OK, RDCUCL_OK);
        RunScan();
        logged = strstr(logText, refreshFailure);
        check(geometryReads == 1 && logged != NULL && strstr(logged + 1, refreshFailure) == NULL,
              "a failed NT 3.1 geometry refresh is logged once");
        check(layoutReads == !pull && dosOwned[2] == !pull,
              "after a failed refresh NT 3.1 reads the layout and assigns a letter if the medium remains");
        if (!pull) {
            Detach(&hostA);
        }
        RunScan();
    }
}

static void TestNativeDiskHiveWait(void)
{
    ULONG savedClock = clockMs;
    static const char readFailure[] = "cannot read the NT version for disk class load";
    const char *logged;

    BeginNativeDiskScan(L"3.1", L"\\Driver\\Scsidisk");
    versionOpenStatus = STATUS_OBJECT_PATH_NOT_FOUND;
    Attach(&hostA, 1, RDCUCL_OK, RDCUCL_OK);
    RunScan();
    check(versionReads == 1 && !loadCount && diskSends == 1 && !addressReads &&
          !geometryReads && !layoutReads && !dosCreated && Has("Software hive not loaded"),
          "a missing hive defers the letter pass even when a native disk can be rescanned");
    clockMs += 1999UL;
    Turn();
    check(scanRoutine == NULL && versionReads == 1, "the native disk waits two seconds for the first retry");
    clockMs++;
    RunScan();
    check(versionReads == 2 && !addressReads, "the native disk retries without reading letters while the hive is missing");
    clockMs += 118000UL;
    RunScan();
    check(versionReads == 3 && !addressReads && Has("retried every 30 s"),
          "the native disk uses the slow hive retry after 120 seconds");
    versionOpenStatus = STATUS_SUCCESS;
    clockMs += 29999UL;
    Turn();
    check(scanRoutine == NULL && versionReads == 3, "the slow native disk retry waits the full 30 seconds");
    clockMs++;
    RunScan();
    check(versionReads == 4 && !loadCount && geometryReads == 1 && layoutReads == 1 && dosOwned[2],
          "the native disk reads the version before assigning a letter when the hive appears");
    clockMs += 30000UL;
    Turn();
    check(scanRoutine == NULL && versionReads == 4, "the native disk stops retrying after a successful version read");
    Detach(&hostA);
    RunScan();

    BeginNativeDiskScan(L"3.1", L"\\Driver\\Scsidisk");
    versionOpenStatus = STATUS_OBJECT_NAME_NOT_FOUND;
    Attach(&hostA, 1, RDCUCL_OK, RDCUCL_OK);
    RunScan();
    Detach(&hostA);
    RunScan();
    clockMs += 2000UL;
    Turn();
    check(scanRoutine == NULL && versionReads == 1 && !addressReads &&
          Has("storage class load wait cancelled, no disk or CD drive present"),
          "removing the last USB disk cancels the wait with a native disk still present");

    BeginNativeDiskScan(L"3.51", L"\\Driver\\Scsidisk");
    versionOpenStatus = STATUS_ACCESS_DENIED;
    nativePartStart = STICK_START;
    Attach(&hostA, 1, RDCUCL_OK, RDCUCL_OK);
    RunScan();
    ChangeScanDisk();
    RunScan();
    clockMs += 2000UL;
    Turn();
    logged = strstr(logText, readFailure);
    check(scanRoutine == NULL && versionReads == 2 && !loadCount && !geometryReads &&
          layoutReads == 2 && dosOwned[2] && logged != NULL && strstr(logged + 1, readFailure) == NULL,
          "a denied version read logs once and the native disk letter pass proceeds without a hive wait");
    Detach(&hostA);
    RunScan();
    clockMs = savedClock;
}

static void TestNt31PartitionNumber(void)
{
    static const struct {
        const WCHAR *Version;
        int Service;
        BOOLEAN ScsidiskOwner;
        int Reply;
        BOOLEAN Assign;
        const char *Check;
    } cases[] = {
        { L"3.1", ScsiKey, TRUE, PartRefresh, TRUE, "NT 3.1 assigns a letter for a matching zero ordinal" },
        { L"3.10", ScsiKey, TRUE, PartRefresh, TRUE, "NT 3.10 assigns a letter for a matching zero ordinal" },
        { L"3.1", ScsiKey, TRUE, PartAbsent, FALSE, "NT 3.1 requires an existing partition" },
        { L"3.1", ScsiKey, TRUE, PartWrongOwner, FALSE, "NT 3.1 rejects a foreign partition owner" },
        { L"3.1", ScsiKey, TRUE, PartWrongStart, FALSE, "NT 3.1 rejects a zero ordinal with the wrong offset" },
        { L"3.1", ScsiKey, TRUE, PartWrongLength, FALSE, "NT 3.1 rejects a zero ordinal with the wrong length" },
        { L"3.1", ScsiKey, TRUE, PartWrongNumber, FALSE, "NT 3.1 rejects a wrong nonzero ordinal" },
        { L"3.1", ScsiKey, FALSE, PartRefresh, FALSE, "NT 3.1 rejects a zero ordinal from Disk" },
        { L"3.50", ScsiKey, TRUE, PartRefresh, FALSE, "NT 3.50 rejects a zero ordinal" },
        { L"3.51", ScsiKey, TRUE, PartRefresh, FALSE, "NT 3.51 rejects a zero ordinal" },
        { L"4.0", DiskKey, FALSE, PartRefresh, FALSE, "NT 4.0 rejects a zero ordinal" }
    };
    unsigned i;
    UNICODE_STRING target;

    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        BeginIdeScan();
        ntVersion = cases[i].Version;
        expectedServiceKey = cases[i].Service;
        if (cases[i].ScsidiskOwner) {
            RtlInitUnicodeString(&diskDriver.DriverName, L"\\Driver\\Scsidisk");
        }
        loadMakesDisk = 1;
        diskStatus = STATUS_INVALID_DEVICE_REQUEST;
        layoutPort = 2;
        layoutReply = LayoutAfterPlaceholder;
        nativeCapacity = STICK_LAST;
        partReply = cases[i].Reply;
        partZeroNumber = 1;
        modelStick = 1;
        Attach(&hostA, 1, RDCUCL_OK, RDCUCL_OK);
        RunScan();
        check(loadCount == 1 && loadKey == cases[i].Service && aliasLoads == 0 &&
              Has("load status 00000000") && Has("Harddisk1 Partition0 appeared after disk class load") &&
              diskSends == 1 && Has("disk rescan issued for SCSI port 2, status c0000010"),
              "the class load creates a disk before the unsupported rescan");
        check(layoutReads == 1 && partOpens != 0 &&
              partReads == (partReply != PartAbsent && partReply != PartWrongOwner),
              "the unnumbered layout probes the numbered partition and only reads a same-owner partition");
        RtlInitUnicodeString(&target, linkTarget);
        if (cases[i].Assign) {
            check(dosCreated == 1 && dosOwned[2] &&
                  WEqualStr(&target, "\\Device\\Harddisk1\\Partition1"), cases[i].Check);
        } else {
            check(dosCreated == 0 && Has("Harddisk1 has unnumbered extents with no matching partition device"),
                  cases[i].Check);
        }
        Detach(&hostA);
        RunScan();
        check(!dosOwned[2], "removing the disk releases any letter from the partition refresh");
    }
}

static void TestMountedPartitionReplug(void)
{
    static const struct {
        const WCHAR *Version;
        int Service;
        BOOLEAN Nt31;
        int Reply;
    } cases[] = {
        { L"3.1", ScsiKey, TRUE, PartRefresh },
        { L"3.10", ScsiKey, TRUE, PartRefresh },
        { L"3.1", ScsiKey, TRUE, PartWrongLength },
        { L"3.1", ScsiKey, TRUE, PartAbsent },
        { L"3.5", ScsiKey, FALSE, PartRefresh },
        { L"3.50", ScsiKey, FALSE, PartRefresh },
        { L"3.51", ScsiKey, FALSE, PartRefresh },
        { L"4.0", DiskKey, FALSE, PartRefresh }
    };
    static const char queryFailure[] = "Harddisk1 Partition1 query on device type 8 failed (c000000d)\n";
    unsigned i;
    UNICODE_STRING target;

    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        BeginIdeScan();
        ntVersion = cases[i].Version;
        expectedServiceKey = cases[i].Service;
        RtlInitUnicodeString(&diskDriver.DriverName, L"\\Driver\\Scsidisk");
        loadMakesDisk = 1;
        diskStatus = STATUS_INVALID_DEVICE_REQUEST;
        layoutPort = 2;
        layoutReply = LayoutAfterPlaceholder;
        nativeCapacity = STICK_LAST;
        modelStick = 1;

        Attach(&hostA, 1, RDCUCL_OK, RDCUCL_OK);
        RunScan();
        check(geometryReads == cases[i].Nt31 && layoutReads == 1,
              "the first Scsidisk scan refreshes geometry before layout only on NT 3.1");
        check(loadCount == 1 && loadKey == cases[i].Service && partReads == 1 &&
              dosCreated == 1 && dosOwned[2], "the first scan assigns C: through the class device");

        numberedVpb.Flags = VPB_MOUNTED;
        numberedDisk.Vpb = &numberedVpb;
        Detach(&hostA);
        RunScan();
        check(!dosOwned[2] && dosDeletes == 1, "pulling the mounted stick releases C:");

        numberedDisk.Flags |= DO_VERIFY_VOLUME;
        nativePartStart = 0;
        partReply = cases[i].Reply;
        partZeroNumber = cases[i].Nt31;
        logText[0] = 0;
        Attach(&hostA, 1, RDCUCL_OK, RDCUCL_OK);
        RunScan();
        check(geometryReads == 2 * cases[i].Nt31 && layoutReads == 2,
              "the Scsidisk replug refreshes geometry again only on NT 3.1");
        check(partReads == 1 + (cases[i].Nt31 && partReply != PartAbsent) &&
              partFsReads == !cases[i].Nt31,
              "only NT 3.1 queries the class device behind the mounted filesystem");
        if (cases[i].Nt31 && partReply == PartRefresh) {
            RtlInitUnicodeString(&target, linkTarget);
            check(dosCreated == 2 && dosOwned[2] &&
                  WEqualStr(&target, "\\Device\\Harddisk1\\Partition1"),
                  "the matching mounted partition regains C: on replug");
        } else {
            check(dosCreated == 1 && !dosOwned[2] &&
                  Has("Harddisk1 has unnumbered extents with no matching partition device"),
                  "a mismatch, a missing partition or a rejected control leaves C: free");
        }
        check(Has(queryFailure) == !cases[i].Nt31,
              "only a failed control reports the dispatch device type and status");
        check((numberedDisk.Flags & DO_VERIFY_VOLUME) != 0, "the refresh preserves DO_VERIFY_VOLUME");
        Detach(&hostA);
        RunScan();
        check(!dosOwned[2], "the last pull leaves C: free");
    }
}

static void TestClassLoad(void)
{
    UNICODE_STRING target;

    BeginIdeScan();
    serviceMissing = 1;
    Attach(&hostA, 1, RDCUCL_OK, RDCUCL_OK);
    RunScan();
    check(loadCount == 0 && serviceRead == 1 && Has("class Disk service Start unavailable (c0000034)"),
          "a missing native service is reported without a load");
    clockMs += 2000UL;
    Turn();
    check(scanRoutine == NULL && versionReads == 1 && serviceRead == 1 && loadCount == 0,
          "a missing service key does not retry after a successful version read");
    Detach(&hostA);

    BeginIdeScan();
    serviceStart = 4;
    Attach(&hostA, 1, RDCUCL_OK, RDCUCL_OK);
    RunScan();
    check(loadCount == 0 && serviceRead == 1 && Has("class Disk service disabled"),
          "a disabled native service stays disabled");
    Detach(&hostA);

    BeginIdeScan();
    serviceType = 2;
    Attach(&hostA, 1, RDCUCL_OK, RDCUCL_OK);
    RunScan();
    check(loadCount == 0 && serviceRead == 2 && Has("class Disk service unusable"),
          "a non-kernel service cannot be loaded");
    Detach(&hostA);

    BeginIdeScan();
    loadStatus = STATUS_IO_DEVICE_ERROR;
    loadMakesDisk = 1;
    Attach(&hostA, 1, RDCUCL_OK, RDCUCL_OK);
    RunScan();
    check(loadCount == 1 && loadKey == DiskKey && diskOpens == 64 && diskSends == 0 &&
          Has("class Disk load status c0000185"), "a failed load is logged without a recheck or an IOCTL");
    RdcuMsNtTurn();
    check(scanRoutine == NULL && loadCount == 1, "a native loader failure cannot loop");
    diskAt = -1;
    loadMakesDisk = 0;
    ChangeScanDisk();
    RunScan();
    check(loadCount == 1, "a media notice does not retry the load");
    Attach(&hostB, 1, RDCUCL_OK, RDCUCL_OK);
    RunScan();
    check(loadCount == 2, "a subsequent new disk re-arms one class load");
    Detach(&hostB);
    Detach(&hostA);

    BeginIdeScan();
    Attach(&hostA, 1, RDCUCL_OK, RDCUCL_OK);
    RunScan();
    check(loadCount == 1 && diskOpens == 128 && diskSends == 0 &&
          Has("class Disk load status 00000000") && Has("no SCSI class disk after disk class load"),
          "a successful load with no class-owned disk reports the discovery gap");
    Detach(&hostA);

    BeginIdeScan();
    ntVersion = L"3.51";
    RtlInitUnicodeString(&diskDriver.DriverName, L"\\Driver\\Scsidisk");
    loadStatus = STATUS_IMAGE_ALREADY_LOADED;
    aliasMode = AliasNoDisk;
    Attach(&hostA, 1, RDCUCL_OK, RDCUCL_OK);
    RunScan();
    check(loadCount == 1 && loadKey == ScsiKey && diskOpens == 192 && diskSends == 0 &&
          Has("class Scsidisk load status c000010e") && Has("disk class image already loaded without a SCSI class disk"),
          "already loaded requires a recheck, and reports a missing class disk");
    Detach(&hostA);

    BeginIdeScan();
    loadStatus = STATUS_IMAGE_ALREADY_LOADED;
    loadMakesDisk = 1;
    Attach(&hostA, 1, RDCUCL_OK, RDCUCL_OK);
    RunScan();
    check(loadCount == 1 && aliasLoads == 0 && !aliasKey && diskSends == 1 && Has("SCSI class disk found after disk class load"),
          "already loaded can still yield a usable class disk");
    Detach(&hostA);

    BeginIdeScan();
    loadMakesDisk = 1;
    layoutPort = 2;
    dosOccupied[2] = 1;
    Attach(&hostA, 1, RDCUCL_OK, RDCUCL_OK);
    RunScan();
    check(loadCount == 1 && diskSends == 1 && layoutReads == 1 && dosOwned[3] && dosOwned[4] &&
          !dosOwned[2] && !dosOwned[5] && Has("Harddisk1 Partition0 appeared after disk class load") &&
          Has("DOS letter D: assigned to Harddisk1 Partition1") &&
          Has("DOS letter E: assigned to Harddisk1 Partition3"), "a successful load assigns only recognized partitions");
    RtlInitUnicodeString(&target, linkTarget);
    check(WEqualStr(&target, "\\Device\\Harddisk1\\Partition3"),
          "a DOS link names the numbered partition, not Partition0");
    Attach(&hostB, 1, RDCUCL_OK, RDCUCL_OK);
    RunScan();
    check(loadCount == 1 && diskSends == 2 && !dosOwned[5] && dosOwned[3] && dosOwned[4],
          "an existing class disk uses the IOCTL and no duplicate letters");
    Detach(&hostB);
    RunScan();
    check(dosOwned[3] && dosOwned[4] && diskSends == 2, "another slot leaving does not remove our links or rescan");
    Detach(&hostA);
    RunScan();
    check(!dosOwned[3] && !dosOwned[4] && dosOccupied[2] && diskSends == 2,
          "the removed disk's links are deleted, with an occupied letter untouched");
    Attach(&hostA, 1, RDCUCL_OK, RDCUCL_OK);
    RunScan();
    check(dosOwned[3] && dosOwned[4] && diskSends == 3,
          "replug rediscovers the same native disk and recreates the links");
    Detach(&hostA);
    RunScan();
}

static void TestLateLetters(void)
{
    int reads;

    BeginScanPort(3);
    diskAppear = 1;
    layoutPort = 3;
    Attach(&hostA, 1, RDCUCL_OK, RDCUCL_OK);
    RunScan();
    check(layoutReads == 0 && !dosOwned[2] &&
          Has("SCSI address rejected (00000000), bytes 8 length 8 port 3 (ours 2)"),
          "a disk on another SCSI port is logged without assigning a letter");
    logText[0] = 0;
    RdcuClUtLevel = RDCUCL_UT_ERR;
    reads = addressReads;
    ChangeScanDisk();
    RunScan();
    RdcuClUtLevel = RDCUCL_UT_INFO;
    check(addressReads > reads && layoutReads == 0 && !Has("SCSI address rejected"),
          "another scan does not report a foreign port at error level");

    layoutPort = 2;
    layoutInvalid = 1;
    ChangeScanDisk();
    RunScan();
    check(layoutReads == 1 && !dosOwned[2] && Has("cannot read Harddisk0 partition layout"),
          "a truncated partition array cannot create a link");

    layoutInvalid = 0;
    pullDuringLayout = 1;
    ChangeScanDisk();
    RunScan();
    check(layoutReads == 2 && !dosCreated && !dosOwned[2] && !dosOwned[3] && hostA.Inst == NULL,
          "a pull while reading the layout cannot assign letters");
    RunScan();

    BeginScanPort(3);
    diskAppear = 1;
    layoutPort = 2;
    memset(dosOccupied, 1, sizeof(dosOccupied));
    dosOccupied[25] = 0;
    Attach(&hostA, 1, RDCUCL_OK, RDCUCL_OK);
    RunScan();
    check(dosCreated == 1 && dosOwned[25] && Has("DOS letter Z: assigned to Harddisk0 Partition1") &&
          Has("no free DOS letter for Harddisk0 Partition3"), "letter search reaches Z and stops there");
    Detach(&hostA);
    RunScan();
    check(!dosOwned[25], "the last letter is also cleaned up");

    BeginScanPort(3);
    diskAppear = 1;
    layoutPort = 2;
    Attach(&hostA, 1, RDCUCL_OK, RDCUCL_OK);
    RunScan();
    check(dosOwned[2] && dosOwned[3] && !dosOwned[4] && Has("Harddisk0 Partition0 appeared after disk rescan"),
          "the ordinary late rescan assigns letters starting at C");
    Detach(&hostA);
    RunScan();
    check(!dosOwned[2] && !dosOwned[3], "a removed disk loses the links from an ordinary rescan");
}

static void TestClassAlias(void)
{
    int version, mode;

    for (version = 0; version < 2; version++) {
        BeginIdeScan();
        if (version) {
            ntVersion = L"3.51";
            nativeImagePath = L"system32\\Drivers\\SCSIDISK.SYS";
        } else {
            nativeImagePath = L"\\SystemRoot\\System32\\Drivers\\DISK.SYS";
            nativeObjectName = L"\\Driver\\Disk";
        }
        loadStatus = STATUS_IMAGE_ALREADY_LOADED;
        layoutPort = 2;
        Attach(&hostA, 1, RDCUCL_OK, RDCUCL_OK);
        RunScan();
        check(loadCount == 1 && aliasLoads == 1 && aliasValues == (version ? 4 : 5) &&
              aliasKey && !aliasHandle && aliasLink && !aliasDeletes && !aliasLinkDeletes &&
              diskSends == 1 && dosOwned[2] &&
              Has(version ? "alias Scsidisk result 00000000" : "alias Disk result 00000000") &&
              Has("Harddisk1 Partition0 appeared after disk class load") &&
              Has("DOS letter C: assigned to Harddisk1 Partition1"),
              "the native loader recovers the IDE-only class and letters after the image collision");
        Detach(&hostA);
        RunScan();
        check(!dosOwned[2], "the alias-loaded disk loses its letter on removal");
        Attach(&hostA, 1, RDCUCL_OK, RDCUCL_OK);
        RunScan();
        check(loadCount == 1 && aliasLoads == 1 && diskSends == 2 && dosOwned[2],
              "later arrivals go directly to the loaded class");
        Detach(&hostA);
        RunScan();
    }

    BeginIdeScan();
    loadStatus = STATUS_IMAGE_ALREADY_LOADED;
    aliasMode = AliasNoDisk;
    layoutPort = 2;
    Attach(&hostA, 1, RDCUCL_OK, RDCUCL_OK);
    RunScan();
    check(aliasLoaded && aliasLoads == 1 && !diskSends &&
          Has("disk alias loaded, waiting for a class disk"), "report an alias whose disk cannot yet open");
    Detach(&hostA);
    RunScan();
    Attach(&hostA, 1, RDCUCL_OK, RDCUCL_OK);
    RunScan();
    check(loadCount == 1 && aliasLoads == 1 && !diskSends, "do not load an already initialized alias");
    aliasHiddenDisk = 0;
    ChangeScanDisk();
    RunScan();
    check(aliasLoads == 1 && diskSends == 1 && dosOwned[2],
          "when a class disk becomes visible, rescan and letter it using the saved vacancy");
    Detach(&hostA);
    RunScan();

    for (mode = AliasKeyFailure; mode <= AliasCleanupFailure; mode++) {
        int called, keyCreated;

        if (mode == AliasNoDisk) {
            continue;
        }
        called = mode == AliasLoadFailure || mode == AliasCleanupFailure;
        keyCreated = mode != AliasKeyFailure && mode != AliasKeyExists && mode != AliasPullBeforeCreate;
        BeginIdeScan();
        loadStatus = STATUS_IMAGE_ALREADY_LOADED;
        aliasMode = mode;
        if (mode == AliasCleanupFailure) {
            ntVersion = L"3.51";
        }
        Attach(&hostA, 1, RDCUCL_OK, RDCUCL_OK);
        RunScan();
        check(loadCount == 1 && aliasLoads == called && aliasDeletes == keyCreated &&
              aliasLinkDeletes == (called || mode == AliasPull) && !aliasHandle &&
              aliasLink == (mode == AliasCleanupFailure) && aliasKey == (mode == AliasCleanupFailure) &&
              !diskSends && !aliasLoaded, "each alias failure cleans up only the objects it created");
        if (mode == AliasPullBeforeCreate) {
            check(Has("alias deferred until a disk is present"), "check presence before creating the alias");
        }
        if (hostA.Inst != NULL) {
            Detach(&hostA);
        }
        if (mode == AliasLoadFailure || mode == AliasCleanupFailure ||
            mode == AliasKeyExists || mode == AliasLinkExists) {
            RunScan();
            aliasMode = AliasOk;
            Attach(&hostA, 1, RDCUCL_OK, RDCUCL_OK);
            RunScan();
            check(aliasLoaded && aliasLoads == called + 1 && diskSends == 1 &&
                  aliasKey == (mode == AliasLoadFailure ? 1 : 2) && aliasLink == aliasKey,
                  "retry a failed alias load even if its old names survived");
            Detach(&hostA);
            RunScan();
        }
    }
    BeginIdeScan();
    ntVersion = L"3.51";
    loadStatus = STATUS_IMAGE_ALREADY_LOADED;
    aliasMode = AliasKeyExists;
    layoutPort = 2;
    Attach(&hostA, 1, RDCUCL_OK, RDCUCL_OK);
    RunScan();
    for (mode = 1; mode <= 10; mode++) {
        Detach(&hostA);
        RunScan();
        if (mode == 10) {
            aliasMode = AliasOk;
        }
        Attach(&hostA, 1, RDCUCL_OK, RDCUCL_OK);
        RunScan();
    }
    check(loadCount == 11 && aliasKey == 11 && aliasLink == 11 && dosOwned[2],
          "the eleventh attempt loads alias 10 and recognizes its derived owner");
    Detach(&hostA);
    RunScan();

    for (mode = 0; mode < 5; mode++) {
        BeginIdeScan();
        loadStatus = STATUS_IMAGE_ALREADY_LOADED;
        if (mode == 1) {
            nativeObjectName = L"\\Driver\\OtherDisk";
        } else if (mode == 0) {
            nativeImagePath = L"\\SystemRoot\\System32\\Drivers\\other.sys";
        } else {
            nativeImagePath = L"\\SystemRoot\\System32\\Drivers\\disk.sys";
            aliasBadImage = mode - 1;
        }
        Attach(&hostA, 1, RDCUCL_OK, RDCUCL_OK);
        RunScan();
        check(loadCount == 1 && !aliasLoads && !aliasDeletes && !aliasHandle &&
              Has(mode == 1 ? "alias refused by native ObjectName" : "alias refused by native ImagePath"),
              "an invalid or customized inbox service never becomes an alias load");
        Detach(&hostA);
    }
}

static void TestPopulatedScan(void)
{
    ULONG savedClock = clockMs;

    clockMs = TEST_START_MS;
    BeginScanPort(3);
    modelStick = 1;
    layoutReply = LayoutFromFirstScan;
    diskAppear = 1;
    diskAppearsAt = 1;
    layoutPort = 2;
    dosOccupied[2] = 1;
    Attach(&hostA, 1, RDCUCL_OK, RDCUCL_OK);
    RunScan();
    check(dosLookups == 1, "the late scan runs the link resolver");
    check(!geometryReads && !partReads && layoutReads == 1 && dosCreated == 1 && dosOwned[3] &&
          !dosOwned[2] && Has("DOS letter D: assigned to Harddisk1 Partition1"),
          "the first hosted scan assigns D: to the real FAT16 partition without a refresh");
    Detach(&hostA);
    RunScan();
    check(!dosOwned[3] && dosOccupied[2], "pulling the stick releases D: only");
    clockMs = savedClock;
}

static void TestSlotPlaceholder(void)
{
    ULONG savedClock = clockMs;
    int mode;

    clockMs = TEST_START_MS;
    BeginScanPort(3);
    modelStick = 1;
    Attach(&hostA, 1, RDCUCL_OK, RDCUCL_OK);
    RescanInquiry();
    UsbScsiPlaceholder(24);
    check(ReadCapacity(0) == STICK_LAST, "an already ready unit supplies its capacity when placeholders are set");
    Detach(&hostA);
    check(ReadCapacity(0) == 0, "a pull after the real capacity read cannot restore the placeholder");
    RunScan();

    BeginScanPort(3);
    RescanInquiry();
    modelStick = 1;
    Attach(&hostA, 1, RDCUCL_OK, RDCUCL_OK);
    Detach(&hostA);
    check(ReadCapacity(0) == PLACEHOLDER_LAST, "a pull before the first capacity read restores the reservation");
    RunScan();

    for (mode = 0; mode < 2; mode++) {
        BeginScanPort(3);
        if (mode) {
            RtlInitUnicodeString(&diskDriver.DriverName, L"\\Driver\\Scsidisk");
        }
        RescanInquiry();
        modelStick = emptyReader = 1;
        Attach(&hostA, 1, RDCUCL_OK, RDCUCL_OK);
        check(ReadCapacity(0) == PLACEHOLDER_LAST, "attachment of an empty reader keeps the reservation");
        UsbScsiPlaceholder(24);
        nativeCapacity = ReadCapacity(0);
        check(nativeCapacity == PLACEHOLDER_LAST, "an empty attached reader reserves the placeholder capacity");
        nativePartStart = mode ? STICK_START : 2048;
        if (mode) {
            nativeCapacity = STICK_LAST; /* Scsidisk model supplies its capacity without a separate IOCTL. */
        }
        layoutReply = LayoutAfterPlaceholder;
        diskAppear = 1;
        diskAppearsAt = 1;
        layoutPort = 2;
        RunScan();
        check(!dosCreated && !layoutReads, "an empty reader has no letter");
        hostA.Inst->Units[0].InsertNext = 1;
        RunScan();
        check(dosOwned[2] && geometryReads == !mode && layoutReads == 1,
              "inserting a card retires the placeholder and queues the letter pass");
        hostA.Inst->Units[0].Attention = 0;
        hostA.Inst->Units[0].ChangeNext = 1;
        RdcuMsNtTurn();
        check(!hostA.Inst->Units[0].Attention, "a later notice does not repeat the placeholder attention");
        RunScan();
        Detach(&hostA);
        RunScan();
        check(!dosOwned[2], "removing the reader cleans up the card's letter");
    }
    clockMs = savedClock;
}

static void TestPlaceholderLetters(void)
{
    UCHAR read[10] = { 0x28, 0, 0, 0, 0, 0, 0, 0, 1, 0 };
    static const UCHAR tur[6] = { 0 };
    ULONG lba, savedClock = clockMs;
    int mode, part;

    /* Begin gives the test port new placeholders. The slot layer's
       first inquiry is shared with the other tests in this process. */
    clockMs = TEST_START_MS;
    for (mode = PartRefresh; mode <= PartGeometryPull; mode++) {
        BeginScanPort(3);
        RescanInquiry();
        nativeCapacity = ReadCapacity(0);
        check(nativeCapacity == PLACEHOLDER_LAST, "Disk caches the empty slot's geometry");
        NewSrb(SRB_FUNCTION_EXECUTE_SCSI, 0, read, sizeof(read), 512, SRB_FLAGS_DATA_IN);
        check(SrbTurn() == STATUS_SUCCESS && dataBuf[450] == 0x06 &&
              dataBuf[510] == 0x55 && dataBuf[511] == 0xAA, "Disk reads the empty slot's synthetic MBR");
        nativePartStart = (ULONG)dataBuf[454] | ((ULONG)dataBuf[455] << 8);
        check(nativePartStart == 2048 && nativePartStart != STICK_START, "the saved extent differs from the FAT16 stick");
        for (part = 4; part <= 24 && mode != PartEarlyAttach; part++) {
            lba = 2048UL * part - 32;
            read[4] = (UCHAR)(lba >> 8);
            read[5] = (UCHAR)lba;
            NewSrb(SRB_FUNCTION_EXECUTE_SCSI, 0, read, sizeof(read), 512, SRB_FLAGS_DATA_IN);
            check(SrbTurn() == STATUS_SUCCESS && dataBuf[510] == 0x55 && dataBuf[511] == 0xAA,
                  "Disk walks the placeholder's extended partition chain");
        }
        read[4] = read[5] = 0;
        check(Has("slot 0: placeholder done (partition table read)") == (mode != PartEarlyAttach),
              "Disk either finishes the placeholder chain or is interrupted by attachment");
        layoutReply = LayoutAfterPlaceholder;
        partReply = mode;
        pullDuringLayout = mode == PartPullBeforeOpen || mode == PartNewMediumBeforeOpen;
        geometryShort = mode == PartGeometryShort;
        geometryPull = mode == PartGeometryPull;
        diskAppear = 1;
        diskAppearsAt = 1;
        layoutPort = 2;
        modelStick = 1;
        Attach(&hostA, 1, RDCUCL_OK, RDCUCL_OK);
        NewSrb(SRB_FUNCTION_EXECUTE_SCSI, 0, tur, sizeof(tur), 0, 0);
        check(SrbTurn() == STATUS_IO_DEVICE_ERROR && (senseBuf[2] & 0x0F) == 0x06 && senseBuf[12] == 0x28,
              "a real stick replacing the placeholder announces UNIT ATTENTION on its first request");
        NewSrb(SRB_FUNCTION_EXECUTE_SCSI, 0, tur, sizeof(tur), 0, 0);
        check(SrbTurn() == STATUS_SUCCESS, "the retry reaches the real medium");
        RunScan();
        check(geometryReads == 1 && nativeCapacity == STICK_LAST,
              "read-only geometry refresh replaces the cached placeholder capacity");
        if (geometryShort || geometryPull) {
            check(!layoutReads && !partReads && !dosCreated,
                  "a short geometry reply or a pull during refresh leaves the disk unlettered");
            if (hostA.Inst != NULL) {
                Detach(&hostA);
            }
            RunScan();
            continue;
        }
        check(layoutReads == 1 && partReads == (mode != PartWrongOwner && mode != PartPullBeforeOpen &&
                                                   mode != PartNewMediumBeforeOpen),
              "refresh the unnumbered layout only on its live class disk");
        if (mode == PartPullBeforeOpen || mode == PartNewMediumBeforeOpen) {
            check(partOpens == 0, "a pull before refresh stops partition opens");
        } else if (mode == PartPull || mode == PartNewMedium) {
            check(partOpens == 1, "a pull during refresh stops the open for letter assignment");
        }
        if (mode == PartRefresh || mode == PartEarlyAttach) {
            check(partOpens == 2 && dosCreated == 1 && dosOwned[2] &&
                  Has("DOS letter C: assigned to Harddisk1 Partition1"),
                  "the real FAT16 extent gets a letter on the refreshed partition device");
        } else {
            check(dosCreated == 0, "a wrong or truncated native reply, foreign owner or pull cannot assign a letter");
            if (mode != PartPull && mode != PartNewMedium) {
                check(Has("Harddisk1 has unnumbered extents with no matching partition device"),
                      "distinguish a failed partition refresh from an unrecognized layout");
            }
        }
        if (hostA.Inst != NULL) {
            Detach(&hostA);
        }
        RunScan();
        check(!dosOwned[2], "pulling the real medium leaves no link to the placeholder partition");
    }
    clockMs = savedClock;
}

static void TestLetterReplies(void)
{
    static const char *const badAddr[] = {
        "SCSI address rejected (c0000185)", "bytes 7 length 8",
        "bytes 8 length 7", "path 1 target 0 lun 0",
        "path 0 target 0 lun 1", "path 0 target 255 lun 0"
    };
    unsigned i;
    long livePool;

    BeginScanPort(3);
    diskAppear = 1;
    layoutPort = 2;
    Attach(&hostA, 1, RDCUCL_OK, RDCUCL_OK);
    RdcuClUtLevel = RDCUCL_UT_ERR;
    for (i = 0; i < sizeof(badAddr) / sizeof(badAddr[0]); i++) {
        logText[0] = 0;
        addressStatus = i == 0 ? STATUS_IO_DEVICE_ERROR : STATUS_SUCCESS;
        addressBytes = sizeof(SCSI_ADDRESS) - (i == 1);
        addressLength = sizeof(SCSI_ADDRESS) - (i == 2);
        addressPath = (UCHAR)(i == 3);
        addressLun = (UCHAR)(i == 4);
        addressTarget = (UCHAR)(i == 5 ? 255 : 0);
        ChangeScanDisk();
        RunScan();
        check(layoutReads == 0 && dosCreated == 0 && Has(badAddr[i]),
              "each failed or mismatched address is logged at error level before reading a layout");
    }
    RdcuClUtLevel = RDCUCL_UT_INFO;

    addressTarget = 0;
    livePool = pool;
    for (i = LayoutShortReply; i <= LayoutLongReply; i++) {
        logText[0] = 0;
        layoutReply = (int)i;
        ChangeScanDisk();
        RunScan();
        check(pool == livePool && dosCreated == 0 && Has("cannot read Harddisk0 partition layout"),
              "a layout byte count outside the buffer bounds cannot create a link");
    }
    layoutReply = LayoutUnsupported;
    ChangeScanDisk();
    RunScan();
    check(dosCreated == 0 && Has("Harddisk0 has no recognized partition"),
          "an unsupported partition table cannot create a whole-disk link");
    layoutReply = LayoutNumberZero;
    ChangeScanDisk();
    failLayoutAlloc = 1;
    RunScan();
    check(pool == livePool && dosCreated == 0 && Has("cannot allocate Harddisk0 partition layout"),
          "a failed layout allocation cannot create a link");
    ChangeScanDisk();
    dosCreateFails = 1;
    RunScan();
    check(dosCreated == 0 && Has("cannot create DOS letter C: (c0000185)"),
          "an error other than a collision leaves the letter unclaimed");
    ChangeScanDisk();
    dosCreateFails = 0;
    RunScan();
    check(dosCreated == 1 && dosOwned[2] && Has("DOS letter C: assigned to Harddisk0 Partition3"),
          "an entry with partition number zero is not a numbered partition");
    Detach(&hostA);
    dosDeleteFails = 1;
    RunScan();
    check(dosOwned[2] && Has("cannot delete DOS letter C: (c0000185)"),
          "a failed deletion leaves the letter tracked");
    dosDeleteFails = 0;
    Attach(&hostA, 1, RDCUCL_OK, RDCUCL_OK);
    layoutPort = 3;
    RunScan();
    check(!dosOwned[2] && Has("DOS letter C: released from Harddisk0 Partition3"),
          "a later notice retries the failed deletion");
    Detach(&hostA);
}

static void TestWholeDiskLetters(void)
{
    UNICODE_STRING target;
    int mode;

    for (mode = LayoutEmpty; mode <= LayoutWholeHuge; mode++) {
        BeginScanPort(3);
        diskAppear = 1;
        layoutPort = 2;
        layoutReply = mode;
        Attach(&hostA, 1, RDCUCL_OK, RDCUCL_OK);
        RunScan();
        RtlInitUnicodeString(&target, linkTarget);
        check(dosCreated == 1 && dosOwned[2] && WEqualStr(&target, "\\Device\\Harddisk0\\Partition0"),
              "an empty layout or whole-disk entry gives Partition0 a DOS letter");
        ChangeScanDisk();
        RunScan();
        check(dosCreated == 2 && dosOwned[2] && Has("DOS letter C: released from Harddisk0 Partition0"),
              "a new medium in the same slot replaces the old link before reassignment");
        Detach(&hostA);
        RunScan();
        check(!dosOwned[2], "removing a whole-disk volume releases its DOS letter");
    }

    BeginScanPort(3);
    diskAppear = 1;
    layoutPort = 2;
    layoutReply = LayoutWholeOffset;
    Attach(&hostA, 1, RDCUCL_OK, RDCUCL_OK);
    for (mode = LayoutWholeOffset; mode <= LayoutWholeFat12; mode++) {
        logText[0] = 0;
        layoutReply = mode;
        ChangeScanDisk();
        RunScan();
        check(dosCreated == 0 && Has("Harddisk0 has no recognized partition"),
              "an ineligible whole-disk layout gets no Partition0 letter");
    }
    layoutReply = LayoutNumberedFat12;
    ChangeScanDisk();
    RunScan();
    RtlInitUnicodeString(&target, linkTarget);
    check(dosCreated == 1 && dosOwned[2] && WEqualStr(&target, "\\Device\\Harddisk0\\Partition1"),
          "a recognized FAT12 entry with a partition number gets a numbered letter");
    Detach(&hostA);
    RunScan();
}

static void ArriveDuringDosDelete(void)
{
    duringDosDelete = NULL;
    Attach(&hostB, 1, RDCUCL_OK, RDCUCL_OK);
}

static void TestLetterOwnership(void)
{
    BeginScanPort(3);
    diskAppear = 1;
    layoutPort = 2;
    Attach(&hostA, 1, RDCUCL_OK, RDCUCL_OK);
    RunScan();
    check(dosOwned[2] && dosOwned[3] && letterPins == 2 &&
          letterDevices[2] != letterDevices[3], "each letter pins its own link object");

    /* C: still exists, though its target is gone. D: now resolves to a
       new partition object under exactly the old partition name. */
    dosTargetStatus[2] = STATUS_OBJECT_NAME_NOT_FOUND;
    newDisk.Flags |= DO_VERIFY_VOLUME;
    letterDevices[3] = &newDisk;
    Detach(&hostA);
    RunScan();
    check(!dosOwned[2] && Has("DOS letter C: released"),
          "remove our dangling link after its partition goes away");
    check(!dosOwned[3] && Has("DOS letter D: released"),
          "remove our intact link when the partition name is reused");
    check(!letterPins && dosDeletes == 2 && !dosTargetOpens,
          "cleanup does not open either target");

    BeginScanPort(3);
    diskAppear = 1;
    Attach(&hostA, 1, RDCUCL_OK, RDCUCL_OK);
    layoutPort = 2;
    RunScan();
    dosOwned[2] = dosOwned[3] = 0;
    dosOccupied[3] = 1;
    Detach(&hostA);
    RunScan();
    check(!dosDeletes && !letterPins && !Has("cannot verify DOS letter C:") && dosOccupied[3] &&
          Has("DOS letter D: reassigned, left in place") &&
          ownedLinks[2].References == 0 && ownedLinks[3].References == 0,
          "retire an absent letter quietly and preserve a replacement to the same target");

    BeginScanPort(3);
    diskAppear = 1;
    layoutPort = 2;
    Attach(&hostA, 1, RDCUCL_OK, RDCUCL_OK);
    RunScan();
    dosLookupStatus[2] = STATUS_IO_DEVICE_ERROR;
    Detach(&hostA);
    RunScan();
    check(dosOwned[2] && !dosOwned[3] && dosDeletes == 1 && letterPins == 1 &&
          Has("cannot verify DOS letter C: (c0000185)"),
          "a verification failure keeps the letter and its link object reference");
    dosLookupStatus[2] = STATUS_SUCCESS;
    dosReplacedOnDelete = 1;
    Attach(&hostA, 1, RDCUCL_OK, RDCUCL_OK);
    layoutPort = 3;
    RunScan();
    check(!dosOwned[2] && dosOccupied[2] && !letterPins && dosDeletes == 2 && !dosTargetOpens,
          "deleting through the checked handle preserves a newly reassigned name");
    Detach(&hostA);

    BeginScanPort(3);
    diskAppear = 1;
    layoutPort = 2;
    dosReferenceFails = 1;
    Attach(&hostA, 1, RDCUCL_OK, RDCUCL_OK);
    RunScan();
    check(!dosOwned[2] && !dosOwned[3] && !letterPins && dosDeletes == 2 &&
          Has("cannot create DOS letter C: (c0000185)"),
          "a reference failure rolls back the untracked letter through its handle");
    Detach(&hostA);
    RunScan();

    BeginScanPort(3);
    diskAppear = 1;
    layoutPort = 2;
    Attach(&hostA, 1, RDCUCL_OK, RDCUCL_OK);
    RunScan();
    dosOccupied[2] = 1;
    dosOwned[2] = 0;
    dosLookupStatus[2] = STATUS_OBJECT_TYPE_MISMATCH;
    Detach(&hostA);
    RunScan();
    check(dosOccupied[2] && !letterPins && dosDeletes == 1 &&
          Has("DOS letter C: reassigned, left in place"),
          "retire a letter replaced by a different object type");

    BeginScanPort(3);
    diskAppear = 1;
    layoutPort = 2;
    dosReferenceFails = dosDeleteFails = 1;
    Attach(&hostA, 1, RDCUCL_OK, RDCUCL_OK);
    RunScan();
    check(dosOwned[2] && !letterPins && Has("cannot roll back DOS letter C: (c0000185)") &&
          Has("cannot create DOS letter C: (c0000185)"),
          "a failed rollback logs both failures and closes the creation handle");
    Detach(&hostA);
    RunScan();

    BeginScanPort(3);
    diskAppear = 1;
    layoutPort = 2;
    dosRoutinesMissing = 1;
    Attach(&hostA, 1, RDCUCL_OK, RDCUCL_OK);
    RunScan();
    check(!dosCreated && Has("native DOS link routines unavailable"),
          "no late letters are issued without native link operations");
    Detach(&hostA);
    dosRoutinesMissing = 0;
    RunScan();
    check(!dosCreated, "removal-only work does not issue letters");
    Attach(&hostA, 1, RDCUCL_OK, RDCUCL_OK);
    RunScan();
    check(dosOwned[2] && dosOwned[3], "a later arrival retries discovery and can create letters");
    Detach(&hostA);
    RunScan();
}

static void TestLetterLifetime(void)
{
    BeginScanPort(3);
    diskAppear = 1;
    layoutPort = 2;
    addressTarget = 1;
    Attach(&hostA, 1, RDCUCL_OK, RDCUCL_OK);
    RunScan();
    check(!dosCreated && layoutReads == 0, "an address for an empty target cannot borrow another slot");
    Attach(&hostB, 1, RDCUCL_OK, RDCUCL_OK);
    RunScan();
    check(dosCreated == 2 && dosOwned[2] && dosOwned[3], "a second live slot can own the letters");
    Detach(&hostA);
    RunScan();
    check(dosOwned[2] && dosOwned[3], "removing target zero does not remove the second target's letters");
    Detach(&hostB);
    RunScan();
    check(!dosOwned[2] && !dosOwned[3], "removing the actual target removes its letters");

    BeginScanPort(3);
    diskAppear = 1;
    layoutPort = 2;
    Attach(&hostA, 1, RDCUCL_OK, RDCUCL_OK);
    RunScan();
    Detach(&hostA);
    duringDosDelete = ArriveDuringDosDelete;
    RunScan();
    check(hostB.Inst != NULL && !dosOwned[2] && diskSends == 1,
          "a cleanup-only pass preserves an arrival during link deletion");
    RunScan();
    check(diskSends == 2, "an arrival during cleanup gets its own scan");
    Detach(&hostB);
    RunScan();

    BeginScanPort(3);
    diskAppear = 1;
    layoutPort = 2;
    Attach(&hostA, 1, RDCUCL_OK, RDCUCL_OK);
    RunScan();
    Attach(&hostB, 1, RDCUCL_OK, RDCUCL_OK);
    pullDuringLayout = 1;
    RunScan();
    check(hostA.Inst == NULL && !dosOwned[2] && !dosOwned[3],
          "a removal during layout I/O cleans up before the scan thread exits");
    Detach(&hostB);
    RunScan();
}

static void TestStorageInventory(void)
{
    int mode;
    SCSI_ADDRESS address;
    for (mode = 0; mode <= 2; ++mode) {
        int queries = storageQueries;
        storageService = mode;
        BeginScanPort(0);
        check(storageQueries == queries + 1 && storageHostFile.References == 0,
              "each port discovers once and closes the host control file");
        Attach(&hostA, 2, RDCUCL_OK, RDCUCL_OK);
        Attach(&hostB, 1, RDCUCL_OK, RDCUCL_OK);
        if (mode != 2) {
            check(!storagePublishes && !storageWithdrawals, "absent service leaves normal slot operations alone");
            check(Ioctl(IOCTL_SCSI_GET_ADDRESS, &address, 0, sizeof(address)) == STATUS_SUCCESS &&
                  address.TargetId == 0, "an older host gets the legacy port-level address");
        } else {
            check(storagePublishes == 3 && storageOwners[0] == &functionA &&
                  storageOwners[1] == &functionA && storageOwners[2] == &functionB,
                  "distinct shared targets are registered against their own function devices");
            check(Ioctl(IOCTL_SCSI_GET_ADDRESS, &address, 0, sizeof(address)) == STATUS_INVALID_DEVICE_REQUEST,
                  "the shared port does not return an ambiguous unit address");
        }
        Detach(&hostA);
        if (mode == 2) check(storageWithdrawals == 2 && !storageOwners[0] && !storageOwners[1] &&
                            storageOwners[2] == &functionB, "detaching one function leaves the other target registered");
        Detach(&hostB);
        if (mode == 2) check(storageWithdrawals == 3 && !storageOwners[2], "the last function withdraws its target");
    }
}

static NTSTATUS DiskPnp(PDEVICE_OBJECT Disk, UCHAR Minor)
{
    NTSTATUS st;
    int taken;

    irp.Stack[1].MinorFunction = Minor;
    st = Send(Disk, IRP_MJ_PNP, &taken);
    check(taken && irp.Completed == 1 && irp.IoStatus.Status == st,
          "the raw disk owns and completes its PnP IRP once");
    return st;
}

static NTSTATUS DiskChange(PDEVICE_OBJECT Disk, UCHAR Minor)
{
    NewIrp();
    return DiskPnp(Disk, Minor);
}

static void CheckDiskId(PDEVICE_OBJECT Disk, int Type, const WCHAR *Id, size_t Bytes)
{
    NTSTATUS st;

    NewIrp();
    irp.Stack[1].Parameters.QueryId.IdType = Type;
    st = DiskPnp(Disk, IRP_MN_QUERY_ID);
    check(st == STATUS_SUCCESS && irp.IoStatus.Information != 0xABCD &&
          lastAllocationSize == Bytes &&
          memcmp((PVOID)irp.IoStatus.Information, Id, Bytes) == 0, "the raw disk returns the expected id");
    if (st == STATUS_SUCCESS) {
        ExFreePool((PVOID)irp.IoStatus.Information);
    }
}

static void CheckDiskDispatch(PDEVICE_OBJECT Disk)
{
    DEVICE_OBJECT fdo;
    PDEVICE_OBJECT self = &fdo;
    int taken;

    NewIrp();
    irp.IoStatus.Status = STATUS_NOT_SUPPORTED;
    irp.Stack[1].MinorFunction = IRP_MN_SET_POWER;
    nextPowerCalls = 0;
    check(Send(Disk, IRP_MJ_POWER, &taken) == STATUS_SUCCESS &&
          taken == 1 && irp.Completed == 1 && nextPowerCalls == 1 &&
          irp.IoStatus.Status == STATUS_SUCCESS, "the raw disk accepts SET_POWER");
    NewIrp();
    irp.IoStatus.Status = STATUS_NOT_SUPPORTED;
    irp.Stack[1].MinorFunction = IRP_MN_QUERY_POWER;
    check(Send(Disk, IRP_MJ_POWER, &taken) == STATUS_SUCCESS &&
          taken == 1 && irp.Completed == 1 && nextPowerCalls == 2 &&
          irp.IoStatus.Status == STATUS_SUCCESS, "the raw disk accepts QUERY_POWER");
    NewIrp();
    irp.IoStatus.Status = STATUS_NOT_SUPPORTED;
    irp.Stack[1].MinorFunction = 0xFF;
    check(Send(Disk, IRP_MJ_POWER, &taken) == STATUS_NOT_SUPPORTED &&
          taken == 1 && irp.Completed == 1 && nextPowerCalls == 3 &&
          irp.IoStatus.Status == STATUS_NOT_SUPPORTED && irp.IoStatus.Information == 0xABCD,
          "an unknown power minor keeps its incoming status and information");
    NewIrp();
    check(Send(Disk, IRP_MJ_CREATE, &taken) == STATUS_INVALID_DEVICE_REQUEST &&
          taken == 1 && irp.Completed == 1 && nextPowerCalls == 3 &&
          irp.IoStatus.Status == STATUS_INVALID_DEVICE_REQUEST && irp.IoStatus.Information == 0,
          "the raw disk rejects an unsupported major");
    NewIrp();
    irp.IoStatus.Status = STATUS_NOT_SUPPORTED;
    check(DiskPnp(Disk, IRP_MN_QUERY_STOP_DEVICE) == STATUS_SUCCESS, "the raw disk accepts QUERY_STOP");
    NewIrp();
    irp.IoStatus.Status = STATUS_NOT_SUPPORTED;
    check(DiskPnp(Disk, IRP_MN_STOP_DEVICE) == STATUS_SUCCESS, "the raw disk accepts STOP");
    check(DiskChange(Disk, IRP_MN_START_DEVICE) == STATUS_SUCCESS, "restart a stopped disk");
    NewIrp();
    irp.IoStatus.Status = STATUS_NOT_SUPPORTED;
    check(DiskPnp(Disk, IRP_MN_CANCEL_STOP_DEVICE) == STATUS_SUCCESS, "the raw disk accepts CANCEL_STOP");
    check(DiskChange(Disk, 0xFF) == 0x12345 && irp.IoStatus.Information == 0xABCD,
          "the raw disk preserves the incoming result for an unknown PnP minor");
    NewIrp();
    irp.Stack[1].Parameters.QueryId.IdType = 0xFF;
    check(DiskPnp(Disk, IRP_MN_QUERY_ID) == 0x12345 && irp.IoStatus.Information == 0xABCD,
          "the raw disk preserves the incoming result for an unknown query-id type");

    memset(&fdo, 0, sizeof(fdo));
    fdo.DeviceType = FILE_DEVICE_MASS_STORAGE;
    fdo.DriverObject = Disk->DriverObject;
    fdo.DeviceExtension = &self; /* WD_DEV starts with Self. */
    NewIrp();
    (void)Send(&fdo, IRP_MJ_PNP, &taken);
    check(!taken && !irp.Completed, "leave a mass storage FDO to its front end");
    fdo.DriverObject = &classDriver;
    fdo.DeviceExtension = Disk->DeviceExtension;
    NewIrp();
    (void)Send(&fdo, IRP_MJ_PNP, &taken);
    check(!taken && !irp.Completed, "a disk signature from another driver is not ours");
}

static void CheckUnlinkedDisk(PDEVICE_OBJECT Disk)
{
    int taken, power = nextPowerCalls;

    check(DiskChange(Disk, IRP_MN_START_DEVICE) == STATUS_NO_SUCH_DEVICE &&
          irp.IoStatus.Information == 0, "an unlinked disk owns and refuses START");
    NewIrp();
    irp.Stack[1].MinorFunction = IRP_MN_SET_POWER;
    check(Send(Disk, IRP_MJ_POWER, &taken) == STATUS_NO_SUCH_DEVICE &&
          taken == 1 && irp.Completed == 1 && nextPowerCalls == power + 1 &&
          irp.IoStatus.Status == STATUS_NO_SUCH_DEVICE && irp.IoStatus.Information == 0,
          "an unlinked disk starts the next power IRP before refusing this one");
}

static void CheckDiskNode(PDEVICE_OBJECT Disk)
{
    static const WCHAR hardware[] = L"RDCUMS\\NtDisk\0";
    DEVICE_CAPABILITIES caps;
    PDEVICE_RELATIONS rel;
    NTSTATUS st;

    check(Disk->DeviceType == FILE_DEVICE_MASS_STORAGE, "the raw node stays out of the disk mount path");
    check((Disk->Flags & DO_DEVICE_INITIALIZING) == 0, "the raw disk is ready to enumerate");
    CheckDiskId(Disk, BusQueryDeviceID, L"RDCUMS\\NtDisk", sizeof(L"RDCUMS\\NtDisk"));
    CheckDiskId(Disk, BusQueryHardwareIDs, hardware, sizeof(hardware));
    CheckDiskId(Disk, BusQueryInstanceID, L"2", sizeof(L"2"));
    NewIrp();
    irp.Stack[1].Parameters.QueryId.IdType = BusQueryCompatibleIDs;
    check(DiskPnp(Disk, IRP_MN_QUERY_ID) == 0x12345 && irp.IoStatus.Information == 0xABCD,
          "there is no compatible id");
    NewIrp();
    irp.Stack[1].Parameters.QueryDeviceText.DeviceTextType = DeviceTextDescription;
    st = DiskPnp(Disk, IRP_MN_QUERY_DEVICE_TEXT);
    check(st == STATUS_SUCCESS && irp.IoStatus.Information != 0xABCD &&
          memcmp((PVOID)irp.IoStatus.Information, L"USB disk", sizeof(L"USB disk")) == 0, "return the disk description");
    if (st == STATUS_SUCCESS) {
        ExFreePool((PVOID)irp.IoStatus.Information);
    }
    memset(&caps, 0, sizeof(caps));
    caps.Removable = caps.UniqueID = TRUE;
    NewIrp();
    irp.Stack[1].Parameters.DeviceCapabilities.Capabilities = &caps;
    check(DiskPnp(Disk, IRP_MN_QUERY_CAPABILITIES) == STATUS_SUCCESS &&
          caps.RawDeviceOK && caps.SurpriseRemovalOK && !caps.Removable && !caps.UniqueID &&
          caps.Address == 2 && caps.UINumber == 2, "the raw disk has the slot's capabilities");

    NewIrp();
    irp.Stack[1].Parameters.QueryDeviceRelations.Type = TargetDeviceRelation;
    st = DiskPnp(Disk, IRP_MN_QUERY_DEVICE_RELATIONS);
    check(st == STATUS_SUCCESS && irp.IoStatus.Information != 0xABCD, "answer target relations");
    if (st == STATUS_SUCCESS) {
        rel = (PDEVICE_RELATIONS)irp.IoStatus.Information;
        check(rel->Count == 1 && rel->Objects[0] == Disk && Disk->References == 2,
              "target relation is a reference to the raw disk itself");
        ObDereferenceObject(rel->Objects[0]);
        ExFreePool(rel);
    }
    NewIrp();
    irp.Stack[1].Parameters.QueryDeviceRelations.Type = RemovalRelations;
    check(DiskPnp(Disk, IRP_MN_QUERY_DEVICE_RELATIONS) == 0x12345 && irp.IoStatus.Information == 0xABCD,
          "leave other relations as received");
    check(DiskChange(Disk, IRP_MN_START_DEVICE) == STATUS_SUCCESS, "start the raw disk");
}

static void ResetVolumeCases(void)
{
    memset(volumes, 0, sizeof(volumes));
    volumes[0].Name = "\\Device\\Harddisk0\\Partition1";
    volumes[1].Name = "\\Device\\Harddisk0\\Partition3";
    volumesExpected = 2;
    volumeOpens = volumeCloses = ejectDelay = volumeWaits = ejectFlushes = 0;
    ejectRawPartition = 0;
    ejectLayoutStatus = ejectOpenStatus = ejectAddressStatus = STATUS_SUCCESS;
    ejectAddressBuildFails = 0;
}

static void CheckVolumeOpenCases(PDEVICE_OBJECT Disk)
{
    static const NTSTATUS absent[] = {
        STATUS_NO_MEDIA_IN_DEVICE, STATUS_UNRECOGNIZED_MEDIA, STATUS_UNRECOGNIZED_VOLUME,
        STATUS_OBJECT_NAME_NOT_FOUND, STATUS_OBJECT_PATH_NOT_FOUND, STATUS_NO_SUCH_DEVICE,
        STATUS_DEVICE_DOES_NOT_EXIST, STATUS_DEVICE_NOT_READY, STATUS_WRONG_VOLUME,
        STATUS_VERIFY_REQUIRED
    };
    unsigned i;
    int removes = ejectRemoves;

    ResetVolumeCases();
    logText[0] = 0;
    volumes[1].WriteOpenStatus = STATUS_SHARING_VIOLATION;
    check(DiskChange(Disk, IRP_MN_QUERY_REMOVE_DEVICE) == STATUS_SHARING_VIOLATION &&
          volumeOpens == 2 && volumes[1].ReadAttempts == 0 && volumeCloses == 1 &&
          !volumes[0].Opened && !volumes[0].Locked && volumes[0].Dismounts == 0 &&
          !volumes[1].Opened && Has("eject slot 2 refused at D: status c0000043"),
          "an unshared volume vetoes removal and closes the earlier lock");
    check(DiskChange(Disk, IRP_MN_CANCEL_REMOVE_DEVICE) == STATUS_SUCCESS &&
          volumeCloses == 1 && ejectRemoves == removes && !Has("remove SRB status"),
          "cancel after an open refusal issues no slot removal or extra close");

    ResetVolumeCases();
    logText[0] = 0;
    volumes[1].WriteOpenStatus = volumes[1].ReadOpenStatus = STATUS_ACCESS_DENIED;
    check(DiskChange(Disk, IRP_MN_QUERY_REMOVE_DEVICE) == STATUS_ACCESS_DENIED &&
          volumeOpens == 3 && volumes[1].ReadAttempts == 1 && volumeCloses == 1 &&
          !volumes[0].Opened && !volumes[1].Opened && volumes[0].Dismounts == 0 &&
          Has("eject slot 2 open D: Harddisk0 Partition3 status c0000022") &&
          Has("eject slot 2 open D read-only: Harddisk0 Partition3 status c0000022") &&
          Has("eject slot 2 refused at D: status c0000022"),
          "a locked volume still refuses removal after one read-only retry");

    ResetVolumeCases();
    logText[0] = 0;
    volumes[0].WriteOpenStatus = STATUS_MEDIA_WRITE_PROTECTED;
    check(DiskChange(Disk, IRP_MN_QUERY_REMOVE_DEVICE) == STATUS_SUCCESS &&
          volumeOpens == 3 && volumes[0].ReadAttempts == 1 &&
          volumes[0].Flushes == 1 && volumes[0].Locked && volumes[0].Dismounts == 1 &&
          volumes[1].Locked && volumes[1].Dismounts == 1 &&
          Has("eject slot 2 open C: Harddisk0 Partition1 status c00000a2") &&
          Has("eject slot 2 open C read-only: Harddisk0 Partition1 status 0"),
          "flush, lock and dismount a write-protected volume through the read-only handle");
    (void)DiskChange(Disk, IRP_MN_CANCEL_REMOVE_DEVICE);

    ResetVolumeCases();
    volumes[1].WriteOpenStatus = STATUS_IO_DEVICE_ERROR;
    check(DiskChange(Disk, IRP_MN_QUERY_REMOVE_DEVICE) == STATUS_IO_DEVICE_ERROR &&
          volumeOpens == 2 && volumeCloses == 1 && ejectFlushes == 0 &&
          Has("eject slot 2 refused at D: status c0000185"),
          "a volume open I/O error refuses removal before the device cache flush");

    for (i = 0; i < sizeof(absent) / sizeof(absent[0]); i++) {
        ResetVolumeCases();
        volumesExpected = 1;
        volumes[0].WriteOpenStatus = absent[i];
        check(DiskChange(Disk, IRP_MN_QUERY_REMOVE_DEVICE) == STATUS_SUCCESS &&
              volumeOpens == 3 && volumes[0].ReadAttempts == 0 &&
              !volumes[0].Opened && volumes[1].Locked && volumes[1].Dismounts == 1,
              "pass over an absent volume and lock the mounted one");
        (void)DiskChange(Disk, IRP_MN_CANCEL_REMOVE_DEVICE);
    }
}

static void CheckEjectPartitions(PDEVICE_OBJECT Disk)
{
    int reads = layoutReads;

    ResetVolumeCases();
    ejectRawPartition = 1;
    volumes[1].Name = "\\Device\\Harddisk0\\Partition4";
    volumes[1].WriteOpenStatus = STATUS_SHARING_VIOLATION;
    logText[0] = 0;
    check(DiskChange(Disk, IRP_MN_QUERY_REMOVE_DEVICE) == STATUS_SHARING_VIOLATION &&
          volumeOpens == 2 && volumeCloses == 1 && ejectFlushes == 0 &&
          Has("eject slot 2 refused at Harddisk0 Partition4: status c0000043"),
          "an open native-only volume refuses removal");

    ResetVolumeCases();
    ejectRawPartition = 1;
    volumes[1].Name = "\\Device\\Harddisk0\\Partition4";
    logText[0] = 0;
    check(DiskChange(Disk, IRP_MN_QUERY_REMOVE_DEVICE) == STATUS_SUCCESS &&
          volumeOpens == 2 && volumes[0].Locks == 1 && volumes[1].Locks == 1 &&
          volumes[0].Dismounts == 1 && volumes[1].Dismounts == 1 &&
          Has("eject slot 2 open Harddisk0 Partition4: status 0") &&
          Has("eject slot 2 lock Harddisk0 Partition4: tries 1 status 0") &&
          Has("eject slot 2 dismount Harddisk0 Partition4: status 0"),
          "lock and dismount two volumes without letters, skipping container and unused entries");
    (void)DiskChange(Disk, IRP_MN_CANCEL_REMOVE_DEVICE);

    ResetVolumeCases();
    layoutReply = LayoutUnnumbered;
    volumes[1].Name = "\\Device\\Harddisk0\\Partition2";
    volumes[1].WriteOpenStatus = STATUS_SHARING_VIOLATION;
    logText[0] = 0;
    check(DiskChange(Disk, IRP_MN_QUERY_REMOVE_DEVICE) == STATUS_SHARING_VIOLATION &&
          volumeOpens == 2 && volumeCloses == 1 && ejectFlushes == 0 &&
          Has("eject slot 2 refused at Harddisk0 Partition2: status c0000043"),
          "a held letterless partition whose layout extent has no number refuses removal");

    ResetVolumeCases();
    volumes[1].Name = NULL;
    volumesExpected = 1;
    logText[0] = 0;
    check(DiskChange(Disk, IRP_MN_QUERY_REMOVE_DEVICE) == STATUS_SUCCESS &&
          volumeOpens == 4 && volumes[0].Locks == 1 && volumes[0].Dismounts == 1 && ejectFlushes == 1 &&
          Has("eject slot 2 open Harddisk0 Partition2: status c0000034"),
          "pass over missing partition devices and lock the numbered volume only once");
    (void)DiskChange(Disk, IRP_MN_CANCEL_REMOVE_DEVICE);

    ResetVolumeCases();
    volumes[0].Name = "\\Device\\Harddisk0\\Partition0";
    volumes[1].Name = "\\Device\\Harddisk0\\Partition1";
    volumes[1].WriteOpenStatus = STATUS_SHARING_VIOLATION;
    layoutReply = LayoutWholeFat;
    logText[0] = 0;
    check(DiskChange(Disk, IRP_MN_QUERY_REMOVE_DEVICE) == STATUS_SHARING_VIOLATION &&
          volumeOpens == 2 && volumes[0].Locks == 1 && volumeCloses == 1 && ejectFlushes == 0 &&
          Has("eject slot 2 refused at Harddisk0 Partition1: status c0000043"),
          "a held numbered partition of a sector-zero volume refuses removal");
    (void)DiskChange(Disk, IRP_MN_CANCEL_REMOVE_DEVICE);

    ResetVolumeCases();
    volumes[0].Name = "\\Device\\Harddisk0\\Partition0";
    volumes[1].Name = "\\Device\\Harddisk0\\Partition1";
    volumes[1].WriteOpenStatus = STATUS_OBJECT_NAME_NOT_FOUND;
    volumesExpected = 1;
    logText[0] = 0;
    check(DiskChange(Disk, IRP_MN_QUERY_REMOVE_DEVICE) == STATUS_SUCCESS &&
          volumeOpens == 2 && volumes[0].Locks == 1 && volumes[0].Dismounts == 1 &&
          Has("eject slot 2 open Harddisk0 Partition1: status c0000034"),
          "lock Partition0 and pass over the absent numbered partition of a sector-zero volume");
    (void)DiskChange(Disk, IRP_MN_CANCEL_REMOVE_DEVICE);
    layoutReply = LayoutNormal;

    ResetVolumeCases();
    layoutPort = 3;
    logText[0] = 0;
    check(DiskChange(Disk, IRP_MN_QUERY_REMOVE_DEVICE) == STATUS_SUCCESS &&
          volumeOpens == 0 && ejectFlushes == 1 && layoutReads == reads + 6 &&
          Has("eject slot 2 no class disk"),
          "a disk from another port is skipped and a query with no matching disk still flushes");
    (void)DiskChange(Disk, IRP_MN_CANCEL_REMOVE_DEVICE);
    layoutPort = 2;

    ResetVolumeCases();
    ejectLayoutStatus = STATUS_DEVICE_NOT_READY;
    check(DiskChange(Disk, IRP_MN_QUERY_REMOVE_DEVICE) == STATUS_SUCCESS &&
          volumeOpens == 0 && ejectFlushes == 1,
          "a not-ready layout leaves no volume to open and still flushes");
    (void)DiskChange(Disk, IRP_MN_CANCEL_REMOVE_DEVICE);

    ResetVolumeCases();
    ejectLayoutStatus = STATUS_IO_DEVICE_ERROR;
    check(DiskChange(Disk, IRP_MN_QUERY_REMOVE_DEVICE) == STATUS_IO_DEVICE_ERROR &&
          volumeOpens == 0 && ejectFlushes == 0,
          "a layout I/O error refuses removal");
    ResetVolumeCases();
    layoutReply = LayoutShortReply;
    check(DiskChange(Disk, IRP_MN_QUERY_REMOVE_DEVICE) == STATUS_INVALID_PARAMETER &&
          volumeOpens == 0 && ejectFlushes == 0,
          "a malformed layout refuses removal without opening any partitions");
    layoutReply = LayoutNormal;
}

static void CheckEjectLetters(PDEVICE_OBJECT Disk)
{
    int reads = layoutReads;

    ResetVolumeCases();
    layoutReply = LayoutNumberZero;
    check(DiskChange(Disk, IRP_MN_QUERY_REMOVE_DEVICE) == STATUS_SUCCESS &&
          volumeOpens == 4 && volumes[0].Opened && volumes[0].Locked &&
          volumes[0].Locks == 1 && volumes[0].Dismounts == 1 &&
          volumes[1].Locks == 1 && volumes[1].Dismounts == 1,
          "a lettered partition with layout number zero is opened, locked and dismounted");
    (void)DiskChange(Disk, IRP_MN_CANCEL_REMOVE_DEVICE);
    layoutReply = LayoutNormal;

    ResetVolumeCases();
    layoutPort = 3;
    volumes[0].Refuse = 20;
    logText[0] = 0;
    check(DiskChange(Disk, IRP_MN_QUERY_REMOVE_DEVICE) == STATUS_ACCESS_DENIED &&
          layoutReads == reads + 1 && volumeOpens == 1 && volumes[0].Locks == 20 &&
          volumeCloses == 1 && !volumes[0].Opened && volumes[0].Dismounts == 0 &&
          ejectFlushes == 0 && Has("eject slot 2 no class disk") &&
          Has("eject slot 2 refused at C: status c0000022"),
          "a held lettered volume vetoes removal even without a matching class disk");
    (void)DiskChange(Disk, IRP_MN_CANCEL_REMOVE_DEVICE);
    layoutPort = 2;

    ResetVolumeCases();
    ejectLayoutStatus = STATUS_DEVICE_NOT_READY;
    check(DiskChange(Disk, IRP_MN_QUERY_REMOVE_DEVICE) == STATUS_SUCCESS &&
          volumeOpens == 2 && volumes[0].Locked && volumes[1].Locked &&
          volumes[0].Dismounts == 1 && volumes[1].Dismounts == 1 && ejectFlushes == 1,
          "a not-ready layout still leaves the lettered volumes to lock and dismount");
    (void)DiskChange(Disk, IRP_MN_CANCEL_REMOVE_DEVICE);
}

static void CheckEjectIdentity(PDEVICE_OBJECT Disk)
{
    int oldDiskAt = diskAt;
    int removes = ejectRemoves;
    int reads = layoutReads;
    NTSTATUS st;

    diskAt = -1;
    ResetVolumeCases();
    logText[0] = 0;
    ejectAddressBuildFails = 1;
    st = DiskChange(Disk, IRP_MN_QUERY_REMOVE_DEVICE);
    check(st == STATUS_INSUFFICIENT_RESOURCES && layoutReads == reads &&
          ejectFlushes == 0 && volumeOpens == 0 && !volumes[0].Opened && !volumes[1].Opened &&
          !newFile.References && Has("eject slot 2 refused: cannot identify Harddisk0 (c000009a)") &&
          !Has("no class disk"),
          "an allocation failure building GET_ADDRESS refuses the query before any volume work");
    if (st == STATUS_INSUFFICIENT_RESOURCES) {
        check(DiskChange(Disk, IRP_MN_REMOVE_DEVICE) == STATUS_SUCCESS &&
              ejectRemoves == removes && !Has("remove SRB status"),
              "an identity failure leaves no successful query to remove");
    }
    (void)DiskChange(Disk, IRP_MN_CANCEL_REMOVE_DEVICE);

    ResetVolumeCases();
    logText[0] = 0;
    ejectOpenStatus = STATUS_INSUFFICIENT_RESOURCES;
    check(DiskChange(Disk, IRP_MN_QUERY_REMOVE_DEVICE) == STATUS_INSUFFICIENT_RESOURCES &&
          ejectFlushes == 0 && volumeOpens == 0 &&
          Has("eject slot 2 refused: cannot identify Harddisk0 (c000009a)"),
          "an allocation failure opening Partition0 refuses the query");
    (void)DiskChange(Disk, IRP_MN_CANCEL_REMOVE_DEVICE);

    ResetVolumeCases();
    addressBytes = sizeof(SCSI_ADDRESS) - 1;
    check(DiskChange(Disk, IRP_MN_QUERY_REMOVE_DEVICE) == STATUS_INVALID_PARAMETER &&
          ejectFlushes == 0 && volumeOpens == 0 && !newFile.References,
          "a short GET_ADDRESS reply leaves the class disk unidentified");
    (void)DiskChange(Disk, IRP_MN_CANCEL_REMOVE_DEVICE);
    addressBytes = sizeof(SCSI_ADDRESS);

    ResetVolumeCases();
    logText[0] = 0;
    ejectAddressStatus = STATUS_INVALID_DEVICE_REQUEST;
    check(DiskChange(Disk, IRP_MN_QUERY_REMOVE_DEVICE) == STATUS_SUCCESS &&
          layoutReads == reads && volumeOpens == 2 && volumes[0].Locked && volumes[1].Locked &&
          ejectFlushes == 1 && Has("no class disk"),
          "a class disk without GET_ADDRESS is skipped and the slot's letters are locked");
    (void)DiskChange(Disk, IRP_MN_CANCEL_REMOVE_DEVICE);

    diskAt = oldDiskAt;
    layoutPort = 3;
    ResetVolumeCases();
    logText[0] = 0;
    ejectAddressStatus = STATUS_IO_DEVICE_ERROR;
    check(DiskChange(Disk, IRP_MN_QUERY_REMOVE_DEVICE) == STATUS_IO_DEVICE_ERROR &&
          layoutReads == reads && ejectFlushes == 0 && volumeOpens == 0 &&
          !newFile.References && !nativeFile.References &&
          Has("eject slot 2 refused: cannot identify Harddisk0 (c0000185)"),
          "a GET_ADDRESS I/O error on another disk refuses the query when no disk matches");
    (void)DiskChange(Disk, IRP_MN_CANCEL_REMOVE_DEVICE);

    addressStatus = STATUS_INSUFFICIENT_RESOURCES;
    check(DiskChange(Disk, IRP_MN_QUERY_REMOVE_DEVICE) == STATUS_IO_DEVICE_ERROR &&
          layoutReads == reads && ejectFlushes == 0 && volumeOpens == 0,
          "return the first identity failure when both class disks fail");
    (void)DiskChange(Disk, IRP_MN_CANCEL_REMOVE_DEVICE);
    addressStatus = STATUS_SUCCESS;

    ResetVolumeCases();
    layoutPort = 2;
    logText[0] = 0;
    ejectAddressStatus = STATUS_IO_DEVICE_ERROR;
    check(DiskChange(Disk, IRP_MN_QUERY_REMOVE_DEVICE) == STATUS_SUCCESS &&
          layoutReads == reads + 1 && ejectFlushes == 1 && !Has("cannot identify") &&
          !newFile.References && !nativeFile.References,
          "a later matching class disk wins after an earlier GET_ADDRESS I/O error");
    (void)DiskChange(Disk, IRP_MN_CANCEL_REMOVE_DEVICE);
}

static void CheckEjectCacheFailure(PDEVICE_OBJECT Disk)
{
    RDCUMS_UNIT *unit = &hostB.Inst->Units[0];
    int removes = ejectRemoves;

    ResetVolumeCases();
    logText[0] = 0;
    unit->FlushStatus = RDCUCL_E_IO;
    check(DiskChange(Disk, IRP_MN_QUERY_REMOVE_DEVICE) == STATUS_IO_DEVICE_ERROR &&
          ejectFlushes == 1 && volumes[0].Locks == 1 && volumes[1].Locks == 1 &&
          volumes[0].Dismounts == 1 && volumes[1].Dismounts == 1 &&
          volumes[0].Unlocks == 1 && volumes[1].Unlocks == 1 && volumeCloses == 2 &&
          !volumes[0].Opened && !volumes[1].Opened &&
          Has("eject slot 2 cache flush SRB status 4") &&
          Has("eject slot 2 unlock C: status 0") && Has("eject slot 2 unlock D: status 0") &&
          Has("eject slot 2 refused: cache flush SRB status 4"),
          "a failed device cache flush refuses removal and unlocks and closes every volume");
    check(DiskChange(Disk, IRP_MN_REMOVE_DEVICE) == STATUS_SUCCESS &&
          DiskChange(Disk, IRP_MN_CANCEL_REMOVE_DEVICE) == STATUS_SUCCESS &&
          ejectRemoves == removes && volumeCloses == 2 && !Has("remove SRB status"),
          "a failed query leaves no successful query for REMOVE or CANCEL to act on");

    ResetVolumeCases();
    logText[0] = 0;
    unit->FlushStatus = RDCUCL_E_GONE;
    check(DiskChange(Disk, IRP_MN_QUERY_REMOVE_DEVICE) == STATUS_DEVICE_DOES_NOT_EXIST &&
          ejectFlushes == 1 && volumes[0].Unlocks == 1 && volumes[1].Unlocks == 1 &&
          volumeCloses == 2 && Has("eject slot 2 refused: cache flush SRB status a"),
          "selection timeout reports the device gone and releases both locks");
    unit->FlushStatus = RDCUCL_OK;
}

static void TestEject(void)
{
    static const UCHAR write10[10] = { 0x2A, 0, 0, 0, 0, 0, 0, 0, 1, 0 };
    PVOID a[2] = { NULL, NULL }, b[2] = { NULL, NULL };
    PDEVICE_OBJECT disk, other;
    IRP earlier;
    SCSI_REQUEST_BLOCK earlierSrb;
    ULONG writes;
    int rescans;

    BeginScanPort(3);
    attachType = 5;
    Attach(&hostA, 1, RDCUCL_OK, RDCUCL_OK);
    check(RdcuMsNtSide.Children(&hostA, a, 2) == 0 && devices == 1,
          "a CD unit has no child PDO");
    if (a[0] != NULL) {
        ObDereferenceObject(a[0]);
        a[0] = NULL;
    }
    Detach(&hostA);
    RdcuMsNtSide.Gone(&hostA);

    BeginScanPort(3);
    diskAppear = 1;
    layoutPort = 2;
    /* TestStorageInventory left A's two LUN identities in slots 0 and 1
       and B's in slot 2. The slot layer keeps identities across replug. */
    addressTarget = 2;
    attachType = 0;
    Attach(&hostA, 1, RDCUCL_OK, RDCUCL_OK);
    Attach(&hostB, 1, RDCUCL_OK, RDCUCL_OK);
    check(RdcuMsNtSide.Children(&hostA, a, 2) == 1 && RdcuMsNtSide.Children(&hostB, b, 2) == 1 &&
          a[0] != b[0], "each parent reports only its own disk PDO");
    other = (PDEVICE_OBJECT)a[0];
    disk = (PDEVICE_OBJECT)b[0];
    if (other == NULL || disk == NULL) {
        return;
    }
    CheckDiskNode(disk);
    CheckDiskDispatch(disk);

    ResetVolumeCases();
    expectEjectThread = failEjectThread = 1;
    check(DiskChange(disk, IRP_MN_QUERY_REMOVE_DEVICE) == STATUS_INSUFFICIENT_RESOURCES && volumeOpens == 0,
          "a thread startup failure issues no volume I/O");
    failEjectThread = 0;

    /* Exercise the layout on a class disk before the scan assigns letters. */
    appearedAt = 0;
    CheckEjectPartitions(disk);
    expectEjectThread = 0;
    appearedAt = -1;
    RunScan();
    check(dosOwned[2] && dosOwned[3], "the scan assigns two partitions to slot two");

    ResetVolumeCases();
    logText[0] = 0;
    check(DiskChange(other, IRP_MN_QUERY_REMOVE_DEVICE) == STATUS_SUCCESS && volumeOpens == 0 &&
          ejectFlushes == 1 && Has("no class disk"),
          "a disk query excludes a disk with another SCSI target and flushes its own slot");
    check(DiskChange(other, IRP_MN_CANCEL_REMOVE_DEVICE) == STATUS_SUCCESS, "cancel the empty query");

    ejectFlushes = 0;
    check(DiskChange(disk, IRP_MN_QUERY_REMOVE_DEVICE) == STATUS_SUCCESS &&
          ejectFlushes == 1 && volumeOpens == 2 && volumes[0].Locked && volumes[1].Locked &&
          volumes[0].Dismounts == 1 && volumes[1].Dismounts == 1 &&
          volumeCloses == 0 && volumeWaits == 6 && ejectDelay == 0,
          "flush, lock, and dismount both volumes, keeping their handles");
    check(Has("eject slot 2 open C: Harddisk0 Partition1") && Has("eject slot 2 open D: Harddisk0 Partition3"),
          "log each opened partition and letter against its slot");
    check(DiskChange(disk, IRP_MN_CANCEL_REMOVE_DEVICE) == STATUS_SUCCESS &&
          volumeCloses == 2 && !volumes[0].Opened && !volumes[1].Opened,
          "cancel closes every locked handle on the volume thread");
    (void)DiskChange(disk, IRP_MN_SURPRISE_REMOVAL);

    ResetVolumeCases();
    volumes[1].Refuse = 20;
    check(DiskChange(disk, IRP_MN_QUERY_REMOVE_DEVICE) == STATUS_ACCESS_DENIED &&
          volumes[1].Locks == 20 && volumes[1].Flushes == 20 && ejectDelay == 19 &&
          volumeCloses == 2 && !volumes[0].Locked && !volumes[1].Opened &&
          volumes[0].Dismounts == 0 && volumes[1].Dismounts == 0 &&
          Has("eject slot 2 refused at D: status c0000022"),
          "a persistent lock refusal vetoes the removal and undoes the whole query");

    ResetVolumeCases();
    volumes[0].Refuse = 2;
    volumes[1].DismountRefused = 1;
    check(DiskChange(disk, IRP_MN_QUERY_REMOVE_DEVICE) == STATUS_SUCCESS &&
          volumes[0].Locks == 3 && volumes[0].Flushes == 3 && ejectDelay == 2 &&
          volumes[1].Locked && volumes[1].Dismounts == 1 && volumeCloses == 0 &&
          Has("eject slot 2 dismount D: status c00000bb"),
          "a retried lock can succeed and a dismount refusal leaves the volume locked");
    check(DiskChange(disk, IRP_MN_SURPRISE_REMOVAL) == STATUS_SUCCESS &&
          volumeCloses == 2 && ejectRemoves == 0, "surprise removal closes without a slot request");

    CheckVolumeOpenCases(disk);
    CheckEjectLetters(disk);
    CheckEjectIdentity(disk);
    CheckEjectCacheFailure(disk);

    logText[0] = 0;
    check(DiskChange(other, IRP_MN_REMOVE_DEVICE) == STATUS_SUCCESS && !other->Deleted &&
          ejectRemoves == 0 && !Has("remove SRB status"),
          "remove without a query keeps the present PDO without a slot request");
    Detach(&hostA);
    check(RdcuMsNtSide.Children(&hostA, a, 2) == 0 && !other->Deleted,
          "a previously removed PDO stays alive when the bus reports it missing");
    check(DiskChange(other, IRP_MN_REMOVE_DEVICE) == STATUS_SUCCESS && other->Deleted &&
          !Has("remove SRB status"), "a second REMOVE deletes the missing PDO at once");
    CheckUnlinkedDisk(other);
    RdcuMsNtSide.Gone(&hostA);
    ObDereferenceObject(other);

    ResetVolumeCases();
    check(DiskChange(disk, IRP_MN_QUERY_REMOVE_DEVICE) == STATUS_SUCCESS && ejectFlushes == 1 &&
          Has("eject slot 2 cache flush SRB status 1"), "flush the cache at query before ordered removal");
    writes = hostB.Inst->Units[0].Writes;
    NewSrb(SRB_FUNCTION_EXECUTE_SCSI, 2, write10, 10, 512, SRB_FLAGS_DATA_OUT);
    earlier = irp;
    earlierSrb = srb;
    earlier.Stack[1].Parameters.Scsi.Srb = &earlierSrb;
    check(SendSrbIrp(&earlier) == STATUS_PENDING, "queue a write before removing the disk");
    rescans = rawDiskRescans;
    ObReferenceObject(disk); /* Keep a test reference after WDMHOST forgets the node. */
    check(DiskChange(disk, IRP_MN_REMOVE_DEVICE) == STATUS_SUCCESS && !disk->Deleted &&
          earlier.Completed == 1 && ejectWrites == writes + 1 && ejectRemoves == 1 &&
          volumeCloses == 2 && !volumes[0].Opened && !volumes[1].Opened &&
          Has("eject slot 2 remove SRB status 1"),
          "remove queues internal request 3 behind the write, closes handles and keeps the present PDO");
    b[0] = NULL;
    check(rawDiskRescans == rescans && hostB.Inst->Units[0].Prepared &&
          RdcuMsNsSlot(&hostB.Inst->Units[0]) == 2,
          "node-only removal prepares the unit without a Left notice");
    check(RdcuMsNtSide.Children(&hostB, b, 2) == 1 && b[0] == disk,
          "the same PDO is still in BusRelations after node-only removal");
    if (b[0] != NULL) {
        ObDereferenceObject(b[0]);
    }
    NewIrp();
    irp.IoStatus.Status = STATUS_NOT_SUPPORTED;
    check(DiskPnp(disk, IRP_MN_START_DEVICE) == STATUS_SUCCESS, "restart the removed but present disk");
    ResetVolumeCases();
    check(DiskChange(disk, IRP_MN_QUERY_REMOVE_DEVICE) == STATUS_SUCCESS &&
          volumeOpens == 2 && volumes[0].Locked && volumes[1].Locked &&
          volumes[0].Dismounts == 1 && volumes[1].Dismounts == 1,
          "the next query after restart opens, locks and dismounts both volumes again");
    check(DiskChange(disk, IRP_MN_CANCEL_REMOVE_DEVICE) == STATUS_SUCCESS &&
          volumeCloses == 2 && !volumes[0].Opened && !volumes[1].Opened && ejectRemoves == 1,
          "cancel after restart closes the new handles");

    Detach(&hostB);
    check(rawDiskRescans == rescans + 1 && RdcuMsNtSide.Children(&hostB, b, 2) == 0 && !disk->Deleted,
          "Left requests a rescan and the kept child disappears from BusRelations");
    ObDereferenceObject(disk);
    checkGoneDisk = disk;
    RdcuMsNtSide.Gone(&hostB);
    check(checkGoneDisk == NULL && disk->Deleted && volumeCloses == 2 && ejectRemoves == 1,
          "Gone deletes the missing child even without a second REMOVE");
    checkGoneDisk = NULL;
    CheckUnlinkedDisk(disk);
    ObDereferenceObject(disk);
    RunScan();

    /* Replug with the same slot and remove the parent with a query held. */
    Attach(&hostB, 1, RDCUCL_OK, RDCUCL_OK);
    RunScan();
    b[0] = NULL;
    check(RdcuMsNtSide.Children(&hostB, b, 2) == 1 && dosOwned[2] && dosOwned[3],
          "a replug reports a new child and reassigns the letters");
    disk = (PDEVICE_OBJECT)b[0];
    if (disk == NULL) {
        return;
    }
    ResetVolumeCases();
    check(DiskChange(disk, IRP_MN_QUERY_REMOVE_DEVICE) == STATUS_SUCCESS && volumes[0].Locked && volumes[1].Locked,
          "keep both locks until the parent is removed");
    Detach(&hostB);
    check(RdcuMsNtSide.Children(&hostB, b, 2) == 0 && !disk->Deleted,
          "Left omits a reported child from bus relations until its removal");
    RdcuMsNtSide.Gone(&hostB);
    check(disk->Deleted && volumeCloses == 2 && ejectRemoves == 1,
          "parent removal deletes its remaining child and drops locks without slot I/O");
    ObDereferenceObject(disk);
    RunScan();
    check(rawDisks == NULL, "no raw disk PDO references left");
}

static void ReplugBeforeEjectSlotTurn(void)
{
    beforeEjectSlotTurn = NULL;
    keepDetached = hostB.Inst;
    Detach(&hostB);
    Attach(&hostB, 1, RDCUCL_OK, RDCUCL_OK);
}

static void TestEjectReplug(void)
{
    PVOID pdos[2] = { NULL, NULL };
    PDEVICE_OBJECT disk;
    ULONG slot;
    int removes = ejectRemoves;

    expectEjectThread = 0;
    BeginScanPort(3);
    attachType = 0;
    Attach(&hostB, 1, RDCUCL_OK, RDCUCL_OK);
    slot = (ULONG)RdcuMsNsSlot(&hostB.Inst->Units[0]);
    check(RdcuMsNtSide.Children(&hostB, pdos, 2) == 1, "report the disk before queuing an eject");
    disk = (PDEVICE_OBJECT)pdos[0];
    if (disk == NULL) {
        return;
    }
    expectEjectThread = 1;
    check(DiskChange(disk, IRP_MN_QUERY_REMOVE_DEVICE) == STATUS_SUCCESS,
          "query removal before reusing the slot");
    expectEjectThread = 0;
    beforeEjectSlotTurn = ReplugBeforeEjectSlotTurn;
    check(DiskChange(disk, IRP_MN_REMOVE_DEVICE) == STATUS_SUCCESS &&
          beforeEjectSlotTurn == NULL && disk->Deleted && ejectRemoves == removes &&
          hostB.Inst != keepDetached && (ULONG)RdcuMsNsSlot(&hostB.Inst->Units[0]) == slot &&
          !hostB.Inst->Units[0].Prepared && Has("remove SRB status a"),
          "a queued eject skips the replacement in the same slot");
    beforeEjectSlotTurn = NULL;
    free(keepDetached);
    keepDetached = NULL;
    ObDereferenceObject(disk);

    pdos[0] = NULL;
    check(RdcuMsNtSide.Children(&hostB, pdos, 2) == 1, "report the disk before repeated arrival");
    disk = (PDEVICE_OBJECT)pdos[0];
    onExec = &hostB;
    inNotice = 1;
    RdcuMsNtSide.Arrived(&hostB, &hostB.Inst->Units[0]);
    inNotice = 0;
    onExec = NULL;
    pdos[0] = pdos[1] = NULL;
    check(RdcuMsNtSide.Children(&hostB, pdos, 2) == 1 && pdos[0] == disk && devices == 2,
          "repeated arrival keeps the original PDO without allocating another");
    ObDereferenceObject(disk);
    ObDereferenceObject(pdos[0]);
    if (pdos[1] != NULL) {
        ObDereferenceObject(pdos[1]);
    }
    Detach(&hostB);
    RdcuMsNtSide.Gone(&hostB);
    RunScan();
}

static void BeginCdScan(const WCHAR *Version)
{
    BeginScanPort(3);
    ntVersion = Version;
    attachType = 5;
}

static void EndCdScan(void)
{
    int left = hostA.Inst != NULL || hostB.Inst != NULL;

    if (hostA.Inst != NULL) {
        Detach(&hostA);
    }
    if (hostB.Inst != NULL) {
        Detach(&hostB);
    }
    if (left) {
        RunScan();
    }
    attachType = 0;
}

/* The CD class loaded late (record 0029, section 11.3; task 5.11): a CD
   drive of host A takes target 4, one of host B with A's there target 5. */
static void TestCdClass(void)
{
    static const WCHAR *const versions[] = { L"3.1", L"3.10", L"3.5", L"3.50", L"3.51", L"4.0" };
    static const UCHAR ready[6] = { 0 };
    unsigned v;
    int i;

    /* TestEjectReplug notifies one unit's arrival twice, which leaves the
       first of its two registrations in the model */
    memset(storageOwners, 0, sizeof(storageOwners));
    for (v = 0; v < sizeof(versions) / sizeof(versions[0]); v++) {
        int nt4 = v == 5;

        /* no CD drive at boot: the service loads */
        BeginCdScan(versions[v]);
        cdLoadTargets = 1UL << 4;
        Attach(&hostA, 1, RDCUCL_OK, RDCUCL_OK);
        RunScan();
        check(cdLoads == 1 && cdLoadKey == (nt4 ? 1 : 2) && !cdAliasLoads && !cdAliasKey && !loadCount && !diskOpens &&
              cdAddressReads == 1 && Has(nt4 ? "CD class Cdrom load status 00000000" :
                                               "CD class Scsicdrm load status 00000000"),
              "a CD drive loads the CD class of the version, and no disk class");
        check(cdfsLoads == 1 && Has("CD file system load status 00000000"),
              "the boot's first CD device brings the CD file system, which no recognizer would load");
        check(dosCreated == 1 && dosOwned[2] && letterDevices[2] == &cdroms[0].Dev && WEqual(linkName, "\\DosDevices\\C:") &&
              WEqual(linkTarget, "\\Device\\CdRom0") && Has("CdRom0 serves slot 4 (SCSI port 2 target 4)") &&
              Has("DOS letter C: assigned to CdRom0") && !Has("no CD class device"),
              "the CD drive's device gets the first free letter");
        emptyReader = 1;
        ChangeScanDisk();
        RdcuMsNtTurn();
        check(scanRoutine == NULL && dosOwned[2], "an eject or a new medium keeps the CD letter and queues no scan");
        emptyReader = 0;
        Detach(&hostA);
        RunScan();
        check(!dosOwned[2] && !letterPins && Has("DOS letter C: released from CdRom0"),
              "the CD letter is released when the drive leaves");
        Attach(&hostA, 1, RDCUCL_OK, RDCUCL_OK);
        RunScan();
        check(cdLoads == 1 && !cdAliasLoads && dosOwned[2] && dosCreated == 2 && cdfsLoads == 1,
              "a drive plugged back is served by the device made for its slot");
        EndCdScan();

        /* the class running for another drive: the aliases */
        BeginCdScan(versions[v]);
        cdClassRunning = 1;
        CdMake(&cdAtapiDriver, 0, 0);
        if (!nt4) {
            RtlInitUnicodeString(&cdAtapiDriver.DriverName, L"\\Driver\\Scsicdrm");
        }
        cdImagePath = nt4 ? L"System32\\DRIVERS\\cdrom.sys" : NULL;
        cdAliasTargets = 1UL << 4;
        Attach(&hostA, 1, RDCUCL_OK, RDCUCL_OK);
        RunScan();
        check(cdLoads == 1 && cdAliasLoads == 1 && cdAliasKey == 1 && cdAliasLink == 1 && !cdAliasHandle &&
              !cdAliasDeletes && !cdAliasLinkDeletes && dosCreated == 1 && dosOwned[2] &&
              WEqual(linkTarget, "\\Device\\CdRom1") && Has("DOS letter C: assigned to CdRom1") &&
              Has("CD class alias retained for this boot") && !cdfsLoads,
              "a running CD class gets an alias, which serves the drive under its own number");
        cdAliasTargets = 1UL << 5;
        Attach(&hostB, 1, RDCUCL_OK, RDCUCL_OK);
        RunScan();
        check(cdAliasLoads == 2 && cdAliasKey == 2 && cdAliasLink == 2 && dosOwned[2] && dosOwned[3] &&
              WEqual(linkTarget, "\\Device\\CdRom2") && Has("DOS letter D: assigned to CdRom2") && dosCreated == 2,
              "a second drive gets the next alias and letter; the first keeps its own");
        Detach(&hostA);
        RunScan();
        check(!dosOwned[2] && dosOwned[3], "a drive that leaves takes its own letter alone");
        Attach(&hostA, 1, RDCUCL_OK, RDCUCL_OK);
        RunScan();
        check(cdLoads == 2 && cdAliasLoads == 2 && dosOwned[2] && dosOwned[3] &&
              WEqual(linkTarget, "\\Device\\CdRom1"), "a served slot needs no third alias");
        EndCdScan();
        check(!letterPins, "no CD letter's link object left referenced");
    }

    /* found by the system's own start of the class: its letter is the system's */
    BeginCdScan(L"4.0");
    cdClassRunning = 1;
    CdMake(&cdNativeDriver, 2, 4);
    Attach(&hostA, 1, RDCUCL_OK, RDCUCL_OK);
    RunScan();
    check(!cdLoads && !cdAliasLoads && !dosCreated && cdAddressReads == 1 && !versionReads,
          "a drive the class found itself is neither loaded for nor lettered twice");
    cdAliasTargets = 1UL << 5;
    Attach(&hostB, 1, RDCUCL_OK, RDCUCL_OK);
    RunScan();
    check(cdAliasLoads == 1 && dosCreated == 1 && WEqual(linkTarget, "\\Device\\CdRom1"),
          "a later drive beside it is lettered alone");
    EndCdScan();

    /* another driver's device under a CD name; a mounted volume */
    BeginCdScan(L"4.0");
    CdMake(&cdOtherDriver, 2, 4);
    cdLoadTargets = 1UL << 4;
    Attach(&hostA, 1, RDCUCL_OK, RDCUCL_OK);
    RunScan();
    check(cdLoads == 1 && cdAddressReads == 1 && dosCreated == 1 && WEqual(linkTarget, "\\Device\\CdRom1"),
          "a CD device of another driver is not asked and serves no slot");
    cdroms[1].Mounted = 1;
    Attach(&hostB, 1, RDCUCL_OK, RDCUCL_OK);
    RunScan();
    check(cdAddressReads == 4 && !Has("SCSI address unreadable") && Has("no CD class device for slot 5"),
          "a mounted CD volume's class device is still asked for its address");
    EndCdScan();

    /* addresses of another port, path or LUN, and unreadable ones */
    for (i = 0; i < 4; i++) {
        BeginCdScan(L"3.51");
        cdClassRunning = 1;
        CdMake(&cdNativeDriver, (UCHAR)(i == 0 ? 3 : 2), 4);
        RtlInitUnicodeString(&cdNativeDriver.DriverName, L"\\Driver\\Scsicdrm");
        if (i == 1) {
            cdroms[0].AddressStatus = STATUS_INVALID_DEVICE_REQUEST;
        } else if (i == 2) {
            cdroms[0].AddressBytes = 0;
        } else if (i == 3) {
            cdroms[0].Target = 8;
        }
        cdAliasTargets = 1UL << 4;
        Attach(&hostA, 1, RDCUCL_OK, RDCUCL_OK);
        RunScan();
        check(cdAliasLoads == 1 && dosCreated == 1 && WEqual(linkTarget, "\\Device\\CdRom1") &&
              Has("CdRom0 SCSI address unreadable") == (i == 1 || i == 2) && !Has("CdRom0 serves"),
              "a CD device with no address on this port's slots serves none");
        EndCdScan();
    }

    /* the service absent, disabled, not a driver, or failing */
    for (i = 0; i < 4; i++) {
        BeginCdScan(L"4.0");
        cdServiceMissing = i == 0;
        cdServiceStart = i == 1 ? 4UL : 1UL;
        cdServiceType = i == 2 ? 2UL : 1UL;
        cdLoadStatus = i == 3 ? STATUS_NO_SUCH_DEVICE : STATUS_SUCCESS;
        cdLoadTargets = 1UL << 4;
        Attach(&hostA, 1, RDCUCL_OK, RDCUCL_OK);
        RunScan();
        check(cdLoads == (i == 3) && !cdAliasLoads && !dosCreated && cdOpens == 1 &&
              Has(i == 0 ? "CD class Cdrom service Start unavailable" : i == 1 ? "CD class Cdrom service disabled" :
                  i == 2 ? "CD class Cdrom service unusable" : "CD class Cdrom load status c000000e"),
              "a missing, disabled or unusable CD service is logged and left alone");
        EndCdScan();
    }

    /* a service with its own image or driver name gets no alias */
    for (i = 0; i < 2; i++) {
        BeginCdScan(L"4.0");
        cdClassRunning = 1;
        if (i == 0) {
            cdImagePath = L"\\SystemRoot\\System32\\Drivers\\other.sys";
        } else {
            cdObjectName = L"\\Driver\\OtherCd";
        }
        Attach(&hostA, 1, RDCUCL_OK, RDCUCL_OK);
        RunScan();
        check(!cdAliasLoads && !cdAliasKey && !cdAliasLink &&
              Has(i == 0 ? "CD class Cdrom alias refused by native ImagePath" :
                           "CD class Cdrom alias refused by native ObjectName") &&
              Has("no CD class device for slot 4"), "a customised CD service never becomes an alias load");
        EndCdScan();
    }

    /* an alias that fails is cleaned up, and the next arrival tries again */
    BeginCdScan(L"3.51");
    cdClassRunning = cdAliasFail = 1;
    cdAliasTargets = 1UL << 4;
    Attach(&hostA, 1, RDCUCL_OK, RDCUCL_OK);
    RunScan();
    check(cdAliasLoads == 1 && cdAliasDeletes == 1 && cdAliasLinkDeletes == 1 && !cdAliasKey && !cdAliasLink &&
          !dosCreated && Has("no CD class device for slot 4"), "a failed CD alias leaves no key and no link");
    cdAliasFail = 0;
    Detach(&hostA);
    RunScan();
    Attach(&hostA, 1, RDCUCL_OK, RDCUCL_OK);
    RunScan();
    check(cdAliasLoads == 2 && cdAliasKey == 1 && dosOwned[2], "the next arrival takes the same alias names");
    EndCdScan();

    /* no more aliases than slots, though none serves the drive */
    BeginCdScan(L"4.0");
    cdClassRunning = 1;
    cdAliasTargets = 1UL << 7;
    for (i = 0; i < 10; i++) {
        Attach(&hostA, 1, RDCUCL_OK, RDCUCL_OK);
        RunScan();
        Detach(&hostA);
        RunScan();
    }
    check(cdAliasLoads == 8 && cdAliasRetained == 8 && Has("CD class Cdrom alias not made: 8 aliases retained"),
          "the retained CD aliases are bounded");
    EndCdScan();

    /* the drive pulled inside the load, of the service and of the alias:
       no letter then, and none lost to the drive that comes next */
    for (i = 0; i < 2; i++) {
        BeginCdScan(L"4.0");
        cdClassRunning = i;
        cdLoadTargets = cdAliasTargets = 1UL << 4;
        cdPullOnLoad = !i;
        cdPullOnAlias = i;
        Attach(&hostA, 1, RDCUCL_OK, RDCUCL_OK);
        RunScan();
        check(hostA.Inst == NULL && !dosCreated && !Has("no CD class device"),
              "a drive pulled during the load gets no letter");
        RunScan();
        Attach(&hostA, 1, RDCUCL_OK, RDCUCL_OK);
        RunScan();
        check(cdLoads == 1 && cdAliasLoads == i && dosCreated == 1 && dosOwned[2],
              "the device the load made serves and letters the next drive");
        EndCdScan();
    }

    /* pulled while its device is asked for the address: no letter is made */
    BeginCdScan(L"4.0");
    cdLoadTargets = 1UL << 4;
    cdPullOnAddress = 1;
    Attach(&hostA, 1, RDCUCL_OK, RDCUCL_OK);
    RunScan();
    check(hostA.Inst == NULL && cdAddressReads == 1 && !dosCreated, "a drive pulled before its letter gets none");
    RunScan();
    EndCdScan();

    /* the Software hive not there yet: the wait of the disk class */
    BeginCdScan(L"4.0");
    cdLoadTargets = 1UL << 4;
    versionOpenStatus = STATUS_OBJECT_NAME_NOT_FOUND;
    Attach(&hostA, 1, RDCUCL_OK, RDCUCL_OK);
    RunScan();
    check(!cdLoads && versionReads == 1 && Has("Software hive not loaded"), "a missing hive defers the CD class load");
    clockMs += 2000UL;
    RunScan();
    check(!cdLoads && versionReads == 2, "the CD class load is tried again while the hive is missing");
    versionOpenStatus = STATUS_SUCCESS;
    clockMs += 2000UL;
    RunScan();
    check(cdLoads == 1 && dosOwned[2] && versionReads == 3 && !loadCount && !diskOpens, "the hive there, the CD class loads");
    clockMs += 2000UL;
    Turn();
    check(scanRoutine == NULL, "and the wait has ended");
    EndCdScan();

    /* a disk that comes in the wait ends it for both classes */
    BeginCdScan(L"4.0");
    diskAppear = 1;
    layoutPort = 2;
    cdLoadTargets = 1UL << 4;
    versionOpenStatus = STATUS_OBJECT_NAME_NOT_FOUND;
    Attach(&hostA, 1, RDCUCL_OK, RDCUCL_OK);
    RunScan();
    versionOpenStatus = STATUS_SUCCESS;
    attachType = 0;
    addressTarget = 1;
    Attach(&hostB, 1, RDCUCL_OK, RDCUCL_OK);
    RunScan();
    check(cdLoads == 1 && diskSends == 1 && Has("assigned to CdRom0") && Has("CdRom0 serves slot 4"),
          "a disk's pass during the wait loads the CD class too");
    EndCdScan();
    addressTarget = 0;

    /* the wait beside a CD drive the system's class serves: it ends with
       the last need for the hive, not with the last drive */
    BeginCdScan(L"4.0");
    versionOpenStatus = STATUS_OBJECT_NAME_NOT_FOUND;
    Attach(&hostA, 1, RDCUCL_OK, RDCUCL_OK);
    RunScan();
    check(versionReads == 1 && Has("Software hive not loaded"), "an unserved CD drive waits for the hive");
    cdClassRunning = 1;
    CdMake(&cdNativeDriver, 2, 4);
    clockMs += 2000UL;
    RunScan();
    clockMs += 60000UL;
    Turn();
    check(scanRoutine == NULL && versionReads == 1 && !cdLoads && !dosCreated && !Has("wait cancelled"),
          "the system's own class serving the drive ends the wait");
    attachType = 0;
    Attach(&hostB, 1, RDCUCL_OK, RDCUCL_OK);
    RunScan();
    clockMs += 2000UL;
    RunScan();
    check(versionReads == 3, "a disk beside the served drive waits");
    Detach(&hostB);
    RunScan();
    clockMs += 2000UL;
    RunScan();
    clockMs += 60000UL;
    Turn();
    check(scanRoutine == NULL && versionReads == 3, "the disk pulled, the wait ends though the CD drive stays");
    EndCdScan();

    /* the CD file system: for an alias that made the first device, tried
       again while it fails, and left alone when it is not a file system's */
    BeginCdScan(L"4.0");
    cdClassRunning = 1;
    cdAliasTargets = 1UL << 4;
    cdfsStatus = STATUS_INSUFFICIENT_RESOURCES;
    Attach(&hostA, 1, RDCUCL_OK, RDCUCL_OK);
    RunScan();
    check(cdAliasLoads == 1 && cdfsLoads == 1 && dosOwned[2] && Has("CD file system not loaded (c000009a)"),
          "a failed file system load is logged and the drive keeps its letter");
    Detach(&hostA);
    RunScan();
    cdfsStatus = STATUS_IMAGE_ALREADY_LOADED;
    Attach(&hostA, 1, RDCUCL_OK, RDCUCL_OK);
    RunScan();
    check(cdAliasLoads == 1 && cdfsLoads == 2 && dosOwned[2], "the next arrival tries the file system again");
    Detach(&hostA);
    RunScan();
    Attach(&hostA, 1, RDCUCL_OK, RDCUCL_OK);
    RunScan();
    check(cdfsLoads == 2, "and no more once it is there");
    EndCdScan();
    BeginCdScan(L"4.0");
    cdClassRunning = 1;
    cdAliasTargets = 1UL << 4;
    cdfsStatus = STATUS_INSUFFICIENT_RESOURCES;
    Attach(&hostA, 1, RDCUCL_OK, RDCUCL_OK);
    RunScan();
    cdfsStatus = STATUS_SUCCESS;
    cdAliasTargets = 1UL << 5;
    Attach(&hostB, 1, RDCUCL_OK, RDCUCL_OK);
    RunScan();
    check(cdAliasLoads == 2 && cdfsLoads == 2, "a second drive that needs its own load tries the file system again");
    EndCdScan();
    BeginCdScan(L"3.1");
    cdLoadTargets = 1UL << 4;
    cdfsType = 1;
    Attach(&hostA, 1, RDCUCL_OK, RDCUCL_OK);
    RunScan();
    check(!cdfsLoads && dosOwned[2] && Has("CD file system not loaded (c000000d)"),
          "a Cdfs service that is no file system driver is not loaded");
    EndCdScan();

    /* no Cdfs service: logged, the drive keeps its letter, tried again */
    BeginCdScan(L"3.51");
    cdLoadTargets = 1UL << 4;
    cdfsMissing = 1;
    Attach(&hostA, 1, RDCUCL_OK, RDCUCL_OK);
    RunScan();
    check(!cdfsLoads && dosOwned[2] && Has("CD file system not loaded (c0000034)"),
          "a missing Cdfs service is logged and the drive keeps its letter");
    Detach(&hostA);
    RunScan();
    cdfsMissing = 0;
    Attach(&hostA, 1, RDCUCL_OK, RDCUCL_OK);
    RunScan();
    check(cdfsLoads == 1 && dosOwned[2], "the service there, the next arrival loads it");
    EndCdScan();

    /* the drive pulled inside the Cdfs load, after the service's load and
       after the alias's */
    for (i = 0; i < 2; i++) {
        BeginCdScan(L"4.0");
        cdClassRunning = i;
        cdLoadTargets = cdAliasTargets = 1UL << 4;
        cdPullOnCdfs = 1;
        Attach(&hostA, 1, RDCUCL_OK, RDCUCL_OK);
        RunScan();
        check(hostA.Inst == NULL && cdfsLoads == 1 && !dosCreated && !Has("no CD class device"),
              "a drive pulled during the file system's load gets no letter");
        RunScan();
        Attach(&hostA, 1, RDCUCL_OK, RDCUCL_OK);
        RunScan();
        check(cdLoads == 1 && cdAliasLoads == i && cdfsLoads == 1 && dosCreated == 1 && dosOwned[2],
              "the next drive gets the letter without another load");
        EndCdScan();
    }

    /* the user's Autorun, as it stands at each load, in NT 4.0's alias */
    for (i = -1; i < 3; i++) {
        BeginCdScan(L"4.0");
        cdClassRunning = 1;
        cdAutorun = i == 2 ? 1 : i;
        cdAutorunOdd = i == 2;
        cdAliasTargets = 1UL << 4;
        Attach(&hostA, 1, RDCUCL_OK, RDCUCL_OK);
        RunScan();
        check(cdAliasLoads == 1 && cdAliasValues == CdAliasWant() && cdAliasAutorun == (i == 2 ? -1 : i),
              "the alias has the service's Autorun, and none when the service has none to give");
        cdAutorunOdd = 0;
        cdAutorun = i == 1 ? 0 : 1;
        cdAliasAutorun = -1;
        cdAliasTargets = 1UL << 5;
        Attach(&hostB, 1, RDCUCL_OK, RDCUCL_OK);
        RunScan();
        check(cdAliasLoads == 2 && cdAliasAutorun == cdAutorun, "a later alias takes the value as changed since");
        EndCdScan();
    }

    /* an Autorun that cannot be written does not keep the drive away */
    BeginCdScan(L"4.0");
    cdClassRunning = cdAutorun = cdAutorunFails = 1;
    cdAliasTargets = 1UL << 4;
    Attach(&hostA, 1, RDCUCL_OK, RDCUCL_OK);
    RunScan();
    check(cdAliasLoads == 1 && cdAliasAutorun == -1 && dosOwned[2] && !cdAliasDeletes &&
          Has("CD class alias Autorun status c000009a"), "a failed Autorun write is logged and the alias still loads");
    EndCdScan();

    /* the slots: a CD drive never in a disk slot, nor a disk in its */
    BeginCdScan(L"4.0");
    cdLoadTargets = 1UL << 4;
    Attach(&hostA, 1, RDCUCL_OK, RDCUCL_OK);
    check(RdcuMsNsSlot(&hostA.Inst->Units[0]) == 4, "a CD drive takes the first slot past the disk slots");
    NewSrb(SRB_FUNCTION_EXECUTE_SCSI, 4, ready, 6, 0, 0);
    (void)SrbTurn();
    check((srb.SrbStatus & 0x3F) == SRB_STATUS_SUCCESS, "the CD slot answers its unit");
    attachType = 0;
    Attach(&hostB, 1, RDCUCL_OK, RDCUCL_OK);
    check(RdcuMsNsSlot(&hostB.Inst->Units[0]) < 4, "a disk beside it takes a disk slot");
    Detach(&hostB);
    attachType = 5;
    Attach(&hostB, 1, RDCUCL_OK, RDCUCL_OK);
    check(RdcuMsNsSlot(&hostB.Inst->Units[0]) == 5, "after the classes' scan a second CD drive still gets a slot");
    EndCdScan();

    /* the four slots past the disks': targets 4 to 7, each served, lettered,
       answered and registered with the host by its own number */
    storageService = 2;                 /* a host with the target registration */
    storagePublishes = storageWithdrawals = 0;
    BeginCdScan(L"4.0");
    cdLoadTargets = 0xF0;
    Attach(&hostA, 2, RDCUCL_OK, RDCUCL_OK);
    Attach(&hostB, 2, RDCUCL_OK, RDCUCL_OK);
    RunScan();
    check(cdLoads == 1 && !cdAliasLoads && cdAddressReads == 4 && dosCreated == 4 &&
          Has("DOS letter C: assigned to CdRom0") && Has("DOS letter F: assigned to CdRom3"),
          "one load serves four CD drives, each with its letter");
    check(storagePublishes == 4 && storageOwners[4] == &functionA && storageOwners[5] == &functionA &&
          storageOwners[6] == &functionB && storageOwners[7] == &functionB,
          "each drive's target registered for its own function");
    for (i = 0; i < 4; i++) {
        RDCUMS_UNIT *u = &(i < 2 ? &hostA : &hostB)->Inst->Units[i % 2];
        ULONG was = u->Executes;
        char line[80];

        sprintf(line, "CdRom%d serves slot %d (SCSI port 2 target %d)", i, 4 + i, 4 + i);
        check(RdcuMsNsSlot(u) == 4 + i && Has(line), "each drive's slot, target and device agree");
        NewSrb(SRB_FUNCTION_EXECUTE_SCSI, (UCHAR)(4 + i), ready, 6, 0, 0);
        (void)SrbTurn();
        check((srb.SrbStatus & 0x3F) == SRB_STATUS_SUCCESS && u->Executes == was + 1,
              "a request to targets 4 to 7 reaches that target's drive");
    }
    attachType = 0;
    Attach(&hostC, 1, RDCUCL_OK, RDCUCL_OK);
    check(RdcuMsNsSlot(&hostC.Inst->Units[0]) < 4, "four CD drives leave the disks their slots");
    Detach(&hostC);
    attachType = 5;
    Attach(&hostC, 1, RDCUCL_OK, RDCUCL_OK);
    check(RdcuMsNsSlot(&hostC.Inst->Units[0]) < 0 && Has("no free slot for a unit of type 5 (4 slots for"),
          "a fifth CD drive is refused");
    Detach(&hostC);
    Detach(&hostA);
    check(!storageOwners[4] && !storageOwners[5] && storageOwners[6] == &functionB, "and withdrawn with it alone");

    /* a slot of CD drives takes no unit of a third kind */
    attachType = 1;
    Attach(&hostA, 1, RDCUCL_OK, RDCUCL_OK);
    check(RdcuMsNsSlot(&hostA.Inst->Units[0]) < 0 && Has("no free slot for a unit of type 1 (4 slots for"),
          "a unit that is neither disk nor CD does not take a CD drive's slot");
    EndCdScan();

    /* the disk slots full: a further disk gets none of the others */
    BeginScanPort(0);
    attachType = 0;
    Attach(&hostA, 2, RDCUCL_OK, RDCUCL_OK);
    Attach(&hostB, 2, RDCUCL_OK, RDCUCL_OK);
    Attach(&hostC, 1, RDCUCL_OK, RDCUCL_OK);
    check(RdcuMsNsSlot(&hostC.Inst->Units[0]) < 0 && Has("no free disk slot (RdcUsbStorageMaxDisks=4)"),
          "a fifth disk is refused, the slots past the disks' left alone");
    Detach(&hostC);
    Detach(&hostB);
    Detach(&hostA);

    /* the slots of a host that does not split them: once the classes have
       looked, a CD drive has no slot among the disks' */
    BeginCdScan(L"4.0");
    UsbScsiSlotCount = UsbScsiDiskSlotCount;
    UsbScsiDiskSlotCount = 0;
    attachIdentity = 0x1000;
    check(UsbScsiSlotCount == 4, "the split keeps the setting's count for the disks");
    Attach(&hostB, 1, RDCUCL_OK, RDCUCL_OK);
    check(Has("no free disk slot (RdcUsbStorageMaxDisks=4)") && RdcuMsNsSlot(&hostB.Inst->Units[0]) < 0,
          "without the split a late CD drive is refused as before");
    Detach(&hostB);
    attachType = 0;
    Attach(&hostB, 1, RDCUCL_OK, RDCUCL_OK);
    check(RdcuMsNsSlot(&hostB.Inst->Units[0]) >= 0, "and a disk still gets a slot");
    attachIdentity = 0;
    EndCdScan();
}

/* A unit that is neither disk nor CD, in a process of its own: a slot keeps
   the kind of its first unit, and TestCdClass gives all four to CD drives. */
static void TestOtherUnit(void)
{
    BeginCdScan(L"4.0");
    attachType = 1;
    Attach(&hostA, 1, RDCUCL_OK, RDCUCL_OK);
    RdcuMsNtTurn();
    check(RdcuMsNsSlot(&hostA.Inst->Units[0]) == 4 && scanRoutine == NULL,
          "a unit neither disk nor CD takes a free slot past the disks', and no class is loaded for it");
    attachType = 5;
    Attach(&hostB, 1, RDCUCL_OK, RDCUCL_OK);
    check(RdcuMsNsSlot(&hostB.Inst->Units[0]) == 5, "a CD drive beside it takes the next");
    Detach(&hostA);
    attachIdentity = 0x1000;
    Attach(&hostA, 1, RDCUCL_OK, RDCUCL_OK);
    check(RdcuMsNsSlot(&hostA.Inst->Units[0]) == 6, "another CD drive does not take the slot it left");
    attachIdentity = 0;
    EndCdScan();
}

#include "rdcunopt.h"
RDCU_TEST_MAIN_ARGS(rdcumsntBody)
{
    if (argc == 2 && strcmp(argv[1], "probe") == 0) {
        TestProbeCache();
    } else if (argc == 2 && strcmp(argv[1], "other") == 0) {
        TestBegin();
        TestOtherUnit();
    } else {
        TestBegin();
        TestRequests();
        TestSrbFunctions();
        TestSrbRefused();
        TestEmptySlots();
        TestUnits();
        TestStray();
        TestInquiryData();
        TestControls();
        TestPassThrough();
        TestMediaChange();
        TestAttachFails();
        Detach(&hostB);
        TestReaderClass();
#if defined(RDCUMS_WD_UAS)
        TestUasClass();
#endif
        TestRescan();
        TestClassVersion();
        TestClassHiveWait();
        TestNativeDiskVersion();
        TestNativeDiskHiveWait();
        TestNt31PartitionNumber();
        TestMountedPartitionReplug();
        TestClassLoad();
        TestLateLetters();
        TestClassAlias();
        TestPopulatedScan();
        TestSlotPlaceholder();
        TestPlaceholderLetters();
        TestLetterReplies();
        TestWholeDiskLetters();
        TestLetterLifetime();
        TestLetterOwnership();
        BeginScanPort(0);
        TestCacheSrbs();
        TestCacheTwoUnits();
        TestStorageInventory();
        TestEject();
        TestEjectReplug();
        TestCdClass();
    }
    check(pool == 0, "no memory left");
    check(devices == 1, "the port device alone stands");
    check(heldLocks == 0, "no lock left held");
    printf("rdcumsnt: %d checks, %d failures\n", checks, failures);
    return failures != 0;
}
