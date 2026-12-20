# test-cardrd.ps1 - the host test of the card readers' first step (design
# record 0022, section 9): src\common\rdcuscbk.c, a block read or write
# decoded and checked, and src\basic\storage\rdcumscw.c, the medium change
# watch, with its step 2's change told outside the watch and signs of a
# change in sense data (section 13), by tests\host\rdcucrdt.c. Built with MSVC 6.0 (x86: /W4 /WX, twice
# as C with /Za and once as C++), with Open Watcom 2's wcl386 and, where
# RDCU_WDK71 (else tools\WinDDK71) names the WDK 7.1, with its amd64 compiler; run on the build
# host; then the altered copies, each of which must fail.
#
#   powershell -NoProfile -ExecutionPolicy Bypass -File scripts\test-cardrd.ps1
#       [-NoMutants] [-AlterJobs <n>] [-Rebuild] [-Out <dir>]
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
if ($Out -eq "") { $Out = Join-Path $Root "out\cardrd-test" }
$Out = Resolve-HostTestOut $Out
$Common = Join-Path $Root "src\common"
$Storage = Join-Path $Root "src\basic\storage"
$Test = Join-Path $Root "tests\host\rdcucrdt.c"
$Units = @{ "rdcuscbk.c" = (Join-Path $Common "rdcuscbk.c"); "rdcumscw.c" = (Join-Path $Storage "rdcumscw.c") }

$m = $env:RDCU_MSVC6
if (-not $m) { Write-Host "test-cardrd.ps1: RDCU_MSVC6 not set"; exit 1 }
if (-not (Test-Path -LiteralPath "$m\VC98\BIN\CL.EXE")) { Write-Host "test-cardrd.ps1: no MSVC 6.0 at $m"; exit 1 }

# Each altered copy: the file, a name, the fragment and its replacement.
$Mutants = @(
    @{ File = "rdcuscbk.c"; Name = "old-length"; Old = "count > dataLength / blockSize"; New = "dataLength < M32(count * blockSize)" },
    @{ File = "rdcuscbk.c"; Name = "six-address-bits"; Old = "(cdb[1] & 0x1F)"; New = "cdb[1]" },
    @{ File = "rdcuscbk.c"; Name = "six-zero"; Old = "(unsigned long)cdb[4] : 256UL"; New = "(unsigned long)cdb[4] : 0UL" },
    @{ File = "rdcuscbk.c"; Name = "ten-count-byte"; Old = "((unsigned long)cdb[7] << 8) | (unsigned long)cdb[8]"; New = "(unsigned long)cdb[8]" },
    @{ File = "rdcuscbk.c"; Name = "sixteen-high"; Old = "out->LbaHigh = Be32(cdb + 2);"; New = "out->LbaHigh = 0;" },
    @{ File = "rdcuscbk.c"; Name = "twelve-as-sixteen"; Old = "case 5: group = 12; break;"; New = "case 5: group = 16; break;" },
    @{ File = "rdcuscbk.c"; Name = "short-cdb"; Old = "if (cdbLength < group) {"; New = "if (cdbLength < 6) {" },
    @{ File = "rdcuscbk.c"; Name = "write-as-read"; Old = "kind = RDCU_SCBK_WRITE;"; New = "kind = RDCU_SCBK_READ;" },
    @{ File = "rdcuscbk.c"; Name = "zero-goes"; Old = "return RDCU_SCBK_NOTHING;"; New = "return RDCU_SCBK_GO;" },
    @{ File = "rdcuscbk.c"; Name = "last-refused"; Old = "lbaLow > lastLow)"; New = "lbaLow >= lastLow)" },
    @{ File = "rdcuscbk.c"; Name = "count-left"; Old = "count - 1UL > leftLow"; New = "count > leftLow" },
    @{ File = "rdcuscbk.c"; Name = "no-borrow"; Old = "(lastLow < lbaLow ? 1UL : 0UL)"; New = "0UL" },
    @{ File = "rdcuscbk.c"; Name = "high-left-ignored"; Old = "leftHigh == 0 && count"; New = "count" },
    @{ File = "rdcuscbk.c"; Name = "high-address-ignored"; Old = "lbaHigh > lastHigh || "; New = "" },
    @{ File = "rdcuscbk.c"; Name = "no-buffer"; Old = "data == 0 || count"; New = "(data == 0 && data != 0) || count" },
    @{ File = "rdcuscbk.c"; Name = "protect-read"; Old = "c->Kind == RDCU_SCBK_WRITE && writeProtected != 0"; New = "writeProtected != 0" },
    @{ File = "rdcuscbk.c"; Name = "protect-lost"; Old = "c->Kind == RDCU_SCBK_WRITE && writeProtected != 0"; New = "c->Kind == RDCU_SCBK_WRITE && writeProtected > 1" },
    @{ File = "rdcuscbk.c"; Name = "qualifier"; Old = "sense[2] = 0;"; New = "" },
    @{ File = "rdcuscbk.c"; Name = "be32"; Old = "((unsigned long)p[1] << 16)"; New = "((unsigned long)p[1] << 8)" },
    @{ File = "rdcuscbk.c"; Name = "size-zero"; Old = "blockSize == 0) {"; New = "blockSize == 0 && lastLow == 1234567UL) {" },
    @{ File = "rdcuscbk.c"; Name = "other-checked"; Old = "(c->Kind != RDCU_SCBK_READ && c->Kind != RDCU_SCBK_WRITE) ||"; New = "" },
    @{ File = "rdcumscw.c"; Name = "init-zero"; Old = "    w->Told = generation;"; New = "    w->Told = generation - generation;" },
    @{ File = "rdcumscw.c"; Name = "pass-ignored"; Old = "if (kind == RDCUMS_CW_PASS) {"; New = "if (kind == 99U) {" },
    @{ File = "rdcumscw.c"; Name = "peek-takes"; Old = "if (kind != RDCUMS_CW_PEEK) {"; New = "if (kind != 99U) {" },
    @{ File = "rdcumscw.c"; Name = "never-takes"; Old = "if (kind != RDCUMS_CW_PEEK) {"; New = "if (kind == 99U) {" },
    @{ File = "rdcumscw.c"; Name = "take-peeks"; Old = "if (kind != RDCUMS_CW_PEEK) {"; New = "if (kind != RDCUMS_CW_PEEK && kind != RDCUMS_CW_TAKE) {" },
    @{ File = "rdcumscw.c"; Name = "ordered"; Old = "if (w->Told == generation && stamp == generation) {"; New = "if (w->Told >= generation && stamp >= generation) {" },
    @{ File = "rdcumscw.c"; Name = "stamp-ignored"; Old = "w->Told == generation && stamp == generation"; New = "w->Told == generation && (stamp == generation || stamp != generation)" },
    @{ File = "rdcumscw.c"; Name = "stamp-at-run"; Old = "    return w->Told;"; New = "    return w->Told + 1UL;" },
    @{ File = "rdcumscw.c"; Name = "report-luns"; Old = "case 0xA0:"; New = "case 0xA1:" },
    @{ File = "rdcumscw.c"; Name = "request-sense"; Old = "case 0x03:"; New = "case 0x00:" },
    @{ File = "rdcumscw.c"; Name = "inquiry"; Old = "case 0x12:"; New = "case 0x13:" },
    @{ File = "rdcumscw.c"; Name = "default-passes"; Old = "        return RDCUMS_CW_REQUEST;"; New = "        return RDCUMS_CW_PASS;" },
    @{ File = "rdcumscw.c"; Name = "tell-ignored"; Old = "void RdcuMsCwTell(RDCUMS_CW *w, unsigned long generation)`r`n{`r`n    w->Told = generation;"; New = "void RdcuMsCwTell(RDCUMS_CW *w, unsigned long generation)`r`n{`r`n    w->Told = w->Told + 0UL * generation;" },
    @{ File = "rdcumscw.c"; Name = "sign-key-any"; Old = "    if (key != 0x06) {"; New = "    if (key == 0x07) {" },
    @{ File = "rdcumscw.c"; Name = "sign-28-lost"; Old = "    if (asc == 0x28) {"; New = "    if (asc == 0x27) {" },
    @{ File = "rdcumscw.c"; Name = "sign-29-fixed"; Old = "(asc == 0x29 && removable != 0)"; New = "(asc == 0x29 && removable + 1U != 0U)" },
    @{ File = "rdcumscw.c"; Name = "sign-29-never"; Old = "(asc == 0x29 && removable != 0)"; New = "(asc == 0x2A && removable != 0)" },
    @{ File = "rdcumscw.c"; Name = "sign-removable-bit"; Old = "removable != 0)"; New = "removable == 1)" }
)

function Invoke-Quiet {
    # Runs a script block with errors of native programs not stopping the run.
    param([scriptblock]$Block)
    $old = $ErrorActionPreference
    $ErrorActionPreference = "Continue"
    try { & $Block } finally { $ErrorActionPreference = $old }
}

function Build-One {
    # The test with the two units, or a copy of one in its place; the image or "".
    param([string]$Dir, [string]$Tool, [string[]]$Opt, [hashtable]$With = @{})
    New-Item -ItemType Directory -Force -Path $Dir | Out-Null
    $exe = Join-Path $Dir "rdcucrdt.exe"
    $log = Join-Path $Dir "rdcucrdt.build.log"
    if (Test-Path -LiteralPath $exe) { Remove-Item -LiteralPath $exe -Force }
    $srcs = @($Test)
    foreach ($k in @("rdcuscbk.c", "rdcumscw.c")) { if ($With.ContainsKey($k)) { $srcs += $With[$k] } else { $srcs += $Units[$k] } }
    if ($Tool -eq "ow") {
        $code = Invoke-Quiet { Invoke-HostTestWcl $exe -zq -w3 -we -bt=nt @Opt "-i=$Common" "-i=$Storage" "-fe=$exe" "-fo=$Dir\" @srcs *> $log; $LASTEXITCODE }
    } else {
        $code = Invoke-Quiet { Invoke-HostTestCl $exe /nologo /W4 /WX @Opt "/I$Common" "/I$Storage" "/Fe$exe" "/Fo$Dir\" @srcs *> $log; if ($LASTEXITCODE -ne 0 -and (Test-CompilerFault $log)) { Write-Host ("{0}: compiler fault ({1}), built once more" -f $log, (Get-CompilerFault $log)); Invoke-HostTestCl $exe /nologo /W4 /WX @Opt "/I$Common" "/I$Storage" "/Fe$exe" "/Fo$Dir\" @srcs *> $log }; $LASTEXITCODE }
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
    $legs = @(@{ Name = "msvc6-c"; Opt = @("/MD", "/Za", "/Od") }, @{ Name = "msvc6-o2"; Opt = @("/MD", "/Za", "/O2") }, @{ Name = "msvc6-cpp"; Opt = @("/MD", "/TP", "/O2") })
    foreach ($l in $legs) { if (-not (Run-Leg $l.Name "cl" $l.Opt)) { $bad = $true } }

    if (-not $NoMutants -and -not $bad) {
        # Each copy's verdict: "caught", else what went wrong (altpar.ps1).
        $verdicts = Invoke-AlteredCopies -Items $Mutants -Jobs $AltJobs -WorkDir (Join-Path $Out "altpar") -Body {
            param($mu)
            $text = [System.IO.File]::ReadAllText($Units[$mu.File])
            $at = $text.IndexOf($mu.Old, [System.StringComparison]::Ordinal)
            if ($at -lt 0) { Write-Host "altered copy $($mu.Name): its fragment is not in $($mu.File)"; return "not applied" }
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
        Write-Host "wdk71-amd64: NOT RUN (RDCU_WDK71, tools\WinDDK71)"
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
