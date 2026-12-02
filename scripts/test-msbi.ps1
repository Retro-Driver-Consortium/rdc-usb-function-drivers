# test-msbi.ps1 - host tests and altered copies of the pure INT 13h unit,
# record 0049. Four build legs; each altered copy must build and fail.
#
#   powershell -NoProfile -ExecutionPolicy Bypass -File scripts\test-msbi.ps1
#       [-NoMutants] [-AlterJobs <n>] [-Rebuild] [-Out <dir>]
#
# Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
[CmdletBinding()]
param(
    [switch]$Rebuild, # This suite always rebuilds.
    [switch]$NoMutants,
    [string]$Out = "",
    [int]$AlterJobs = 0
)

$ErrorActionPreference = "Stop"
Set-StrictMode -Version 2.0
$Root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot "..")).Path
. (Join-Path $PSScriptRoot "host-test-manifest.ps1")
# The altered copies run on -AlterJobs workers (altpar.ps1): half the processors, at most 4, when not given; 1 runs them one after another.
. (Join-Path $PSScriptRoot "altpar.ps1")
$AltJobs = Get-AlterJobs $AlterJobs
# Kits: RDCU_MSVC6 and WATCOM win when set; else tools\MSVC600 or tools\msvc6, and tools\watcom.
if (-not $env:RDCU_MSVC6) { foreach ($kitName in @("MSVC600", "msvc6")) { $kitDir = Join-Path $Root "tools\$kitName"; if (Test-Path -LiteralPath (Join-Path $kitDir "VC98\BIN\CL.EXE")) { $env:RDCU_MSVC6 = $kitDir; break } } }
if (-not $env:WATCOM) { $kitDir = Join-Path $Root "tools\watcom"; if (Test-Path -LiteralPath $kitDir) { $env:WATCOM = $kitDir } }
# RDCU_WDK71 wins when set; else tools\WinDDK71 (the amd64 legs run without an environment variable).
if (-not $env:RDCU_WDK71) { $kitDir = Join-Path $Root "tools\WinDDK71"; if (Test-Path -LiteralPath (Join-Path $kitDir "bin\x86\amd64\cl.exe")) { $env:RDCU_WDK71 = $kitDir } }
if ($Out -eq "") { $Out = Join-Path $Root "out\msbi-test" }
# A full path: the altered copies run in working folders of their own (altpar.ps1).
$Out = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Out)
$Storage = Join-Path $Root "src\basic\storage"
$Test = Join-Path $Root "tests\host\rdcumsbi.c"
$Units = @{ "rdcumsbi.c" = $Storage }

$m = $env:RDCU_MSVC6
if (-not $m) { Write-Host "test-msbi.ps1: RDCU_MSVC6 not set"; exit 1 }
if (-not (Test-Path -LiteralPath "$m\VC98\BIN\CL.EXE")) { Write-Host "test-msbi.ps1: no MSVC 6.0 at $m"; exit 1 }

# Each altered copy changes one answer or address rule.
$Mutants = @(
    @{ Name = "range-end"; Old = "Bytes <= 0x10FFF0UL - p"; New = "Bytes < 0x10FFF0UL - p" },
    @{ Name = "range-wrap"; Old = "Bytes <= 0x10FFF0UL - p"; New = "Bytes != 0xFFFFFFFEUL" },
    @{ Name = "range-start"; Old = "p < 0x10FFF0UL"; New = "p < 0x10FFEFUL" },
    @{ Name = "range-width"; Old = "Seg > 0xFFFFU || Off > 0xFFFFU"; New = "Seg > 0x1FFFFU || Off > 0x1FFFFU" },
    @{ Name = "carry"; Old = "Carry ? 1U : 0U"; New = "Carry ? 0U : 1U" },
    @{ Name = "flags"; Old = "R->Flags & 0xFFFEU"; New = "R->Flags & 0U" },
    @{ Name = "status"; Old = "return Status;"; New = "return Status ^ 1U;" },
    @{ Name = "range-exact"; Old = "A->Count <= low"; New = "A->Count < low" },
    @{ Name = "range-high"; Old = "A->LbaHigh > D->SectorsHigh"; New = "A->LbaHigh < D->SectorsHigh" },
    @{ Name = "range-borrow"; Old = "D->SectorsLow < A->LbaLow ? 1UL : 0UL"; New = "D->SectorsLow < A->LbaLow ? 0UL : 1UL" },
    @{ Name = "packet-count"; Old = "b[0] = (unsigned char)Done;"; New = "b[0] = (unsigned char)(Done + 1);" },
    @{ Name = "packet-count-address"; Old = "A->PacketOff + 2UL"; New = "A->PacketOff + 3UL" },
    @{ Name = "packet-count-ceiling"; Old = "p > 0xFFFFFUL ? 0xFFFFUL : p >> 4"; New = "p >> 4" },
    @{ Name = "reject-al"; Old = "R->Ax & 0xFF00U);"; New = "R->Ax & 0xFFFFU);" },
    @{ Name = "completion-clamp"; Old = "Done > A->Count"; New = "Done < A->Count" },
    @{ Name = "completion-al"; Old = "| Done);"; New = "| 0U);" },
    @{ Name = "completion-errors"; Old = "0xCCU : 0x10U"; New = "0x10U : 0xCCU" },
    @{ Name = "completion-count-fault"; Old = "if (!BiCount(M, A, Done))"; New = "if (BiCount(M, A, Done))" },
    @{ Name = "busy"; Old = "if (Busy)"; New = "if (Busy && !Gone)" },
    @{ Name = "busy-status"; Old = "BiStatus(R, 0xAAU)"; New = "BiStatus(R, 0x80U)" },
    @{ Name = "gone"; Old = "if (Gone)"; New = "if (Gone && Busy)" },
    @{ Name = "gone-status"; Old = "BiStatus(R, 0x80U)"; New = "BiStatus(R, 0xAAU)" },
    @{ Name = "reset"; Old = "case 0x00U: case 0x0CU:"; New = "case 0x05U: case 0x0CU:" },
    @{ Name = "seek"; Old = "case 0x0CU: case 0x0DU:"; New = "case 0x05U: case 0x0DU:" },
    @{ Name = "altreset"; Old = "case 0x0DU: case 0x10U:"; New = "case 0x05U: case 0x10U:" },
    @{ Name = "ready"; Old = "case 0x10U: case 0x11U:"; New = "case 0x05U: case 0x11U:" },
    @{ Name = "recalibrate"; Old = "case 0x11U: case 0x47U:"; New = "case 0x05U: case 0x47U:" },
    @{ Name = "extended-seek"; Old = "case 0x47U:"; New = "case 0x05U:" },
    @{ Name = "geometry-last-status"; Old = "fn == 0x08U ||"; New = "fn == 0xFFU ||" },
    @{ Name = "type-last-status"; Old = "fn == 0x15U ||"; New = "fn == 0xFFU ||" },
    @{ Name = "extension-last-status"; Old = "fn == 0x41U ||"; New = "fn == 0xFFU ||" },
    @{ Name = "info-last-status"; Old = "fn == 0x48U)"; New = "fn == 0xFFU)" },
    @{ Name = "last-status"; Old = "Last & 0xFFU"; New = "Last & 0xFEU" },
    @{ Name = "extension-signature"; Old = "R->Bx != 0x55AAU"; New = "R->Bx == 0x55AAU" },
    @{ Name = "replay-cx"; Old = "(unsigned short)answer->Cx"; New = "(unsigned short)answer->Dx" },
    @{ Name = "replay-dx"; Old = "(unsigned short)answer->Dx"; New = "(unsigned short)answer->Cx" },
    @{ Name = "replay-bx"; Old = "(unsigned short)answer->Bx"; New = "(unsigned short)0x55AAU" },
    @{ Name = "replay-ah"; Old = "BiAnswer(R, answer->Ah,"; New = "BiAnswer(R, 0," },
    @{ Name = "type-carry"; Old = "                        answer->Failed);"; New = "                        (fn == 0x15U ? 1 : answer->Failed));" },
    @{ Name = "extension-carry"; Old = "fn == 0x08U ? (answer->Failed || answer->Ah != 0) :"; New = "fn != 0x15U ? (answer->Failed || answer->Ah != 0) :" },
    @{ Name = "info-failed"; Old = "if (D->InfoFailed)"; New = "if (!D->InfoFailed)" },
    @{ Name = "info-size-address"; Old = "!RdcuMsBiRange(R->Ds, R->Si, 2)"; New = "!RdcuMsBiRange(0, 0, 2)" },
    @{ Name = "info-minimum"; Old = "n < 0x1AU"; New = "n < 0x19U" },
    @{ Name = "info-stored-minimum"; Old = "s < 0x1AU"; New = "s < 0x19U" },
    @{ Name = "info-stored-limit"; Old = "s = 66U;"; New = "s = 65U;" },
    @{ Name = "info-caller-limit"; Old = "if (n > s)"; New = "if (n != s)" },
    @{ Name = "info-copy-address"; Old = "!RdcuMsBiRange(R->Ds, R->Si, n)"; New = "!RdcuMsBiRange(0, 0, n)" },
    @{ Name = "info-size-word"; Old = "info[0] = (unsigned char)n;"; New = "info[0] = (unsigned char)s;" },
    @{ Name = "info-bytes"; Old = "info[i] = D->Info[i];"; New = "info[i] = 0;" },
    @{ Name = "info-write-fault"; Old = "if (!M->Write(M->Context, R->Ds, R->Si, info, n))"; New = "if (M->Write(M->Context, R->Ds, R->Si, info, n))" },
    @{ Name = "chs-sector-zero"; Old = "s == 0 || s > D->Spt"; New = "s > D->Spt" },
    @{ Name = "chs-sector-limit"; Old = "s > D->Spt"; New = "s > 63U" },
    @{ Name = "chs-head"; Old = "h >= D->Heads"; New = "h > D->Heads" },
    @{ Name = "chs-cylinder"; Old = "c >= D->Cyls"; New = "c > D->Cyls" },
    @{ Name = "chs-high-cylinder"; Old = "((R->Cx & 0xC0U) << 2)"; New = "0U" },
    @{ Name = "chs-zero-count"; Old = "A->Count == 0 || A->Count > 127U"; New = "A->Count > 127U" },
    @{ Name = "chs-count-limit"; Old = "A->Count > 127U"; New = "A->Count > 128U" },
    @{ Name = "chs-lba"; Old = "D->Spt + s - 1UL"; New = "D->Spt + s" },
    @{ Name = "chs-buffer"; Old = "A->Seg = R->Es;"; New = "A->Seg = R->Ds;" },
    @{ Name = "chs-action"; Old = "A->Kind = fn - 1U;"; New = "A->Kind = 1U;" },
    @{ Name = "packet-address"; Old = "!RdcuMsBiRange(R->Ds, R->Si, 16)"; New = "!RdcuMsBiRange(0, 0, 16)" },
    @{ Name = "packet-read-fault"; Old = "!M->Read(M->Context, R->Ds, R->Si, p, 16)"; New = "M->Read(M->Context, R->Ds, R->Si, p, 16)" },
    @{ Name = "packet-size"; Old = "p[0] < 0x10U"; New = "p[0] < 0x0FU" },
    @{ Name = "packet-zero-count"; Old = "A->Count == 0 || A->Count > 0x7FU"; New = "A->Count > 0x7FU" },
    @{ Name = "packet-count-limit"; Old = "A->Count > 0x7FU"; New = "A->Count > 0x80U" },
    @{ Name = "packet-flat"; Old = "BiLong(p + 4) == 0xFFFFFFFFUL"; New = "BiLong(p + 4) == 0UL" },
    @{ Name = "packet-offset"; Old = "A->Off = BiWord(p + 4);"; New = "A->Off = BiWord(p + 6);" },
    @{ Name = "packet-segment"; Old = "A->Seg = BiWord(p + 6);"; New = "A->Seg = BiWord(p + 4);" },
    @{ Name = "packet-high-lba"; Old = "A->LbaHigh = BiLong(p + 12);"; New = "A->LbaHigh = 0;" },
    @{ Name = "packet-action"; Old = "A->Kind = fn - 0x41U;"; New = "A->Kind = 1U;" },
    @{ Name = "unsupported"; Old = "default:`r`n        return BiStatus(R, 0x01U);"; New = "default:`r`n        return BiStatus(R, 0);" },
    @{ Name = "dma-physical"; Old = "(linear & 0xFFFFUL) + bytes"; New = "(unsigned long)A->Off + bytes" },
    @{ Name = "dma-exact-end"; Old = "+ bytes > 0x10000UL"; New = "+ bytes >= 0x10000UL" },
    @{ Name = "dma-packet"; Old = "!A->Packet && A->Kind"; New = "A->Packet && A->Kind" },
    @{ Name = "dma-error"; Old = "BiReject(R, A, M, 0x09U)"; New = "BiReject(R, A, M, 0x04U)" },
    @{ Name = "buffer-ceiling"; Old = "!RdcuMsBiRange(A->Seg, A->Off, bytes)"; New = "!RdcuMsBiRange(0, 0, bytes)" }
)
foreach ($mu in $Mutants) { $mu.File = "rdcumsbi.c" }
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
    $exe = Join-Path $Dir "rdcumsbi.exe"
    $log = Join-Path $Dir "rdcumsbi.build.log"
    if (Test-Path -LiteralPath $exe) { Remove-Item -LiteralPath $exe -Force }
    $testCopy = Join-Path $Dir "test.c"
    [IO.File]::WriteAllText($testCopy, [IO.File]::ReadAllText($Test), [Text.Encoding]::ASCII)
    $srcs = @($testCopy)
    foreach ($u in $Units.Keys) {
        if ($From -ne "" -and (Test-Path -LiteralPath (Join-Path $From $u))) { $srcs += (Join-Path $From $u) } else { $srcs += (Join-Path $Units[$u] $u) }
    }
    $incs = @("$Root\tests\host", $Storage)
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
    $stdout = $Exe + ".run.log"
    $stderr = $Exe + ".err.log"
    Assert-HostTestManifest $Exe
    $p = Start-AltParProgram -FilePath $Exe -Out $stdout -Err $stderr
    try {
        if (-not $p.WaitForExit(10000)) {
            $p.Kill()
            $p.WaitForExit()
            Complete-AltParProgram $p
            return @{ Code = 1; Text = @("test did not finish") }
        }
        Complete-AltParProgram $p
        return @{ Code = $p.ExitCode; Text = @(Get-Content -LiteralPath $stdout) + @(Get-Content -LiteralPath $stderr) }
    } finally { $p.Dispose() }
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
    return ($r.Code -eq 0 -and $last -match "^rdcumsbi: \d+ checks, 0 failures$")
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
