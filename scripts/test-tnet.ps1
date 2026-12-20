# test-tnet.ps1 - the host test of the CDC-ECM test miniport's part with no
# system header (src\class\net\rdcutnet\rdcutnep.c; design record 0039,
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
if ($Out -eq "") { $Out = Join-Path $Root "out\tnet-test" }
$Out = Resolve-HostTestOut $Out
$Part = Join-Path $Root "src\class\net\rdcutnet"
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
    @{ Name = "zlp-no-frame"; Old = "if (MaxPacket == 0 || FrameLength == 0) {"; New = "if (MaxPacket == 0) {" },
    @{ Name = "data-endpoints-fixed"; Old = "f.DataEndpoints = C[at + 4];"; New = "f.DataEndpoints = 2;" },
    @{ Name = "notify-length-minimum"; Old = "ULONG length = 16;"; New = "ULONG length = 8;" },
    @{ Name = "notify-length-zero"; Old = "if (NotifyMax != 0) {"; New = "if (NotifyMax == 0) { return 0; } else {" },
    @{ Name = "notify-length-fixed"; Old = "length = ((length + NotifyMax - 1) / NotifyMax) * NotifyMax;"; New = "length = 16;" },
    @{ Name = "notify-length-round-down"; Old = "length = ((length + NotifyMax - 1) / NotifyMax) * NotifyMax;"; New = "length = NotifyMax >= length ? NotifyMax : (length / NotifyMax) * NotifyMax;" },
    @{ Name = "notify-length-no-cap"; Old = "return RDCUTN_NOTIFY_MAX;"; New = "return length;" },
    @{ Name = "gone-disconnected"; Old = "NtStatus == 0xC000009DUL"; New = "NtStatus == 0xC000009CUL" },
    @{ Name = "gone-removed"; Old = "NtStatus == 0xC00002B6UL"; New = "NtStatus == 0xC00002B5UL" },
    @{ Name = "gone-no-device"; Old = "NtStatus == 0xC000000EUL"; New = "NtStatus == 0xC000000FUL" },
    @{ Name = "gone-delete"; Old = "NtStatus == 0xC0000056UL"; New = "NtStatus == 0xC0000057UL" },
    @{ Name = "gone-usb"; Old = "UsbdStatus == 0xC0007000UL"; New = "UsbdStatus == 0xC0007001UL" },
    @{ Name = "gone-nt-cancel"; Old = "NtStatus == 0xC00002B6UL"; New = "NtStatus == 0xC00002B6UL || NtStatus == 0xC0000120UL" },
    @{ Name = "gone-usb-cancel"; Old = "UsbdStatus == 0xC0007000UL"; New = "UsbdStatus == 0xC0007000UL || UsbdStatus == 0xC0010000UL" },
    @{ Name = "no-response-is-stall"; Old = "UsbdStatus == 0xC0000005UL"; New = "UsbdStatus == 0xC0000004UL" },
    @{ Name = "retry-ignore-stop"; Old = "if (Stopping || RdcuTnStatusGone(NtStatus, UsbdStatus))"; New = "if (Stopping && RdcuTnStatusGone(NtStatus, UsbdStatus))" },
    @{ Name = "retry-stop-counts"; Old = "RdcuTnStatusGone(NtStatus, UsbdStatus)) {`r`n        return RDCUTN_RETRY_STOP;"; New = "RdcuTnStatusGone(NtStatus, UsbdStatus)) {`r`n        Retry->Rounds++; return RDCUTN_RETRY_STOP;" },
    @{ Name = "retry-join-counts"; Old = "return RDCUTN_RETRY_JOIN;`r`n    }`r`n    if (Retry->Rounds"; New = "Retry->Rounds++; return RDCUTN_RETRY_JOIN;`r`n    }`r`n    if (Retry->Rounds" },
    @{ Name = "retry-join-rearms"; Old = "return RDCUTN_RETRY_JOIN;`r`n    }`r`n    if (Retry->Rounds"; New = "return RDCUTN_RETRY_WAIT;`r`n    }`r`n    if (Retry->Rounds" },
    @{ Name = "retry-last-join"; Old = "if (Retry->Armed) {`r`n        return RDCUTN_RETRY_JOIN;`r`n    }`r`n    if (Retry->Rounds"; New = "if (Retry->Armed && Retry->Rounds < RDCUTN_RETRY_ROUNDS) {`r`n        return RDCUTN_RETRY_JOIN;`r`n    }`r`n    if (Retry->Rounds" },
    @{ Name = "retry-extra-round"; Old = "if (Retry->Rounds >= RDCUTN_RETRY_ROUNDS) {"; New = "if (Retry->Rounds > RDCUTN_RETRY_ROUNDS) {" },
    @{ Name = "retry-delay-stale"; Old = "*DelayMs = 0;`r`n    if (Stopping ||"; New = "*DelayMs = 10;`r`n    if (Stopping ||" },
    @{ Name = "retry-no-backoff"; Old = "delay = 10UL << Retry->Rounds;"; New = "delay = 10UL + Retry->Rounds;" },
    @{ Name = "retry-no-delay-cap"; Old = "delay > 1000 ? 1000 : delay"; New = "delay" },
    @{ Name = "retry-fires-armed"; Old = "Retry->Armed = 0;"; New = "Retry->Armed = 1;" },
    @{ Name = "retry-success-keeps-rounds"; Old = "Retry->Rounds = 0;"; New = "Retry->Rounds = 1;" },
    @{ Name = "retry-success-disarms"; Old = "Retry->Rounds = 0;"; New = "Retry->Rounds = 0; Retry->Armed = 0;" },
    @{ Name = "retry-hang-late"; Old = "Retry->Rounds >= RDCUTN_RETRY_HANG_ROUNDS"; New = "Retry->Rounds > RDCUTN_RETRY_HANG_ROUNDS" },
    @{ Name = "retry-reset-keeps-rounds"; Old = "RdcuTnRetrySuccess(Retry);"; New = "(void)Retry;" },
    @{ Name = "retry-reset-keeps-armed"; Old = "RdcuTnRetryFired(Retry);"; New = "(void)Retry;" },
    @{ Name = "reset-self-unbounded"; Old = "if (!Host && RdcuTnResetGaveUp(R)) {"; New = "if (!Host && R->Fails == 255) {" },
    @{ Name = "reset-host-bounded"; Old = "if (!Host && RdcuTnResetGaveUp(R)) {"; New = "(void)Host; if (RdcuTnResetGaveUp(R)) {" },
    @{ Name = "reset-refusal-counts"; Old = "if (!Host && RdcuTnResetGaveUp(R)) {`r`n        return 0;"; New = "if (!Host && RdcuTnResetGaveUp(R)) {`r`n        R->Fails++; return 0;" },
    @{ Name = "reset-attempt-not-counted"; Old = "R->Fails++;"; New = "R->Fails = 0;" },
    @{ Name = "reset-count-wraps"; Old = "if (R->Fails < 255) {`r`n        R->Fails++;`r`n    }"; New = "R->Fails++;" },
    @{ Name = "reset-good-keeps-count"; Old = "R->Fails = 0;"; New = "(void)R;" },
    @{ Name = "reset-limit-late"; Old = "return R->Fails >= RDCUTN_RESET_MAX;"; New = "return R->Fails > RDCUTN_RESET_MAX;" },
    @{ Name = "nomem-ignore-stop"; Old = "if (Stopping) {"; New = "if (Stopping && !Retry->Armed) {" },
    @{ Name = "nomem-does-not-join"; Old = "return RDCUTN_RETRY_JOIN;`r`n    }`r`n    Retry->Armed"; New = "return RDCUTN_RETRY_WAIT;`r`n    }`r`n    Retry->Armed" },
    @{ Name = "nomem-delay-stale"; Old = "*DelayMs = 0;`r`n    if (Stopping)"; New = "*DelayMs = 10;`r`n    if (Stopping)" },
    @{ Name = "nomem-wait-counts"; Old = "*DelayMs = RDCUTN_NOMEM_MS;"; New = "Retry->Rounds++; *DelayMs = RDCUTN_NOMEM_MS;" },
    @{ Name = "nomem-refuses-exhausted"; Old = "*DelayMs = 0;`r`n    if (Stopping)"; New = "*DelayMs = 0;`r`n    if (Retry->Rounds >= RDCUTN_RETRY_ROUNDS) { return RDCUTN_RETRY_DEAD; }`r`n    if (Stopping)" },
    @{ Name = "nomem-no-arm"; Old = "Retry->Armed = 1;`r`n    *DelayMs = RDCUTN_NOMEM_MS;"; New = "*DelayMs = RDCUTN_NOMEM_MS;" },
    @{ Name = "nomem-short-delay"; Old = "*DelayMs = RDCUTN_NOMEM_MS;"; New = "*DelayMs = 10;" },
    @{ Name = "watch-counts-idle"; Old = "Seq == 0 || Seq != W->Seq"; New = "Seq != W->Seq" },
    @{ Name = "watch-ignores-new-seq"; Old = "Seq == 0 || Seq != W->Seq"; New = "Seq == 0" },
    @{ Name = "watch-keeps-time"; Old = "W->Ms = 0;"; New = "W->Ms = AddMs;" },
    @{ Name = "watch-keeps-cancelled"; Old = "W->Cancelled = 0;"; New = "W->Cancelled = 1;" },
    @{ Name = "watch-time-wraps"; Old = "W->Ms = AddMs > maxMs - W->Ms ? maxMs : W->Ms + AddMs;"; New = "(void)maxMs; W->Ms += AddMs;" },
    @{ Name = "watch-cancel-late"; Old = "W->Ms >= RDCUTN_STUCK_MS"; New = "W->Ms > RDCUTN_STUCK_MS" },
    @{ Name = "watch-cancel-repeats"; Old = " && !W->Cancelled"; New = "" },
    @{ Name = "watch-giveup-missing"; Old = "return RDCUTN_WATCH_GIVEUP;"; New = "return RDCUTN_WATCH_NONE;" },
    @{ Name = "watch-giveup-late"; Old = "W->Ms >= RDCUTN_GIVEUP_MS"; New = "W->Ms > RDCUTN_GIVEUP_MS" },
    @{ Name = "watch-giveup-once"; Old = "W->Ms >= RDCUTN_GIVEUP_MS"; New = "W->Ms == RDCUTN_GIVEUP_MS" }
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
    $text = @(Invoke-SuiteTestImage $Exe 2>&1 | ForEach-Object { "$_" })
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
