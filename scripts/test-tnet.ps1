# test-tnet.ps1 - the host test of the CDC-ECM test miniport's part with no
# system header (src\test\net\rdcutnet\rdcutnep.c; design record 0039,
# section 7.1): tests\host\rdcutnpt.c built and run with MSVC 6.0 (x86:
# /W4 /WX, once /Za /Od, once /Za /O2 and once as C++), with Open
# Watcom 2's wcl386 and, where RDCU_WDK71 or tools\WinDDK71 gives it, with
# the WDK 7.1's amd64 compiler; then the altered copies of rdcutnep.c, each
# of which must fail.
#
#   powershell -NoProfile -ExecutionPolicy Bypass -File scripts\test-tnet.ps1
#       [-NoMutants] [-AlterJobs <n>] [-Rebuild] [-Out <dir>]
#
# This repository supplies rdcutypes.h. MSVC 6.0 is RDCU_MSVC6. Every
# test is built at every run. Exit 0 when each leg built with no warning and
# passed and every altered copy was caught; 1 otherwise. A leg whose kit is
# not named (WATCOM, RDCU_WDK71) is not run and the run says so.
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
if ($Out -eq "") { $Out = Join-Path $Root "out\tnet-test" }
# A full path: the altered copies run in working folders of their own (altpar.ps1).
$Out = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Out)
$Part = Join-Path $Root "src\test\net\rdcutnet"
$Test = Join-Path $Root "tests\host\rdcutnpt.c"

$m = $env:RDCU_MSVC6
if (-not $m) { Write-Host "test-tnet.ps1: RDCU_MSVC6 not set"; exit 1 }
if (-not (Test-Path -LiteralPath "$m\VC98\BIN\CL.EXE")) { Write-Host "test-tnet.ps1: no MSVC 6.0 at $m"; exit 1 }

# Each altered copy of rdcutnep.c: a name, the fragment and its replacement.
$Mutants = @(
    @{ Name = "comm-any-alt"; Old = "if (C[at + 3] == 0 && C[at + 5] == RDCUTN_CLASS_COMM"; New = "if (C[at + 5] == RDCUTN_CLASS_COMM" },
    @{ Name = "subclass-any"; Old = "C[at + 6] == RDCUTN_SUBCLASS_ECM)"; New = "C[at + 6] != 0xFF)" },
    @{ Name = "union-any-master"; Old = "if (C[at + 3] == f.CommIf) {"; New = "if (C[at + 3] != 0xFF) {" },
    @{ Name = "segment-byte"; Old = "f.MaxSegment = Le16(C + at + 8);"; New = "f.MaxSegment = C[at + 8];" },
    @{ Name = "mac-string-zero"; Old = " || f.MacString == 0)"; New = ")" },
    @{ Name = "notify-out"; Old = "if (kind == 3 && (addr & 0x80)"; New = "if (kind == 3" },
    @{ Name = "size-unmasked"; Old = "max = (USHORT)(Le16(C + At + 4) & 0x07FF);"; New = "max = Le16(C + At + 4);" },
    @{ Name = "bulk-size-zero"; Old = "if (in != 0 && out != 0 && inMax != 0 && outMax != 0) {"; New = "if (in != 0 && out != 0) {" },
    @{ Name = "data-any-class"; Old = "C[at + 5] != RDCUTN_CLASS_DATA)"; New = "C[at + 5] == 0xFF)" },
    @{ Name = "total-past-data"; Old = "if (total > Length || total < 9) {"; New = "if (total < 9) {" },
    @{ Name = "chain-past-total"; Old = "C[at] > total - at)"; New = "C[at] > Length - at)" },
    @{ Name = "mac-group"; Old = "if (!any || (m[0] & 1)) {"; New = "if (!any) {" },
    @{ Name = "hex-lower"; Old = "return W - 'a' + 10;"; New = "return W - 'a';" },
    @{ Name = "notify-type"; Old = "Buffer[0] != RDCUTN_NOTIFY_TYPE)"; New = "Buffer[0] == 0x00)" },
    @{ Name = "link-unchanged"; Old = "if (c == L->Connected) {"; New = "if (c == 2) {" },
    @{ Name = "speed-wlength"; Old = " || Le16(Buffer + 6) < 8)"; New = ")" },
    @{ Name = "speed-zero"; Old = "if (down == 0 || down == L->DownBits) {"; New = "if (down == L->DownBits) {" },
    @{ Name = "speed-units"; Old = "return L->DownBits / 100;"; New = "return L->DownBits;" },
    @{ Name = "speed-floor"; Old = "if (L == 0 || L->DownBits < 100) {"; New = "if (L == 0) {" },
    @{ Name = "zlp-rule"; Old = "return (FrameLength % MaxPacket) == 0;"; New = "return FrameLength >= MaxPacket;" },
    @{ Name = "frame-header"; Old = "return Length >= RDCUTN_FRAME_HEADER && Length <= max;"; New = "return Length > RDCUTN_FRAME_HEADER && Length <= max;" },
    @{ Name = "segment-zero"; Old = "ULONG max = MaxSegment != 0 ? MaxSegment : RDCUTN_FRAME_MAX;"; New = "ULONG max = MaxSegment;" },
    @{ Name = "zlp-no-frame"; Old = "if (MaxPacket == 0 || FrameLength == 0) {"; New = "if (MaxPacket == 0) {" }
)

function Invoke-Quiet {
    # Runs a command block; its exit code.
    param([scriptblock]$Block, [string]$Log)
    $old = $ErrorActionPreference
    $ErrorActionPreference = "Continue"
    & $Block *> $Log
    $code = $LASTEXITCODE
    $ErrorActionPreference = $old
    return $code
}

function Build-Test {
    # The test with the part, or with the altered copy $Src in its place;
    # the image, or "".
    param([string]$Dir, [string]$Tool, [string[]]$Opt, [string]$Src = "")
    New-Item -ItemType Directory -Force -Path $Dir | Out-Null
    $exe = Join-Path $Dir "rdcutnpt.exe"
    $log = Join-Path $Dir "rdcutnpt.build.log"
    if (Test-Path -LiteralPath $exe) { Remove-Item -LiteralPath $exe -Force }
    if ($Src -eq "") { $Src = Join-Path $Part "rdcutnep.c" }
    $inc = @($Part, (Join-Path $Root "src\include"))
    if ($Tool -eq "cl") {
        $i = @($inc | ForEach-Object { "/I$_" })
        $code = Invoke-Quiet { Invoke-HostTestCl $exe /nologo /W4 /WX @Opt @i "/Fe$exe" "/Fo$Dir\" $Test $Src } $log
        if ($code -ne 0 -and (Test-CompilerFault $log)) {
            Write-Host ("{0}: compiler fault ({1}), built once more" -f $log, (Get-CompilerFault $log))
            $code = Invoke-Quiet { Invoke-HostTestCl $exe /nologo /W4 /WX @Opt @i "/Fe$exe" "/Fo$Dir\" $Test $Src } $log
        }
    } else {
        $i = @($inc | ForEach-Object { "-i=$_" })
        $code = Invoke-Quiet { Invoke-HostTestWcl $exe -zq -w3 -we -bt=nt @Opt @i "-fe=$exe" "-fo=$Dir\" $Test $Src } $log
    }
    if ($code -ne 0 -or -not (Test-Path -LiteralPath $exe) -or
        (Select-String -LiteralPath $log -Pattern "warning|Warning!" -Quiet)) {
        Get-Content -LiteralPath $log | Select-Object -First 15 | ForEach-Object { Write-Host "   $_" }
        return ""
    }
    return $exe
}

function Run-Test {
    param([string]$Exe)
    $e = $ErrorActionPreference
    $ErrorActionPreference = "Continue"
    $text = @(Invoke-HostTestImage $Exe 2>&1 | ForEach-Object { "$_" })
    $code = $LASTEXITCODE
    $ErrorActionPreference = $e
    return @{ Code = $code; Text = $text }
}

function Show-Leg {
    # One leg's result: its last line, and whether it passed.
    param([string]$Name, [string]$Exe)
    if ($Exe -eq "") { Write-Host "$Name`: BUILD FAILED"; return $false }
    $r = Run-Test $Exe
    $last = if ($r.Text.Count -gt 0) { $r.Text[$r.Text.Count - 1] } else { "" }
    foreach ($t in $r.Text) { if ($t -match "^FAIL: ") { Write-Host "   $t" } }
    Write-Host "$Name`: exit $($r.Code), $last"
    return ($r.Code -eq 0 -and $last -match ", 0 failures$")
}

$bad = $false
$oldEnv = @{}
foreach ($k in @("PATH", "INCLUDE", "LIB", "LIBPATH", "CL", "_CL_", "LINK", "_LINK_", "WCL386")) { $oldEnv[$k] = [Environment]::GetEnvironmentVariable($k) }
try {
    foreach ($k in @("LIBPATH", "CL", "_CL_", "LINK", "_LINK_", "WCL386")) { [Environment]::SetEnvironmentVariable($k, $null) }
    $env:PATH = "$m\VC98\BIN;$m\Common\MSDev98\Bin;$($oldEnv['PATH'])"
    $env:INCLUDE = "$m\VC98\INCLUDE"
    $env:LIB = "$m\VC98\LIB"
    $legs = @(@{ Name = "msvc6-c"; Opt = @("/MD", "/Za", "/Od") }, @{ Name = "msvc6-o2"; Opt = @("/MD", "/Za", "/O2") }, @{ Name = "msvc6-cpp"; Opt = @("/MD", "/TP", "/O2") })
    foreach ($l in $legs) {
        if (-not (Show-Leg $l.Name (Build-Test (Join-Path $Out $l.Name) "cl" $l.Opt))) { $bad = $true }
    }
    if (-not $NoMutants -and -not $bad) {
        $text = [System.IO.File]::ReadAllText((Join-Path $Part "rdcutnep.c"))
        # Each copy's verdict: "caught", else what went wrong (altpar.ps1).
        $verdicts = Invoke-AlteredCopies -Items $Mutants -Jobs $AltJobs -WorkDir (Join-Path $Out "altpar") -Body {
            param($mu)
            $at = $text.IndexOf($mu.Old, [System.StringComparison]::Ordinal)
            if ($at -lt 0 -or $text.IndexOf($mu.Old, $at + 1, [System.StringComparison]::Ordinal) -ge 0) {
                Write-Host "altered copy $($mu.Name): its fragment is not once in rdcutnep.c"
                return "not applied"
            }
            $dir = Join-Path $Out ("mutant-" + $mu.Name)
            New-Item -ItemType Directory -Force -Path $dir | Out-Null
            $src = Join-Path $dir "rdcutnep.c"
            [System.IO.File]::WriteAllText($src, $text.Substring(0, $at) + $mu.New + $text.Substring($at + $mu.Old.Length), (New-Object System.Text.ASCIIEncoding))
            $exe = Build-Test $dir "cl" @("/MD", "/Za", "/Od") $src
            if ($exe -eq "") { Write-Host "altered copy $($mu.Name): BUILD FAILED"; return "build failed" }
            $r = Run-Test $exe
            [System.IO.File]::WriteAllLines((Join-Path $dir "rdcutnpt.out"), [string[]]$r.Text)
            # Caught only by failed checks: exit 1, a FAIL line and the
            # summary with failures. A fault, or a run that stops before its
            # summary, is not a catch.
            $said = @($r.Text | Where-Object { $_ -match "^FAIL: " })
            $sum = @($r.Text | Where-Object { $_ -match "^\d+ checks, [1-9]\d* failures$" })
            if ($r.Code -eq 1 -and $said.Count -gt 0 -and $sum.Count -eq 1) { return "caught" }
            Write-Host "altered copy $($mu.Name): NOT CAUGHT (exit $($r.Code))"
            return "not caught"
        }
        $caught = @($verdicts | Where-Object { $_ -eq "caught" }).Count
        if ($caught -ne $Mutants.Count) { $bad = $true }
        Write-Host "altered copies: $caught of $($Mutants.Count) caught"
    }

    if (-not $env:WATCOM -or -not (Test-Path -LiteralPath $env:WATCOM)) {
        Write-Host "ow: NOT RUN (WATCOM)"
    } else {
        $bin = Join-Path $env:WATCOM "binnt64"
        if (-not (Test-Path -LiteralPath (Join-Path $bin "wcl386.exe"))) { $bin = Join-Path $env:WATCOM "binnt" }
        $env:PATH = "$bin;$($oldEnv['PATH'])"
        $env:INCLUDE = "$($env:WATCOM)\h;$($env:WATCOM)\h\nt"
        if (-not (Show-Leg "ow" (Build-Test (Join-Path $Out "ow") "wcl" @()))) { $bad = $true }
    }

    $w = $env:RDCU_WDK71
    if (-not $w -or -not (Test-Path -LiteralPath "$w\bin\x86\amd64\cl.exe")) {
        Write-Host "wdk71-amd64: NOT RUN (RDCU_WDK71)"
    } else {
        $env:PATH = "$w\bin\x86\amd64;$w\bin\x86;$($oldEnv['PATH'])"
        $env:INCLUDE = "$w\inc\crt;$w\inc\api"
        $env:LIB = "$w\lib\crt\amd64;$w\lib\win7\amd64"
        if (-not (Show-Leg "wdk71-amd64" (Build-Test (Join-Path $Out "wdk71-amd64") "cl" @("/MT", "/O2")))) { $bad = $true }
    }
} finally {
    foreach ($k in $oldEnv.Keys) { [Environment]::SetEnvironmentVariable($k, $oldEnv[$k]) }
}
if ($bad) { exit 1 }
exit 0
