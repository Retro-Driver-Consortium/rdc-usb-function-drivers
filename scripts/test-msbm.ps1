# test-msbm.ps1 - host tests of BIOS disk identity, then altered copies.
# Four compiler legs; every altered copy must build and fail a check.
# Distinct test and unit source names keep their objects separate.
#
#   powershell -NoProfile -ExecutionPolicy Bypass -File scripts\test-msbm.ps1
#       [-NoMutants] [-AlterJobs <n>] [-Rebuild] [-Out <dir>]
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
if ($Out -eq "") { $Out = Join-Path $Root "out\msbm-test" }
$Out = Resolve-HostTestOut $Out
$Storage = Join-Path $Root "src\basic\storage"
$Test = Join-Path $Root "tests\host\rdcumsbm.c"
$Common = Join-Path $Root "src\common"
$Inc = Join-Path $Root "src\include"
$Units = @{ "rdcumsbm.c" = $Storage; "rdcumsip.c" = $Storage; "rdcuscmd.c" = $Common }

$m = $env:RDCU_MSVC6
if (-not $m) { Write-Host "test-msbm.ps1: RDCU_MSVC6 not set"; exit 1 }
if (-not (Test-Path -LiteralPath "$m\VC98\BIN\CL.EXE")) { Write-Host "test-msbm.ps1: no MSVC 6.0 at $m"; exit 1 }

# Each altered copy: a name, its file, the fragment and its replacement.
$Mutants = @(
    @{ Name = "unknown-sticky"; Old = "if (uncertain && e->State == RDCUMS_BM_FIT) { e->State = RDCUMS_BM_UNKNOWN; }"; New = "if (uncertain) { e->State = RDCUMS_BM_UNKNOWN; }" },
    @{ Name = "empty-size-edge"; Old = "if (!BmSize(drive, &Units[u])) { continue; }"; New = "if (drive->DosCount == 0) { e->State = RDCUMS_BM_UNKNOWN; continue; }`r`n            if (!BmSize(drive, &Units[u])) { continue; }" },
    @{ Name = "incomplete-size-edge"; Old = "if (!BmSize(drive, &Units[u])) { continue; }"; New = "if (!drive->Complete) { e->State = RDCUMS_BM_UNKNOWN; continue; }`r`n            if (!BmSize(drive, &Units[u])) { continue; }" },
    @{ Name = "hidden-compared"; Old = "f != RDCUMS_BM_HIDDEN && bpb->Field[f] != entry->Bpb.Field[f]"; New = "bpb->Field[f] != entry->Bpb.Field[f]" },
    @{ Name = "edd-count"; Old = "if (a[i] != b[i])"; New = "if (a[i] != a[i])" },
    @{ Name = "edd-sector"; Old = "D->BytesPerSector != 0 && D->BytesPerSector != 512UL"; New = "D->BytesPerSector == 1UL" },
    @{ Name = "count-carry"; Old = "U->LastHigh + (low == 0 ? 1UL : 0UL)"; New = "U->LastHigh" },
    @{ Name = "count-high"; Old = "BmProduct(low, high, U->BlockSize, b)"; New = "BmProduct(low, 0UL, U->BlockSize, b)" },
    @{ Name = "geometry-absent"; Old = "if (!D->Has08) { return 0; }"; New = "if (!D->Has08) { return 1; }" },
    @{ Name = "geometry-size"; Old = "D->Cylinders, 0UL, D->Heads"; New = "D->Cylinders + 1UL, 0UL, D->Heads" },
    @{ Name = "geometry-short"; Old = "a[0] | (a[1] << 16),`r`n                             a[2]"; New = "(a[0] | (a[1] << 16)) - 1UL,`r`n                             a[2]" },
    @{ Name = "geometry-tolerance"; Old = "D->Heads, D->Spt, &info"; New = "255UL, 63UL, &info" },
    @{ Name = "signature-low"; Old = "S[510] == 0x55U && S[511] == 0xAAU"; New = "S[511] == 0xAAU" },
    @{ Name = "signature-high"; Old = "S[510] == 0x55U && S[511] == 0xAAU"; New = "S[510] == 0x55U" },
    @{ Name = "drive-overflow"; Old = "DriveCount > RDCUMS_BM_DRIVES ||"; New = "0 ||" },
    @{ Name = "dos-overflow"; Old = "Drives[d].DosCount > RDCUMS_BM_DRIVES"; New = "Drives[d].DosCount > RDCUMS_BM_DRIVES + 1U" },
    @{ Name = "incomplete-edges"; Old = "!drive->Complete || drive->DosCount == 0"; New = "drive->DosCount == 0" },
    @{ Name = "empty-edges"; Old = "!drive->Complete || drive->DosCount == 0"; New = "!drive->Complete" },
    @{ Name = "incomplete-result"; Old = "!Drives[d].Complete || Drives[d].DosCount == 0"; New = "Drives[d].DosCount == 0" },
    @{ Name = "empty-result"; Old = "!Drives[d].Complete || Drives[d].DosCount == 0"; New = "!Drives[d].Complete" },
    @{ Name = "size-read"; Old = "if (!BmSize(drive, &Units[u])) { continue; }"; New = "if (!BmSize(drive, &Units[u])) { e->State = RDCUMS_BM_UNKNOWN; }" },
    @{ Name = "eligibility"; Old = "!Units[u].Eligible || Units[u].BlockSize != 512UL"; New = "Units[u].BlockSize != 512UL" },
    @{ Name = "block-size"; Old = "!Units[u].Eligible || Units[u].BlockSize != 512UL"; New = "!Units[u].Eligible" },
    @{ Name = "cache"; Old = "Work->Cache[f].Lba == bpb->Field[RDCUMS_BM_HIDDEN]"; New = "Work->Cache[f].Lba == 0xFFFFFFFFUL" },
    @{ Name = "read-failure"; Old = "uncertain = 1;`r`n                    continue;"; New = "uncertain = 0;`r`n                    continue;" },
    @{ Name = "fat32-short"; Old = "!bpb->Fat32Present && bpb->Field[RDCUMS_BM_FAT16] == 0"; New = "bpb->Fat32Present > 1U" },
    @{ Name = "fat32-long"; Old = "bpb->Fat32Present ? RDCUMS_BM_FIELDS : RDCUMS_BM_FAT32"; New = "RDCUMS_BM_FAT32" },
    @{ Name = "all-volumes"; Old = "k < drive->DosCount"; New = "k < 1U" },
    @{ Name = "first-field"; Old = "e->Field = f;"; New = "e->Field = RDCUMS_BM_SIGNATURE;" },
    @{ Name = "row-fit"; Old = "if (fits > 1)"; New = "if (fits > 2)" },
    @{ Name = "row-unknown"; Old = "else if (unknown)"; New = "else if (unknown > 1)" },
    @{ Name = "column-fit"; Old = "other ? RDCUMS_BM_AMBIGUOUS"; New = "0 ? RDCUMS_BM_AMBIGUOUS" },
    @{ Name = "column-unknown"; Old = "unknown ? RDCUMS_BM_UNKNOWN_EDGE : RDCUMS_BM_MATCHED"; New = "0 ? RDCUMS_BM_UNKNOWN_EDGE : RDCUMS_BM_MATCHED" },
    @{ Name = "unit-id"; Old = "Result->Id[d] = Units[chosen].Id"; New = "Result->Id[d] = chosen" }
)
foreach ($f in 1..18) {
    # Hidden sectors supplies the read address, not a compared BPB field.
    if ($f -eq 11) { continue }
    $Mutants += @{ Name = "bpb-field-$f"; Old = "bpb->Field[f] != entry->Bpb.Field[f]"; New = "f != $f && bpb->Field[f] != entry->Bpb.Field[f]" }
}
foreach ($mu in $Mutants) { $mu.File = "rdcumsbm.c" }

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
    $exe = Join-Path $Dir "rdcumsbm.exe"
    $log = Join-Path $Dir "rdcumsbm.build.log"
    if (Test-Path -LiteralPath $exe) { Remove-Item -LiteralPath $exe -Force }
    $testCopy = Join-Path $Dir "test.c"
    [IO.File]::WriteAllText($testCopy, [IO.File]::ReadAllText($Test), [Text.Encoding]::ASCII)
    $srcs = @($testCopy)
    foreach ($u in $Units.Keys) {
        if ($From -ne "" -and (Test-Path -LiteralPath (Join-Path $From $u))) { $srcs += (Join-Path $From $u) } else { $srcs += (Join-Path $Units[$u] $u) }
    }
    $incs = @("$Root\tests\host", $Storage, $Common, $Inc)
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
    return ($r.Code -eq 0 -and $last -match "^rdcumsbm: \d+ checks, 0 failures$")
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
            $text = [System.IO.File]::ReadAllText((Join-Path $Units[$mu.File] $mu.File))
            $at = $text.IndexOf($mu.Old, [System.StringComparison]::Ordinal)
            if ($at -lt 0) { Write-Host "altered copy $($mu.Name): its fragment is not in $($mu.File)"; return "not applied" }
            if ($text.IndexOf($mu.Old, $at + 1, [System.StringComparison]::Ordinal) -ge 0) { Write-Host "altered copy $($mu.Name): its fragment is in $($mu.File) more than once"; return "not applied" }
            $dir = Join-Path $Out ("mutant-" + $mu.Name)
            New-Item -ItemType Directory -Force -Path $dir | Out-Null
            [System.IO.File]::WriteAllText((Join-Path $dir $mu.File), $text.Substring(0, $at) + $mu.New + $text.Substring($at + $mu.Old.Length), (New-Object System.Text.ASCIIEncoding))
            $exe = Build-One $dir "cl" @("/MD", "/Za", "/Od") $dir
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
