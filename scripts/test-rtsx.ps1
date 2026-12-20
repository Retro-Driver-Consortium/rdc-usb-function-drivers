# test-rtsx.ps1 - the host test of the Realtek USB card readers (design
# record 0022, sections 7 and 14; roadmap task 13.1): the class table of
# src\manufacturer\storage\rtsxusb (rdcurtsx.c and the SD card rdcusdcd.c),
# its card a target unit of the storage unit core (src\basic\storage\
# rdcumsco.c, with the watch rdcumscw.c), on the fake reader and small
# contract of tests\host\rdcurtfk.c, by tests\host\rdcurtst.c; linked with
# src\common's rdcuscbk.c, rdcuscmd.c, rdcuclut.c and rdcuclsx.c. Built with
# MSVC 6.0 (x86: twice as C with /Za), with Open Watcom 2's wcl386 and, where
# RDCU_WDK71 (else tools\WinDDK71) names the WDK 7.1, with its amd64
# compiler, each at the warning level the driver images are built at (/W3
# /WX, wcl386 -w3 -we): the arriving files' narrowing of an int to a UCHAR,
# which /W4 reports, is left as it arrived; C alone, as a core is (AGENTS.md,
# Coding style); run on the build host; then the altered copies, each of
# which must fail.
#
#   powershell -NoProfile -ExecutionPolicy Bypass -File scripts\test-rtsx.ps1
#       [-NoMutants] [-AlterJobs <n>] [-Rebuild] [-Out <dir>]
#
# The base types are in src/include/rdcutypes.h. Every test is built at every run.
# Exit 0 when each test built with no warning and passed and every altered
# copy was caught; 1 otherwise. Without WATCOM or RDCU_WDK71 that leg is not
# run and the run says so.
#
# Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.

[CmdletBinding()]
param(
    [switch]$Rebuild, # This suite always rebuilds.
    [switch]$NoMutants,
    [string]$Out = "",
    [int]$AlterJobs = 0,
    [ValidateRange(1, 2000000)][int]$TimeoutSec = 300,
    [ValidateRange(0, 2000000)][int]$MutantTimeoutSec = 0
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
# RDCU_WDK71 wins when set; else tools\WinDDK71.
if (-not $env:RDCU_WDK71) { $kitDir = Join-Path $Root "tools\WinDDK71"; if (Test-Path -LiteralPath (Join-Path $kitDir "bin\x86\amd64\cl.exe")) { $env:RDCU_WDK71 = $kitDir } }
if ($Out -eq "") { $Out = Join-Path $Root "out\rtsx-test" }
$Out = Resolve-HostTestOut $Out
$Common = Join-Path $Root "src\common"
$Storage = Join-Path $Root "src\basic\storage"
$Rtsx = Join-Path $Root "src\manufacturer\storage\rtsxusb"
$Tests = Join-Path $Root "tests\host"
$Incs = @((Join-Path $Root "src\include"), $Common, $Storage, $Rtsx, $Tests)
$Fixed = @((Join-Path $Tests "rdcurtst.c"), (Join-Path $Tests "rdcurtfk.c"))
$Units = [ordered]@{
    "rdcurtsx.c" = (Join-Path $Rtsx "rdcurtsx.c")
    "rdcusdcd.c" = (Join-Path $Rtsx "rdcusdcd.c")
    "rdcumsco.c" = (Join-Path $Storage "rdcumsco.c")
    "rdcumscw.c" = (Join-Path $Storage "rdcumscw.c")
    "rdcuscbk.c" = (Join-Path $Common "rdcuscbk.c")
    "rdcuscmd.c" = (Join-Path $Common "rdcuscmd.c")
    "rdcuclut.c" = (Join-Path $Common "rdcuclut.c")
    "rdcuclsx.c" = (Join-Path $Common "rdcuclsx.c")
}

$m = $env:RDCU_MSVC6
if (-not $m) { Write-Host "test-rtsx.ps1: RDCU_MSVC6 not set"; exit 1 }
if (-not (Test-Path -LiteralPath "$m\VC98\BIN\CL.EXE")) { Write-Host "test-rtsx.ps1: no MSVC 6.0 at $m"; exit 1 }

# Each altered copy: the file, a name, the fragment and its replacement.
$Mutants = @(
    @{ File = "rdcusdcd.c"; Name = "old-length"; Old = "        switch (RdcuScbkCheck(&k,"; New = "        if (cnt != 0 && !(Len < cnt * 512)) k.Count = 1;`r`n        switch (RdcuScbkCheck(&k," },
    @{ File = "rdcusdcd.c"; Name = "no-check"; Old = "        case RDCU_SCBK_REFUSED:`r`n            RdcuMsTargetSense(Sense, sk[0], sk[1], sk[2]);`r`n            return RDCUMS_TG_FAILED;`r`n"; New = "" },
    @{ File = "rdcusdcd.c"; Name = "reset-end-success-only"; Old = "if (Result != SD_OK) c->Ready = FALSE;"; New = "if (Result != SD_OK) { c->Ready = FALSE; return; }" },
    @{ File = "rdcusdcd.c"; Name = "byte-address"; Old = "ULONG addr = c->HighCap ? lba : lba * 512;"; New = "ULONG addr = lba;" },
    @{ File = "rdcusdcd.c"; Name = "no-poll-change"; Old = "        RdcuMsTargetChanged(c->Target);`r`n    }`r`n    return c->Present;"; New = "    }`r`n    return c->Present;" },
    @{ File = "rdcusdcd.c"; Name = "no-target-work"; Old = "RdcuMsTargetWork(c->Target, NotBefore) != RDCUCL_WORK_PASS_DONE"; New = "RDCUCL_WORK_IDLE != RDCUCL_WORK_PASS_DONE" },
    @{ File = "rdcusdcd.c"; Name = "work-at-once"; Old = "        next = RdcuClClockMs() + 500;"; New = "        next = next + 0;" },
    @{ File = "rdcusdcd.c"; Name = "pulled-not-gone"; Old = "            c->Present = FALSE;`r`n            c->Ready = FALSE;`r`n            RdcuMsTargetSense(Sense, SENSE_NOT_READY, 0x3A, 0);"; New = "            RdcuMsTargetSense(Sense, SENSE_MEDIUM_ERROR, 0x11, 0);" },
    @{ File = "rdcurtsx.c"; Name = "no-presence-read"; Old = "if (!(cs & SD_CD)) return SD_ENOMEDIUM;"; New = "if (!(cs & SD_CD) && cs == 0xFFFF) return SD_ENOMEDIUM;" },
    @{ File = "rdcurtsx.c"; Name = "gone-as-io"; Old = "(r == RDCUCL_E_GONE || r == RDCUCL_E_KEPT || u->Sync.Detached || u->Sync.Kept) ? SD_ENODEV"; New = "(r == RDCUCL_E_KEPT || u->Sync.Kept) ? SD_ENODEV" },
    @{ File = "rdcurtsx.c"; Name = "any-product"; Old = "(pid != 0x0129 && pid != 0x0139 && pid != 0x0140)"; New = "(pid == 0x0001)" },
    @{ File = "rdcurtsx.c"; Name = "no-serial"; Old = "    return buf[2];"; New = "    return 0;" },
    @{ File = "rdcurtsx.c"; Name = "name-5139"; Old = "pid == 0x0139 ? 39 : 79"; New = "pid == 0x0139 ? 79 : 79" },
    @{ File = "rdcurtsx.c"; Name = "short-response"; Old = "u->Rsp, (len + 3) & ~3UL, RDCUCL_XF_SHORT_OK,"; New = "u->Rsp, (len + 3) & ~3UL, 0,"; },
    @{ File = "rdcurtsx.c"; Name = "short-answer-taken"; Old = "    return got >= len ? SD_OK : SD_EIO;"; New = "    return SD_OK;" },
    @{ File = "rdcusdcd.c"; Name = "card-without-unit"; Old = "    if (c->Target == NULL) {`r`n"; New = "    if (c->Target == (RDCUMS_UNIT *)1) {`r`n" },
    @{ File = "rdcurtsx.c"; Name = "reinit-lost"; Old = "    u->Reinit = 1;`r`n    u->ReinitGen"; New = "    u->ReinitGen" },
    @{ File = "rdcurtsx.c"; Name = "stale-reset-told"; Old = "        current = (BOOLEAN)(gen == u->ResetGen && !u->Resetting);"; New = "        current = (BOOLEAN)(gen == u->ResetGen || !u->Resetting || gen + 1UL != 0UL || gen == 0UL);" },
    @{ File = "rdcurtsx.c"; Name = "package-read-unchecked"; Old = "    r = ReadReg(u, CARD_SHARE_MODE, &val);`r`n    if (r != SD_OK) return r;"; New = "    r = ReadReg(u, CARD_SHARE_MODE, &val);" },
    @{ File = "rdcurtsx.c"; Name = "restore-no-pipes"; Old = "    r = RtsxOpen(u, epOut, &u->Out);`r`n    if (r == RDCUCL_OK) r = RtsxOpen(u, epIn, &u->In);"; New = "    r = RDCUCL_OK;" },
    @{ File = "rdcurtsx.c"; Name = "end-keeps-pipes"; Old = "        RtsxClose(u);`r`n        SdEndReset(u->Card, SD_EIO);"; New = "        SdEndReset(u->Card, SD_EIO);" },
    @{ File = "rdcumsco.c"; Name = "target-not-reader"; Old = " || m->Proto == MSC_PROTO_VIRT);"; New = ");" },
    @{ File = "rdcumsco.c"; Name = "target-sense-lost"; Old = "    case RDCUMS_TG_FAILED:`r`n        m->VSenseValid = 1;"; New = "    case RDCUMS_TG_FAILED:`r`n        m->VSenseValid = 0;" },
    @{ File = "rdcumsco.c"; Name = "target-nodev-error"; Old = "    case RDCUMS_TG_NODEV:`r`n        MscSeen(m, RDCUCL_E_GONE, FALSE);   /* gone for good, as a USB transport's device */`r`n        return MSC_NODEV;"; New = "    case RDCUMS_TG_NODEV:`r`n        return MSC_ERROR;" },
    @{ File = "rdcumsco.c"; Name = "target-change-untold"; Old = "    s->PollGone = 0;`r`n    UnitChanged(s);"; New = "    s->PollGone = 0;" },
    @{ File = "rdcumsco.c"; Name = "target-came-twice"; Old = "if (m == NULL || m->Proto != MSC_PROTO_VIRT) {"; New = "if (m == NULL || m->Proto != 0x77) {" },
    @{ File = "rdcumsco.c"; Name = "target-gone-not-kept"; Old = "        MscSeen(m, RDCUCL_E_GONE, FALSE);   /* gone for good, as a USB transport's device */"; New = "" },
    @{ File = "rdcumsco.c"; Name = "target-poll-came-twice"; Old = "        } else if (!s->Ejected && !s->MediaReady) {`r`n            if (m->Proto != MSC_PROTO_VIRT) {"; New = "        } else if (!s->Ejected && !s->MediaReady) {`r`n            if (m->Proto != 0x77) {" },
    @{ File = "rdcumsco.c"; Name = "target-past-bound"; Old = "            if (m->Proto == MSC_PROTO_VIRT || m->Proto == MSC_PROTO_UAS) {`r`n                /* a target's bound below one block: refused, never exceeded */"; New = "            if (m->Proto == MSC_PROTO_UAS) {`r`n                /* a target's bound below one block: refused, never exceeded */" },
    @{ File = "rdcumsco.c"; Name = "target-protocol"; Old = "m->Proto = MSC_PROTO_VIRT;"; New = "m->Proto = MSC_PROTO_BOT;" },
    @{ File = "rdcumsco.c"; Name = "target-queue-kept"; Old = "    m = s->Msc;`r`n    tok = RdcuClLock(m->Host);`r`n    m->Gone = 1;`r`n    RdcuClUnlock(m->Host, tok);`r`n    MscFree(m);"; New = "    m = s->Msc;`r`n    tok = RdcuClLock(m->Host);`r`n    m->Gone = 1;`r`n    m->QHead = NULL;`r`n    m->QTail = NULL;`r`n    RdcuClUnlock(m->Host, tok);`r`n    MscFree(m);" },
    @{ File = "rdcumsco.c"; Name = "target-request-sense"; Old = "    if (Cdb[0] == 0x03) {                                   /* REQUEST SENSE: the stored sense */"; New = "    if (Cdb[0] == 0x7F) {" }
)

function Invoke-Quiet {
    # Runs a script block with errors of native programs not stopping the run.
    param([scriptblock]$Block)
    $old = $ErrorActionPreference
    $ErrorActionPreference = "Continue"
    try { & $Block } finally { $ErrorActionPreference = $old }
}

function Build-One {
    # The test with the units, or a copy of one in its place; the image or "".
    param([string]$Dir, [string]$Tool, [string[]]$Opt, [hashtable]$With = @{})
    New-Item -ItemType Directory -Force -Path $Dir | Out-Null
    $exe = Join-Path $Dir "rdcurtst.exe"
    $log = Join-Path $Dir "rdcurtst.build.log"
    if (Test-Path -LiteralPath $exe) { Remove-Item -LiteralPath $exe -Force }
    $srcs = @($Fixed)
    foreach ($k in $Units.Keys) { if ($With.ContainsKey($k)) { $srcs += $With[$k] } else { $srcs += $Units[$k] } }
    if ($Tool -eq "ow") {
        $code = Invoke-Quiet { Invoke-HostTestWcl $exe -zq -w3 -we -bt=nt @Opt @($Incs | ForEach-Object { "-i=$_" }) "-fe=$exe" "-fo=$Dir\" @srcs *> $log; $LASTEXITCODE }
    } else {
        $code = Invoke-Quiet { Invoke-HostTestCl $exe /nologo /W3 /WX @Opt @($Incs | ForEach-Object { "/I$_" }) "/Fe$exe" "/Fo$Dir\" @srcs *> $log; if ($LASTEXITCODE -ne 0 -and (Test-CompilerFault $log)) { Write-Host ("{0}: compiler fault ({1}), built once more" -f $log, (Get-CompilerFault $log)); Invoke-HostTestCl $exe /nologo /W3 /WX @Opt @($Incs | ForEach-Object { "/I$_" }) "/Fe$exe" "/Fo$Dir\" @srcs *> $log }; $LASTEXITCODE }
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
    return ($r.Code -eq 0 -and $last -match ", 0 failures$")
}

$bad = $false
$oldEnv = @{}
foreach ($k in @("PATH", "INCLUDE", "LIB", "LIBPATH", "CL", "_CL_", "LINK", "_LINK_", "WCL386", "WCC386", "WLINK")) { $oldEnv[$k] = [Environment]::GetEnvironmentVariable($k) }
try {
    foreach ($k in @("LIBPATH", "CL", "_CL_", "LINK", "_LINK_", "WCL386", "WCC386", "WLINK")) { [Environment]::SetEnvironmentVariable($k, $null) }
    $env:PATH = "$m\VC98\BIN;$m\Common\MSDev98\Bin;$($oldEnv['PATH'])"
    $env:INCLUDE = "$m\VC98\INCLUDE"
    $env:LIB = "$m\VC98\LIB"
    $legs = @(@{ Name = "msvc6-c"; Opt = @("/MD", "/Za", "/Od") }, @{ Name = "msvc6-o2"; Opt = @("/MD", "/Za", "/O2") })
    foreach ($l in $legs) { if (-not (Run-Leg $l.Name "cl" $l.Opt)) { $bad = $true } }

    if (-not $NoMutants -and -not $bad) {
        # Each copy's verdict: "caught", else what went wrong (altpar.ps1).
        $verdicts = Invoke-AlteredCopies -Items $Mutants -Jobs $AltJobs -WorkDir (Join-Path $Out "altpar") -Body {
            param($mu)
            $text = [System.IO.File]::ReadAllText($Units[$mu.File])
            $at = $text.IndexOf($mu.Old, [System.StringComparison]::Ordinal)
            if ($at -lt 0) { Write-Host "altered copy $($mu.Name): its fragment is not in $($mu.File)"; return "not applied" }
            if ($text.IndexOf($mu.Old, $at + 1, [System.StringComparison]::Ordinal) -ge 0) { Write-Host "altered copy $($mu.Name): its fragment is in $($mu.File) twice"; return "not applied" }
            $dir = Join-Path $Out ("mutant-" + $mu.Name)
            New-Item -ItemType Directory -Force -Path $dir | Out-Null
            $copy = Join-Path $dir $mu.File
            [System.IO.File]::WriteAllText($copy, $text.Substring(0, $at) + $mu.New + $text.Substring($at + $mu.Old.Length), (New-Object System.Text.ASCIIEncoding))
            $exe = Build-One $dir "cl" @("/MD", "/Za", "/Od") @{ $mu.File = $copy }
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

    $w = $env:RDCU_WDK71
    if (-not $w -or -not (Test-Path -LiteralPath "$w\bin\x86\amd64\cl.exe")) {
        Write-Host "wdk71-amd64: NOT RUN (RDCU_WDK71)"
    } else {
        $env:PATH = "$w\bin\x86\amd64;$w\bin\x86;$($oldEnv['PATH'])"
        $env:INCLUDE = "$w\inc\crt;$w\inc\api"
        $env:LIB = "$w\lib\crt\amd64;$w\lib\win7\amd64"
        if (-not (Run-Leg "wdk71-amd64" "cl" @("/MT", "/O2"))) { $bad = $true }
    }
} finally {
    foreach ($k in $oldEnv.Keys) { [Environment]::SetEnvironmentVariable($k, $oldEnv[$k]) }
}

if ($bad) { exit 1 }
exit 0
