# test-plat.ps1 - the host test of the platform answer, src\common\rdcuplat.c
# (design record 0021, section 8), built with MSVC 6.0 (x86: /W4 /WX, once /Za
# and once as C++) and, where RDCU_WDK71 or tools\WinDDK71 holds the WDK 7.1, with its amd64
# compiler, and run on the build host; then the altered copies, each of which
# must fail; then the uses: the drivers that have the answer ask WDM 1.10
# nowhere, and DriverEntry reads the facts before anything else.
#
#   powershell -NoProfile -ExecutionPolicy Bypass -File scripts\test-plat.ps1
#       [-NoMutants] [-AlterJobs <n>] [-Rebuild] [-Out <dir>]
#
# Every test is built at every run. Exit 0 when each test built with no
# warning and passed, every altered copy was caught and the uses hold; 1
# otherwise. Without the WDK 7.1 at RDCU_WDK71 or tools\WinDDK71 the 64-bit leg is not run and the run says so.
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
# RDCU_WDK71 wins when set; else tools\WinDDK71 (the amd64 legs run without an environment variable).
if (-not $env:RDCU_WDK71) { $kitDir = Join-Path $Root "tools\WinDDK71"; if (Test-Path -LiteralPath (Join-Path $kitDir "bin\x86\amd64\cl.exe")) { $env:RDCU_WDK71 = $kitDir } }
if ($Out -eq "") { $Out = Join-Path $Root "out\plat-test" }
# A full path: the altered copies run in working folders of their own (altpar.ps1).
$Out = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Out)
$Plat = Join-Path $Root "src\common"
$Test = Join-Path $Root "tests\host\rdcuplt.c"

$m = $env:RDCU_MSVC6
if (-not $m) { Write-Host "test-plat.ps1: RDCU_MSVC6 not set"; exit 1 }
if (-not (Test-Path -LiteralPath "$m\VC98\BIN\CL.EXE")) { Write-Host "test-plat.ps1: no MSVC 6.0 at $m"; exit 1 }

# Each altered copy of rdcuplat.c: a name, the fragment and its replacement.
$Mutants = @(
    @{ Name = "either-nt"; Old = "form == RDCU_PLAT_FORM_NT && selector == RDCU_PLAT_CS_NT"; New = "form == RDCU_PLAT_FORM_NT || selector == RDCU_PLAT_CS_NT" },
    @{ Name = "path-alone-nt"; Old = "form == RDCU_PLAT_FORM_NT && selector == RDCU_PLAT_CS_NT"; New = "form == RDCU_PLAT_FORM_NT" },
    @{ Name = "selector-alone-nt"; Old = "form == RDCU_PLAT_FORM_NT && selector == RDCU_PLAT_CS_NT"; New = "selector == RDCU_PLAT_CS_NT" },
    @{ Name = "path-alone-vmm"; Old = "form == RDCU_PLAT_FORM_VMM && selector != RDCU_PLAT_CS_NT"; New = "form == RDCU_PLAT_FORM_VMM" },
    @{ Name = "selector-alone-vmm"; Old = "form == RDCU_PLAT_FORM_VMM && selector != RDCU_PLAT_CS_NT"; New = "selector != RDCU_PLAT_CS_NT" },
    @{ Name = "no-path-vmm"; Old = "form == RDCU_PLAT_FORM_VMM && selector != RDCU_PLAT_CS_NT"; New = "form != RDCU_PLAT_FORM_NT && selector != RDCU_PLAT_CS_NT" },
    @{ Name = "vmm-28-only"; Old = "selector != RDCU_PLAT_CS_NT"; New = "selector == 0x28U" },
    @{ Name = "unsure-nt"; Old = "    return RDCU_PLAT_UNSURE;"; New = "    return RDCU_PLAT_NT;" },
    @{ Name = "unsure-vmm"; Old = "    return RDCU_PLAT_UNSURE;"; New = "    return RDCU_PLAT_VMM;" },
    @{ Name = "case"; Old = "if (c >= 'a' && c <= 'z')"; New = "if (c >= 'a' && c < 'a')" },
    @{ Name = "case-end"; Old = "c <= 'z'"; New = "c <= 'q'" },
    @{ Name = "fold-all"; Old = "if (c >= 'a' && c <= 'z')"; New = "if (c >= 'a')" },
    @{ Name = "fold-below"; Old = "if (c >= 'a' && c <= 'z')"; New = "if (c <= 'z')" },
    @{ Name = "short-prefix"; Old = '"\\REGISTRY\\"'; New = '"\\REGISTRY"' },
    @{ Name = "past-end"; Old = "if (i >= chars) {"; New = "if (i > chars) {" },
    @{ Name = "low-byte"; Old = "c = path[i];"; New = "c = path[i] & 0xFFU;" },
    @{ Name = "bytes-as-chars"; Old = "chars = bytes / 2U;"; New = "chars = bytes;" },
    @{ Name = "no-path"; Old = "path == 0 || chars == 0U"; New = "chars == 0U && path == 0" },
    @{ Name = "wide-read"; Old = "if (wide != 0U) {"; New = "if (wide == 2U) {" },
    @{ Name = "not-kept"; Old = "    RdcuPlatAnswer = answer;"; New = "" },
    @{ Name = "unread-nt"; Old = "RdcuPlatAnswer = RDCU_PLAT_UNREAD;"; New = "RdcuPlatAnswer = RDCU_PLAT_NT;" },
    @{ Name = "not-nt-is-vmm"; Old = "RdcuPlatAnswer == RDCU_PLAT_VMM"; New = "RdcuPlatAnswer != RDCU_PLAT_NT" },
    @{ Name = "not-vmm-is-nt"; Old = "RdcuPlatAnswer == RDCU_PLAT_NT"; New = "RdcuPlatAnswer != RDCU_PLAT_VMM" },
    @{ Name = "no-selector-fact"; Old = "((unsigned long)selector << 16)"; New = "0UL" },
    @{ Name = "no-form-fact"; Old = "((unsigned long)form << 8)"; New = "0UL" }
)

function Build-Plat {
    # The test with rdcuplat.c, or $With in its place; the image, or "".
    param([string]$Dir, [string[]]$Opt, [string]$With = "")
    New-Item -ItemType Directory -Force -Path $Dir | Out-Null
    $exe = Join-Path $Dir "rdcuplt.exe"
    $log = Join-Path $Dir "rdcuplt.build.log"
    if (Test-Path -LiteralPath $exe) { Remove-Item -LiteralPath $exe -Force }
    if ($With -eq "") { $With = Join-Path $Plat "rdcuplat.c" }
    $old = $ErrorActionPreference
    $ErrorActionPreference = "Continue"
    Invoke-HostTestCl $exe /nologo /W4 /WX /DRDCU_PLAT_HOST @Opt "/I$Plat" "/Fe$exe" "/Fo$Dir\" $Test $With *> $log; if ($LASTEXITCODE -ne 0 -and (Test-CompilerFault $log)) { Write-Host ("{0}: compiler fault ({1}), built once more" -f $log, (Get-CompilerFault $log)); Invoke-HostTestCl $exe /nologo /W4 /WX /DRDCU_PLAT_HOST @Opt "/I$Plat" "/Fe$exe" "/Fo$Dir\" $Test $With *> $log }
    $code = $LASTEXITCODE
    $ErrorActionPreference = $old
    if ($code -ne 0 -or -not (Test-Path -LiteralPath $exe) -or
        (Select-String -LiteralPath $log -Pattern "warning|Warning!" -Quiet)) {
        Get-Content -LiteralPath $log | Select-Object -First 15 | ForEach-Object { Write-Host "   $_" }
        return ""
    }
    return $exe
}

function Run-Plat {
    param([string]$Exe)
    $e = $ErrorActionPreference
    $ErrorActionPreference = "Continue"
    $text = @(Invoke-SuiteTestImage $Exe 2>&1 | ForEach-Object { "$_" })
    $code = $LASTEXITCODE
    $ErrorActionPreference = $e
    return @{ Code = $code; Text = $text }
}

function Get-UseFaults {
    # What a driver's sources say wrongly of the answer, from their text.
    param([string]$Usb, [string]$Wdm)
    $f = @()
    foreach ($t in @(@{ N = "uacusb.c"; T = $Usb }, @{ N = "uacwdm.cpp"; T = $Wdm })) {
        if ($t.T -match 'IoIsWdmVersionAvailable\s*\(\s*1\s*,\s*(0x0*10|16)\s*\)') { $f += "$($t.N) asks for WDM 1.10" }
    }
    if ($Wdm -notmatch 'DriverEntry\(PDRIVER_OBJECT driver, PUNICODE_STRING path\)\s*\{\s*RdcuPlatInit\(path \? path->Buffer : NULL, path \? path->Length : 0\);') { $f += "DriverEntry does not read the facts first" }
    $want = @(
        @{ T = $Usb; S = "(RdcuPlatIsVmm() || usb11)"; N = "the Full Speed of Windows' own 9x stack" },
        @{ T = $Usb; S = "if (RdcuPlatIsNt() && !IoIsWdmVersionAvailable(1, 0x20) &&"; N = "2000's USB 1.1 hub" },
        @{ T = $Usb; S = "s->WaitThread = (BOOLEAN)RdcuPlatIsNt();"; N = "the wait on the thread object" },
        @{ T = $Wdm; S = "UacGateReset(&ext->Gate, RdcuPlatIsNt() &&"; N = "the failed state" },
        @{ T = $Wdm; S = "BOOLEAN old = RdcuPlatIsVmm() != 0, surprised"; N = "the remove with no surprise removal" })
    foreach ($w in $want) { if (-not $w.T.Contains($w.S)) { $f += "$($w.N): not asked of the platform answer" } }
    return $f
}

$bad = $false
$oldEnv = @{}
foreach ($k in @("PATH", "INCLUDE", "LIB", "LIBPATH", "CL", "_CL_", "LINK", "_LINK_")) { $oldEnv[$k] = [Environment]::GetEnvironmentVariable($k) }
try {
    foreach ($k in @("LIBPATH", "CL", "_CL_", "LINK", "_LINK_")) { [Environment]::SetEnvironmentVariable($k, $null) }
    $env:PATH = "$m\VC98\BIN;$m\Common\MSDev98\Bin;$($oldEnv['PATH'])"
    $env:INCLUDE = "$m\VC98\INCLUDE"
    $env:LIB = "$m\VC98\LIB"
    $legs = @(@{ Name = "msvc6-c"; Opt = @("/MD", "/Za", "/Od") }, @{ Name = "msvc6-o2"; Opt = @("/MD", "/Za", "/O2") }, @{ Name = "msvc6-cpp"; Opt = @("/MD", "/TP", "/O2") })
    foreach ($l in $legs) {
        $exe = Build-Plat (Join-Path $Out $l.Name) $l.Opt
        if ($exe -eq "") { Write-Host "$($l.Name): BUILD FAILED"; $bad = $true; continue }
        $r = Run-Plat $exe
        Write-Host "$($l.Name): exit $($r.Code), $($r.Text -join '; ')"
        if ($r.Code -ne 0 -or ($r.Text -join "`n") -notmatch ", 0 failures") { $bad = $true }
    }
    if (-not $NoMutants -and -not $bad) {
        $text = [System.IO.File]::ReadAllText((Join-Path $Plat "rdcuplat.c"))
        # Each copy's verdict: "caught", else what went wrong (altpar.ps1).
        $verdicts = Invoke-AlteredCopies -Items $Mutants -Jobs $AltJobs -WorkDir (Join-Path $Out "altpar") -Body {
            param($mu)
            $at = $text.IndexOf($mu.Old, [System.StringComparison]::Ordinal)
            if ($at -lt 0) { Write-Host "altered copy $($mu.Name): its fragment is not in rdcuplat.c"; return "not applied" }
            $dir = Join-Path $Out ("mutant-" + $mu.Name)
            New-Item -ItemType Directory -Force -Path $dir | Out-Null
            $copy = Join-Path $dir "rdcuplat.c"
            [System.IO.File]::WriteAllText($copy, $text.Substring(0, $at) + $mu.New + $text.Substring($at + $mu.Old.Length), (New-Object System.Text.ASCIIEncoding))
            $exe = Build-Plat $dir @("/MD", "/Za", "/Od") $copy
            if ($exe -eq "") { Write-Host "altered copy $($mu.Name): BUILD FAILED"; return "build failed" }
            $r = Run-Plat $exe
            # Caught by a failed check, or by a fault (an exit code below 0:
            # the copy read where there is no path).
            $said = @($r.Text | Where-Object { $_ -match "^FAIL: " })
            if ($r.Code -ge 0 -and ($r.Code -eq 0 -or $said.Count -eq 0)) { Write-Host "altered copy $($mu.Name): NOT CAUGHT"; return "not caught" }
            return "caught"
        }
        $caught = @($verdicts | Where-Object { $_ -eq "caught" }).Count
        if ($caught -ne $Mutants.Count) { $bad = $true }
        Write-Host "altered copies of rdcuplat.c: $caught of $($Mutants.Count) caught"
    }

    $w = $env:RDCU_WDK71
    if (-not $w -or -not (Test-Path -LiteralPath "$w\bin\x86\amd64\cl.exe")) {
        Write-Host "wdk71-amd64: NOT RUN (RDCU_WDK71, tools\WinDDK71)"
    } else {
        $env:PATH = "$w\bin\x86\amd64;$w\bin\x86;$($oldEnv['PATH'])"
        $env:INCLUDE = "$w\inc\crt;$w\inc\api"
        $env:LIB = "$w\lib\crt\amd64;$w\lib\win7\amd64"
        $exe = Build-Plat (Join-Path $Out "wdk71-amd64") @("/MT", "/O2")
        if ($exe -eq "") { Write-Host "wdk71-amd64: BUILD FAILED"; $bad = $true }
        else {
            $r = Run-Plat $exe
            Write-Host "wdk71-amd64: exit $($r.Code), $($r.Text -join '; ')"
            if ($r.Code -ne 0 -or ($r.Text -join "`n") -notmatch ", 0 failures") { $bad = $true }
        }
    }
} finally {
    foreach ($k in $oldEnv.Keys) { [Environment]::SetEnvironmentVariable($k, $oldEnv[$k]) }
}

# The uses, and altered copies of them.
$usb = [System.IO.File]::ReadAllText((Join-Path $Root "src\test\audio\common\uacusb.c"))
$wdm = [System.IO.File]::ReadAllText((Join-Path $Root "src\test\audio\common\uacwdm.cpp"))
$faults = @(Get-UseFaults $usb $wdm)
foreach ($f in $faults) { Write-Host "uses: $f"; $bad = $true }
$planted = @(
    @{ N = "wdm-110-again"; U = $usb.Replace("(RdcuPlatIsVmm() || usb11)", "(!IoIsWdmVersionAvailable(1, 0x10) || usb11)"); W = $wdm },
    @{ N = "spaced"; U = $usb + "x = IoIsWdmVersionAvailable ( 1 , 0x10 );"; W = $wdm },
    @{ N = "decimal"; U = $usb; W = $wdm + "x = IoIsWdmVersionAvailable(1, 16);" },
    @{ N = "wait-turned"; U = $usb.Replace("WaitThread = (BOOLEAN)RdcuPlatIsNt()", "WaitThread = (BOOLEAN)RdcuPlatIsVmm()"); W = $wdm },
    @{ N = "speed-turned"; U = $usb.Replace("(RdcuPlatIsVmm() || usb11)", "(RdcuPlatIsNt() || usb11)"); W = $wdm },
    @{ N = "hub-turned"; U = $usb.Replace("if (RdcuPlatIsNt() && !Io", "if (RdcuPlatIsVmm() && !Io"); W = $wdm },
    @{ N = "gate-turned"; U = $usb; W = $wdm.Replace("&ext->Gate, RdcuPlatIsNt()", "&ext->Gate, RdcuPlatIsVmm()") },
    @{ N = "remove-turned"; U = $usb; W = $wdm.Replace("old = RdcuPlatIsVmm()", "old = RdcuPlatIsNt()") },
    @{ N = "facts-late"; U = $usb; W = $wdm.Replace("    RdcuPlatInit(path", "    KeInitializeSpinLock(&FilesLock);`r`n    RdcuPlatInit(path") })
$hit = 0
foreach ($p in $planted) {
    if (@(Get-UseFaults $p.U $p.W).Count -eq 0) { Write-Host "altered use $($p.N): NOT CAUGHT"; $bad = $true } else { $hit++ }
}
Write-Host "uses: $($faults.Count) faults; altered uses: $hit of $($planted.Count) caught"
if ($bad) { exit 1 }
exit 0
