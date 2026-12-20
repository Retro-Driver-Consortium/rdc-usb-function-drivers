# test-msis.ps1 - the host test of the storage upper side to the I/O
# Supervisor (design record 0034, section 3; question 675):
# src\basic\storage\rdcumsip.c, the pure part, rdcumsib.c, the bridge's
# pure part (section 2.12), and rdcumsis.c, the side, over a fake of the
# system, the port driver file and the I/O Supervisor and a fake unit core
# of the test's, by tests\host\rdcumsit.c, with rdcumsfs.c, rdcumscw.c and
# src\common\rdcuscmd.c. Built with MSVC 6.0 (x86: /W4 /WX, as C with /Za,
# unoptimized and with /O2), with Open Watcom 2's wcl386 and, where
# RDCU_WDK71 names the WDK 7.1, with its amd64 compiler; run on the build
# host; then the altered copies of rdcumsis.c, rdcumsip.c and rdcumsib.c,
# each of which must fail. x86 boot legs also read transport, refusal,
# ordinary completion, timeout orphan and kept-buffer accounting.
#
#   powershell -NoProfile -ExecutionPolicy Bypass -File scripts\test-msis.ps1
#       [-Compiler <leg>] [-NoMutants] [-AlterJobs <n>] [-Rebuild] [-Out <dir>] [-PublishMode <0|1|2>]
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
    [ValidateRange(0, 2)][int]$PublishMode = 1,
    [ValidateRange(1, 2000000)][int]$TimeoutSec = 300,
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
if ($Out -eq "") { $Out = Join-Path $Root "out\msis-test" }
$Out = Resolve-HostTestOut $Out
$Storage = Join-Path $Root "src\basic\storage"
$Common = Join-Path $Root "src\common"
$Inc = Join-Path $Root "src\include"
$Test = Join-Path $Root "tests\host\rdcumsit.c"
$Units = @{ "rdcumsis.c" = $Storage; "rdcumsip.c" = $Storage; "rdcumsib.c" = $Storage; "rdcumsfs.c" = $Storage;
           "rdcumscw.c" = $Storage; "rdcuscmd.c" = $Common }

$m = $env:RDCU_MSVC6
if ($Compiler -contains "msvc6" -and -not $m) { Write-Host "test-msis.ps1: RDCU_MSVC6 not set"; exit 1 }
if ($Compiler -contains "msvc6" -and -not (Test-Path -LiteralPath "$m\VC98\BIN\CL.EXE")) { Write-Host "test-msis.ps1: no MSVC 6.0 at $m"; exit 1 }

# Each altered copy: a name, its file, the fragment and its replacement.
$Mutants = @(
    @{ Name = "preamble-ignores-perf-switch"; File = "rdcumsis.c"; Perf = $true; Old = "preamble.Start = IsTimer != 0 && RdcuIoPerfActive() ? start : 0;"; New = "preamble.Start = IsTimer != 0 ? start : 0;" },
    @{ Name = "preamble-loses-inline-entry"; File = "rdcumsis.c"; Perf = $true; Old = "preamble->DoneStart = b->TraceDone;"; New = "preamble->DoneStart = preamble->Start;" },
    @{ Name = "preamble-no-timer-stamp"; File = "rdcumsis.c"; Perf = $true; Old = "IS_DPC_BATCH, 1, &preamble.Timer"; New = "IS_DPC_BATCH, 1, 0" },
    @{ Name = "preamble-omits-stopped-pop"; File = "rdcumsis.c"; Perf = $true; Old = "preamble.Stopped = RdcuIoTrNow();"; New = "preamble.Stopped = preamble.Start;" },
    @{ Name = "perf-off-programs-ingress-timer"; File = "rdcumsis.c"; Perf = $true; Old = "    if (!RdcuIoPerfActive()) {`r`n        return;`r`n    }`r`n#endif`r`n    IsIngressTimer = Program;"; New = "#endif`r`n    IsIngressTimer = Program;" },
    @{ Name = "perf-turn-not-taken"; File = "rdcumsis.c"; Perf = $true; Old = "            Io->TraceTurnFrom = r->TraceCbStart;`r`n            r->TraceCbStart = 0;"; New = "            Io->TraceTurnFrom = r->TraceCbStart;" },
    @{ Name = "perf-idle-lost-on-refusal"; File = "rdcumsis.c"; Perf = $true; Old = "        if (r->TraceLastDone == 0) {`r`n            r->TraceLastDone = idleFrom;`r`n        }"; New = "" },
    @{ Name = "perf-idle-not-taken"; File = "rdcumsis.c"; Perf = $true; Old = "    idleFrom = r->TraceLastDone;`r`n    r->TraceLastDone = 0;"; New = "    idleFrom = r->TraceLastDone;" },
    @{ Name = "perf-no-callback-start"; File = "rdcumsis.c"; Perf = $true; Old = "        r->TraceCbStart = RdcuIoTrNow();"; New = "" },
    @{ Name = "perf-no-piece"; File = "rdcumsis.c"; Perf = $true; Old = "RdcuIoPerfPiece(b->Req.TraceDisk == 2, bytes);"; New = "(void)bytes;" },
    @{ Name = "perf-no-retry-wait"; File = "rdcumsis.c"; Perf = $true; Old = "RdcuIoPerfEvent(retry ? RDCU_IP_RETRY : RDCU_IP_BUSY);"; New = "RdcuIoPerfEvent(RDCU_IP_BUSY);" },
    @{ Name = "callback-log-every-iop"; File = "rdcumsis.c"; Old = "        if (age >= 1000UL || Io->IorStatus != RDCUMS_IP_S_SUCCESS ||`r`n            (Io->HasSrb && (Io->Answer.SrbStatus & 0x3FU) != RDCUMS_IS_SRB_SUCCESS) ||`r`n            abnormal)"; New = "        if (abnormal || id != 0)" },
    @{ Name = "callback-log-age-too-late"; File = "rdcumsis.c"; Old = "if (age >= 1000UL || Io->IorStatus"; New = "if (age > 1000UL || Io->IorStatus" },
    @{ Name = "callback-log-misses-failed-ior"; File = "rdcumsis.c"; Old = "age >= 1000UL || Io->IorStatus != RDCUMS_IP_S_SUCCESS ||"; New = "age >= 1000UL ||" },
    @{ Name = "submit-logs-every-iop"; File = "rdcumsis.c"; Old = "#if defined(RDCUCL_LOG_E9)`r`n        Env->Log(`"rdcumsis: IOP %lu submit"; New = "#if 1`r`n        Env->Log(`"rdcumsis: IOP %lu submit" },
    @{ Name = "bridge-borrows-second-payload"; File = "rdcumsis.c"; Old = "*bytes = (ULONG)sizeof(IS_BRIDGE) + header;"; New = "*bytes = (ULONG)sizeof(IS_BRIDGE) + header + r->BounceRoom;" },
    @{ Name = "bridge-return-ignores-attempt"; File = "rdcumsis.c"; Old = " || p->Attempt != Timing->Attempt"; New = "" },
    @{ Name = "bridge-leaves-lease-pinned"; File = "rdcumsis.c"; Old = "    IsDrop(b);`r`n    if (kick) {"; New = "    if (kick) {" },
    @{ Name = "bridge-default-side-uncharged"; File = "rdcumsis.c"; Old = "int charged = Room > IS_BOUNCE_MAX || (Room != 0 && r->Info.IosBridgeHeader != 0);"; New = "int charged = Room > IS_BOUNCE_MAX;" },
    @{ Name = "bridge-shortage-submits"; File = "rdcumsis.c"; Old = "if (b->Req.AsyncPrivate != 0 && r->FreeBridge == 0) {"; New = "if (b->Req.AsyncPrivate != 0 && r->BridgeBlocks == 0) {" },
    @{ Name = "bridge-wait-has-no-cost"; File = "rdcumsis.c"; Old = "io->RetryCredit -= now - io->ReserveSince;"; New = "io->RetryCredit -= now - now;" },
    @{ Name = "bridge-retired-reused"; File = "rdcumsis.c"; Old = "else if (p->Retired || r->Closed) {"; New = "else if (r->Closed) {" },
    @{ Name = "bridge-kept-reused"; File = "rdcumsis.c"; Old = "    if (Kept) {`r`n        (void)Env->Inc(&IsKeptBlocks);"; New = "    if (Kept && r->Closed) {`r`n        (void)Env->Inc(&IsKeptBlocks);" },
    @{ Name = "large-ios-cuts-wake-budget"; File = "rdcumsis.c"; Old = "large && Io->ActiveMs == IS_ACTIVE_MS ? RdcuMsIpLargeTimeout"; New = "large ? RdcuMsIpLargeTimeout" },
    @{ Name = "large-ios-keeps-legacy-gather-limit"; File = "rdcumsip.c"; Old = "if (!large && take > gather) {"; New = "if ((large || !large) && take > gather) {" },
    @{ Name = "large-ios-accepts-extra-sg"; File = "rdcumsip.c"; Old = "n == maxSg"; New = "n > maxSg" },
    @{ Name = "large-ios-flat-timeout"; File = "rdcumsip.c"; Old = "4000UL + 1000UL * (bytes / 65536UL + ((bytes % 65536UL) != 0))"; New = "20000UL + 0UL * bytes" },
    @{ Name = "large-ios-ignores-image-budget"; File = "rdcumsis.c"; Old = "if (bytes > IS_LARGE_BUDGET - IsLargeBytes) {"; New = "if (bytes > IS_LARGE_BUDGET) {" },
    @{ Name = "async-busy-forgets-retry"; File = "rdcumsis.c"; Old = "IsAsyncQueue(b, retry ? IS_ASYNC_RETRY : IS_ASYNC_SEND,"; New = "IsAsyncQueue(b, IS_ASYNC_SEND," },
    @{ Name = "async-busy-loses-port-cutoff"; File = "rdcumsis.c"; Old = "        io->PortWait = portWait;`r`n        io->PortUntil = portUntil;"; New = "        io->PortWait = (unsigned char)(st == RDCUCL_E_BUSY ? 0 : portWait);`r`n        io->PortUntil = portUntil;" },
    @{ Name = "async-refusal-keeps-old-admission"; File = "rdcumsis.c"; Old = "        IsZero(&b->Req.Proof, sizeof(b->Req.Proof));"; New = "" },
    @{ Name = "async-busy-charges-attempt"; File = "rdcumsis.c"; Old = "b->Req.Timing.Attempt = --io->Attempt;"; New = "b->Req.Timing.Attempt = io->Attempt;" },
    @{ Name = "unbounded-registration"; File = "rdcumsis.c"; Old = "count < Limit && (io = IsPopRawIngress())"; New = "count < Limit + 100 && (io = IsPopRawIngress())" },
    @{ Name = "unbounded-ready-actions"; File = "rdcumsis.c"; Old = "actions < IS_DPC_BATCH && (b = IsAsyncPop())"; New = "(b = IsAsyncPop())" },
    @{ Name = "watchdog-rearms-each-scan"; File = "rdcumsis.c"; Old = "if (IsTimerDue == 0 || RDCUST_LEFT(due, (unsigned long)IsTimerDue) > 0 ||`r`n                RDCUST_LEFT(now, (unsigned long)IsTimerDue) < -IS_WATCH_LATE_MS) {"; New = "{" },
    @{ Name = "watchdog-no-selfheal"; File = "rdcumsis.c"; Old = "if (IsTimerDue == 0 || RDCUST_LEFT(due, (unsigned long)IsTimerDue) > 0 ||`r`n                RDCUST_LEFT(now, (unsigned long)IsTimerDue) < -IS_WATCH_LATE_MS) {"; New = "if (IsTimerDue == 0 || RDCUST_LEFT(due, (unsigned long)IsTimerDue) > 0) {" },
    @{ Name = "watchdog-fire-never-rearms"; File = "rdcumsis.c"; Old = "                IsTimer(delay, Timer);"; New = "                if (!Kick) IsTimer(delay, Timer);" },
    @{ Name = "watchdog-idle-cancels"; File = "rdcumsis.c"; Old = "if (IsTimerDue != 0 && RDCUST_LEFT(now, (unsigned long)IsTimerDue) <= 0) {"; New = "if (IsTimerDue != 0) {`r`n                IsTimer(0, Timer);" },
    @{ Name = "watchdog-idle-keeps-overdue"; File = "rdcumsis.c"; Old = "                IsTimerDue = 0;`r`n"; New = "" },
    @{ Name = "watchdog-final-skips-due-action"; File = "rdcumsis.c"; Old = "IsWatchScan(0, 0, 0, 0, 0);`r`n    }`r`n#ifdef RDCU_IP_PREAMBLE"; New = "IsWatchScan(0, 0, 0, 1, 0);`r`n    }`r`n#ifdef RDCU_IP_PREAMBLE" },
    @{ Name = "watchdog-no-final-scan"; File = "rdcumsis.c"; Old = "        (void)IsWatchScan(0, 0, 0, 0, 0);`r`n    }`r`n#ifdef RDCU_IP_PREAMBLE"; New = "    }`r`n#ifdef RDCU_IP_PREAMBLE" },
    @{ Name = "watchdog-preamble-wakes-due-action"; File = "rdcumsis.c"; Old = "IsWatchScan(0, 0, IS_DPC_BATCH, 1, 0);"; New = "IsWatchScan(0, 0, IS_DPC_BATCH, 0, 0);" },
    @{ Name = "watchdog-fire-keeps-due"; File = "rdcumsis.c"; Old = "        IsTimerDue = 0; /* the one-shot fired */"; New = "" },
    @{ Name = "watchdog-ignores-earlier-deadline"; File = "rdcumsis.c"; Old = "RDCUST_LEFT(due, (unsigned long)IsTimerDue) > 0 ||`r`n                "; New = "" },
    @{ Name = "unbounded-watchdog-answers"; File = "rdcumsis.c"; Old = "    if (Kick && IsRegister(IS_DPC_BATCH, 0) == IS_DPC_BATCH) {"; New = "    Answers += Answers > 1 ? 100 : 0;`r`n    if (Kick && IsRegister(IS_DPC_BATCH, 0) == IS_DPC_BATCH) {" },
    @{ Name = "drop-budget-continuation"; File = "rdcumsis.c"; Old = "    return IsSweep() || more;"; New = "    (void)more;`r`n    return IsSweep();" },
    @{ Name = "lose-ingress-kick-after-scan"; File = "rdcumsis.c"; Old = "            Env->KickRaw();"; New = "            (void)0;" },
    @{ Name = "direct-ignores-running"; File = "rdcumsdk.h"; Old = "if (gate->Running || gate->Pending || gate->Paused)"; New = "if (gate->Pending || gate->Paused)" },
    @{ Name = "direct-on-stopped"; File = "rdcumsis.c"; Old = "    if (IsTimer != 0 && !stopped) {"; New = "    if (IsTimer != 0) {" },
    @{ Name = "direct-before-push"; File = "rdcumsis.c"; Old = "    Env->Push(Io, stopped, IsTimer != 0);"; New = "    if (IsTimer != 0 && !stopped && Env->Direct != 0) { (void)Env->Direct(top); }`r`n    Env->Push(Io, stopped, IsTimer != 0);" },
    @{ Name = "direct-before-pin-drop"; File = "rdcumsis.c"; Old = "    (void)Env->Dec(&r->Calls);`r`n    if (IsTimer != 0 && !stopped) {"; New = "    if (IsTimer != 0 && !stopped && Env->Direct != 0) { (void)Env->Direct(top); }`r`n    (void)Env->Dec(&r->Calls);`r`n    if (IsTimer != 0 && !stopped) {" },
    @{ Name = "direct-on-untimed"; File = "rdcumsis.c"; Old = "    if (IsTimer != 0 && !stopped) {"; New = "    if (!stopped) {" },
    @{ Name = "fake-direct-ignores-lock"; File = "rdcumsit.c"; Old = "if (lockOwned != 0 || previous"; New = "if (previous" },
    @{ Name = "direct-during-watchdog-answer"; File = "rdcumsis.c"; Old = "if (IsAnswering != 0 || Env->Direct"; New = "if (Env->Direct" },
    @{ Name = "fake-direct-skips-end"; File = "rdcumsit.c"; Old = "        directNext = RdcuMsDkEnd(wakeGate, FCalldown(RDCU_IP_PRE_DIRECT));"; New = "        (void)FCalldown(RDCU_IP_PRE_DIRECT);`r`n        directNext = RDCUMS_DK_IDLE;" },
    @{ Name = "skip-callback-registration"; File = "rdcumsis.c"; Old = "if (io == 0 && registered < IS_DPC_BATCH) {"; New = "if (io == 0 && registered < 0) {" },
    @{ Name = "kick-timed-answer-in-calldown"; File = "rdcumsis.c"; Old = "if (id != 0 && IsDispatching) {"; New = "if (id != 0 && IsDispatching == -1) {" },
    @{ Name = "retain-scanned-raw-wake"; File = "rdcumsdk.h"; Old = "    gate->RawOwed = 0;`r`n}"; New = "    (void)gate;`r`n}" },
    @{ Name = "lose-raw-wake-at-exit"; File = "rdcumsdk.h"; Old = "    int owed = gate->Owed || gate->RawOwed;"; New = "    int owed = gate->Owed;" },
    @{ Name = "kick-inline-done"; File = "rdcumsis.c"; Old = "    kick = !IsDispatching;"; New = "    kick = 1;" },
    @{ Name = "lose-done-after-scan"; File = "rdcumsis.c"; Old = "    kick = !IsDispatching;"; New = "    kick = 0;" },
    @{ Name = "kick-current-send"; File = "rdcumsis.c"; Old = "        int kick = !IsDispatching;"; New = "        int kick = 1;" },
    @{ Name = "lose-owed-calldown"; File = "rdcumsdk.h"; Old = "    return owed ? RDCUMS_DK_RELAY : RDCUMS_DK_IDLE;"; New = "    return RDCUMS_DK_IDLE;" },
    @{ Name = "timer-for-owed-without-budget"; File = "rdcumsdk.h"; Old = "    if (more) {`r`n        return RDCUMS_DK_TIMER;"; New = "    if (more || gate->Owed) {`r`n        return RDCUMS_DK_TIMER;" },
    @{ Name = "inline-never"; File = "rdcumsis.c"; Old = "    if (kick && (Env->Inline == 0 || !Env->Inline())) {"; New = "    if (kick) {" },
    @{ Name = "inline-and-kick"; File = "rdcumsis.c"; Old = "    if (kick && (Env->Inline == 0 || !Env->Inline())) {"; New = "    if (kick && (Env->Inline == 0 || Env->Inline() >= 0)) {" },
    @{ Name = "inline-while-running"; File = "rdcumsdk.h"; Old = "    if (gate->Running || gate->Pending || gate->Paused) {"; New = "    if (gate->Pending || gate->Paused) {" },
    @{ Name = "inline-while-reserved"; File = "rdcumsdk.h"; Old = "    if (gate->Running || gate->Pending || gate->Paused) {"; New = "    if (gate->Running || gate->Paused) {" },
    @{ Name = "inline-in-budget-pause"; File = "rdcumsdk.h"; Old = "    if (gate->Running || gate->Pending || gate->Paused) {"; New = "    if (gate->Running || gate->Pending) {" },
    @{ Name = "inline-turn-not-owner"; File = "rdcumsdk.h"; Old = "    gate->Running = 1;`r`n    return 1;"; New = "    return 1;" },
    @{ Name = "busy-admission-spins"; File = "rdcumsis.c"; Old = "Env->Now() + IS_ASYNC_BUSY_MS"; New = "Env->Now()" },
    @{ Name = "async-resource-not-retried"; File = "rdcumsis.c"; Old = "    if (st == RDCUMS_S_RESOURCE && (proof & RDCUST_NEVER_STARTED) != 0) {"; New = "    if (st == RDCUMS_S_RESOURCE && (proof & RDCUST_NEVER_STARTED) == 0) {" },
    @{ Name = "async-resource-reported-as-media"; File = "rdcumsip.c"; Old = "    case RDCUMS_S_RESOURCE:`r`n        return RDCUMS_IP_S_MEMORY_ERROR;"; New = "    case RDCUMS_S_RESOURCE:`r`n        return RDCUMS_IP_S_MEDIA_ERROR;" },
    @{ Name = "unsent-busy-reported-as-media"; File = "rdcumsis.c"; Old = "        IsDispositionKnown(Done, write)) {"; New = "        !IsDispositionKnown(Done, write)) {" },
    @{ Name = "disk-pieces-back-on-worker"; File = "rdcumsis.c"; Old = "if (IsAsyncDisk && Io->Rec->Kind == RDCUMS_IP_DISK"; New = "if (IsAsyncDisk && Io->Rec->Kind == RDCUMS_IP_CD" },
    @{ Name = "async-retry-blocks"; File = "rdcumsis.c"; Old = "        IsAsyncQueue(b, IS_ASYNC_RETRY, Env->Now() + delay);"; New = "        Env->RetryPause(delay);`r`n        IsAsyncQueue(b, IS_ASYNC_RETRY, Env->Now());" },
    @{ Name = "timed-continuation-no-watchdog-kick"; File = "rdcumsis.c"; Old = "        if (!FromDpc) {`r`n            Env->Kick();`r`n        }"; New = "        if (FromDpc) {`r`n            Env->Kick();`r`n        }" },
    @{ Name = "timed-clean-check-fences"; File = "rdcumsis.c"; Old = "(Done->Status & 0x3FU) != RDCUMS_S_ERROR || Done->ScsiStatus != 0x02"; New = "(Done->Status & 0x3FU) != RDCUMS_S_SUCCESS || Done->ScsiStatus != 0x02" },
    @{ Name = "wake-regrant"; File = "rdcumsis.c"; Old = "            next->WakeGeneration = r->WakeReserved = Io->WakeGeneration;"; New = "            next->WakeGeneration = r->WakeReserved = 0;" },
    @{ Name = "timed-pinned-ack-refill"; File = "rdcumsis.c"; Old = "} else if (b->Room == 0 && (Done->Status & 0x3FU) == RDCUMS_S_ISOLATED) {"; New = "} else if (b->Room == 0 && (Done->Status & 0x3FU) == RDCUMS_S_ISOLATED && Io != 0) {" },
    @{ Name = "watchdog-skips-expiry"; File = "rdcumsis.c"; Old = "        (void)IsWatchScan(0, 1, IS_DPC_BATCH, 0, 0);"; New = "        Env->Kick();" },
    @{ Name = "timed-first-send-ignores-cutoff"; File = "rdcumsis.c"; Old = "        cutoff -= RDCUST_RESERVED_MS + RDCUST_MIN_ACTIVE_MS - 1UL;"; New = "        cutoff -= 0UL;" },
    @{ Name = "timed-replay-credit-unlimited"; File = "rdcumsis.c"; Old = '    if (Io->Replayed) {'; New = '    if (!Io->Replayed && Io->Retries > 3) {' },
    @{ Name = "timed-write-replay-without-proof"; File = "rdcumsis.c"; Old = "(proof & RDCUST_NEVER_STARTED) != 0 ? 3 : 0;"; New = "(proof & RDCUST_PROGRESS) == 0 ? 3 : 0;" },
    @{ Name = "timed-write-no-start-ignored"; File = "rdcumsis.c"; Old = "(proof & RDCUST_NEVER_STARTED) != 0 ? 3 : 0;"; New = "(proof & RDCUST_REPLAY_SAFE) != 0 ? 3 : 0;" },
    @{ Name = "timed-write-abort-not-fenced"; File = "rdcumsis.c"; Old = "if (!Write) {"; New = "if (!Write || Done->Transferred == 0) {" },
    @{ Name = "timed-data-out-is-write"; File = "rdcumsis.c"; Old = "Done->Cdb[0] == 0x8E;"; New = "Done->Cdb[0] == 0x8E || Done->Direction == RDCUMS_DIR_OUT;" },
    @{ Name = "timed-write6-not-fenced"; File = "rdcumsis.c"; Old = "Done->Cdb[0] == 0x0A || /* WRITE (6) */"; New = "/* WRITE (6) excluded */" },
    @{ Name = "timed-pauses-free"; File = "rdcumsis.c"; Old = "            io->RetryCredit -= delay;"; New = "            io->RetryCredit -= 0UL;" },
    @{ Name = "timed-format-synchronous"; File = "rdcumsis.c"; Old = "    if (Io->TimingId != 0 && !IsOpticalAllowed(Io)) {"; New = "    if (Io->TimingId != 0 && !IsOpticalAllowed(Io) && Io->TimingId == 0) {" },
    @{ Name = "timed-optical-synchronous"; File = "rdcumsis.c"; Old = "    if (Io->TimingId != 0 && !IsLongOpticalAllowed(&Io->Plan)) {"; New = "    if (Io->TimingId != 0 && !IsLongOpticalAllowed(&Io->Plan) && Io->TimingId == 0) {" },
    @{ Name = "boot-transport-unaccounted"; File = "rdcumsis.c"; Old = "        r->Transport++;"; New = "        r->Transport += 0;" },
    @{ Name = "boot-acknowledged-unaccounted"; File = "rdcumsis.c"; Old = "    b->BootTracked = r->BootPin;"; New = "    b->BootTracked = r->BootPin && !Acknowledge;" },
    @{ Name = "boot-refused-stays-counted"; File = "rdcumsis.c"; Old = "        IsBootRelease(b->BootTracked ? r : 0, 0);"; New = "        (void)b->BootTracked;" },
    @{ Name = "boot-kept-mistaken-for-idle"; File = "rdcumsis.c"; Old = "Rec->Closed || Rec->Kept || Rec->Unit == NULL"; New = "Rec->Closed || Rec->Unit == NULL" },
    @{ Name = "boot-accounting-on-ordinary-disk"; File = "rdcumsis.c"; Old = "    b->BootTracked = r->BootPin;"; New = "    b->BootTracked = 1;" },
    @{ Name = "outstanding-not-counted"; File = "rdcumsis.c"; Old = "    Env->Inc(&r->Outstanding);"; New = "" },
    @{ Name = "acceptance-stamped-before-push"; File = "rdcumsis.c"; Old = "    Env->Push(Io, stopped, IsTimer != 0);"; New = "    if (IsTimer != 0) {`r`n        Io->AcceptedMs = Env->Now();`r`n    }`r`n    Env->Push(Io, stopped, 0);" },
    @{ Name = "stamp-in-dpc"; File = "rdcumsis.c"; Old = "RDCUMS_CW_TAKE) ? r->Snapshot : Io->Stamp;"; New = "RDCUMS_CW_TAKE) ? r->Snapshot : r->Snapshot;" },
    @{ Name = "publish-any-order"; File = "rdcumsis.c"; Old = "if (seq != 0 && (long)(seq - r->PublishedSeq) > 0) {"; New = "if (seq != 0) {" },
    @{ Name = "peek-tells"; File = "rdcumsis.c"; Old = "    if (Kind != RDCUMS_CW_PEEK) {"; New = "    if (Kind != 99U) {" },
    @{ Name = "size-not-written"; File = "rdcumsis.c"; Old = "        Env->SizeDcb(r->Dcb, r->SizeLow, r->SizeHigh, r->Writeable);"; New = "" },
    @{ Name = "poll-attention-kept"; File = "rdcumsis.c"; Old = "RdcuMsSetPoll(Unit, IS_POLL_MS, RDCUMS_POLL_WORK);"; New = "RdcuMsSetPoll(Unit, IS_POLL_MS, RDCUMS_POLL_ATTENTION | RDCUMS_POLL_WORK);" },
    @{ Name = "stopped-reply-recurses"; File = "rdcumsis.c"; Old = "    Env->Push(Io, stopped, IsTimer != 0);"; New = "    if (stopped) {`r`n        IsAnswer(Io, RDCUMS_IP_S_NO_DEVICE);`r`n    } else {`r`n        Env->Push(Io, 0, IsTimer != 0);`r`n    }" },
    @{ Name = "closed-not-read-in-dpc"; File = "rdcumsis.c"; Old = "    if (IsStopped(r) || r->Unit == 0) {"; New = "    if (r->Unit == 0) {" },
    @{ Name = "unit-not-read-in-dpc"; File = "rdcumsis.c"; Old = "    if (IsStopped(r) || r->Unit == 0) {"; New = "    if (IsStopped(r)) {" },
    @{ Name = "submitting-not-lowered"; File = "rdcumsis.c"; Old = "    if (FromDpc) {`r`n        Env->Lock();`r`n        r->Submitting--;"; New = "    if (FromDpc) {`r`n        Env->Lock();`r`n        r->Submitting += 0;" },
    @{ Name = "inquiry-any-unit"; File = "rdcumsis.c"; Old = "A->Unit == 0 && A->Dcb != 0"; New = "A->Dcb != 0" },
    @{ Name = "config-not-inserted"; File = "rdcumsis.c"; Old = "    if (Env->Insert(A->Dcb, A->Ddb, A->Lgn) != 0) {"; New = "    if (Env == 0) {" },
    @{ Name = "config-other-refused"; File = "rdcumsis.c"; Old = "result = rec != 0 ? IsConfig(A, rec) : RDCUMS_IS_AEP_SUCCESS;"; New = "result = rec != 0 ? IsConfig(A, rec) : RDCUMS_IS_AEP_FAILURE;" },
    @{ Name = "rec-not-checked"; File = "rdcumsis.c"; Old = "rec != 0 && rec != A->Rec;"; New = "rec != 0 && rec != IsRecs;" },
    @{ Name = "notice-refused"; File = "rdcumsis.c"; Old = "    case RDCUMS_IS_AEP_DESTROY_VRP:"; New = "    case 0x7FU:" },
    @{ Name = "left-trace-after-free"; File = "rdcumsis.c"; Old = "IOPs not called back\n"", number, left);"; New = "IOPs not called back\n"", (unsigned long)r->Number, left);" },
    @{ Name = "timeout-claims-other-given"; File = "rdcumsis.c"; Old = "            if ((*pp)->Iop == A->Iop) {`r`n                Io = *pp;"; New = "            if ((*pp)->Iop != 0) {`r`n                Io = *pp;" },
    @{ Name = "drain-timeout-rearms"; File = "rdcumsis.c"; Old = "`r`n                if (!IsStopped(r) && Env->Now() - Io->PieceStarted < IS_PIECE_MS)"; New = "`r`n                if (!r->Closed && Env->Now() - Io->PieceStarted < IS_PIECE_MS)" },
    @{ Name = "poll-no-work"; File = "rdcumsis.c"; Old = "RdcuMsSetPoll(Unit, IS_POLL_MS, RDCUMS_POLL_WORK);"; New = "RdcuMsSetPoll(Unit, IS_POLL_MS, 0);" },
    @{ Name = "poll-cd"; File = "rdcumsis.c"; Old = "if (kind == RDCUMS_IP_DISK && info.Removable != 0) {"; New = "if (info.Removable != 0) {" },
    @{ Name = "bios-ignored"; File = "rdcumsis.c"; Old = "Env->BiosDisk(&r->Info)"; New = "Env->BiosDisk(&r->Info) > 1" },
    @{ Name = "protect-ignored"; File = "rdcumsis.c"; Old = "if (Io->Ior.Func == RDCUMS_IP_WRITE && !r->Writeable) {"; New = "if (Io->Ior.Func == RDCUMS_IP_WRITE && r->Writeable > 1) {" },
    @{ Name = "short-good"; File = "rdcumsis.c"; Old = "    if (Req->Transferred != Io->PieceBytes) {"; New = "    if (Req->Transferred > 0xFFFFFFFEUL) {" },
    @{ Name = "srb-no-attention"; File = "rdcumsis.c"; Old = "        RdcuMsIpChangedSense(Io->Sense);"; New = "" },
    @{ Name = "bounce-not-back"; File = "rdcumsis.c"; Old = "            } else if (Io->SrbScatter) {"; New = "            } else if (Io->SrbScatter) {`r`n                got = 0;" },
    @{ Name = "refused-invalid"; File = "rdcumsis.c"; Old = "        IsAnswer(Io, st == RDCUCL_E_REFUSED ? RDCUMS_IP_S_NO_DEVICE : RDCUMS_IP_S_INVALID_COMMAND);"; New = "        IsAnswer(Io, RDCUMS_IP_S_INVALID_COMMAND);" },
    @{ Name = "no-medium-sent"; File = "rdcumsis.c"; Old = "    if (!r->Served) {"; New = "    if (r->Served > 1) {" },
    @{ Name = "look-no-medium"; File = "rdcumsis.c"; Old = "IsAnswer(Io, !served ? RDCUMS_IP_S_NO_MEDIA :"; New = "IsAnswer(Io, (served && Env == 0) ? RDCUMS_IP_S_NO_MEDIA :" },
    @{ Name = "warn-every-time"; File = "rdcumsis.c"; Old = "if (!r->Served && info.MediumReady && !r->Warned) {"; New = "if (!r->Served && info.MediumReady) {" },
    @{ Name = "unit-kept-at-left"; File = "rdcumsis.c"; Old = "            r->Unit = 0;"; New = "" },
    @{ Name = "srb-function-planned"; File = "rdcumsis.c"; Old = "if (Io->Srb.Function != RDCUMS_FS_FN_EXECUTE_SCSI) {"; New = "if (Io->Srb.Function == 0x7FU) {" },
    @{ Name = "kind-none-served"; File = "rdcumsis.c"; Old = "    if (kind == RDCUMS_IP_NONE) {"; New = "    if (kind == 99U) {" },
    @{ Name = "init-twice"; File = "rdcumsis.c"; Old = "    take = r->State == RDCUMS_IS_ST_NEW;"; New = "    take = r->State != RDCUMS_IS_ST_LIVE;" },
    @{ Name = "ddb-devnode-other"; File = "rdcumsis.c"; Old = "ddb = Env->CreateDdb(A->DevNode);"; New = "ddb = Env->CreateDdb(0UL);" },
    @{ Name = "ddb-not-kept"; File = "rdcumsis.c"; Old = "        r->Ddb = ddb;"; New = "" },
    @{ Name = "ddb-fail-stuck"; File = "rdcumsis.c"; Old = "    } else if (r->State == RDCUMS_IS_ST_BOUND) {"; New = "    } else if (r->State == 99U) {" },
    @{ Name = "inquiry-unbound"; File = "rdcumsis.c"; Old = "r->State == RDCUMS_IS_ST_BOUND && !r->Bios;"; New = "!r->Bios;" },
    @{ Name = "inquiry-ddb-ignored"; File = "rdcumsis.c"; Old = "for (r = IsRecs; r != 0 && r->Ddb != Ddb; r = r->Next) {"; New = "for (r = IsRecs; r != 0 && r->Ddb == 0; r = r->Next) {" },
    @{ Name = "uninit-not-reinitialized"; File = "rdcumsis.c"; Old = "        r->InqDcb = 0;`r`n        r->State = RDCUMS_IS_ST_NEW;"; New = "        r->InqDcb = 0;`r`n        r->State = RDCUMS_IS_ST_ENDED;" },
    @{ Name = "uninit-closed-reinitialized"; File = "rdcumsis.c"; Old = "    if (!r->Closed && r->Unit != 0) {"; New = "    if (r->Unit != 0 || r->State == RDCUMS_IS_ST_ENDED) {" },
    @{ Name = "srb-no-data-waits-for-core"; File = "rdcumsis.c"; Old = "    if (Acknowledge) {`r`n        b->Io = 0;"; New = "    if (Acknowledge && Env == 0) {`r`n        b->Io = 0;" },
    @{ Name = "srb-no-data-refusal-leaks-block"; File = "rdcumsis.c"; Old = "        if (Acknowledge || !taken) {`r`n            IsReturn(b, 0);"; New = "        if (!taken) {`r`n            IsReturn(b, 0);" },
    @{ Name = "cd-restart-refused"; File = "rdcumsis.c"; Old = "Io->Ior.Func == RDCUMS_IP_RESTART_QUEUE && !Io->HasSrb"; New = "Io->Ior.Func == RDCUMS_IP_RESTART_QUEUE && Io->HasSrb" },
    @{ Name = "config-inquiry-taken"; File = "rdcumsis.c"; Old = "r->Dcb = A->Dcb != r->InqDcb ? A->Dcb : 0;"; New = "r->Dcb = A->Dcb;" },
    @{ Name = "inqdcb-unkept"; File = "rdcumsis.c"; Old = "        r->InqDcb = A->Dcb;"; New = "" },
    @{ Name = "inquiry-not-reserved"; File = "rdcumsis.c"; Old = "    take = !r->Closed && r->State == RDCUMS_IS_ST_BOUND;"; New = "    take = 1;" },
    @{ Name = "unconfig-ignored"; File = "rdcumsis.c"; Old = "    return A->Dcb != 0 && r->State == RDCUMS_IS_ST_LIVE &&"; New = "    return A->Dcb != 0 && r->State == 99U &&" },
    @{ Name = "unconfig-any-dcb"; File = "rdcumsis.c"; Old = "A->Dcb == (r->Dcb != 0 ? r->Dcb : r->InqDcb)"; New = "r->State != 0" },
    @{ Name = "unconfig-inquiry-ignored"; File = "rdcumsis.c"; Old = "(r->Dcb != 0 ? r->Dcb : r->InqDcb)"; New = "(r->Dcb != 0 ? r->Dcb : (void *)1)" },
    @{ Name = "free-before-unconfig"; File = "rdcumsis.c"; Old = "            if (r->State == RDCUMS_IS_ST_ENDED) {"; New = "            if (r->State != 99U) {" },
    @{ Name = "free-with-child"; File = "rdcumsis.c"; Old = "r->Unit == 0 && !r->Child && r->Calls == 0"; New = "r->Unit == 0 && r->Calls == 0" },
    @{ Name = "free-with-iop"; File = "rdcumsis.c"; Old = "r->Calls == 0 && r->Outstanding == 0 &&"; New = "r->Calls == 0 &&" },
    @{ Name = "asked-freed"; File = "rdcumsis.c"; Old = "if (r->State == RDCUMS_IS_ST_NEW || r->State == RDCUMS_IS_ST_BOUND) {"; New = "if (r->State != RDCUMS_IS_ST_LIVE) {" },
    @{ Name = "bound-kept"; File = "rdcumsis.c"; Old = "if (r->State == RDCUMS_IS_ST_NEW || r->State == RDCUMS_IS_ST_BOUND) {"; New = "if (r->State == RDCUMS_IS_ST_NEW) {" },
    @{ Name = "kept-asked-skipped"; File = "rdcumsis.c"; Old = "if (r->State == RDCUMS_IS_ST_ASKED || (r->State == RDCUMS_IS_ST_LIVE && r->Dcb == 0)) {"; New = "if (r->State == 99U) {" },
    @{ Name = "unchild-skipped"; File = "rdcumsis.c"; Old = "    Env->Unchild(r);"; New = "" },
    @{ Name = "child-not-asked"; File = "rdcumsis.c"; Old = "if (Env->Child(r, Fe, kind, info.Number) != 0) {"; New = "if (Env == 0) {" },
    @{ Name = "child-flag-unset"; File = "rdcumsis.c"; Old = "    r->Child = 1;"; New = "" },
    @{ Name = "child-gone-ignored"; File = "rdcumsis.c"; Old = "    Rec->Child = 0;"; New = "    (void)Rec;" },
    @{ Name = "child-failed-kept"; File = "rdcumsis.c"; Old = "        r->Child = 0;"; New = "" },
    @{ Name = "ib-length"; File = "rdcumsib.c"; Old = "Length != (unsigned long)sizeof(RDCUMS_IB_VALUE)"; New = "Length == 0xFFFFFFFFUL" },
    @{ Name = "ib-magic"; File = "rdcumsib.c"; Old = "if (v->Magic != RDCUMS_IB_MAGIC ||"; New = "if (v->Magic == 1UL ||" },
    @{ Name = "ib-version"; File = "rdcumsib.c"; Old = "v->Version != RDCUMS_IB_VERSION ||"; New = "v->Version == 99UL ||" },
    @{ Name = "ib-side-magic"; File = "rdcumsib.c"; Old = "if (s->Magic != RDCUMS_IB_MAGIC ||"; New = "if (s->Magic == 1UL ||" },
    @{ Name = "ib-side-size"; File = "rdcumsib.c"; Old = "s->Size != size"; New = "s->Size == size + 100UL" },
    @{ Name = "ib-side-entry"; File = "rdcumsib.c"; Old = "|| s->Aer == 0) {"; New = ") {" },
    @{ Name = "ib-inquiry-failure"; File = "rdcumsib.c"; Old = "        return IB_AEP_NO_MORE_DEVICES;"; New = "        return IB_AEP_FAILURE;" },
    @{ Name = "ib-boot-failure"; File = "rdcumsib.c"; Old = "    case 2U:    /* AEP_BOOT_COMPLETE */"; New = "    case 0x72U:" },
    @{ Name = "ib-hardware-one-zero"; File = "rdcumsib.c"; Old = "        zeros = 2;"; New = "        zeros = 1;" },
    @{ Name = "ib-two-digits"; File = "rdcumsib.c"; Old = "num[0] = (char)('0' + Number / 10U);"; New = "num[0] = (char)('0' + Number % 10U);" },
    @{ Name = "ib-cd-as-disk"; File = "rdcumsib.c"; Old = "id = RDCUMS_IB_ID_CD_NAME;"; New = "id = RDCUMS_IB_ID_DISK_NAME;" },
    @{ Name = "ib-room"; File = "rdcumsib.c"; Old = "        if (*n < Room) {"; New = "        if (*n < Room + 4U) {" },
    @{ Name = "ib-number-limit"; File = "rdcumsib.c"; Old = "if (Number > 99U) {"; New = "if (Number > 200U) {" },
    @{ Name = "ib-host-any-case-off"; File = "rdcumsib.c"; Old = "    return (c >= 'a' && c <= 'z') ? c - ('a' - 'A') : c;"; New = "    return c;" },
    @{ Name = "ib-host-tail-taken"; File = "rdcumsib.c"; Old = "        if (Value[i] != 0) {"; New = "        if (Value[i] == 7) {" },
    @{ Name = "ib-host-short-taken"; File = "rdcumsib.c"; Old = "        if (i >= Length || IbUpper"; New = "        if (i >= Length + 1UL || IbUpper" },
    @{ Name = "ib-host-wdmkit-as-ntkern"; File = "rdcumsib.c"; Old = "        return RDCUMS_IB_HOST_WINWDM;"; New = "        return RDCUMS_IB_HOST_NTKERN;" },
    @{ Name = "ib-path-no-room-check"; File = "rdcumsib.c"; Old = "if (Path == 0 || n == 0 || n >= Room) {"; New = "if (Path == 0 || n == 0) {" },
    @{ Name = "ib-path-high-taken"; File = "rdcumsib.c"; Old = "if (Path[i] == 0 || Path[i] > 0x7FU) {"; New = "if (Path[i] == 0) {" },
    @{ Name = "ib-key-length-ignored"; File = "rdcumsib.c"; Old = "if (nw == 0 || nw != na) {"; New = "if (nw == 0) {" },
    @{ Name = "ib-key-empty-same"; File = "rdcumsib.c"; Old = "if (nw == 0 || nw != na) {"; New = "if (nw != na) {" },
    @{ Name = "ib-key-high-taken"; File = "rdcumsib.c"; Old = "if (Wide[i] > 0x7FU || a > 0x7FU || IbUpper"; New = "if (IbUpper" },
    @{ Name = "ib-arena-low"; File = "rdcumsib.c"; Old = "if (Bytes == 0 || Address < RDCUMS_IB_SYSTEM_ARENA) {"; New = "if (Bytes == 0) {" },
    @{ Name = "ib-arena-wrap"; File = "rdcumsib.c"; Old = "return (0xFFFFFFFFUL - Address) >= (Bytes - 1UL);"; New = "return 1;" },
    @{ Name = "ib-route-other-kept"; File = "rdcumsib.c"; Old = "return Kept == Parent ? RDCUMS_IB_ROUTE_KEPT : RDCUMS_IB_ROUTE_REFUSE;"; New = "return RDCUMS_IB_ROUTE_KEPT;" },
    @{ Name = "ib-route-none-taken"; File = "rdcumsib.c"; Old = "if (Parent != RDCUMS_IB_HOST_NTKERN && Parent != RDCUMS_IB_HOST_WINWDM) {"; New = "if (Parent == 99U) {" },
    @{ Name = "ib-route-value-as-ntkern"; File = "rdcumsib.c"; Old = "RDCUMS_IB_ROUTE_NTKERN : RDCUMS_IB_ROUTE_VALUE;"; New = "RDCUMS_IB_ROUTE_NTKERN : RDCUMS_IB_ROUTE_NTKERN;" },
    @{ Name = "kind-optical"; File = "rdcumsip.c"; Old = "    case 0x07U:"; New = "    case 0x77U:" },
    @{ Name = "size-no-carry"; File = "rdcumsip.c"; Old = "*high = u->LastLbaHigh + (*low == 0 ? 1UL : 0UL);"; New = "*high = u->LastLbaHigh;" },
    @{ Name = "served-any-block"; File = "rdcumsip.c"; Old = "u->BlockSize == RdcuMsIpBlockOf(kind);"; New = "u->BlockSize != 0;" },
    @{ Name = "removable-bit-ignored"; File = "rdcumsip.c"; Old = "if (u->Removable != 0 || kind == RDCUMS_IP_CD) {"; New = "if (kind == RDCUMS_IP_CD) {" },
    @{ Name = "protect-dcb-ignored"; File = "rdcumsip.c"; Old = "if (kind == RDCUMS_IP_DISK && u->WriteProtect == 0) {"; New = "if (kind == RDCUMS_IP_DISK) {" },
    @{ Name = "not-512-missing"; File = "rdcumsip.c"; Old = "        d->DmdFlags |= RDCUMS_IP_DMD_NOT_512;"; New = "" },
    @{ Name = "maxxfer-unit-ignored"; File = "rdcumsip.c"; Old = "if (u->MaxXfer != 0 && u->MaxXfer < max) {"; New = "if (u->MaxXfer == 0xFFFFFFFFUL && u->MaxXfer < max) {" },
    @{ Name = "maxxfer-part-block"; File = "rdcumsip.c"; Old = "    max -= max % block;"; New = "" },
    @{ Name = "char-any-count"; File = "rdcumsip.c"; Old = "return (count % block) == 0 ? count : IP_BAD_BYTES;"; New = "return count;" },
    @{ Name = "pair-any-count"; File = "rdcumsip.c"; Old = "if (b == IP_BAD_BYTES || (maxSg != 0 && e->Address == 0))"; New = "if (b == 0xFFFFFFFEUL || (maxSg != 0 && e->Address == 0))" },
    @{ Name = "direct-pair-overrun"; File = "rdcumsip.c"; Old = "if (take > first) {"; New = "if (take < first) {" },
    @{ Name = "direct-pair-offset-lost"; File = "rdcumsip.c"; Old = "p->Data = (unsigned char *)e->Address + c->EntryDone;"; New = "p->Data = e->Address;" },
    @{ Name = "no-cut"; File = "rdcumsip.c"; Old = "    if (take > maxXfer) {"; New = "    if (take > 0xFFFFFFFEUL) {" },
    @{ Name = "write-answers-after-first-piece"; File = "rdcumsis.c"; Old = "    if (!RdcuMsIpAdvance(&Io->Ior, block, &Io->Cur, Io->PieceBytes)) {"; New = "    if (Io->Ior.Func == RDCUMS_IP_WRITE) { IsAnswer(Io, RDCUMS_IP_S_SUCCESS); return; }`r`n    if (!RdcuMsIpAdvance(&Io->Ior, block, &Io->Cur, Io->PieceBytes)) {" },
    @{ Name = "lba-not-moved"; File = "rdcumsip.c"; Old = "    lbaLow = r->StartLow + offBlocks;"; New = "    lbaLow = r->StartLow;" },
    @{ Name = "ten-across-boundary"; File = "rdcumsip.c"; Old = "if (lbaHigh == 0 && blocks <= 0xFFFFUL && lbaLow + (blocks - 1UL) >= lbaLow) {"; New = "if (lbaHigh == 0 && blocks <= 0xFFFFUL) {" },
    @{ Name = "short-list-ends"; File = "rdcumsip.c"; Old = "            return RDCUMS_IP_SHORT;"; New = "            return RDCUMS_IP_END;" },
    @{ Name = "pair-not-advanced"; File = "rdcumsip.c"; Old = "            c->Entry++;"; New = "" },
    @{ Name = "pooled-read-scatters-dirty-tail"; File = "rdcumsis.c"; Old = "RdcuMemCopy(Req->Data, b + 1, got);"; New = "RdcuMemCopy(Req->Data, b + 1, Req->DataLength);" },
    @{ Name = "scatter-not-packed"; File = "rdcumsip.c"; Old = "        take = IpWalk(r, blockSize, &next, take, 0, 0);"; New = "        take = IpWalk(r, blockSize, &next, blockSize, 0, 0);" },
    @{ Name = "scatter-large-run-capped"; File = "rdcumsip.c"; Old = "            gather = first;"; New = "            gather = 8192UL;" },
    @{ Name = "continue-above-dcb-limit"; File = "rdcumsis.c"; Old = " && Io->Cur.Total <= r->Fields.MaxXfer"; New = "" },
    @{ Name = "continue-cd-at-head"; File = "rdcumsis.c"; Old = "if (!FromDpc && r->Kind == RDCUMS_IP_DISK &&"; New = "if (!FromDpc &&" },
    @{ Name = "scatter-copies-first-run"; File = "rdcumsip.c"; Old = "        if (buffer != 0) {"; New = "        if (buffer != 0 && moved == 0) {" },
    @{ Name = "kept-not-gone"; File = "rdcumsip.c"; Old = "    case RDCUMS_S_KEPT:"; New = "    case 0x3EU:" },
    @{ Name = "not-ready-no-medium"; File = "rdcumsip.c"; Old = "if (s.Key == 0x2U && s.Asc == 0x3AU) {"; New = "if (s.Key == 0x2U) {" },
    @{ Name = "sense-not-valid-read"; File = "rdcumsip.c"; Old = "if ((status & RDCUMS_S_SENSE_VALID) != 0 && sense != 0 &&"; New = "if (sense != 0 &&" },
    @{ Name = "attention-code"; File = "rdcumsip.c"; Old = "    sense[12] = 0x28U;"; New = "    sense[12] = 0x29U;" },
    @{ Name = "bios-not-mapper"; File = "rdcumsip.c"; Old = "if ((deviceFlags & (RDCUMS_IP_DEV_PHYSICAL | RDCUMS_IP_DEV_RMM)) !="; New = "if ((deviceFlags & RDCUMS_IP_DEV_PHYSICAL) == 0 && deviceFlags !=" },
    @{ Name = "bios-no-int13"; File = "rdcumsip.c"; Old = "if (int13 < 0x80U && (deviceFlags & RDCUMS_IP_DEV_RMM_INT13) == 0) {"; New = "if (int13 > 0x1FFU) {" },
    @{ Name = "bios-any-size"; File = "rdcumsip.c"; Old = "    return dHigh < cHigh || (dHigh == cHigh && dLow < cLow);"; New = "    return 1;" },
    @{ Name = "bios-block-zero"; File = "rdcumsip.c"; Old = "        blockSize = 512UL;"; New = "" },
    @{ Name = "bios-one-cylinder"; File = "rdcumsip.c"; Old = "IpMul(2UL * cyl, 0UL, blockSize, &cLow, &cHigh);"; New = "IpMul(cyl, 0UL, blockSize, &cLow, &cHigh);" },
    @{ Name = "bios-no-cap"; File = "rdcumsip.c"; Old = "if (sectorsHigh == 0 && sectorsLow == 1024UL * cyl) {"; New = "if (sectorsHigh == 1UL && sectorsLow == 1024UL * cyl) {" },
    @{ Name = "bios-larger-taken"; File = "rdcumsip.c"; Old = "if (aHigh > bHigh || (aHigh == bHigh && aLow > bLow)) {"; New = "if (aHigh > bHigh) {" },
    @{ Name = "bios-geometry-unchecked"; File = "rdcumsip.c"; Old = "heads <= IP_HEADS && spt >= 1UL"; New = "spt >= 1UL" },
    @{ Name = "mul-cross-dropped"; File = "rdcumsip.c"; Old = "    unsigned long p01 = a0 * m1;"; New = "    unsigned long p01 = 0UL;" },
    @{ Name = "list-no-sectors"; File = "rdcumsip.c"; Old = "} else if (sum * 512UL == len) {"; New = "} else if (len == 0xFFFFFFFFUL) {" },
    @{ Name = "cylinders-zero"; File = "rdcumsip.c"; Old = "            d->Cylinders = 1;"; New = "            d->Cylinders = 0;" },
    @{ Name = "list-limit-ignored"; File = "rdcumsip.c"; Old = "    if (limit > len) {"; New = "    if (limit != len) {" },
    @{ Name = "sync-change-not-said"; File = "rdcumsip.c"; Old = "        d->DeviceFlags |= RDCUMS_IP_DEV_SYNC_MED_CHG;"; New = "" },
    @{ Name = "sync-change-on-cd"; File = "rdcumsip.c"; Old = "    if (kind == RDCUMS_IP_DISK && u->Removable != 0) {"; New = "    if (u->Removable != 0 || kind == RDCUMS_IP_CD) {" },
    @{ Name = "sync-change-on-fixed"; File = "rdcumsip.c"; Old = "    if (kind == RDCUMS_IP_DISK && u->Removable != 0) {"; New = "    if (kind == RDCUMS_IP_DISK) {" },
    @{ Name = "kept-block-freed"; File = "rdcumsis.c"; Old = "        Env->Inc(&IsKeptBlocks);"; New = "        Env->Inc(&IsKeptBlocks); Io->Blk = b;" },
    @{ Name = "kept-read"; File = "rdcumsis.c"; Old = "if ((Done->Status & 0x3FU) == RDCUMS_S_KEPT) {"; New = "if ((Done->Status & 0x3FU) == 0x3EU) {" },
    @{ Name = "copy-past-transferred"; File = "rdcumsis.c"; Old = "got = Req->Transferred < b->Req.DataLength ? Req->Transferred : b->Req.DataLength;"; New = "got = b->Req.DataLength;" },
    @{ Name = "srb-copy-full"; File = "rdcumsis.c"; Old = "Req->DataLength, got, 0);"; New = "Req->DataLength, Req->DataLength, 0);" },
    @{ Name = "write-not-copied"; File = "rdcumsis.c"; Old = "            RdcuMemCopy(b + 1, Io->Req.Data, bytes);"; New = "" },
    @{ Name = "iop-memory-given"; File = "rdcumsis.c"; Old = "b->Req.Data = bytes != 0 ? (void *)(b + 1) : 0;"; New = "b->Req.Data = Io->Req.Data;" },
    @{ Name = "no-block-sent"; File = "rdcumsis.c"; Old = "            IsAnswer(io, RDCUMS_IP_S_MEMORY_ERROR);"; New = "            IsAnswer(io, RDCUMS_IP_S_NO_DEVICE);" },
    @{ Name = "reserve-succeeds-without-refill"; File = "rdcumsis.c"; Old = "            IsRefill(r, 0);`r`n            if (FromDpc) {"; New = "            if (FromDpc) {" },
    @{ Name = "reserve-in-use-untracked"; File = "rdcumsis.c"; Old = "r->Submitting == 0 && r->InUse == 0"; New = "r->Submitting == 0" },
    @{ Name = "kept-reserve-not-replaced"; File = "rdcumsis.c"; Old = "if (Kept && !closed) {"; New = "if (Kept && closed) {" },
    @{ Name = "waiter-never-runs"; File = "rdcumsis.c"; Old = "if (!IsStopped(r) && r->WaitHead != 0 && r->FreeBlocks != 0) {"; New = "if (!IsStopped(r) && r->WaitHead != 0 && r->FreeBlocks == 0) {" },
    @{ Name = "held-timeout-not-rearmed"; File = "rdcumsis.c"; Old = "`r`n                if (!IsStopped(r) && Env->Now() - Io->PieceStarted < IS_PIECE_MS) {"; New = "`r`n                if (IsStopped(r) && Env->Now() - Io->PieceStarted < IS_PIECE_MS) {" },
    # record 0079: the dedicated zero-data CD acknowledgement header
    @{ Name = "ack-busy-not-cleared"; File = "rdcumsis.c"; Old = "        if (!b->ReserveRetired) {`r`n            r->AckBusy = 0;"; New = "        if (!b->ReserveRetired) {`r`n            r->AckBusy = 1;" },
    @{ Name = "ack-joins-data-waiters"; File = "rdcumsis.c"; Old = "    if (Acknowledge) {`r`n        b = r->AckBlock;"; New = "    if (Acknowledge && r->FreeBlocks != 0) {`r`n        b = r->AckBlock;" },
    @{ Name = "ack-absent-fails"; File = "rdcumsis.c"; Old = "            IsAnswer(Io, RDCUMS_IP_S_SUCCESS);`r`n            return;`r`n        }`r`n        r->AckBlock = 0;"; New = "            IsAnswer(Io, RDCUMS_IP_S_MEMORY_ERROR);`r`n            return;`r`n        }`r`n        r->AckBlock = 0;" },
    @{ Name = "ack-absent-not-refilled"; File = "rdcumsis.c"; Old = "            if (!r->AckBusy) {"; New = "            if (r->AckBusy) {" },
    @{ Name = "ack-kept-not-refilled"; File = "rdcumsis.c"; Old = "            if (Kept) {`r`n                IsRefill(r, 1);"; New = "            if (Kept) {`r`n                (void)0;" },
    @{ Name = "ack-abandoned-at-departure"; File = "rdcumsis.c"; Old = "            blocks = r->AckBlock;`r`n"; New = "" },
    @{ Name = "ack-arrival-failure-not-logged"; File = "rdcumsis.c"; Old = "        if (r->AckBlock == 0) {"; New = "        if (r->AckBlock != 0) {" },
    # record 0079: FIFO age, real timer writes and retry decisions
    @{ Name = "fifo-bound-inclusive"; File = "rdcumsis.c"; Old = "                    if (!IsStopped(r) && Env->Now() - Io->PieceStarted < IS_PIECE_MS) {"; New = "                    if (!IsStopped(r) && Env->Now() - Io->PieceStarted <= IS_PIECE_MS) {" },
    @{ Name = "fifo-bound-early"; File = "rdcumsis.c"; Old = "                    if (!IsStopped(r) && Env->Now() - Io->PieceStarted < IS_PIECE_MS) {"; New = "                    if (!IsStopped(r) && Env->Now() - Io->PieceStarted < IS_PIECE_MS - 1UL) {" },
    @{ Name = "fifo-rearm-restarts-age"; File = "rdcumsis.c"; Old = "                    if (!IsStopped(r) && Env->Now() - Io->PieceStarted < IS_PIECE_MS) {"; New = "                    if (!IsStopped(r) && Env->Now() - Io->PieceStarted < IS_PIECE_MS) {`r`n                        Io->PieceStarted = Env->Now();" },
    @{ Name = "timer-rearm-not-written"; File = "rdcumsis.c"; Old = "    Env->Rearm(Io->Iop);`r`n"; New = "" },
    @{ Name = "retry-timer-not-rearmed"; File = "rdcumsis.c"; Old = "    IsRearm(io);`r`n    count ="; New = "    count =" },
    @{ Name = "winwdm-retries"; File = "rdcumsis.c"; Old = "if (IsDiskRetry && Io != 0 && !IsStopped(Io->Rec) &&`r`n        Io->TimingId == 0"; New = "if (Io != 0 && !IsStopped(Io->Rec) &&`r`n        Io->TimingId == 0" },
    @{ Name = "medium-error-retried-again"; File = "rdcumsis.c"; Old = "return Io->MediumRetried ? 0 : 2;"; New = "return 2;" },
    @{ Name = "medium-change-retried"; File = "rdcumsis.c"; Old = "return (sense.Key == 6U && sense.Asc != 0x28U) ||"; New = "return (sense.Key == 6U) ||" },
    @{ Name = "becoming-ready-too-broad"; File = "rdcumsis.c"; Old = "(sense.Key == 2U && sense.Asc == 4U && sense.Ascq == 1U) ||"; New = "(sense.Key == 2U && sense.Asc == 4U) ||" },
    @{ Name = "aborted-command-not-retried"; File = "rdcumsis.c"; Old = "sense.Key == 0x0BU;"; New = "sense.Key == 0xFFU;" },
    @{ Name = "retry-short-disabled"; File = "rdcumsis.c"; Old = "return Done->Transferred < Done->DataLength;"; New = "return Done->Transferred > Done->DataLength;" },
    @{ Name = "retry-limited-to-two"; File = "rdcumsis.c"; Old = "Io->TimingId == 0 && Io->Retries < 3"; New = "Io->TimingId == 0 && Io->Retries < 2" },
    @{ Name = "retried-answer-not-sent"; File = "rdcumsis.c"; Old = "Io->IorStatus = RDCUMS_IP_S_RETRIED;"; New = "Io->IorStatus = RDCUMS_IP_S_SUCCESS;" },
    @{ Name = "retry-not-counted"; File = "rdcumsis.c"; Old = "count = (unsigned long)Env->Inc(&r->Counts.Retries);"; New = "count = 0;" },
    @{ Name = "arrival-not-warned"; File = "rdcumsis.c"; Old = "    if (!r->Served && info.MediumReady) {"; New = "    if (!r->Served && info.MediumReady > 1) {" },
    @{ Name = "stamp-not-given"; File = "rdcumsis.c"; Old = "        q->Flags = RDCUMS_RQ_STAMPED;"; New = "" },
    @{ Name = "stamp-wrong"; File = "rdcumsis.c"; Old = "        q->Stamp = Io->Stamp;"; New = "        q->Stamp = Io->Stamp + 1UL;" },
    @{ Name = "cd-stamped"; File = "rdcumsis.c"; Old = "    if (Io->Rec->Kind != RDCUMS_IP_CD) {"; New = "    if (Io->Rec != 0) {" },
    # record 0034, section 2.13: an IOP's time-out and the IOPs left at a unit's leaving (questions 934 and 935)
    @{ Name = "timeout-unclaimed"; File = "rdcumsis.c"; Old = "        result = IsTimeout(A);"; New = "        result = RDCUMS_IS_AEP_FAILURE;`r`n        (void)IsTimeout;" },
    @{ Name = "timeout-status"; File = "rdcumsis.c"; Old = "    unsigned int status = RDCUMS_IP_S_TIME_OUT;"; New = "    unsigned int status = RDCUMS_IP_S_NO_DEVICE;" },
    @{ Name = "timeout-block-freed"; File = "rdcumsis.c"; Old = "                (void)IsClaim(pp, 0, 0, 0, 1);"; New = "                (void)IsClaim(pp, 0, 0, 0, 0);" },
    @{ Name = "given-not-listed"; File = "rdcumsis.c"; Old = "        Io->GivenNext = r->Given;`r`n        r->Given = Io;"; New = "        Io->GivenNext = 0;" },
    @{ Name = "given-kept-listed"; File = "rdcumsis.c"; Old = "        if (!IsUngive(Io->Rec, Io, 0)) {`r`n            Io = 0;`r`n        }`r`n    } else if (b->Room == 0"; New = "        (void)0;`r`n    } else if (b->Room == 0" },
    @{ Name = "boot-attached-kept-lost"; File = "rdcumsis.c"; Old = "IsBootRelease(record, (Done->Status & 0x3F) == RDCUMS_S_KEPT);"; New = "IsBootRelease(record, 0);" },
    @{ Name = "orphan-not-freed"; File = "rdcumsis.c"; Old = "        IsReturn(b, kept);`r`n        return;"; New = "        (void)kept;`r`n        return;" },
    @{ Name = "refused-answered-twice"; File = "rdcumsis.c"; Old = "    if (st != RDCUCL_OK && taken) {"; New = "    if (st != RDCUCL_OK) {" },
    @{ Name = "left-unanswered"; File = "rdcumsis.c"; Old = "    answered = IsDrain(r, 0);"; New = "    answered = 0;" },
    @{ Name = "left-block-freed"; File = "rdcumsis.c"; Old = "        } else if (r->Given != 0) {`r`n            io = IsClaim(&r->Given, 0, 0, 0, 1);`r`n            given++;"; New = "        } else if (r->Given != 0) {`r`n            RDCUMS_IS_BLK *b = r->Given->Blk;`r`n`r`n            io = IsClaim(&r->Given, 0, 0, 0, 1);`r`n            if (!Ingress && b != 0) {`r`n                Env->Unlock();`r`n                IsReturn(b, 0);`r`n                Env->Lock();`r`n            }`r`n            given++;" },
    @{ Name = "drain-block-not-detached"; File = "rdcumsis.c"; Old = "io = IsClaim(&r->Given, 0, 0, 0, 1);"; New = "io = IsClaim(&r->Given, 0, 0, 0, 0);" },
    @{ Name = "drain-skips-registered"; File = "rdcumsis.c"; Old = "io = IsClaim(pp, &IsIngressTail, prev, 0, 1);"; New = "io = 0;" },
    @{ Name = "watchdog-ignores-drain"; File = "rdcumsis.c"; Old = "int stopped = IsStopped(io->Rec);"; New = "int stopped = io->Rec->Closed;" },
    @{ Name = "completion-times-out-during-drain"; File = "rdcumsis.c"; Old = "if (Io != 0 && !IsStopped(Io->Rec) && Io->TimingId != 0 &&"; New = "if (Io != 0 && Io->TimingId != 0 &&" },
    @{ Name = "drain-overwrites-claimed-timeout"; File = "rdcumsis.c"; Old = "if (IsStopped(r) &&`r`n        (id == 0 || Io->IorStatus != RDCUMS_IP_S_TIME_OUT)) {"; New = "if (IsStopped(r)) {" },
    @{ Name = "drain-skips-ingress"; File = "rdcumsis.c"; Old = "io = Ingress ? IsClaim(0, 0, 0, r, 1) : 0;"; New = "io = 0;" },
    @{ Name = "final-status-only-checks-closed"; File = "rdcumsis.c"; Old = "    if (IsStopped(r) &&`r`n        (id == 0 || Io->IorStatus != RDCUMS_IP_S_TIME_OUT)) {`r`n        IsSetStatus(Io, RDCUMS_IP_S_NO_DEVICE);"; New = "    if (r->Closed &&`r`n        (id == 0 || Io->IorStatus != RDCUMS_IP_S_TIME_OUT)) {`r`n        IsSetStatus(Io, RDCUMS_IP_S_NO_DEVICE);" },
    @{ Name = "gone-transport-retried"; File = "rdcumsis.c"; Old = "    if (st != RDCUMS_S_ERROR) {`r`n        return 0;`r`n    }`r`n    if (!(Done->Status"; New = "    if (st != RDCUMS_S_ERROR && st != RDCUMS_S_NO_DEVICE) {`r`n        return 0;`r`n    }`r`n    if (!(Done->Status" },
    @{ Name = "hold-releases-busy"; File = "rdcumsis.c"; Old = "if (result == 0) {`r`n                pending &= ~bit;"; New = "if (result >= -1) {`r`n                pending &= ~bit;" },
    @{ Name = "hold-time-limit"; File = "rdcumsis.c"; Old = "        Env->RetryPause(1000UL);"; New = "        if (noted) { break; }`r`n        Env->RetryPause(1000UL);" },
    @{ Name = "hold-note-repeats"; File = "rdcumsis.c"; Old = "            noted = 1;"; New = "            noted = 0;" },
    @{ Name = "hold-includes-boot"; File = "rdcumsis.c"; Old = "&& !RdcuMsWdBootKeep(rec)"; New = "&& (A->Func == RDCUMS_IS_AEP_PEND_UNCONFIG_DCB || !RdcuMsWdBootKeep(rec))" }
)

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
    $exe = Join-Path $Dir "rdcumsit.exe"
    $log = Join-Path $Dir "rdcumsit.build.log"
    if (Test-Path -LiteralPath $exe) { Remove-Item -LiteralPath $exe -Force }
    $testSource = $Test
    if ($From -ne "") {
        $alteredTest = Join-Path $From "rdcumsit.c"
        if (Test-Path -LiteralPath $alteredTest) { $testSource = $alteredTest }
    }
    $srcs = @($testSource)
    foreach ($u in $Units.Keys) {
        if ($From -ne "" -and (Test-Path -LiteralPath (Join-Path $From $u))) { $srcs += (Join-Path $From $u) } else { $srcs += (Join-Path $Units[$u] $u) }
    }
    $incs = @($Storage, $Common, $Inc)
    if ($From -ne "") { $incs = @($From) + $incs }
    if ($testSource -ne $Test) { $incs += Split-Path -Parent $Test }
    if ($Tool -eq "ow") {
        $Opt += "-dRDCU_IV_PUBLISH_MODE=$PublishMode"
        $code = Invoke-Quiet { Invoke-HostTestWcl $exe -zq -w3 -we -bt=nt @Opt @($incs | ForEach-Object { "-i=$_" }) "-fe=$exe" "-fo=$Dir\" @srcs *> $log; $LASTEXITCODE }
    } else {
        $Opt += "/DRDCU_IV_PUBLISH_MODE=$PublishMode"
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
    param([string]$Exe)
    $text = @(Invoke-Quiet { Invoke-SuiteTestImage $Exe 2>&1 | ForEach-Object { "$_" } })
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
    return ($r.Code -eq 0 -and $last -match "^rdcumsit: \d+ checks, 0 failures$")
}

function Test-CriticalAer {
    param([string]$Source)
    # This bridge is built with the x86 driver, outside the host C test.
    # Require the note and success return before any of the ordinary AER work.
    $pattern = 'static void __cdecl IvAerBody\(IV_AEP \*A\)\s*\{\s*RDCUMS_IS_AEP e;\s*unsigned int r;\s*(?:/\*[^*]*\*/\s*)?'
    $pattern += 'if \(A->Func == RDCUMS_IS_AEP_SYSTEM_CRIT_SHUTDOWN\) \{\s*'
    $pattern += '#if defined\(RDCU_IOTR\) && \(defined\(RDCU_IOS_PERF\) \|\| defined\(RDCUCL_LOG_E9\)\)\s*'
    $pattern += 'RdcuIoTrStopNote\(\);\s*#endif\s*A->Result = RDCUMS_IS_AEP_SUCCESS;\s*return;\s*\}'
    if ($Source -cnotmatch $pattern) {
        Write-Host "FAIL: critical-shutdown AEP must only note the stop and return success before ordinary AER work"
        return $false
    }
    Write-Host "critical-shutdown AEP: lock-free note and immediate success"
    return $true
}

function Test-DirectIrql {
    param([string]$Source)
    $turn = [regex]::Match($Source, '(?s)\r\nstatic int IvTryTurn\(int Raise, int Completion, ULONG Top\)\r\n\{(.*?)\r\n\}')
    $code = [regex]::Replace($turn.Groups[1].Value, '(?s)/\*.*?\*/', '')
    $gate = 'flags = IvDisableInterrupts\(\);\s*if \(\(flags & 0x200\) == 0 \|\| IvLockOwned != 0 \|\| !RdcuMsDkInline\(&IvDpcGate\)\) \{\s*IvRestoreInterrupts\(flags\);\s*return 0;\s*\}'
    $raise = 'previous = DISPATCH_LEVEL;\s*if \(current < DISPATCH_LEVEL\) \{\s*KeRaiseIrql\(DISPATCH_LEVEL, &previous\);\s*\}\s*IvRestoreInterrupts\(flags\);'
    return ([regex]::Matches($code, 'KeRaiseIrql\(').Count -eq 1 -and $code -cmatch ($gate + '\s*' + $raise) -and
            $Source -cmatch 'static volatile LONG IvLockOwned;' -and
            $Source -cmatch 'static void IvLockFn\(void\)\s*\{\s*\(void\)InterlockedIncrement\(\(PLONG\)&IvLockOwned\);\s*KeAcquireSpinLock\(&IvLock, &IvIrql\);\s*\}' -and
            $Source -cmatch 'static void IvUnlockFn\(void\)\s*\{\s*KeReleaseSpinLock\(&IvLock, IvIrql\);\s*\(void\)InterlockedDecrement\(\(PLONG\)&IvLockOwned\);\s*\}')
}

$ivSource = [System.IO.File]::ReadAllText((Join-Path $Storage "rdcumsiv.c"))
$bad = $false
if ($Compiler -contains "msvc6") {
    $bad = -not (Test-CriticalAer $ivSource)
    if (Test-DirectIrql $ivSource) {
        Write-Host "IOS Direct: IF and lock guards before the gate, IRQL raised before restoring flags"
        if (-not $NoMutants) {
            $raise = "    previous = DISPATCH_LEVEL;`r`n    if (current < DISPATCH_LEVEL) {`r`n        KeRaiseIrql(DISPATCH_LEVEL, &previous);`r`n    }`r`n"
            $mask = "    flags = IvDisableInterrupts();`r`n    if ((flags & 0x200) == 0 || IvLockOwned != 0 || !RdcuMsDkInline(&IvDpcGate)) {"
            $restore = "    IvRestoreInterrupts(flags);"
            $mutations = @(
                @{ Name = "direct-raises-before-gate"; Text = $ivSource.Replace($raise, "").Replace($mask, $raise + $mask) },
                @{ Name = "direct-raises-after-restore"; Text = $ivSource.Replace($raise + $restore, $restore + "`r`n" + $raise) },
                @{ Name = "direct-ignores-lock"; Text = $ivSource.Replace(" || IvLockOwned != 0", "") },
                @{ Name = "direct-ignores-if"; Text = $ivSource.Replace("(flags & 0x200) == 0 || ", "") },
                @{ Name = "direct-lock-acquire-uncounted"; Text = $ivSource.Replace("    (void)InterlockedIncrement((PLONG)&IvLockOwned);`r`n", "") },
                @{ Name = "direct-lock-release-uncounted"; Text = $ivSource.Replace("    (void)InterlockedDecrement((PLONG)&IvLockOwned);`r`n", "") }
            )
            foreach ($mutation in $mutations) {
                if ($mutation.Text -ceq $ivSource -or (Test-DirectIrql $mutation.Text)) {
                    Write-Host "altered copy $($mutation.Name): NOT CAUGHT by the source check"
                    $bad = $true
                } else {
                    Write-Host "altered copy $($mutation.Name): caught by the source check"
                }
            }
        }
    } else {
        Write-Host "IOS Direct: GATE AND IRQL CHECK FAILED"
        $bad = $true
    }
}
$oldEnv = @{}
foreach ($k in @("PATH", "INCLUDE", "LIB", "LIBPATH", "CL", "_CL_", "LINK", "_LINK_", "WCL386", "WCC386", "WLINK")) { $oldEnv[$k] = [Environment]::GetEnvironmentVariable($k) }
try {
    foreach ($k in @("LIBPATH", "CL", "_CL_", "LINK", "_LINK_", "WCL386", "WCC386", "WLINK")) { [Environment]::SetEnvironmentVariable($k, $null) }
    if ($Compiler -contains "msvc6") {
        $env:PATH = "$m\VC98\BIN;$m\Common\MSDev98\Bin;$($oldEnv['PATH'])"
        $env:INCLUDE = "$m\VC98\INCLUDE"
        $env:LIB = "$m\VC98\LIB"
        $legs = @(@{ Name = "msvc6-c"; Opt = @("/MD", "/Za", "/Od") }, @{ Name = "msvc6-o2"; Opt = @("/MD", "/Za", "/O2", "/DRDCUMS_WD_BOOT") })
        $legs += @{ Name = "msvc6-boot-c"; Opt = @("/MD", "/Za", "/Od", "/DRDCUMS_WD_BOOT") }
        foreach ($l in $legs) { if (-not (Run-Leg $l.Name "cl" $l.Opt)) { $bad = $true } }
        $directOk = & {
            Set-Alias -Name Invoke-HostTestImage -Value Invoke-SuiteTestImage -Scope Local
            Test-IvDirectModes $ivSource $Out
        }
        if (-not $directOk) { $bad = $true }

        if (-not (Run-Leg "msvc6-perf" "cl" @("/MD", "/Za", "/Od", "/DRDCU_IOS_INSTRUMENT", "/DRDCU_IOS_PERF", "/DRDCU_IOT_PREAMBLE_TEST"))) { $bad = $true }

        if (-not $NoMutants -and -not $bad) {
            # Each copy's verdict: "caught", else what went wrong (altpar.ps1).
            $verdicts = Invoke-AlteredCopies -Items $Mutants -Jobs $AltJobs -WorkDir (Join-Path $Out "altpar") -Body {
                param($mu)
                $source = switch ($mu.File) {
                    "rdcumsit.c" { $Test }
                    "rdcumsdk.h" { Join-Path $Storage $mu.File }
                    default { Join-Path $Units[$mu.File] $mu.File }
                }
                $text = [System.IO.File]::ReadAllText($source)
                $at = $text.IndexOf($mu.Old, [System.StringComparison]::Ordinal)
                if ($at -lt 0) { Write-Host "altered copy $($mu.Name): its fragment is not in $($mu.File)"; return "not applied" }
                if ($text.IndexOf($mu.Old, $at + 1, [System.StringComparison]::Ordinal) -ge 0) { Write-Host "altered copy $($mu.Name): its fragment is in $($mu.File) more than once"; return "not applied" }
                $dir = Join-Path $Out ("mutant-" + $mu.Name)
                New-Item -ItemType Directory -Force -Path $dir | Out-Null
                [System.IO.File]::WriteAllText((Join-Path $dir $mu.File), $text.Substring(0, $at) + $mu.New + $text.Substring($at + $mu.Old.Length), (New-Object System.Text.ASCIIEncoding))
                $opts = @("/MD", "/Za", "/Od")
                if ($mu.ContainsKey("Perf")) { $opts += @("/DRDCU_IOS_INSTRUMENT", "/DRDCU_IOS_PERF", "/DRDCU_IOT_PREAMBLE_TEST") }
                else { $opts += "/DRDCUMS_WD_BOOT" }
                $exe = Build-One $dir "cl" $opts $dir
                if ($exe -eq "") { Write-Host "altered copy $($mu.Name): BUILD FAILED"; return "build failed" }
                $r = Run-One $exe
                # Caught by a failed check, or by a fault (an exit code below 0).
                $said = @($r.Text | Where-Object { $_ -match "^FAIL: " })
                if ($r.Code -ge 0 -and ($r.Code -eq 0 -or $said.Count -eq 0)) { Write-Host "altered copy $($mu.Name): NOT CAUGHT"; return "not caught" }
                return "caught"
            }
            $caught = @($verdicts | Where-Object { $_ -eq "caught" }).Count
            if ($caught -ne $Mutants.Count) { $bad = $true }
            Write-Host "altered copies: $caught of $($Mutants.Count) caught"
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
            if (-not (Run-Leg "ow" "ow" @("-ox", "-dRDCUMS_WD_BOOT"))) { $bad = $true }
            if (-not (Run-Leg "ow-perf" "ow" @("-ox", "-dRDCU_IOS_INSTRUMENT", "-dRDCU_IOS_PERF", "-dRDCU_IOT_PREAMBLE_TEST"))) { $bad = $true }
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
