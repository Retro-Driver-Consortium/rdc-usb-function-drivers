# test-msfe.ps1 - the host test of the storage front ends' SRB part (design
# record 0029, section 4): src\basic\storage\rdcumsfs.c, an SRB put into a
# storage request and the answer put back, by tests\host\rdcumsft.c. Built
# with MSVC 6.0 (x86: /W4 /WX, twice as C with /Za and once as C++), with
# Open Watcom 2's wcl386 and, where RDCU_WDK71 or tools\WinDDK71 holds the WDK 7.1, with its
# amd64 compiler; run on the build host; then the altered copies, each of
# which must fail.
#
#   powershell -NoProfile -ExecutionPolicy Bypass -File scripts\test-msfe.ps1
#       [-Compiler <leg>] [-NoMutants] [-AlterJobs <n>] [-Rebuild] [-Out <dir>]
#
# Every test is built at every run. Exit 0 when each test built with no
# warning and passed and every altered copy was caught; 1 otherwise. Without
# WATCOM or the WDK 7.1 (RDCU_WDK71, else tools\WinDDK71) that leg is not run and the run says so.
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
if ($Out -eq "") { $Out = Join-Path $Root "out\msfe-test" }
$Out = Resolve-HostTestOut $Out
$Storage = Join-Path $Root "src\basic\storage"
$Test = Join-Path $Root "tests\host\rdcumsft.c"
$Unit = Join-Path $Storage "rdcumsfs.c"

$m = $env:RDCU_MSVC6
if ($Compiler -contains "msvc6" -and -not $m) { Write-Host "test-msfe.ps1: RDCU_MSVC6 not set"; exit 1 }
if ($Compiler -contains "msvc6" -and -not (Test-Path -LiteralPath "$m\VC98\BIN\CL.EXE")) { Write-Host "test-msfe.ps1: no MSVC 6.0 at $m"; exit 1 }

# Each altered copy: a name, the fragment and its replacement.
$Mutants = @(
    @{ Name = "any-function"; Old = "if (Srb->Function != RDCUMS_FS_FN_EXECUTE_SCSI) {"; New = "if (Srb->Function == 0xEEU) {" },
    @{ Name = "cdb-17"; Old = "Srb->CdbLength > sizeof(Out->Cdb)"; New = "Srb->CdbLength > sizeof(Out->Cdb) + 1U" },
    @{ Name = "cdb-null"; Old = "Srb->Cdb == 0 || "; New = "" },
    @{ Name = "room-min"; Old = "SenseRoom < RDCUMS_FS_SENSE_MIN ||"; New = "SenseRoom < 1U ||" },
    @{ Name = "room-max"; Old = " || SenseRoom > RDCUMS_FS_SENSE_MAX"; New = "" },
    @{ Name = "no-address"; Old = "if (!Srb->HasData) {"; New = "if (Srb->HasData == 2) {" },
    @{ Name = "unspecified-in"; Old = "dir = (DirOf != 0) ? DirOf(Srb->Cdb, Srb->CdbLength) : RDCUMS_FS_DIR_UNKNOWN;"; New = "dir = (DirOf != 0) ? RDCUMS_FS_DIR_IN : RDCUMS_FS_DIR_IN;" },
    @{ Name = "kind-none-sent"; Old = "if (dir != RDCUMS_FS_DIR_IN && dir != RDCUMS_FS_DIR_OUT) {"; New = "if (dir == RDCUMS_FS_DIR_UNKNOWN) {" },
    @{ Name = "in-bit-first"; Old = "(flags & (RDCUMS_FS_FL_DATA_IN | RDCUMS_FS_FL_DATA_OUT)) == RDCUMS_FS_FL_DATA_IN)"; New = "(flags & RDCUMS_FS_FL_DATA_IN) != 0)" },
    @{ Name = "cdb-tail"; Old = "for (i = 0; i < Srb->CdbLength; i++) {"; New = "for (i = 0; i < 16U; i++) {" },
    @{ Name = "bypass-ignored"; Old = "if ((flags & RDCUMS_FS_FL_BYPASS_LOCKED) != 0) {"; New = "if ((flags & 0x10UL) != 0) {" },
    @{ Name = "bypass-always"; Old = "        Out->PastHold = 1;"; New = "        Out->PastHold = 1;
    }
    {
        Out->PastHold = 1;" },
    @{ Name = "queue-action-always"; Old = "if ((flags & RDCUMS_FS_FL_QUEUE_ACTION) != 0) {"; New = "if (flags != 0xFFFFFFFFUL) {" },
    @{ Name = "timeout-wraps"; Old = "} else if (Srb->TimeOutValue > FS_TIMEOUT_MAX_S) {"; New = "} else if (Srb->TimeOutValue > FS_TIMEOUT_MAX_S * 1000UL) {" },
    @{ Name = "timeout-seconds"; Old = "Out->TimeoutMs = Srb->TimeOutValue * 1000UL;"; New = "Out->TimeoutMs = Srb->TimeOutValue;" },
    @{ Name = "clear-lost"; Old = "    Out->SenseRoom = 0;"; New = "" },
    @{ Name = "kept-without-number"; Old = "KeptStatus != 0 && "; New = "" },
    @{ Name = "kept-with-bits"; Old = "number == FS_NUMBER(KeptStatus)"; New = "Status == KeptStatus" },
    @{ Name = "pending-passed"; Old = "if (number == 0) {"; New = "if (number == 0xEEU) {" },
    @{ Name = "frozen-passed"; Old = "((s) & 0x3FU)"; New = "((s) & 0x7FU)" },
    @{ Name = "short-overrun"; Old = "Out->SrbStatus = (unsigned char)number;"; New = "Out->SrbStatus = (unsigned char)((number == 1U && Transferred < Plan->DataLength) ? 0x12U : number);" },
    @{ Name = "scsi-lost"; Old = "Out->ScsiStatus = (unsigned char)ScsiStatus;"; New = "Out->ScsiStatus = (unsigned char)(ScsiStatus & 0U);" },
    @{ Name = "moved-unbounded"; Old = "if (Transferred > Plan->DataLength) {"; New = "if (Transferred > Plan->DataLength + 0x100000UL) {" },
    @{ Name = "sense-bit-ignored"; Old = "(Status & RDCUMS_FS_ST_AUTOSENSE_VALID) != 0 && "; New = "" },
    @{ Name = "no-buffer-copied"; Old = " && Srb->HasSense &&"; New = " &&" },
    @{ Name = "autosense-disable-ignored"; Old = "(Srb->SrbFlags & RDCUMS_FS_FL_NO_AUTOSENSE) == 0"; New = "(Srb->SrbFlags & 0x100UL) == 0" },
    @{ Name = "srb-buffer-unbounded"; Old = "if (n > Srb->SenseInfoBufferLength) {"; New = "if (n > 255U) {" },
    @{ Name = "room-unbounded"; Old = "if (n > Plan->SenseRoom) {"; New = "if (n > 255U) {" },
    @{ Name = "autosense-bit-lost"; Old = "Out->SrbStatus = (unsigned char)(Out->SrbStatus | RDCUMS_FS_ST_AUTOSENSE_VALID);"; New = "Out->SrbStatus = Out->SrbStatus;" },
    @{ Name = "sense-length-kept"; Old = "Out->SenseInfoBufferLength = (unsigned char)n;"; New = "Out->SenseInfoBufferLength = Srb->SenseInfoBufferLength;" }
)

function Invoke-Quiet {
    # Runs a script block with errors of native programs not stopping the run.
    param([scriptblock]$Block)
    $old = $ErrorActionPreference
    $ErrorActionPreference = "Continue"
    try { & $Block } finally { $ErrorActionPreference = $old }
}

function Build-One {
    # The test with the unit, or a copy of it in its place; the image or "".
    param([string]$Dir, [string]$Tool, [string[]]$Opt, [string]$With = "")
    New-Item -ItemType Directory -Force -Path $Dir | Out-Null
    $exe = Join-Path $Dir "rdcumsft.exe"
    $log = Join-Path $Dir "rdcumsft.build.log"
    if (Test-Path -LiteralPath $exe) { Remove-Item -LiteralPath $exe -Force }
    $srcs = @($Test)
    if ($With -ne "") { $srcs += $With } else { $srcs += $Unit }
    if ($Tool -eq "ow") {
        $code = Invoke-Quiet { Invoke-HostTestWcl $exe -zq -w3 -we -bt=nt @Opt "-i=$Storage" "-fe=$exe" "-fo=$Dir\" @srcs *> $log; $LASTEXITCODE }
    } else {
        $code = Invoke-Quiet { Invoke-HostTestCl $exe /nologo /W4 /WX @Opt "/I$Storage" "/Fe$exe" "/Fo$Dir\" @srcs *> $log; if ($LASTEXITCODE -ne 0 -and (Test-CompilerFault $log)) { Write-Host ("{0}: compiler fault ({1}), built once more" -f $log, (Get-CompilerFault $log)); Invoke-HostTestCl $exe /nologo /W4 /WX @Opt "/I$Storage" "/Fe$exe" "/Fo$Dir\" @srcs *> $log }; $LASTEXITCODE }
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
    return @{ Code = $LASTEXITCODE; Text = $text; TimedOut = $HostSuiteTimedOut }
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
    return ($r.Code -eq 0 -and $last -match ", 0 failures$")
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
        $legs = @(@{ Name = "msvc6-c"; Opt = @("/MD", "/Za", "/Od") }, @{ Name = "msvc6-o2"; Opt = @("/MD", "/Za", "/O2") }, @{ Name = "msvc6-cpp"; Opt = @("/MD", "/TP", "/O2") })
        foreach ($l in $legs) { if (-not (Run-Leg $l.Name "cl" $l.Opt)) { $bad = $true } }

        if (-not $NoMutants -and -not $bad) {
            $text = [System.IO.File]::ReadAllText($Unit)
            # Each copy's verdict: "caught", else what went wrong (altpar.ps1).
            $verdicts = Invoke-AlteredCopies -Items $Mutants -Jobs $AltJobs -WorkDir (Join-Path $Out "altpar") -Body {
                param($mu)
                $at = $text.IndexOf($mu.Old, [System.StringComparison]::Ordinal)
                if ($at -lt 0) { Write-Host "altered copy $($mu.Name): its fragment is not in rdcumsfs.c"; return "not applied" }
                if ($text.IndexOf($mu.Old, $at + 1, [System.StringComparison]::Ordinal) -ge 0) { Write-Host "altered copy $($mu.Name): its fragment is in rdcumsfs.c more than once"; return "not applied" }
                $dir = Join-Path $Out ("mutant-" + $mu.Name)
                New-Item -ItemType Directory -Force -Path $dir | Out-Null
                $copy = Join-Path $dir "rdcumsfs.c"
                [System.IO.File]::WriteAllText($copy, $text.Substring(0, $at) + $mu.New + $text.Substring($at + $mu.Old.Length), (New-Object System.Text.ASCIIEncoding))
                $exe = Build-One $dir "cl" @("/MD", "/Za", "/Od") $copy
                if ($exe -eq "") { Write-Host "altered copy $($mu.Name): BUILD FAILED"; return "build failed" }
                $r = Run-One $exe 120
                if ($r.TimedOut) {
                    Write-Host "altered copy $($mu.Name): TIMED OUT, NOT CAUGHT"
                    return "not caught"
                }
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
            if (-not (Run-Leg "ow" "ow" @("-ox"))) { $bad = $true }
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

# The front end's two-host UAS path (record 0057) lives in the WDM
# front-end suite (compatible ids, sleep, shutdown and ordered stop);
# keep this entry point covering both storage parts.
$wdParams = @{
    Compiler = $Compiler
    Out = (Join-Path $Out "wdm")
    AlterJobs = $AlterJobs
    TimeoutSec = $TimeoutSec
    MutantTimeoutSec = $MutantTimeoutSec
    NoMutants = [bool]$NoMutants
}
Invoke-HostNestedSuite (Join-Path $PSScriptRoot "test-mswd.ps1") $wdParams
if ($LASTEXITCODE -ne 0) { $bad = $true }

if ($bad) { exit 1 }
exit 0
