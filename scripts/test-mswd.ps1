# test-mswd.ps1 - the host test of the storage WDM front end (design record
# 0029, section 9; question 635): src\basic\storage\rdcumswd.c over the
# test's small kernel (tests\host\mswdm) with a WDM host, a unit core and a
# platform helper of the test's, and src\adapt\rdcuclwm.c, the interface a
# class table matches, by tests\host\rdcumswt.c with src\common\rdcuclut.c.
# Built with MSVC 6.0 (x86: /W4 /WX, as C with /Za, unoptimized and with
# /O2), with Open Watcom 2's wcl386 and, where RDCU_WDK71 or tools\WinDDK71 holds the WDK 7.1,
# with its amd64 compiler; run on the build host; then the altered copies of
# rdcumswd.c and rdcuclwm.c, each of which must fail. The x86 legs build
# with RDCUMS_WD_IOS and have RDCUMS_WD_BOOT legs for the real boot route
# over fake WDM, PDO, VxD and PDR entries. The I/O Supervisor
# side's two phases are read over a side of the test's; those phases in
# src\basic\storage\rdcumsiv.c are read from its source, with altered
# copies the reading must refuse (questions 1060 and 1061), and so are its
# rules under WINWDM.386 and the port driver file's route in rdcumsio.c
# (record 0034, section 2.16; questions 1120 to 1122).
#
#   powershell -NoProfile -ExecutionPolicy Bypass -File scripts\test-mswd.ps1
#       [-Compiler <leg>] [-NoMutants] [-AlterJobs <n>] [-Rebuild] [-Out <dir>]
#
# Every test is built at every run. Exit 0 when each test built with no warning
# and passed and every altered copy was caught; 1 otherwise. Without WATCOM
# or the WDK 7.1 (RDCU_WDK71, else tools\WinDDK71) that leg is not run and the run says so.
#
# Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.

[CmdletBinding()]
param(
    [switch]$Rebuild, # This suite always rebuilds.
    [switch]$NoMutants,
    [string]$Out = "",
    [int]$AlterJobs = 0,
    [ValidateRange(1, 2000000)][int]$TimeoutSec = 600,
    [ValidateRange(0, 2000000)][int]$MutantTimeoutSec = 0,
    [ValidateSet("msvc6", "ow", "wdk71-amd64")]
    [string[]]$Compiler = @("msvc6", "ow", "wdk71-amd64")
)

$ErrorActionPreference = "Stop"
Set-StrictMode -Version 2.0
$Root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot "..")).Path
. (Join-Path $PSScriptRoot "host-test-manifest.ps1")
. (Join-Path $PSScriptRoot "iv-direct-host.ps1")
# The altered copies run on -AlterJobs workers (altpar.ps1): half the processors, at most 4, when not given; 1 runs them one after another.
. (Join-Path $PSScriptRoot "altpar.ps1")
$HostSuiteTimes = @{}
$HostSuiteCopy = $null
$AltJobs = Get-AlterJobs $AlterJobs
# Kits: RDCU_MSVC6 and WATCOM win when set; else tools\MSVC600 or tools\msvc6, and tools\watcom.
if (-not $env:RDCU_MSVC6) { foreach ($kitName in @("MSVC600", "msvc6")) { $kitDir = Join-Path $Root "tools\$kitName"; if (Test-Path -LiteralPath (Join-Path $kitDir "VC98\BIN\CL.EXE")) { $env:RDCU_MSVC6 = $kitDir; break } } }
if (-not $env:WATCOM) { $kitDir = Join-Path $Root "tools\watcom"; if (Test-Path -LiteralPath $kitDir) { $env:WATCOM = $kitDir } }
# RDCU_WDK71 wins when set; else tools\WinDDK71 (the amd64 legs run without an environment variable).
if (-not $env:RDCU_WDK71) { $kitDir = Join-Path $Root "tools\WinDDK71"; if (Test-Path -LiteralPath (Join-Path $kitDir "bin\x86\amd64\cl.exe")) { $env:RDCU_WDK71 = $kitDir } }
if ($Out -eq "") { $Out = Join-Path $Root "out\mswd-test" }
$Out = Resolve-HostTestOut $Out
$Storage = Join-Path $Root "src\basic\storage"
$Uas = Join-Path $Root "src\basic\uas"
$Adapt = Join-Path $Root "src\adapt"
$Common = Join-Path $Root "src\common"
$Inc = Join-Path $Root "src\include"
$KFake = Join-Path $Root "tests\host\mswdm"
$Test = Join-Path $Root "tests\host\rdcumswt.c"
$Units = @{ "rdcumswd.c" = $Storage; "rdcuclwm.c" = $Adapt; "rdcuclut.c" = $Common }

$m = $env:RDCU_MSVC6
if ($Compiler -contains "msvc6" -and -not $m) { Write-Host "test-mswd.ps1: RDCU_MSVC6 not set"; exit 1 }
if ($Compiler -contains "msvc6" -and -not (Test-Path -LiteralPath "$m\VC98\BIN\CL.EXE")) { Write-Host "test-mswd.ps1: no MSVC 6.0 at $m"; exit 1 }

# Each altered copy: a name, its file, the fragment and its replacement.
$Mutants = @(
    @{ Name = "start-single-wait"; File = "rdcumswd.c"; Old = ('        RdcuClAwWaitSignal(&done);' + "`r`n" + '        s = Irp->IoStatus.Status;'); New = ('        (void)KeWaitForSingleObject(&done, Executive, KernelMode, FALSE, NULL);' + "`r`n" + '        s = Irp->IoStatus.Status;'); Expected = "an early start wait retries before storage uses the IRP" },
    @{ Name = "boot-bridge-unavailable"; File = "rdcumswd.c"; Old = "RDCU_MSBV_DESCRIPTOR_INIT(RDCU_MSBV_ROLE_SYS)"; New = "{RDCU_MSBV_DESCRIPTOR_MAGIC, RDCU_MSBV_DESCRIPTOR_SIZE, RDCU_MSBV_DESCRIPTOR_VERSION, RDCU_MSBV_ROLE_SYS, 0, RDCU_MSBV_HANDOFF_VERSION}" },
    @{ Name = "boot-handoff-unavailable"; File = "rdcumswd.c"; Old = "RDCU_MSBV_DESCRIPTOR_INIT(RDCU_MSBV_ROLE_SYS)"; New = "{RDCU_MSBV_DESCRIPTOR_MAGIC, RDCU_MSBV_DESCRIPTOR_SIZE, RDCU_MSBV_DESCRIPTOR_VERSION, RDCU_MSBV_ROLE_SYS, RDCU_MSBV_BRIDGE_VERSION, 0}" },
    @{ Name = "boot-reverse-with-live-urbs"; File = "rdcumswd.c"; Old = "held = RdcuClAwHandoff(dev, 1) == RDCUCL_OK;"; New = "held = 1;" },
    @{ Name = "boot-refusal-keeps-urbs-closed"; File = "rdcumswd.c"; Old = "resume = (BOOLEAN)(RdcuClAwHandoff(dev, 0) == RDCUCL_OK);"; New = "(void)0;" },
    @{ Name = "boot-commit-reopens-urbs"; File = "rdcumswd.c"; Old = "            pdr->Publish(&b->Route, b->Link, service, context);"; New = "            (void)RdcuClAwHandoff(dev, 0);`r`n            pdr->Publish(&b->Route, b->Link, service, context);" },
    @{ Name = "boot-serving-d3-forwarded"; File = "rdcumswd.c"; Old = "if (protect && boot->MinorFunction"; New = "if (protect && WdBoot.ShuttingDown && boot->MinorFunction" },
    @{ Name = "boot-idle-sampled-first"; File = "rdcumswd.c"; Old = "            if (pdr->Idle()) {`r`n                idle = RdcuMsIsBootIdle(b->Record);"; New = "            idle = RdcuMsIsBootIdle(b->Record);`r`n            if (pdr->Idle()) {" },
    @{ Name = "boot-flush-kept-unmasked"; File = "rdcumswd.c"; Old = "else if ((req.Status & 0x3FU) == RDCUMS_S_KEPT)"; New = "else if (req.Status == RDCUMS_S_KEPT)" },
    @{ Name = "boot-kept-unmasked"; File = "rdcumswd.c"; Old = "`r`n    if ((req.Status & 0x3FU) == RDCUMS_S_KEPT) {"; New = "`r`n    if (req.Status == RDCUMS_S_KEPT) {" },
    @{ Name = "boot-bad-reply-falls-through"; File = "rdcumswd.c"; Old = "Irp->IoStatus.Status = STATUS_DEVICE_PROTOCOL_ERROR;"; New = "Irp->IoStatus.Status = STATUS_NOT_SUPPORTED;" },
    @{ Name = "boot-reservation-blocks-unrelated"; File = "rdcumswd.c"; Old = "            answer = RDCU_MSBV_NOT_OURS;"; New = "            answer = WdBoot.Route.State == RDCUMS_BR_NONE || WdBoot.Route.State == RDCUMS_BR_RESERVED ? RDCU_MSBV_REFUSED : RDCU_MSBV_NOT_OURS;" },
    @{ Name = "boot-s5-fails"; File = "rdcumswd.c"; Old = "    b->ShutdownIrp = NULL;"; New = "    irp->IoStatus.Status = STATUS_UNSUCCESSFUL;`r`n    b->ShutdownIrp = NULL;" },
    @{ Name = "boot-rollback-skipped"; File = "rdcumswd.c"; Old = "    ExQueueWorkItem(&WdBoot.ShutdownWork, DelayedWorkQueue);`r`n    return 0;"; New = "    return 0;" },
    @{ Name = "boot-removal-keeps-device"; File = "rdcumswd.c"; Old = "    WdBoot.Unit = NULL;`r`n    WdBoot.Device = NULL;"; New = "    WdBoot.Unit = NULL;" },
    @{ Name = "boot-no-producer-refused"; File = "rdcumswd.c"; Old = "Status == STATUS_INVALID_PARAMETER || (NT_SUCCESS(Status) && Bytes == 0)"; New = "(NT_SUCCESS(Status) && Bytes == 0)" },
    @{ Name = "boot-activation-overwrites-abandonment"; File = "rdcumswd.c"; Old = "if (active && WdBoot.Route.State == RDCUMS_BR_BOUND && RdcuMsWdBootMatch(Rec) != NULL)"; New = "if (active)" },
    @{ Name = "boot-pdo-bad-reply"; File = "rdcumswd.c"; Old = "Irp->IoStatus.Information != sizeof(*pdo)"; New = "Irp->IoStatus.Information > sizeof(*pdo)" },
    @{ Name = "boot-pdo-user-query"; File = "rdcumswd.c"; Old = "d == NULL || Irp->RequestorMode != KernelMode ||"; New = "d == NULL ||" },
    @{ Name = "side-path-lost"; File = "rdcumswd.c"; Old = "WdSideNow->Begin(Driver, Path)"; New = "WdSideNow->Begin(Driver, NULL)" },
    @{ Name = "uas-stop-keeps-declaration"; File = "rdcumswd.c"; Old = "    RdcuClWhPowerWithdraw(d->Uas.EngHost, &d->BusPower);"; New = "    (void)d;" },
    @{ Name = "uas-wake-failure-ignored"; File = "rdcumswd.c"; Old = "job->LowerOk && d->Asleep"; New = "d->Asleep" },
    @{ Name = "uas-size-callback-missing"; File = "rdcumsuw.c"; Old = "RDCUCL_WH_IF_MATCH, UasWdmPolicy, &policy"; New = "RDCUCL_WH_IF_MATCH, NULL, &policy" },
    @{ Name = "uas-vendor-lost"; File = "rdcumsuw.c"; Old = "u->Xport.Vendor = (USHORT)(devInfo.Device[8] | ((USHORT)devInfo.Device[9] << 8));"; New = "u->Xport.Vendor = 0;" },
    @{ Name = "uas-product-lost"; File = "rdcumsuw.c"; Old = "u->Xport.Product = (USHORT)(devInfo.Device[10] | ((USHORT)devInfo.Device[11] << 8));"; New = "u->Xport.Product = 0;" },
    @{ Name = "uas-call-not-counted"; File = "rdcumsuw.c"; Old = "        u->Users++;"; New = "        u->Users += 0;" },
    @{ Name = "uas-drain-skipped"; File = "rdcumsuw.c"; Old = "    if (wait) {"; New = "    if (wait && u->Users == 0) {" },
    @{ Name = "uas-order-reversed"; File = "rdcumswd.c"; Old = "        RdcuMsUwStop(&d->Uas);`r`n    }`r`n#endif`r`n    RdcuClWhStop(host);"; New = "        RdcuClWhStop(host);`r`n        RdcuMsUwStop(&d->Uas);`r`n    } else {`r`n        RdcuClWhStop(host);`r`n    }`r`n#else`r`n    RdcuClWhStop(host);`r`n#endif" },
    @{ Name = "uas-ids-ignored"; File = "rdcumswd.c"; Old = "if (WdUasIds(d)) {"; New = "if (!WdUasIds(d)) {" },
    @{ Name = "uas-power-next-early"; File = "rdcumswd.c"; Old = "            IoMarkIrpPending(Irp);`r`n            if (job->Wake) {"; New = "            PoStartNextPowerIrp(Irp);`r`n            IoMarkIrpPending(Irp);`r`n            if (job->Wake) {" },
    @{ Name = "uas-suspend-skipped"; File = "rdcumswd.c"; Old = "!d->Asleep && RdcuClWhSuspend(d->Uas.EngHost, &answer) == RDCUCL_OK"; New = "!d->Asleep && (answer = 0, d->PowerRunning)" },
    @{ Name = "uas-fallback-skipped"; File = "rdcumswd.c"; Old = "s != RDCUCL_E_PARAM && s != RDCUCL_E_NOT_SUPPLIED"; New = "s != RDCUCL_OK" },
    @{ Name = "bases-reversed"; File = "rdcumswd.c"; Old = "{ &RdcuMsClass, &RdcuRtsxClass }"; New = "{ &RdcuRtsxClass, &RdcuMsClass }" },
    @{ Name = "bind-after-other-status"; File = "rdcumswd.c"; Old = "if (s != RDCUCL_E_PARAM) {"; New = "if (s == RDCUCL_E_PARAM) {" },
    @{ Name = "bind-first-only"; File = "rdcumswd.c"; Old = "i < WD_BASES; i++"; New = "i < 1; i++" },
    @{ Name = "side-base-always-storage"; File = "rdcumswd.c"; Old = "WdSideNow->Class(Base)"; New = "WdSideNow->Class(&RdcuMsClass)" },
    @{ Name = "failed-host-pointer-kept"; File = "rdcumswd.c"; Old = "        WdSetHost(d, NULL);`r`n        RdcuClWhDelete(host);`r`n    }`r`n    return s;"; New = "        (void)d;`r`n        RdcuClWhDelete(host);`r`n    }`r`n    return s;" },
    @{ Name = "bind-before-down"; File = "rdcumswd.c"; Old = "        s = WdDownWait(d, Irp);`r`n        if (NT_SUCCESS(s)) {`r`n            s = WdBind(d);`r`n        }"; New = "        s = WdBind(d);`r`n        if (NT_SUCCESS(s)) {`r`n            s = WdDownWait(d, Irp);`r`n        }" },
    @{ Name = "bind-after-bus-failed"; File = "rdcumswd.c"; Old = "        if (NT_SUCCESS(s)) {`r`n            s = WdBind(d);"; New = "        if (NT_SUCCESS(s) || s != 0) {`r`n            s = WdBind(d);" },
    @{ Name = "pending-status"; File = "rdcumswd.c"; Old = "        s = Irp->IoStatus.Status;`r`n    }`r`n    return s;"; New = "    }`r`n    return s;" },
    @{ Name = "interface-zero"; File = "rdcumswd.c"; Old = "NULL, RDCUCL_WH_IF_MATCH);"; New = "NULL, 0);" },
    @{ Name = "image-not-given"; File = "rdcumswd.c"; Old = "    RdcuClAwImage(Driver);"; New = "    (void)0;" },
    @{ Name = "host-after-start"; File = "rdcumswd.c"; Old = "    WdSetHost(d, host);`r`n    s = RdcuClWhStart"; New = "    s = RdcuClWhStart" },
    @{ Name = "failed-host-kept"; File = "rdcumswd.c"; Old = "        RdcuClWhDelete(host);`r`n    }`r`n    return s;"; New = "    }`r`n    return s;" },
    @{ Name = "nomem-status"; File = "rdcumswd.c"; Old = "    case RDCUCL_E_NOMEM:`r`n        return STATUS_INSUFFICIENT_RESOURCES;"; New = "    case RDCUCL_E_NOMEM:`r`n        return STATUS_UNSUCCESSFUL;" },
    @{ Name = "gone-status"; File = "rdcumswd.c"; Old = "    case RDCUCL_E_GONE:`r`n        return STATUS_NO_SUCH_DEVICE;"; New = "    case RDCUCL_E_GONE:`r`n        return STATUS_UNSUCCESSFUL;" },
    @{ Name = "stop-not-detached"; File = "rdcumswd.c"; Old = "    case IRP_MN_STOP_DEVICE:`r`n"; New = "" },
    @{ Name = "surprise-not-detached"; File = "rdcumswd.c"; Old = "    case IRP_MN_SURPRISE_REMOVAL:`r`n"; New = "" },
    @{ Name = "relations-side-skipped"; File = "rdcumswd.c"; Old = "    n = (ULONG)WdSideNow->Children(d, kids, RDCUMS_WD_UNITS);"; New = "    n = (ULONG)(d == NULL);" },
    @{ Name = "relations-above-dropped"; File = "rdcumswd.c"; Old = "    for (i = 0; i < have; i++) {"; New = "    for (i = 0; i < have && have > 99; i++) {" },
    @{ Name = "relations-memory-after-side"; File = "rdcumswd.c"; Old = "    if (rel == NULL) {`r`n        return FALSE;`r`n    }`r`n    n = (ULONG)WdSideNow->Children(d, kids, RDCUMS_WD_UNITS);"; New = "    n = (ULONG)WdSideNow->Children(d, kids, RDCUMS_WD_UNITS);`r`n    if (rel == NULL) {`r`n        return FALSE;`r`n    }" },
    @{ Name = "relations-above-kept"; File = "rdcumswd.c"; Old = "    if (old != NULL && NT_SUCCESS(Irp->IoStatus.Status)) {"; New = "    if (old != NULL && Irp == NULL) {" },
    @{ Name = "gone-not-told"; File = "rdcumswd.c"; Old = "        WdSideNow->Gone(d);"; New = "        (void)d;" },
    @{ Name = "rescan-own-device"; File = "rdcumswd.c"; Old = "IoInvalidateDeviceRelations(d->Pdo, BusRelations);"; New = "IoInvalidateDeviceRelations(d->Self, BusRelations);" },
    @{ Name = "remove-not-detached"; File = "rdcumswd.c"; Old = "    WdUnbind(d);`r`n    WD_P(""fdo-remove unbound"; New = "    WD_P(""fdo-remove unbound" },
    @{ Name = "remove-stack-kept"; File = "rdcumswd.c"; Old = "    IoDetachDevice(d->Lower);"; New = "" },
    @{ Name = "remove-own-hold-kept"; File = "rdcumswd.c"; Old = "    s = IoCallDriver(d->Lower, Irp);`r`n    WdRelease(d);"; New = "    s = IoCallDriver(d->Lower, Irp);" },
    @{ Name = "remove-routine-set"; File = "rdcumswd.c"; Old = "    IoSkipCurrentIrpStackLocation(Irp);`r`n    s = IoCallDriver"; New = "    WdForward(d, Irp);`r`n    s = IoCallDriver" },
    @{ Name = "forward-pending-unmarked"; File = "rdcumswd.c"; Old = "    if (Irp->PendingReturned) {`r`n        IoMarkIrpPending(Irp);`r`n    }`r`n"; New = "    (void)Irp;`r`n" },
    @{ Name = "forward-not-released"; File = "rdcumswd.c"; Old = "    WdRelease((WD_DEV *)Ctx);`r`n"; New = "    (void)Ctx;`r`n" },
    @{ Name = "forward-released-twice"; File = "rdcumswd.c"; Old = "    WdRelease((WD_DEV *)Ctx);"; New = "    WdRelease((WD_DEV *)Ctx);`r`n    WdRelease((WD_DEV *)Ctx);" },
    @{ Name = "forward-released-at-return"; File = "rdcumswd.c"; Old = "    IoCopyCurrentIrpStackLocationToNext(Irp);`r`n    IoSetCompletionRoutine(Irp, WdForwardDone, d, TRUE, TRUE, TRUE);"; New = "    IoSkipCurrentIrpStackLocation(Irp);`r`n    (void)WdForwardDone;`r`n    WdRelease(d);" },
    @{ Name = "pnp-released-early"; File = "rdcumswd.c"; Old = "    /* a Plug and Play request down, held until it completes */`r`n    WdForward(d, Irp);"; New = "    WdForward(d, Irp);`r`n    WdRelease(d);" },
    @{ Name = "power-released-early"; File = "rdcumswd.c"; Old = "    WdForward(d, Irp);`r`n    return PoCallDriver"; New = "    WdForward(d, Irp);`r`n    WdRelease(d);`r`n    return PoCallDriver" },
    @{ Name = "sysctl-released-early"; File = "rdcumswd.c"; Old = "    /* system control down, held until it completes */`r`n    WdForward(d, Irp);"; New = "    WdForward(d, Irp);`r`n    WdRelease(d);" },
    @{ Name = "query-status-unset"; File = "rdcumswd.c"; Old = "    case IRP_MN_CANCEL_REMOVE_DEVICE:`r`n        Irp->IoStatus.Status = STATUS_SUCCESS;"; New = "    case IRP_MN_CANCEL_REMOVE_DEVICE:" },
    @{ Name = "power-next-unstarted"; File = "rdcumswd.c"; Old = "#endif`r`n    PoStartNextPowerIrp(Irp);`r`n    WdForward(d, Irp);"; New = "#endif`r`n    WdForward(d, Irp);" },
    @{ Name = "power-iocalldriver"; File = "rdcumswd.c"; Old = "    return PoCallDriver(d->Lower, Irp);`r`n}`r`n`r`nstatic NTSTATUS WdPassDown"; New = "    return IoCallDriver(d->Lower, Irp);`r`n}`r`n`r`nstatic NTSTATUS WdPassDown" },
    @{ Name = "setting-any-type"; File = "rdcumswd.c"; Old = "(kv->Type != REG_DWORD && kv->Type != REG_BINARY) || "; New = "" },
    @{ Name = "setting-binary-refused"; File = "rdcumswd.c"; Old = "(kv->Type != REG_DWORD && kv->Type != REG_BINARY)"; New = "kv->Type != REG_DWORD" },
    @{ Name = "power-flag-always"; File = "rdcumswd.c"; Old = "fdo->Flags |= d->Lower->Flags & DO_POWER_PAGABLE;"; New = "fdo->Flags |= DO_POWER_PAGABLE;" },
    @{ Name = "setting-any-length"; File = "rdcumswd.c"; Old = " || kv->DataLength != sizeof(ULONG)"; New = "" },
    @{ Name = "setting-default-lost"; File = "rdcumswd.c"; Old = "            v[i] = Cls->Settings[i].Default;"; New = "            v[i] = 0;" },
    @{ Name = "key-left-open"; File = "rdcumswd.c"; Old = "    if (open) {`r`n        (void)ZwClose(key);`r`n    }"; New = "    (void)open;" },
    @{ Name = "values-not-freed"; File = "rdcumswd.c"; Old = "    if (values != NULL) {`r`n        ExFreePool(values);`r`n    }"; New = "    (void)values;" },
    @{ Name = "units-uncapped"; File = "rdcumswd.c"; Old = "if (d->UnitCount >= RDCUMS_WD_UNITS) {"; New = "if (d->UnitCount >= RDCUMS_WD_UNITS + 1) {" },
    @{ Name = "units-not-shifted"; File = "rdcumswd.c"; Old = "        d->Units[i] = d->Units[i + 1];"; New = "        d->Units[i] = d->Units[i];" },
    @{ Name = "changed-any-unit"; File = "rdcumswd.c"; Old = "        if (d->Units[i] == Unit) {"; New = "        if (d->Units[i] != NULL) {" },
    @{ Name = "hostless-notice"; File = "rdcumswd.c"; Old = "    if (Host == NULL) {`r`n        return NULL;`r`n    }`r`n"; New = "" },
    @{ Name = "refused-passed"; File = "rdcumswd.c"; Old = "    }`r`n    return WdComplete(Irp, STATUS_INVALID_DEVICE_REQUEST);"; New = "    }`r`n    return WdPassDown(Fdo, Irp);" },
    @{ Name = "sysctl-refused"; File = "rdcumswd.c"; Old = "    Driver->MajorFunction[IRP_MJ_SYSTEM_CONTROL] = WdPassDown;"; New = "    (void)WdPassDown;" },
    @{ Name = "initializing-kept"; File = "rdcumswd.c"; Old = "    fdo->Flags &= ~DO_DEVICE_INITIALIZING;"; New = "" },
    @{ Name = "unattached-kept"; File = "rdcumswd.c"; Old = "        IoDeleteDevice(fdo);`r`n        return STATUS_NO_SUCH_DEVICE;"; New = "        return STATUS_NO_SUCH_DEVICE;" },
    @{ Name = "side-pnp-unasked"; File = "rdcumswd.c"; Old = "    PIO_STACK_LOCATION sl = IoGetCurrentIrpStackLocation(Irp);`r`n    NTSTATUS s;`r`n`r`n    if (WdSideTakes(Fdo, Irp, &s)) {`r`n        return s;`r`n    }`r`n"; New = "    PIO_STACK_LOCATION sl = IoGetCurrentIrpStackLocation(Irp);`r`n    NTSTATUS s;`r`n`r`n    (void)s;`r`n" },
    @{ Name = "side-power-unasked"; File = "rdcumswd.c"; Old = "static NTSTATUS WdPower(PDEVICE_OBJECT Fdo, PIRP Irp)`r`n{`r`n    WD_DEV *d = (WD_DEV *)Fdo->DeviceExtension;`r`n    NTSTATUS s;`r`n`r`n    if (WdSideTakes(Fdo, Irp, &s)) {`r`n        return s;`r`n    }"; New = "static NTSTATUS WdPower(PDEVICE_OBJECT Fdo, PIRP Irp)`r`n{`r`n    WD_DEV *d = (WD_DEV *)Fdo->DeviceExtension;`r`n    NTSTATUS s;`r`n`r`n    (void)s;" },
    @{ Name = "side-power-after-start"; File = "rdcumswd.c"; Old = "static NTSTATUS WdPower(PDEVICE_OBJECT Fdo, PIRP Irp)`r`n{`r`n    WD_DEV *d = (WD_DEV *)Fdo->DeviceExtension;`r`n    NTSTATUS s;`r`n`r`n    if (WdSideTakes(Fdo, Irp, &s)) {`r`n        return s;`r`n    }"; New = "static NTSTATUS WdPower(PDEVICE_OBJECT Fdo, PIRP Irp)`r`n{`r`n    WD_DEV *d = (WD_DEV *)Fdo->DeviceExtension;`r`n    NTSTATUS s;`r`n`r`n    PoStartNextPowerIrp(Irp);`r`n    if (WdSideTakes(Fdo, Irp, &s)) {`r`n        return s;`r`n    }" },
    @{ Name = "side-passdown-unasked"; File = "rdcumswd.c"; Old = "    if (WdSideTakes(Fdo, Irp, &s)) {`r`n        return s;`r`n    }`r`n    if (d == NULL) {`r`n        return WdComplete(Irp, STATUS_INVALID_DEVICE_REQUEST);`r`n    }`r`n    if (!WdHold(d)) {`r`n        return WdComplete(Irp, STATUS_DELETE_PENDING);`r`n    }`r`n    /* system control down, held until it completes */"; New = "    (void)s;`r`n    if (d == NULL) {`r`n        return WdComplete(Irp, STATUS_INVALID_DEVICE_REQUEST);`r`n    }`r`n    if (!WdHold(d)) {`r`n        return WdComplete(Irp, STATUS_DELETE_PENDING);`r`n    }`r`n    /* system control down, held until it completes */" },
    @{ Name = "side-refuse-unasked"; File = "rdcumswd.c"; Old = "    if (WdSideTakes(Fdo, Irp, &s)) {`r`n        return s;`r`n    }`r`n    return WdComplete(Irp, STATUS_INVALID_DEVICE_REQUEST);"; New = "    (void)s;`r`n    (void)Fdo;`r`n    return WdComplete(Irp, STATUS_INVALID_DEVICE_REQUEST);" },
    @{ Name = "side-taken-ignored"; File = "rdcumswd.c"; Old = "    return (BOOLEAN)(taken != 0);"; New = "    return (BOOLEAN)(taken == 99);" },
    @{ Name = "side-class-ignored"; File = "rdcumswd.c"; Old = "(WdSideNow->Class != NULL) ? WdSideNow->Class(Base) : Base;"; New = "Base;" },
    @{ Name = "nt-side-unchosen"; File = "rdcumswd.c"; Old = "        return &RdcuMsNtSide;"; New = "        return &WdLogSide;" },
    @{ Name = "side-not-begun"; File = "rdcumswd.c"; Old = "        s = WdSideNow->Begin(Driver, Path);"; New = "        s = 0;" },
    @{ Name = "noext-pnp-read"; File = "rdcumswd.c"; Old = "    if (d == NULL) {`r`n        return WdComplete(Irp, STATUS_INVALID_DEVICE_REQUEST);`r`n    }`r`n    if (!WdHold(d)) {`r`n        return WdComplete(Irp, STATUS_DELETE_PENDING);`r`n    }`r`n    WD_P("; New = "    if (!WdHold(d)) {`r`n        return WdComplete(Irp, STATUS_DELETE_PENDING);`r`n    }`r`n    WD_P(" },
    @{ Name = "noext-power-read"; File = "rdcumswd.c"; Old = "    if (d == NULL) {`r`n        PoStartNextPowerIrp(Irp);`r`n        return WdComplete(Irp, STATUS_INVALID_DEVICE_REQUEST);`r`n    }`r`n"; New = "" },
    @{ Name = "noext-power-unstarted"; File = "rdcumswd.c"; Old = "    if (d == NULL) {`r`n        PoStartNextPowerIrp(Irp);`r`n        return WdComplete(Irp, STATUS_INVALID_DEVICE_REQUEST);`r`n    }`r`n"; New = "    if (d == NULL) {`r`n        return WdComplete(Irp, STATUS_INVALID_DEVICE_REQUEST);`r`n    }`r`n" },
    @{ Name = "noext-sysctl-read"; File = "rdcumswd.c"; Old = "    if (d == NULL) {`r`n        return WdComplete(Irp, STATUS_INVALID_DEVICE_REQUEST);`r`n    }`r`n    if (!WdHold(d)) {`r`n        return WdComplete(Irp, STATUS_DELETE_PENDING);`r`n    }`r`n    /* system control down"; New = "    if (!WdHold(d)) {`r`n        return WdComplete(Irp, STATUS_DELETE_PENDING);`r`n    }`r`n    /* system control down" },
    @{ Name = "side-kept-at-entry"; File = "rdcumswd.c"; Old = "    WdSideNow = NULL;`r`n    WdSideNow = WdSideFor("; New = "    WdSideNow = WdSideFor(" },
    @{ Name = "ios-opened-before-published"; File = "rdcumswd.c"; Old = "Path->Length : 0U)) != NULL) {`r`n        return ios;"; New = "Path->Length : 0U)) != NULL) {`r`n        (void)ios->Begin(WdDriverObject, Path);`r`n        return ios;" },
    @{ Name = "ios-path-not-given"; File = "rdcumswd.c"; Old = "RdcuMsIvSide(WdDriverObject, Path != NULL ? (const unsigned short *)Path->Buffer : NULL,"; New = "RdcuMsIvSide(WdDriverObject, NULL," },
    @{ Name = "side-failure-ignored"; File = "rdcumswd.c"; Old = "            return (NTSTATUS)s;`r`n        }`r`n        if (WdSideNow->Pinned) {"; New = "        }`r`n        if (WdSideNow->Pinned) {" },
    @{ Name = "side-pin-ignored"; File = "rdcumswd.c"; Old = "            Driver->DriverUnload = NULL;"; New = "            ;" },
    @{ Name = "match-alternate"; File = "rdcuclwm.c"; Old = "pass < 2"; New = "pass < 1" },
    @{ Name = "match-preference"; File = "rdcuclwm.c"; Old = "(pass == 0 ? c[at + 3] == 0 : c[at + 3] != 0)"; New = "(pass < 2)" },
    @{ Name = "match-mask"; File = "rdcuclwm.c"; Old = "(info->InterfaceMask[n / 32] & (1UL << (n % 32))) != 0"; New = "n < 256" },
    @{ Name = "match-class"; File = "rdcuclwm.c"; Old = "m->Class != ifd[5]"; New = "m->Class != ifd[6]" },
    @{ Name = "match-subclass"; File = "rdcuclwm.c"; Old = "m->SubClass != ifd[6]"; New = "m->SubClass != ifd[5]" },
    @{ Name = "match-protocol"; File = "rdcuclwm.c"; Old = "m->Protocol != ifd[7]"; New = "m->Protocol != ifd[6]" },
    @{ Name = "match-vendor"; File = "rdcuclwm.c"; Old = "(USHORT)(dd[8] | (dd[9] << 8))"; New = "(USHORT)(dd[9] | (dd[8] << 8))" },
    @{ Name = "match-product"; File = "rdcuclwm.c"; Old = "(USHORT)(dd[10] | (dd[11] << 8))"; New = "(USHORT)(dd[10] | (dd[10] << 8))" },
    @{ Name = "match-no-rows"; File = "rdcuclwm.c"; Old = "if (cls->MatchCount == 0) {"; New = "if (cls->MatchCount == 99) {" },
    @{ Name = "match-overrun"; File = "rdcuclwm.c"; Old = "c[at] > len - at"; New = "c[at] > len - at + 1" },
    @{ Name = "match-short"; File = "rdcuclwm.c"; Old = " && c[at] >= 9 &&"; New = " &&" },
    @{ Name = "match-no-config"; File = "rdcuclwm.c"; Old = " || info->Config == NULL ||"; New = " ||" }
)

# The I/O Supervisor side's two phases in rdcumsiv.c (questions 1060 and
# 1061), read from its source, since its VxD part runs under VMM alone and
# no host test runs it: RdcuMsIvSide leaves its holding device marked
# initializing and gives IvBegin as its table's Begin, and IvBegin clears
# the mark. Then the altered copies of those lines, each of which the
# reading must refuse.
$IvFile = Join-Path $Storage "rdcumsiv.c"
$IsFile = Join-Path $Storage "rdcumsis.c"
$IvGate = "    flags = IvDisableInterrupts();`r`n    if ((flags & 0x200) == 0 || IvLockOwned != 0 || !RdcuMsDkInline(&IvDpcGate)) {"
$IvRaise = "    previous = DISPATCH_LEVEL;`r`n    if (current < DISPATCH_LEVEL) {`r`n        KeRaiseIrql(DISPATCH_LEVEL, &previous);`r`n    }"
$IvRestore = "    IvRestoreInterrupts(flags);"
$IvMutants = @(
    @{ Name = "iv-direct-raises-before-gate";
       Old = $IvGate + "`r`n        IvRestoreInterrupts(flags);`r`n        return 0;`r`n    }";
       New = $IvRaise + "`r`n" + $IvGate + "`r`n        IvRestoreInterrupts(flags);`r`n        return 0;`r`n    }" },
    @{ Name = "iv-direct-raises-after-restore"; Old = $IvRaise + "`r`n" + $IvRestore; New = $IvRestore + "`r`n" + $IvRaise },
    @{ Name = "iv-direct-unmasked-gate"; Old = $IvGate; New = $IvGate.Replace("IvDisableInterrupts()", "0") },
    @{ Name = "iv-direct-ignores-gate"; Old = "!RdcuMsDkInline(&IvDpcGate)) {"; New = "0) {" },
    @{ Name = "iv-direct-ignores-lock"; Old = " || IvLockOwned != 0"; New = "" },
    @{ Name = "iv-direct-ignores-if"; Old = "(flags & 0x200) == 0 || "; New = "" },
    @{ Name = "iv-lock-counts-after-acquire";
       Old = "    (void)InterlockedIncrement((PLONG)&IvLockOwned);`r`n    KeAcquireSpinLock(&IvLock, &IvIrql);";
       New = "    KeAcquireSpinLock(&IvLock, &IvIrql);`r`n    (void)InterlockedIncrement((PLONG)&IvLockOwned);" },
    @{ Name = "iv-unlock-counts-before-release";
       Old = "    KeReleaseSpinLock(&IvLock, IvIrql);`r`n    (void)InterlockedDecrement((PLONG)&IvLockOwned);";
       New = "    (void)InterlockedDecrement((PLONG)&IvLockOwned);`r`n    KeReleaseSpinLock(&IvLock, IvIrql);" },
    @{ Name = "iv-direct-raise-by-default"; Old = "#define RDCU_IV_DIRECT 0"; New = "#define RDCU_IV_DIRECT 2" },
    @{ Name = "iv-direct-counted-as-inline"; Old = "RDCU_IP_INLINE : RDCU_IP_DIRECT"; New = "RDCU_IP_INLINE : RDCU_IP_INLINE" },
    @{ Name = "iv-direct-raises-at-dispatch"; Old = "    if (current < DISPATCH_LEVEL) {"; New = "    if (current <= DISPATCH_LEVEL) {" },
    @{ Name = "iv-direct-leaves-irql-raised"; Old = "    if (previous < DISPATCH_LEVEL) {`r`n        KeLowerIrql(previous);`r`n    }`r`n    return 1;"; New = "    return 1;" },
    @{ Name = "iv-direct-all-hosts"; Old = "    if (IvHost != RDCUMS_IB_HOST_NTKERN) {`r`n        return 0;`r`n    }`r`n    current = KeGetCurrentIrql();"; New = "    current = KeGetCurrentIrql();" },
    @{ Name = "iv-direct-without-gate-exit"; Old = "        next = RdcuMsDkEnd(&IvDpcGate, more);"; New = "        next = RDCUMS_DK_IDLE;" },
    @{ Name = "iv-now-uses-interrupt-time"; Old = "    return RdcuClClockMs();"; New = "    return (ULONG)(KeQueryInterruptTime() / 10000);" },
    @{ Name = "iv-extension-absence-skips-rollback"; Old = "if (!RdcuMsWdBootDcb(rec, IvBoot))"; New = "if (IvBoot == NULL || !RdcuMsWdBootDcb(rec, IvBoot))" },
    @{ Name = "iv-opened-in-first-phase"; Old = "    /* left initializing: opened by IvBegin, the start's second phase */`r`n    IvHold = hold;"; New = "    hold->Flags &= ~DO_DEVICE_INITIALIZING;`r`n    IvHold = hold;" },
    @{ Name = "iv-begin-not-opening"; Old = "    IvHold->Flags &= ~DO_DEVICE_INITIALIZING;`r`n    return 0;"; New = "    return 0;" },
    @{ Name = "iv-begin-unset"; Old = "    IvSide.Begin = IvBegin;`r`n"; New = "" },
    @{ Name = "iv-host-unread"; Old = "    host = IvHostOf(Path, Bytes);`r`n"; New = "    host = RDCUMS_IB_HOST_NTKERN;`r`n" },
    @{ Name = "iv-host-unkept"; Old = "    IvHost = host;`r`n"; New = "" },
    @{ Name = "iv-unpublished"; Old = "    if (IvHost == RDCUMS_IB_HOST_WINWDM && IvPublish(Fe) != 0) {`r`n        return 1;`r`n    }`r`n"; New = "" },
    @{ Name = "iv-ntkern-asked-under-winwdm"; Old = "dn = IvSameDriver(ask[i], driver, driverLen) ? DevNode : 0;"; New = "dn = IvDevNodeOf(ask[i]);" }
)
$IoFile = Join-Path $Storage "rdcumsio.c"
$IoMutants = @(
    @{ Name = "io-publish-drops-ordinary-aer"; Old = "    IoForward = NULL;"; New = "    IoForward = NULL;`r`n    IoSide = NULL;" },
    @{ Name = "io-route-refuse-passed"; Old = "        if (route == RDCUMS_IB_ROUTE_REFUSE) {`r`n            A->Result = IO_AEP_FAILURE;`r`n            return;`r`n        }`r`n"; New = "" },
    @{ Name = "io-route-unasked"; Old = "        unsigned int route = RdcuMsIbRoute(host, IoKept);"; New = "        unsigned int route = RDCUMS_IB_ROUTE_NTKERN;" },
    @{ Name = "io-kept-unset"; Old = "                IoKept = host;`r`n"; New = "" },
    @{ Name = "io-extent-unchecked"; Old = "    if (!RdcuMsIbInSystem(at, sizeof(RDCUMS_IB_SIDE)) || !IoPresent(at) ||`r`n        !IoPresent(at + sizeof(RDCUMS_IB_SIDE) - 1UL)) {"; New = "    if (0) {" },
    @{ Name = "io-length-unchecked"; Old = "    if (r != 0 || len != sizeof(v)) {`r`n        return 0;`r`n    }`r`n    at = (ULONG)v.Side;"; New = "    at = (ULONG)v.Side;" }
)

function Test-IvPhases {
    # Whether the text of rdcumsiv.c holds the two phases.
    param([string]$Text)
    $first = [regex]::Match($Text, "(?s)\r\nconst RDCUMS_WD_SIDE \*RdcuMsIvSide\(PVOID Driver, const unsigned short \*Path, unsigned int Bytes\)\r\n\{\r\n.*?\r\n\}\r\n")
    $second = [regex]::Match($Text, "(?s)\r\nstatic long IvBegin\(PVOID Driver, PVOID Path\)\r\n\{\r\n.*?\r\n\}\r\n")
    if (-not $first.Success -or -not $second.Success) { return $false }
    if ($first.Value.Contains("DO_DEVICE_INITIALIZING")) { return $false }
    if (-not $first.Value.Contains("IvSide.Begin = IvBegin;")) { return $false }
    if (-not $second.Value.Contains("IvHold->Flags &= ~DO_DEVICE_INITIALIZING;")) { return $false }
    # Record 0034, section 2.16: the host read from the driver key and kept;
    # under WINWDM.386 the value written before the child is made, and a
    # child matched by its driver key name, never asked of NTKERN.
    if (-not $first.Value.Contains("    host = IvHostOf(Path, Bytes);") -or -not $first.Value.Contains("    IvHost = host;")) { return $false }
    $child = [regex]::Match($Text, "(?s)\r\nstatic int IvChildFn\(.*?\r\n\}\r\n")
    if (-not $child.Success) { return $false }
    $pub = $child.Value.IndexOf("if (IvHost == RDCUMS_IB_HOST_WINWDM && IvPublish(Fe) != 0) {")
    $make = $child.Value.IndexOf("IoCreateDevice(")
    if ($pub -lt 0 -or $make -lt 0 -or $pub -gt $make) { return $false }
    $insert = [regex]::Match($Text, "(?s)\r\nstatic int IvInsert\(.*?\r\n\}\r\n")
    if (-not $insert.Value.Contains("if (!RdcuMsWdBootDcb(rec, IvBoot))")) { return $false }
    $owner = [regex]::Match($Text, "(?s)\r\nstatic RDCUMS_IS_REC \*IvOwner\(ULONG DevNode\)\r\n\{\r\n.*?\r\n\}\r\n")
    if (-not $owner.Success) { return $false }
    return $owner.Value.Contains("dn = IvSameDriver(ask[i], driver, driverLen) ? DevNode : 0;")
}

function Test-IvClock {
    param([string]$Text)
    $body = [regex]::Match($Text, '(?s)\r\nstatic unsigned long IvNow\(void\)\r\n\{(.*?)\r\n\}')
    $code = [regex]::Replace($body.Groups[1].Value, '(?s)/\*.*?\*/', '')
    return ($body.Success -and $code -cmatch '^\s*#ifdef RDCU_CLOCK_TICKS\r\n\s*return RdcuClClockMs\(\);\s*#else\r\n\s*return \(ULONG\)\(KeQueryInterruptTime\(\) / 10000\);\s*#endif\s*$')
}

function Test-IvDirectDefault {
    param([string]$Text)
    return ($Text -cmatch '#ifndef RDCU_IV_DIRECT\s+#define RDCU_IV_DIRECT 0\s+#endif')
}

function Test-IvDirect {
    param([string]$Text)
    $turn = [regex]::Match($Text, '(?s)\r\nstatic int IvTryTurn\(int Raise, int Completion, ULONG Top\)\r\n\{(.*?)\r\n\}')
    $code = [regex]::Replace($turn.Groups[1].Value, '(?s)/\*.*?\*/', '')
    $entry = '^\s*KIRQL previous;\s*KIRQL current;\s*ULONG flags;\s*#ifdef RDCU_IP_STACK\s*RDCU_IP_STACK_SCOPE stack;\s*if \(Completion\) \{\s*RDCU_IP_READ_ESP\(Top\);\s*\}\s*#else\s*\(void\)Top;\s*#endif\s*'
    $entry += 'if \(IvHost != RDCUMS_IB_HOST_NTKERN\) \{\s*return 0;\s*\}\s*current = KeGetCurrentIrql\(\);'
    $entry += '\s*if \(current > DISPATCH_LEVEL \|\| \(!Raise && current != DISPATCH_LEVEL\)\) \{\s*return 0;\s*\}'
    $entry += '\s*flags = IvDisableInterrupts\(\);\s*if \(\(flags & 0x200\) == 0 \|\| IvLockOwned != 0 \|\| !RdcuMsDkInline\(&IvDpcGate\)\) \{\s*IvRestoreInterrupts\(flags\);\s*return 0;\s*\}'
    $entry += '\s*previous = DISPATCH_LEVEL;\s*if \(current < DISPATCH_LEVEL\) \{\s*KeRaiseIrql\(DISPATCH_LEVEL, &previous\);\s*\}\s*IvRestoreInterrupts\(flags\);'
    $body = '\s*#ifdef RDCU_IOS_PERF\s*RdcuIoPerfEvent\(Completion \? RDCU_IP_INLINE : RDCU_IP_DIRECT\);'
    $body += '\s*#else\s*\(void\)Completion;\s*#endif\s*#ifdef RDCU_IP_STACK\s*RdcuIoPerfStackBegin\(&stack, Completion \? RDCU_IP_STACK_INLINETURN : RDCU_IP_STACK_DIRECT, Top\);\s*#endif\s*IvTurn\(1, 0, Completion \? RDCU_IP_PRE_INLINE : RDCU_IP_PRE_DIRECT\);\s*#ifdef RDCU_IP_STACK\s*RdcuIoPerfStackEnd\(&stack\);\s*#endif'
    $exit = '\s*if \(previous < DISPATCH_LEVEL\) \{\s*KeLowerIrql\(previous\);\s*\}\s*return 1;\s*$'
    $owner = [regex]::Match($Text, '(?s)\r\nstatic void IvTurn\(int native, int timer, ULONG kind\)\r\n\{(.*?)\r\n\}')
    $direct = 'static int IvDirect\(ULONG Top\)\s*\{\s*#if RDCU_IV_DIRECT == 0\s*\(void\)Top;\s*return 0;\s*#else\s*return IvTryTurn\(RDCU_IV_DIRECT == 2, 0, Top\);\s*#endif\s*\}'
    return ($code -cmatch ($entry + $body + $exit) -and $Text -cmatch $direct -and
            $Text -cmatch 'static volatile LONG IvLockOwned;' -and
            $Text -cmatch 'static void IvLockFn\(void\)\s*\{\s*\(void\)InterlockedIncrement\(\(PLONG\)&IvLockOwned\);\s*KeAcquireSpinLock\(&IvLock, &IvIrql\);\s*\}' -and
            $Text -cmatch 'static void IvUnlockFn\(void\)\s*\{\s*KeReleaseSpinLock\(&IvLock, IvIrql\);\s*\(void\)InterlockedDecrement\(\(PLONG\)&IvLockOwned\);\s*\}' -and
            $Text.Contains('IvKickRaw, IvScanRaw, IvInline, IvDirect') -and
            $owner.Value.Contains('next = RdcuMsDkEnd(&IvDpcGate, more);'))
}

function Test-IvDirectRequest {
    param([string]$Text)
    $request = [regex]::Match($Text, '(?s)\r\nvoid RdcuMsIsRequest\(RDCUMS_IS_IO \*Io\)\r\n\{(.*?)\r\n\}')
    $code = [regex]::Replace($request.Groups[1].Value, '(?s)/\*.*?\*/', '')
    $tail = 'Env->Push\(Io, stopped, IsTimer != 0\);\s*\(void\)Env->Dec\(&r->Calls\);\s*'
    $tail += 'if \(IsTimer != 0 && !stopped\) \{\s*if \(IsAnswering != 0 \|\| Env->Direct == 0 \|\| !Env->Direct\(top\)\) \{\s*Env->KickRaw\(\);\s*\}'
    $tail += '\s*\} else \{\s*Env->Kick\(\);\s*\}\s*$'
    return ($code -cmatch $tail -and [regex]::Matches($code, 'Env->Direct\(').Count -eq 1)
}

function Test-IoRoutes {
    # Whether the text of rdcumsio.c holds record 0034, section 2.16's
    # route: chosen at each AEP_INITIALIZE by the parent's loader, a refusal
    # answered before any table is asked, the loader kept with the table,
    # and the value read only at its length with its extent checked.
    param([string]$Text)
    $aer = [regex]::Match($Text, "(?s)\r\nstatic void __cdecl IoAerBody\(IO_AEP \*A\)\r\n\{\r\n.*?\r\n\}\r\n")
    $read = [regex]::Match($Text, "(?s)\r\nstatic const RDCUMS_IB_SIDE \*IoReadSide\(ULONG Parent\)\r\n\{\r\n.*?\r\n\}\r\n")
    if (-not $aer.Success -or -not $read.Success) { return $false }
    $a = $aer.Value
    $publish = [regex]::Match($Text, "(?s)\r\nstatic void __cdecl IoPublish\(.*?\r\n\}\r\n")
    if (-not $publish.Success -or $publish.Value.Contains("IoSide = NULL;")) { return $false }
    if (-not $a.Contains("if (IoResident && A->Func == IO_AEP_CRITICAL_SHUTDOWN)") -or
        -not $a.Contains("IoSide->Aer(A, &IoIlb)")) { return $false }
    if (-not $a.Contains("unsigned int route = RdcuMsIbRoute(host, IoKept);")) { return $false }
    $refuse = $a.IndexOf("if (route == RDCUMS_IB_ROUTE_REFUSE) {`r`n            A->Result = IO_AEP_FAILURE;`r`n            return;`r`n        }")
    $ask = $a.IndexOf("IoAskSide()")
    if ($refuse -lt 0 -or $ask -lt 0 -or $refuse -gt $ask) { return $false }
    if (-not $a.Contains("IoKept = host;") -or -not $a.Contains("IoReadSide(parent)")) { return $false }
    $r = $read.Value
    $len = $r.IndexOf("if (r != 0 || len != sizeof(v)) {")
    $ext = $r.IndexOf("if (!RdcuMsIbInSystem(at, sizeof(RDCUMS_IB_SIDE)) || !IoPresent(at) ||")
    $chk = $r.IndexOf("return RdcuMsIbCheck(&v, len);")
    return ($len -ge 0 -and $ext -gt $len -and $chk -gt $ext)
}

function Invoke-Quiet {
    # Runs a script block with errors of native programs not stopping the run.
    param([scriptblock]$Block)
    $old = $ErrorActionPreference
    $ErrorActionPreference = "Continue"
    try { & $Block } finally { $ErrorActionPreference = $old }
}

function Build-One {
    # The test with the units of the tree, or, where $From holds a copy of
    # one, that copy in its place; the image or "".
    param([string]$Dir, [string]$Tool, [string[]]$Opt, [string]$From = "")
    New-Item -ItemType Directory -Force -Path $Dir | Out-Null
    $exe = Join-Path $Dir "rdcumswt.exe"
    $log = Join-Path $Dir "rdcumswt.build.log"
    if (Test-Path -LiteralPath $exe) { Remove-Item -LiteralPath $exe -Force }
    $srcs = @($Test)
    foreach ($u in $Units.Keys) {
        if ($From -ne "" -and (Test-Path -LiteralPath (Join-Path $From $u))) { $srcs += (Join-Path $From $u) } else { $srcs += (Join-Path $Units[$u] $u) }
    }
    if (($Opt -join " ") -match "RDCUMS_WD_IOS") {
        $Opt += $(if ($Tool -eq "ow") { "-dRDCUMS_WD_UAS" } else { "/DRDCUMS_WD_UAS" })
        if ($From -ne "" -and (Test-Path -LiteralPath (Join-Path $From "rdcumsuw.c"))) {
            $srcs += Join-Path $From "rdcumsuw.c"
        } else { $srcs += Join-Path $Storage "rdcumsuw.c" }
    }
    if (($Opt -join " ") -match "RDCUMS_WD_BOOT") {
        $srcs += @((Join-Path $Storage "rdcumsbr.c"), (Join-Path $Storage "rdcumsip.c"),
                   (Join-Path $Common "rdcuscmd.c"))
    }
    # the test's kernel before any kit's
    $incs = @($KFake, $Uas, $Storage, $Adapt, $Common, $Inc)
    if ($Tool -eq "ow") {
        $code = Invoke-Quiet { Invoke-HostTestWcl $exe -zq -w3 -we -bt=nt @Opt @($incs | ForEach-Object { "-i=$_" }) "-fe=$exe" "-fo=$Dir\" @srcs *> $log; $LASTEXITCODE }
    } else {
        $code = Invoke-Quiet { Invoke-HostTestCl $exe /nologo /W4 /WX @Opt @($incs | ForEach-Object { "/I$_" }) "/Fe$exe" "/Fo$Dir\" @srcs *> $log; if ($LASTEXITCODE -ne 0 -and (Test-CompilerFault $log)) { Write-Host ("{0}: compiler fault ({1}), built once more" -f $log, (Get-CompilerFault $log)); Invoke-HostTestCl $exe /nologo /W4 /WX @Opt @($incs | ForEach-Object { "/I$_" }) "/Fe$exe" "/Fo$Dir\" @srcs *> $log }; $LASTEXITCODE }
    }
    if ($code -ne 0 -or -not (Test-Path -LiteralPath $exe) -or
        (Select-String -LiteralPath $log -Pattern "warning|Warning!" -Quiet)) {
        Get-Content -LiteralPath $log | Select-Object -First 15 | ForEach-Object { Write-Host "   $_" }
        return ""
    }
    return $exe
}

function Run-One {
    param([string]$Exe, [int]$Seconds = 0)
    $bound = if ($Seconds -gt 0) { @("-RdcuTimeoutSec", $Seconds) } else { @() }
    $text = @(Invoke-Quiet { Invoke-SuiteTestImage $Exe @bound 2>&1 | ForEach-Object { "$_" } })
    return @{ Code = $LASTEXITCODE; Text = $text }
}

function Run-Leg {
    param([string]$Name, [string]$Tool, [string[]]$Opt)
    $exe = Build-One (Join-Path $Out $Name) $Tool $Opt
    if ($exe -eq "") { Write-Host "$Name`: BUILD FAILED"; return $false }
    $r = Run-One $exe
    $fails = @($r.Text | Where-Object { $_ -match "^FAIL: " })
    $last = if ($r.Text.Count -gt 0) { $r.Text[$r.Text.Count - 1] } else { "" }
    foreach ($f in $fails) { Write-Host "   $f" }
    Write-Host "$Name`: exit $($r.Code), $last"
    return ($r.Code -eq 0 -and $last -match "^rdcumswt: \d+ checks, 0 failures$")
}

$bad = $false
$oldEnv = @{}
foreach ($k in @("PATH", "INCLUDE", "LIB", "LIBPATH", "CL", "_CL_", "LINK", "_LINK_", "WCL386", "WCC386", "WLINK")) { $oldEnv[$k] = [Environment]::GetEnvironmentVariable($k) }
try {
    foreach ($k in @("LIBPATH", "CL", "_CL_", "LINK", "_LINK_", "WCL386", "WCC386", "WLINK")) { [Environment]::SetEnvironmentVariable($k, $null) }
    if ($Compiler -contains "msvc6") {
        $env:PATH = "$m\VC98\BIN;$m\Common\MSDev98\Bin;$($oldEnv['PATH'])"
        $env:INCLUDE = "$m\VC98\INCLUDE"
        $env:LIB = "$m\VC98\LIB"
        $legs = @(@{ Name = "msvc6-c"; Opt = @("/MD", "/Za", "/Od", "/DRDCUMS_WD_IOS") }, @{ Name = "msvc6-o2"; Opt = @("/MD", "/Za", "/O2", "/DRDCUMS_WD_IOS", "/DRDCUMS_WD_BOOT") })
        $legs += @{ Name = "msvc6-boot-c"; Opt = @("/MD", "/Za", "/Od", "/DRDCUMS_WD_IOS", "/DRDCUMS_WD_BOOT") }
        foreach ($l in $legs) { if (-not (Run-Leg $l.Name "cl" $l.Opt)) { $bad = $true } }

        if (-not $NoMutants -and -not $bad) {
            # Each copy's verdict: "caught", else what went wrong (altpar.ps1).
            $verdicts = Invoke-AlteredCopies -Items $Mutants -Jobs $AltJobs -WorkDir (Join-Path $Out "altpar") -Body {
                param($mu)
                $fromDir = if ($mu.File -eq "rdcumsuw.c") { $Storage } else { $Units[$mu.File] }
                $text = [System.IO.File]::ReadAllText((Join-Path $fromDir $mu.File))
                $at = $text.IndexOf($mu.Old, [System.StringComparison]::Ordinal)
                if ($at -lt 0) { Write-Host "altered copy $($mu.Name): its fragment is not in $($mu.File)"; return "not applied" }
                if ($text.IndexOf($mu.Old, $at + 1, [System.StringComparison]::Ordinal) -ge 0) { Write-Host "altered copy $($mu.Name): its fragment is in $($mu.File) more than once"; return "not applied" }
                $dir = Join-Path $Out ("mutant-" + $mu.Name)
                New-Item -ItemType Directory -Force -Path $dir | Out-Null
                [System.IO.File]::WriteAllText((Join-Path $dir $mu.File), $text.Substring(0, $at) + $mu.New + $text.Substring($at + $mu.Old.Length), (New-Object System.Text.ASCIIEncoding))
                $exe = Build-One $dir "cl" @("/MD", "/Za", "/Od", "/DRDCUMS_WD_IOS", "/DRDCUMS_WD_BOOT") $dir
                if ($exe -eq "") { Write-Host "altered copy $($mu.Name): BUILD FAILED"; return "build failed" }
                $r = Run-One $exe 120
                if ($r.Code -eq $HostTestTimedOutCode) { Write-Host "altered copy $($mu.Name): caught, timed out" }
                # Caught by a failed check, or by a fault (an exit code below 0).
                $said = @($r.Text | Where-Object { $_ -match "^FAIL: " })
                if ($mu.ContainsKey("Expected")) {
                    $failed = $said | Where-Object { $_ -clike "FAIL* $($mu.Expected)" } | Select-Object -First 1
                    if ($r.Code -eq 0 -or -not $failed) { Write-Host "altered copy $($mu.Name): NOT CAUGHT BY THE EXPECTED CHECK"; return "not caught" }
                    Write-Host "altered copy $($mu.Name): exit $($r.Code), $failed"
                }
                if ($r.Code -ge 0 -and ($r.Code -eq 0 -or $said.Count -eq 0)) { Write-Host "altered copy $($mu.Name): NOT CAUGHT"; return "not caught" }
                return "caught"
            }
            $caught = @($verdicts | Where-Object { $_ -eq "caught" }).Count
            if ($caught -ne $Mutants.Count) { $bad = $true }
            Write-Host "altered copies: $caught of $($Mutants.Count) caught"
        }

        $ivText = [System.IO.File]::ReadAllText($IvFile)
        if (Test-IvPhases $ivText) { Write-Host "rdcumsiv.c two phases: read" } else { Write-Host "rdcumsiv.c two phases: NOT FOUND"; $bad = $true }
        if (Test-IvClock $ivText) { Write-Host "rdcumsiv.c IvNow: shared tick clock and interrupt-time fallback" } else { Write-Host "rdcumsiv.c IvNow: CLOCK CHECK FAILED"; $bad = $true }
        $isText = [System.IO.File]::ReadAllText($IsFile)
        $directOk = & {
            Set-Alias -Name Invoke-HostTestImage -Value Invoke-SuiteTestImage -Scope Local
            Test-IvDirectModes $ivText $Out
        }
        if (-not $directOk) { $bad = $true }
        if (-not (Test-IvDirectDefault $ivText)) { Write-Host "IOS Direct: DEFAULT CHECK FAILED"; $bad = $true }
        if ((Test-IvDirect $ivText) -and (Test-IvDirectRequest $isText)) {
            Write-Host "IOS Direct: lock and IF guards before the gate, IRQL raised before restoring flags, live timed ingress only"
        } else {
            Write-Host "IOS Direct: SOURCE CHECK FAILED"
            $bad = $true
        }
        $ioText = [System.IO.File]::ReadAllText($IoFile)
        if (Test-IoRoutes $ioText) { Write-Host "rdcumsio.c routes: read" } else { Write-Host "rdcumsio.c routes: NOT FOUND"; $bad = $true }
        if (-not $NoMutants) {
            $ivCaught = 0
            foreach ($mu in $IvMutants) {
                $at = $ivText.IndexOf($mu.Old, [System.StringComparison]::Ordinal)
                if ($at -lt 0 -or $ivText.IndexOf($mu.Old, $at + 1, [System.StringComparison]::Ordinal) -ge 0) { Write-Host "altered copy $($mu.Name): its fragment is not in rdcumsiv.c once"; $bad = $true; continue }
                $altered = $ivText.Substring(0, $at) + $mu.New + $ivText.Substring($at + $mu.Old.Length)
                if ((Test-IvPhases $altered) -and (Test-IvClock $altered) -and (Test-IvDirectDefault $altered) -and (Test-IvDirect $altered)) { Write-Host "altered copy $($mu.Name): NOT CAUGHT"; $bad = $true }
                else { $ivCaught++ }
            }
            Write-Host "altered copies of rdcumsiv.c: $ivCaught of $($IvMutants.Count) caught"
            $live = "    if (IsTimer != 0 && !stopped) {"
            $altered = $isText.Replace($live, "    if (IsTimer != 0) {")
            if ($altered -ceq $isText -or (Test-IvDirectRequest $altered)) {
                Write-Host "altered copy direct-on-stopped: NOT CAUGHT by the source check"
                $bad = $true
            } else {
                Write-Host "altered copy direct-on-stopped: caught by the source check"
            }
            $ioCaught = 0
            foreach ($mu in $IoMutants) {
                $at = $ioText.IndexOf($mu.Old, [System.StringComparison]::Ordinal)
                if ($at -lt 0 -or $ioText.IndexOf($mu.Old, $at + 1, [System.StringComparison]::Ordinal) -ge 0) { Write-Host "altered copy $($mu.Name): its fragment is not in rdcumsio.c once"; $bad = $true; continue }
                if (Test-IoRoutes ($ioText.Substring(0, $at) + $mu.New + $ioText.Substring($at + $mu.Old.Length))) { Write-Host "altered copy $($mu.Name): NOT CAUGHT"; $bad = $true }
                else { $ioCaught++ }
            }
            Write-Host "altered copies of rdcumsio.c: $ioCaught of $($IoMutants.Count) caught"
        }
    }

    if ($Compiler -contains "ow") {
        if (-not $env:WATCOM) {
            Write-Host "ow: NOT RUN (WATCOM)"
        } else {
            $bin = Join-Path $env:WATCOM "binnt64"
            if (-not (Test-Path -LiteralPath (Join-Path $bin "wcl386.exe"))) { $bin = Join-Path $env:WATCOM "binnt" }
            $env:PATH = "$bin;$($env:WATCOM)\binw;$($oldEnv['PATH'])"
            $env:INCLUDE = "$($env:WATCOM)\h;$($env:WATCOM)\h\nt"
            $env:LIB = $null
            if (-not (Run-Leg "ow" "ow" @("-ox", "-dRDCUMS_WD_IOS", "-dRDCUMS_WD_BOOT"))) { $bad = $true }
        }
    }

    if ($Compiler -contains "wdk71-amd64") {
        $w = $env:RDCU_WDK71
        if (-not $w -or -not (Test-Path -LiteralPath "$w\bin\x86\amd64\cl.exe")) {
            Write-Host "wdk71-amd64: NOT RUN (RDCU_WDK71, tools\WinDDK71)"
        } else {
            $env:PATH = "$w\bin\x86\amd64;$w\bin\x86;$($oldEnv['PATH'])"
            $env:INCLUDE = "$w\inc\crt;$w\inc\api"
            $env:LIB = "$w\lib\crt\amd64;$w\lib\win7\amd64"
            if (-not (Run-Leg "wdk71-amd64" "cl" @("/MT", "/O2"))) { $bad = $true }
        }
    }
} finally {
    foreach ($k in $oldEnv.Keys) { [Environment]::SetEnvironmentVariable($k, $oldEnv[$k]) }
}

if ($bad) { exit 1 }
exit 0
