# test-uac1.ps1 - the host test of the test set's uac1 (src\test\audio; design
# record 0015, section 5.6; roadmap question 235): the USB Audio 1.0 parser,
# its model and the shared code it runs on, built as the driver builds them
# (UAC_V1) with MSVC 6.0, as usb-wdm-free's src/audio/uac1/test.cmd builds it
# (/W4 /WX /MD, once /Od and once /O2), and run on the build host.
#
#   powershell -NoProfile -ExecutionPolicy Bypass -File scripts\test-uac1.ps1
#       [-WdmFreeDir <usb-wdm-free clone>] [-BuiltIn] [-NoMutants] [-AlterJobs <n>] [-Rebuild] [-Out <dir>]
#
# The three captured descriptor files it reads are not tracked here. They
# are read from a clone of usb-wdm-free (-WdmFreeDir, else RDCU_WDMFREE, else
# ..\usb-wdm-free beside this repository), from its working tree's
# src\audio\uac1\testdata, and each is held to the SHA-256 of its blob at
# commit 8f8ad83c33aa0f3f916b4b37bfa3caf1bdbee30b before it is used: one that
# is missing or differs fails the run. -BuiltIn runs the built-in layouts
# alone and reads no clone.
#
# Then the deliberately broken copies: each mutant below is one source file
# with one fragment replaced, built /Od and run the same way; each must fail.
# A fragment that is not in its file once fails the run. -NoMutants skips
# them.
#
# Every test is built at every run. Exit 0 when each test built with no
# warning and passed, and every mutant was caught; 1 otherwise.
#
# Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.

[CmdletBinding()]
param(
    [switch]$Rebuild, # This suite always rebuilds.
    [string]$WdmFreeDir = "",
    [switch]$BuiltIn,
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
if ($Out -eq "") { $Out = Join-Path $Root "out\uac1-test" }
# A full path: the altered copies run in working folders of their own (altpar.ps1).
$Out = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Out)
$Uac1 = Join-Path $Root "src\test\audio\uac1"
$Common = Join-Path $Root "src\test\audio\common"

$m = $env:RDCU_MSVC6
if (-not $m) { Write-Host "test-uac1.ps1: RDCU_MSVC6 not set"; exit 1 }
if (-not (Test-Path -LiteralPath "$m\VC98\BIN\CL.EXE")) { Write-Host "test-uac1.ps1: no MSVC 6.0 at $m"; exit 1 }

$Captures = @(
    @{ Name = "brio100.bin";  Sha = "4c6975d2262f3267ccd639c23a0843c4c101f71ea99d6c3768d6eb8d14d7eeb7" },
    @{ Name = "logi0a64.bin"; Sha = "74cb6143c1983c29ffbe04adfd88c6233bed0c40a1d460b7631da72b280f5208" },
    @{ Name = "play2.bin";    Sha = "fbc200d75b2f552fdb3b34ae83cb4c739fee471d4fa6dae92f1924d6682c72df" }
)
$TestArgs = @()
if (-not $BuiltIn) {
    if ($WdmFreeDir -eq "") { $WdmFreeDir = $env:RDCU_WDMFREE }
    if (-not $WdmFreeDir) { $WdmFreeDir = Join-Path $Root "..\usb-wdm-free" }
    foreach ($c in $Captures) {
        $p = Join-Path $WdmFreeDir ("src\audio\uac1\testdata\" + $c.Name)
        if (-not (Test-Path -LiteralPath $p -PathType Leaf)) {
            Write-Host "test-uac1.ps1: no $($c.Name) in the usb-wdm-free clone (-WdmFreeDir, RDCU_WDMFREE; -BuiltIn runs without it)"
            exit 1
        }
        if ((Get-FileHash -Algorithm SHA256 -LiteralPath $p).Hash.ToLowerInvariant() -ne $c.Sha) {
            Write-Host "test-uac1.ps1: $($c.Name) is not the file of usb-wdm-free's 8f8ad83 (SHA-256 differs)"
            exit 1
        }
        $TestArgs += (Resolve-Path -LiteralPath $p).Path
    }
    Write-Host "captures: $($TestArgs.Count) files, each with the SHA-256 of its blob at 8f8ad83"
}

# The sources of usb-wdm-free's test.cmd, by folder.
$Sources = @("uac1\uac1desc.c", "uac1\uacfmt.c", "uac1\uac1model.c", "common\uacplan.c", "common\uacvol.c",
             "common\uacctl.c", "common\uacrate.c", "common\uacdesc.c", "common\uacconv.c")

# Each mutant: a name, the rule it breaks, its file, the fragment and its replacement.
$Mutants = @(
    @{ Name = "sync-bits"; Rule = "the synchronization type read from the transfer type's bits"; File = "uac1\uac1desc.c";
       Old = "a->Sync = (unsigned char)((e->Attributes >> 2) & 3);"; New = "a->Sync = (unsigned char)(e->Attributes & 3);" },
    @{ Name = "async-refused"; Rule = "an asynchronous sink refused with its feedback endpoint"; File = "uac1\uac1desc.c";
       Old = "a->Sync == UAC_SYNC_ASYNC && sync == 2) goto skip;"; New = "a->Sync == UAC_SYNC_ASYNC) goto skip;" },
    @{ Name = "mpo-async"; Rule = "a MaxPacketsOnly asynchronous source taken"; File = "uac1\uac1desc.c";
       Old = "(a->Sync == UAC_SYNC_ASYNC || (a->FormatTag"; New = "((a->FormatTag" },
    @{ Name = "feedback-dropped"; Rule = "the feedback endpoint left out of the model"; File = "uac1\uac1model.c";
       Old = "o->FeedbackEndpoint = a->SyncEndpoint;"; New = "o->FeedbackEndpoint = 0;" },
    @{ Name = "selector-first"; Rule = "a selector's inputs that disagree given the first's layout"; File = "uac1\uac1model.c";
       Old = "if (c != first) return 0;"; New = "" },
    @{ Name = "adaptive-synch"; Rule = "an adaptive source refused for its synch endpoint"; File = "uac1\uac1desc.c";
       Old = "(a->Capture ? a->Sync != UAC_SYNC_ADAPTIVE : a->Sync"; New = "(a->Capture ? 1 : a->Sync" },
    @{ Name = "ff-scale"; Rule = "the synch value scaled as at High Speed"; File = "common\uacconv.c";
       Old = "(rate * 2048UL + 62UL) / 125UL;"; New = "(rate * 1024UL + 62UL) / 125UL;" },
    @{ Name = "mpo-owed"; Rule = "the frames given not taken from the frames owed"; File = "common\uacconv.c";
       Old = "c->Owed -= (long)n;"; New = "" },
    @{ Name = "feedback-scale"; Rule = "a 10.14 feedback value not scaled to 16.16"; File = "common\uacrate.c";
       Old = "else value <<= 2;"; New = "else value <<= 1;" }
)

function Build-Uac1 {
    # Builds the test in $Dir with $Opt; $Replaced is a source's relative path
    # and $With its altered copy. Returns the image's path, or "" on a failure.
    param([string]$Dir, [string]$Opt, [string]$Replaced = "", [string]$With = "")
    New-Item -ItemType Directory -Force -Path $Dir | Out-Null
    $exe = Join-Path $Dir "rdcuuac1t.exe"
    $log = Join-Path $Dir "rdcuuac1t.build.log"
    if (Test-Path -LiteralPath $exe) { Remove-Item -LiteralPath $exe -Force }
    $srcs = @("$Root\tests\host\rdcuuac1t.c")
    foreach ($s in $Sources) { if ($s -eq $Replaced) { $srcs += $With } else { $srcs += "$Root\src\test\audio\$s" } }
    $old = $ErrorActionPreference
    $ErrorActionPreference = "Continue"
    Invoke-HostTestCl $exe /nologo /W4 /WX /MD $Opt /DUAC_V1=1 "/I$Uac1" "/I$Common" "/Fe$exe" "/Fo$Dir\" @srcs *> $log; if ($LASTEXITCODE -ne 0 -and (Test-CompilerFault $log)) { Write-Host ("{0}: compiler fault ({1}), built once more" -f $log, (Get-CompilerFault $log)); Invoke-HostTestCl $exe /nologo /W4 /WX /MD $Opt /DUAC_V1=1 "/I$Uac1" "/I$Common" "/Fe$exe" "/Fo$Dir\" @srcs *> $log }
    $code = $LASTEXITCODE
    $ErrorActionPreference = $old
    if ($code -ne 0 -or -not (Test-Path -LiteralPath $exe) -or
        (Select-String -LiteralPath $log -Pattern "warning|Warning!" -Quiet)) {
        Get-Content -LiteralPath $log | Where-Object { $_ -match "error|warning" } | Select-Object -First 15 | ForEach-Object { Write-Host "   $_" }
        return ""
    }
    return $exe
}

$bad = $false
$oldEnv = @{}
foreach ($k in @("PATH", "INCLUDE", "LIB", "LIBPATH", "CL", "_CL_", "LINK", "_LINK_")) { $oldEnv[$k] = [Environment]::GetEnvironmentVariable($k) }
try {
    foreach ($k in @("LIBPATH", "CL", "_CL_", "LINK", "_LINK_")) { [Environment]::SetEnvironmentVariable($k, $null) }
    $env:PATH = "$m\VC98\BIN;$m\Common\MSDev98\Bin;$($oldEnv['PATH'])"
    $env:INCLUDE = "$m\VC98\INCLUDE"
    $env:LIB = "$m\VC98\LIB"
    foreach ($opt in @("Od", "O2")) {
        $exe = Build-Uac1 (Join-Path $Out $opt) "/$opt"
        if ($exe -eq "") { Write-Host "msvc6 rdcuuac1t /$opt`: BUILD FAILED"; $bad = $true; continue }
        $ErrorActionPreference = "Continue"
        $text = @(Invoke-SuiteTestImage $exe @TestArgs 2>&1 | ForEach-Object { "$_" }); $rc = $LASTEXITCODE
        $ErrorActionPreference = "Stop"
        $text | ForEach-Object { Write-Host "   $_" }
        Write-Host ("msvc6 rdcuuac1t /{0}: exit {1}" -f $opt, $rc)
        if ($rc -ne 0 -or ($text -join "`n") -notmatch "PASS rdcuuac1t") { $bad = $true }
    }
    if (-not $NoMutants -and -not $bad) {
        # Each copy's verdict: "caught", else what went wrong (altpar.ps1).
        $verdicts = Invoke-AlteredCopies -Items $Mutants -Jobs $AltJobs -WorkDir (Join-Path $Out "altpar") -Body {
            param($mu)
            $text = [System.IO.File]::ReadAllText("$Root\src\test\audio\$($mu.File)")
            $at = $text.IndexOf($mu.Old, [System.StringComparison]::Ordinal)
            if ($at -lt 0 -or $text.IndexOf($mu.Old, $at + 1, [System.StringComparison]::Ordinal) -ge 0) {
                Write-Host "mutant $($mu.Name): its fragment is not in $($mu.File) once"
                return "not applied"
            }
            $text = $text.Substring(0, $at) + $mu.New + $text.Substring($at + $mu.Old.Length)
            $dir = Join-Path $Out ("mutant-" + $mu.Name)
            New-Item -ItemType Directory -Force -Path $dir | Out-Null
            $copy = Join-Path $dir (Split-Path -Leaf $mu.File)
            [System.IO.File]::WriteAllText($copy, $text, (New-Object System.Text.ASCIIEncoding))
            $exe = Build-Uac1 $dir "/Od" $mu.File $copy
            if ($exe -eq "") { Write-Host "mutant $($mu.Name): BUILD FAILED"; return "build failed" }
            $ErrorActionPreference = "Continue"
            $mout = @(Invoke-SuiteTestImage $exe @TestArgs 2>&1 | ForEach-Object { "$_" }); $rc = $LASTEXITCODE
            $ErrorActionPreference = "Stop"
            $said = @($mout | Where-Object { $_ -match "^FAIL line" })
            if ($rc -eq 0 -or $said.Count -eq 0) {
                Write-Host "mutant $($mu.Name) ($($mu.Rule)): NOT CAUGHT, exit $rc"
                return "not caught"
            }
            Write-Host "mutant $($mu.Name) ($($mu.Rule)): caught, $($said[0])"
            return "caught"
        }
        $caught = @($verdicts | Where-Object { $_ -eq "caught" }).Count
        if ($caught -ne $Mutants.Count) { $bad = $true }
        Write-Host "mutants: $caught of $($Mutants.Count) caught"
    }
} finally {
    foreach ($k in $oldEnv.Keys) { [Environment]::SetEnvironmentVariable($k, $oldEnv[$k]) }
}
if ($bad) { exit 1 }
exit 0
