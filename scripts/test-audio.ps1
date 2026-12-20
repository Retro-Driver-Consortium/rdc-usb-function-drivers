# test-audio.ps1 - the host tests of the audio vectors and of the merged audio
# core (design record 0017, sections 4 and 5; roadmap tasks 7.6 and 7.8), built
# and run on the build host as console programs with each compiler's own C
# library (a host test is not driver code), no device and no emulator:
#
#   msvc6-Od, msvc6-O2    MSVC 6.0 (RDCU_MSVC6), x86, /W4 /WX /MD
#   ow                    Open Watcom 2's wcl386 (WATCOM), x86, -w3 -we
#
#   powershell -NoProfile -ExecutionPolicy Bypass -File scripts\test-audio.ps1
#       [-Compiler msvc6-Od,msvc6-O2,ow] [-Part base,core,tests,plan,codegen,mutants]
#       [-WdmFreeDir <usb-wdm-free clone>]
#       [-Out <dir>] [-Rebuild] [-AlterJobs <n>]
#
# The parts (with only ow, a full part list omits codegen):
#
#   base     the vectors on usb-wdm-free's shared files in src\test\audio
#            (tests\host\rdcuaubt.c), for USB Audio 2.0 and with UAC_V1 for 1.0.
#            The clock vectors (tests\host\rdcuaubc.c) on the walk's lines
#            copied unchanged from the repository's src\test\audio\common\uacusb.c
#            after tests\host\rdcuaubk.h. The SHA-256 pin covers the file with
#            the two BOOLEAN casts recorded in the uac1 arrival map.
#   core     the vectors on the merged core (tests\host\rdcuauvt.c), held to
#            the expected results in record 0017, and those of the modules
#            written here (tests\host\rdcuauvn.c, rdcuauvm.c, rdcuauv3.c); and
#            those of WINUSB 1.4-pre's engine and synthesizer as they arrived
#            and of the glue of question 218 (tests\host\rdcuaute.c,
#            rdcuauts.c, rdcuautg.c)
#   tests    the host tests carried from usb-wdm-free (its uac2's and uac1's)
#            on the core's modules (src\class\audio). The captured sets come
#            from tests\host\captured; the headset's set and the recorded
#            levels are read from a usb-wdm-free clone by SHA-256
#
#   plan     task 7.1's list read against the suites of tasks 7.8 and 7.9:
#            what those do not read (tests\host\rdcuautq.c) - the topology
#            and streaming alternates of alc4080 and cx31993m, the sample
#            rate request after an alternate is picked, the feedback format
#            a captured endpoint carries, and one second of packets at an
#            asynchronous and at an adaptive endpoint
#
#   codegen  every module compiled with MSVC 6.0 at /O1, /O2 and /Ox, its listing
#            read for an unsigned compare whose answer is constant, the fault
#            this compiler makes in a loop of tests\host\rdcuautk.c (the
#            control: the check must find it there), and the fault reproduced by
#            tests\host\rdcuauto.c, which must pass at /Od and fail at /O2.
#            A smaller part list containing codegen requires an MSVC 6.0 compiler.
#
#   mutants  each deliberately broken copy of audio-mutants.ps1 built with the
#            first compiler asked for (/WX or -we) and run by the program it
#            names, which must fail. A warning fails the build and earns no catch.
#
# Exit 0 when every program asked for built with no warning and passed; 1
# otherwise.
#
# Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.

[CmdletBinding()]
param(
    [string[]]$Compiler = @("msvc6-Od", "msvc6-O2", "ow"),
    [string[]]$Part = @("base", "core", "tests", "plan", "codegen", "mutants"),
    [string]$WdmFreeDir = "",
    [switch]$Rebuild,
    [string]$Out = "",
    [int]$AlterJobs = 0,
    [ValidateRange(1, 2000000)][int]$TimeoutSec = 300,
    [ValidateRange(0, 2000000)][int]$MutantTimeoutSec = 0
)

$ErrorActionPreference = "Stop"
Set-StrictMode -Version 2.0
# A list given through -File comes as one string: split it, then check it.
$AllCompilers = @("msvc6-Od", "msvc6-O2", "ow")
$AllParts = @("base", "core", "tests", "plan", "codegen", "mutants")
$Compiler = @($Compiler | ForEach-Object { $_ -split "," } | Where-Object { $_ -ne "" })
$Part = @($Part | ForEach-Object { $_ -split "," } | Where-Object { $_ -ne "" })
foreach ($x in $Compiler) { if ($AllCompilers -cnotcontains $x) { Write-Host "test-audio.ps1: no compiler '$x' ($($AllCompilers -join ', '))"; exit 1 } }
foreach ($x in $Part) { if ($AllParts -cnotcontains $x) { Write-Host "test-audio.ps1: no part '$x' ($($AllParts -join ', '))"; exit 1 } }
if ($Compiler.Count -eq 0 -or $Part.Count -eq 0) { Write-Host "test-audio.ps1: no compiler or no part"; exit 1 }
. (Join-Path $PSScriptRoot "review.ps1")
$Compiler = Select-ReviewCompiler $Compiler $PSBoundParameters.ContainsKey("Compiler")
if ($Part -contains "codegen" -and -not ($Compiler -like "msvc6*")) {
    $missingParts = @($AllParts | Where-Object { $Part -notcontains $_ })
    if ($missingParts.Count -gt 0) {
        Write-Host "test-audio.ps1: codegen requires MSVC 6.0 when selecting a subset of parts"
        exit 1
    }
    Write-Host "codegen: skipped (Open Watcom only)"
    $Part = @($Part | Where-Object { $_ -ne "codegen" })
}
$Ran = @{}
foreach ($x in $Part) { $Ran[$x] = 0 }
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
. (Join-Path $PSScriptRoot "testcache.ps1")
if ($Out -eq "") { $Out = Join-Path $Root "out\audio-test" }
$Out = Resolve-HostTestOut $Out
$H = "$Root\tests\host"
$WatchRefs = Join-Path $H "rdcuauwk.h"
$C = "$Root\src\test\audio\common"
$U1 = "$Root\src\test\audio\uac1"
$Captured = "$H\captured"

# Each program: its part, its sources, its include folders, its defines, its
# arguments, and the compilers it is for ("" every one asked for).
$Programs = New-Object System.Collections.Generic.List[object]
function Add-Program {
    param([string]$Name, [string]$In, [string[]]$Sources, [string[]]$Includes, [string[]]$Defines = @(),
          [string[]]$Arguments = @(), [string]$Only = "", [string]$Pass = "PASS ")
    $Programs.Add(@{ Name = $Name; Part = $In; Sources = $Sources; Includes = $Includes; Defines = $Defines;
                     Arguments = $Arguments; Only = $Only; Pass = $Pass }) | Out-Null
}

$UCommon = @("uacdesc.c", "uacplan.c", "uacrate.c", "uacvol.c", "uacctl.c", "uacconv.c" | ForEach-Object { "$C\$_" })
Add-Program "rdcuaubt-2" "base" (@("$H\rdcuaubt.c", "$H\rdcuauvx.c") + $UCommon) @($C, $U1, $H) @() @($Captured)
Add-Program "rdcuaubt-1" "base" (@("$H\rdcuaubt.c", "$H\rdcuauvx.c", "$U1\uac1desc.c", "$U1\uacfmt.c", "$U1\uac1model.c") + $UCommon) `
    @($C, $U1, $H) @("UAC_V1=1") @($Captured)

# Copy the USB Audio 2.0 clock walk from the repository's uacusb.c (task 7.6)
# with the two BOOLEAN casts recorded in the uac1 arrival map. Each range
# keeps the file's line numbers through #line. The ranges: CLAIMS and WALK_VISITS,
# CLAIM, UAC_DEV, Word32 to TerminalClock, UacUsbRates, PathClaims to
# ReleasePath, SetClock.
$WalkFile = "$C\uacusb.c"
$WalkHash = "c637912aba2a5a0a2a795df9fa7d88b08841a82fb14fd4d81607b535aa5f8894"
$WalkRanges = @(@(32, 33), @(182, 182), @(197, 212), @(578, 789), @(812, 843), @(938, 1038), @(1093, 1162))
if ((Get-FileHash -Algorithm SHA256 -LiteralPath $WalkFile).Hash.ToLowerInvariant() -ne $WalkHash) {
    Write-Host "test-audio.ps1: src\test\audio\common\uacusb.c is not the file its clock ranges were read from"
    exit 1
}
$WalkDir = Join-Path $Out "base-clock"
New-Item -ItemType Directory -Force -Path $WalkDir | Out-Null
$walkLines = [System.IO.File]::ReadAllLines($WalkFile)
$walk = New-Object System.Text.StringBuilder
[void]$walk.Append("/* The clock walk of src/test/audio/common/uacusb.c, written by test-audio.ps1. */`r`n")
foreach ($r in $WalkRanges) {
    [void]$walk.Append("#line $($r[0]) `"uacusb.c`"`r`n")
    for ($i = $r[0]; $i -le $r[1]; $i++) { [void]$walk.Append($walkLines[$i - 1] + "`r`n") }
}
$WalkUnit = Join-Path $WalkDir "rdcuaucl.c"
[System.IO.File]::WriteAllText($WalkUnit, $walk.ToString(), (New-Object System.Text.ASCIIEncoding))
Add-Program "rdcuaubc" "base" @("$H\rdcuaubc.c", "$H\rdcuauvx.c", "$C\uacdesc.c") @($C, $H, $WalkDir) @() @($Captured)

# The core's sources (src\class\audio) and the tests carried from usb-wdm-free.
$S = "$Root\src\class\audio"
function Core { param([string[]]$Names) return @($Names | ForEach-Object { "$S\$_" }) }

# The captured sets as bytes, for the tests that read a file.
$Bytes = Join-Path $Out "captured"
New-Item -ItemType Directory -Force -Path $Bytes | Out-Null
foreach ($f in @(Get-ChildItem -LiteralPath $Captured -Filter "*.hex")) {
    $words = @(([System.IO.File]::ReadAllText($f.FullName)) -split "\s+" | Where-Object { $_ -ne "" })
    $data = New-Object byte[] $words.Count
    for ($i = 0; $i -lt $words.Count; $i++) { $data[$i] = [Convert]::ToByte($words[$i], 16) }
    [System.IO.File]::WriteAllBytes((Join-Path $Bytes ($f.BaseName + ".bin")), $data)
}

# Read from a usb-wdm-free clone, not tracked here: the headset's set (question
# 356: left to a later choice) and the level recordings of its simulated
# devices (never the cx31993m ones; question 384). Each is its blob, written by
# git, so a checkout's line endings do not matter, and held to its SHA-256.
$Clone = [ordered]@{
    "uac1\testdata\logi0a64.bin" = @("b367295f01f5890ac662ca4b7edcb3256f9c61ab", "74cb6143c1983c29ffbe04adfd88c6233bed0c40a1d460b7631da72b280f5208")
    "uac2\testdata\sbx4\config0.bin" = @("349fe7983b348083f66192e9fdf02562723bfc9e", "89f0b2b70a9be2ddfd9bacb587db7426b8ac5d14727f7e42b6b21111fdafa7e7")
    "uac2\testdata\levels\hs24-above0.lvl" = @("c907e18cab000f895e3802cee2bc6496363e033a", "545b9c10149948b77620ef7a9bdbdef7c02c07893aa2243e5558c4702e287159")
    "uac2\testdata\levels\hs24-channels.bin" = @("c97b3a43c3413e0122121f73baf36277d2e0a5a0", "0d5ffa25fc383a380dea715ff17792272b1f86f237d2a02b5263e2e1c698462f")
    "uac2\testdata\levels\hs24-channels.lvl" = @("2bc46e6d7cbff3144899b0fd7483469dbebe99a9", "9e2bf41008a6f5bd3a9ada310cd357d0e0718edb610c5d11c57d120e433a5a9c")
    "uac2\testdata\levels\hs24-full.bin" = @("138c92138f39cf0e3081593ac46ee51f44744c0f", "1d4d29723f957bd653cfec5cef220170331248837a068c5aba978535e529cdf2")
    "uac2\testdata\levels\hs24-full.lvl" = @("3df71cde6f365c77cf8780d4e8ec38fe719f18bc", "7cfed099c075f590a5bfb240d775e0158827339cd61115889011308d027c7cde")
    "uac2\testdata\levels\hs24-master.bin" = @("27edc03121b538b5d0fba34a0293328fb6ef1e17", "be5722dac84f66b7d0f8ca42c482c45ea999e04b070be0356c26d73d8533ec03")
    "uac2\testdata\levels\hs24-master.lvl" = @("56e4e41bb705dbe7ba16f15b9211e874c614143b", "4bbfb6a3e55a8dd7fb880287ed78b353713c29c7adc1a326a3e7bb04e9bc3705")
    "uac2\testdata\levels\hs24-stall.lvl" = @("3a3f9172876a86970f4c2a20582839303071629e", "b98c3e1536cc81ca9021d5a6024ff1220a5240739cdd1ef44230ffbc445f4b02")
    "uac2\testdata\levels\x4full.lvl" = @("4f2c548b9445293b6feb74f3edd071000b92d356", "4cf298c2a4a9d559cd3ceaf4d6f8aaa46cebf69ce3a7a003349755daf1511793")
}
function Copy-GitBlob([string]$Repo, [string]$Blob, [string]$To) {
    # Writes the blob's bytes to $To; returns git's exit code.
    $git = (Get-Command git -CommandType Application | Select-Object -First 1).Source
    $run = Invoke-BoundedHostProgram $git @("-C", $Repo, "cat-file", "blob", $Blob) $TimeoutSec -BinaryOutput $To
    if ($run.TimedOut -or -not $run.Stopped) { throw "Reading git blob $Blob did not finish. See $($run.Err)." }
    if ($run.Code -eq 0) { Remove-Item -LiteralPath $run.Err }
    return $run.Code
}
if ($WdmFreeDir -eq "") { $WdmFreeDir = $env:RDCU_WDMFREE }
if (-not $WdmFreeDir) { $WdmFreeDir = Join-Path $Root "..\usb-wdm-free" }
$FromClone = Join-Path $Out "clone"
if ($Part -contains "tests") {
    foreach ($f in $Clone.Keys) {
        $p = Join-Path $FromClone $f
        New-Item -ItemType Directory -Force -Path (Split-Path -Parent $p) | Out-Null
        # git is started directly (no shell, so a % in the clone's path stays as written) and its standard
        # output is copied as bytes; PowerShell's own redirection would not keep them.
        $gitExit = Copy-GitBlob $WdmFreeDir $Clone[$f][0] $p
        if ($gitExit -ne 0 -or (Get-FileHash -Algorithm SHA256 -LiteralPath $p).Hash.ToLowerInvariant() -ne $Clone[$f][1]) {
            Write-Host "test-audio.ps1: no blob of $f at 8f8ad83 in the usb-wdm-free clone (-WdmFreeDir, RDCU_WDMFREE)"
            exit 1
        }
    }
}
$Logi = Join-Path $FromClone "uac1\testdata\logi0a64.bin"
$Levels = Join-Path $FromClone "uac2\testdata\levels"
$Lvl = @($Levels, "hs24-full.lvl", "hs24-master.lvl", "hs24-channels.lvl", "x4full.lvl", "hs24-stall.lvl", "hs24-above0.lvl")
$Model = @("rdcuaudd.c", "rdcuaupl.c", "rdcuaucv.c", "rdcuauvo.c", "rdcuauct.c")
$One = @("rdcuaud1.c", "rdcuaum1.c", "rdcuaufm.c")
$T = @($S, $H)
$CodegenDefines = @()
# The engine and the synthesizer of WINUSB 1.4-pre as they arrived, and the
# glue of question 218 (tasks 7.1, 7.3 and 7.4; record 0017, section 10).
$Engine = @("rdcuauen.c", "rdcuausy.c")
Add-Program "rdcuaute" "core" (@("$H\rdcuaute.c") + (Core $Engine)) $T
Add-Program "rdcuauts" "core" (@("$H\rdcuauts.c") + (Core $Engine)) $T
Add-Program "rdcuautg" "core" (@("$H\rdcuautg.c") + (Core (@("rdcuaugl.c") + $Engine))) $T
Add-Program "rdcuauvt" "core" (@("$H\rdcuauvt.c", "$H\rdcuauvx.c") + (Core (@("rdcuauck.c", "rdcuaudv.c", "rdcuaucp.c", "rdcuaura.c") + $Model + $One))) $T @() @($Captured)
Add-Program "rdcuauvn" "core" (@("$H\rdcuauvn.c", "$H\rdcuauvx.c") + (Core (@("rdcuaudv.c", "rdcuaura.c", "rdcuaufb.c", "rdcuauim.c") + $Model + $One))) $T @() @($Captured)
Add-Program "rdcuauvm" "core" (@("$H\rdcuauvm.c", "$H\rdcuauvx.c") + (Core (@("rdcuauvq.c", "rdcuauca.c", "rdcuaupc.c", "rdcuaucp.c") + $Model))) $T @() @($Captured)
Add-Program "rdcuauv3" "core" (@("$H\rdcuauv3.c", "$H\rdcuauvx.c") + (Core (@("rdcuaud3.c", "rdcuauck.c", "rdcuaudv.c", "rdcuauim.c", "rdcuaucp.c", "rdcuaura.c") + $Model + $One))) $T @() @($Captured)
Add-Program "rdcuautd" "tests" (@("$H\rdcuautd.c") + (Core $Model)) $T @() @("$Bytes\sbx4-config0.bin", "$Bytes\sbx4-xpconf.bin")
Add-Program "rdcuautv" "tests" (@("$H\rdcuautv.c") + (Core $Model)) $T @() @("$Bytes\sbx4-config0.bin")
Add-Program "rdcuautr" "tests" (@("$H\rdcuautr.c", "$H\rdcuauwk.c") + (Core @("rdcuaura.c"))) $T
Add-Program "rdcuautw" "tests" @("$H\rdcuautw.c") $T @() @() "" "PASS"
Add-Program "rdcuautk" "tests" (@("$H\rdcuautk.c") + (Core @("rdcuauct.c"))) $T @() @() "" "PASS"
Add-Program "rdcuautl-2" "tests" (@("$H\rdcuautl.c") + (Core (@("rdcuaulv.c") + $Model))) $T @() $Lvl
Add-Program "rdcuautl-1" "tests" (@("$H\rdcuautl.c") + (Core (@("rdcuaulv.c") + $Model))) $T @("UAC_V1=1")
Add-Program "rdcuautc-2" "tests" (@("$H\rdcuautc.c") + (Core (@("rdcuaucp.c") + $Model))) $T @() @("$Bytes\sbx4-config0.bin")
Add-Program "rdcuautc-1" "tests" (@("$H\rdcuautc.c") + (Core (@("rdcuaucp.c") + $Model + $One))) $T @("UAC_V1=1") `
    @("$Bytes\play2-config0.bin", $Logi, "$Bytes\brio100-config0.bin")
Add-Program "rdcuaut1" "tests" (@("$H\rdcuaut1.c") + (Core ($Model + $One + @("rdcuaura.c")))) $T @("UAC_V1=1") `
    @("$Bytes\brio100-config0.bin", $Logi, "$Bytes\play2-config0.bin")
# Task 7.1's list read against the 7.8 and 7.9 suites: the cases they do not run.
Add-Program "rdcuautq" "plan" (@("$H\rdcuautq.c", "$H\rdcuauvx.c") + (Core (@("rdcuauck.c", "rdcuaudv.c", "rdcuaura.c") + $Model + $One))) `
    $T @() @($Captured)

$bad = $false

function Invoke-Program {
    # Builds $P with compiler $Cc in $Dir (a stamp reuses an unchanged image)
    # and runs it. Returns $null for a failed build, otherwise the test result.
    # A native test can exit -1. Its output is in $script:Said. -Quiet prints nothing.
    param([hashtable]$P, [string]$Cc, [string]$Dir, [switch]$Quiet)
    $script:Said = @()
    New-Item -ItemType Directory -Force -Path $Dir | Out-Null
    $exe = Join-Path $Dir "$($P.Name).exe"
    $log = Join-Path $Dir "$($P.Name).build.log"
    $obj = Join-Path $Dir "$($P.Name)-obj"
    New-Item -ItemType Directory -Force -Path $obj | Out-Null
    $since = [DateTime]::UtcNow
    $built = 0
    try {
        $ErrorActionPreference = "Continue"
        if ($Cc -like "msvc6*") {
            $opt = "/" + $Cc.Substring(6)
            $cli = @("/nologo", "/W4", "/WX", "/MD", $opt) + @($P.Defines | ForEach-Object { "/D$_" }) +
                   @($P.Includes | ForEach-Object { "/I$_" }) + @("/Fe$exe", "/Fo$obj\")
            $stamp = Get-TestStamp "cl.exe" (@($P.Sources) + $HostTestManifestInputs) $P.Includes ($cli -join " ") -ToolDirs $script:KitDirs
            $reuse = Test-TestReuse $exe $stamp $log -Rebuild:$Rebuild -Hold
            if (-not $reuse) { Invoke-HostTestCl $exe @cli @($P.Sources) *> $log; if ($LASTEXITCODE -ne 0 -and (Test-CompilerFault $log)) { Write-Host ("{0}: compiler fault ({1}), built once more" -f $log, (Get-CompilerFault $log)); Invoke-HostTestCl $exe @cli @($P.Sources) *> $log }; $built = $LASTEXITCODE }
        } else {
            $cli = @("-zq", "-w3", "-we", "-bt=nt") + @($P.Defines | ForEach-Object { "-d$_" }) +
                   @($P.Includes | ForEach-Object { "-i=$_" }) + @("-fe=$exe", "-fo=$obj\")
            $stamp = Get-TestStamp "wcl386.exe" (@($P.Sources) + $HostTestManifestInputs) $P.Includes ($cli -join " ") -ToolDirs $script:KitDirs -ForcedInclude $WatchRefs
            $reuse = Test-TestReuse $exe $stamp $log -Rebuild:$Rebuild -Hold
            if (-not $reuse) { Invoke-HostTestWcl $exe "-fi=$WatchRefs" @cli @($P.Sources) *> $log; $built = $LASTEXITCODE }
        }
        $ErrorActionPreference = "Stop"
        $warn = @(Get-Content -LiteralPath $log | Where-Object { $_ -match "warning|Warning!" })
        if ($warn.Count -ne 0) { $built = 1 }
        if (-not $reuse -or $warn.Count -ne 0) { Set-TestStamp $exe $stamp $since $built $log -Hold }
        if ($built -ne 0 -or (-not $reuse -and -not (Test-TestBuilt $exe $since $built))) {
            if (-not $Quiet) {
                Write-Host "$Cc $($P.Name): BUILD FAILED"
                Get-Content -LiteralPath $log | Select-Object -First 15 | ForEach-Object { Write-Host "   $_" }
            }
            return $null
        }
        $ErrorActionPreference = "Continue"
        $global:LASTEXITCODE = $null
        $script:Said = @(Invoke-SuiteTestImage $exe @($P.Arguments) 2>&1 | ForEach-Object { "$_" })
        $rc = $global:LASTEXITCODE
        if ($null -eq $rc) { throw "Could not run $exe. $($script:Said -join ' ')" }
    } finally {
        $ErrorActionPreference = "Stop"
        Exit-TestLock $exe
    }
    if (-not $Quiet) {
        $script:Said | ForEach-Object { Write-Host "   $_" }
        Write-Host ("{0} {1}: exit {2}, {3} build warnings" -f $Cc, $P.Name, $rc, $warn.Count)
        $warn | Select-Object -First 8 | ForEach-Object { Write-Host "   $_" }
    }
    if ($rc -eq 0 -and ($script:Said -join "`n") -notmatch $P.Pass) { return 1 }
    return $rc
}

$oldEnv = @{}
foreach ($k in @("PATH", "INCLUDE", "LIB", "LIBPATH", "CL", "_CL_", "LINK", "_LINK_")) { $oldEnv[$k] = [Environment]::GetEnvironmentVariable($k) }
foreach ($cc in $Compiler) {
    try {
        foreach ($k in @("LIBPATH", "CL", "_CL_", "LINK", "_LINK_")) { [Environment]::SetEnvironmentVariable($k, $null) }
        if ($cc -like "msvc6*") {
            $m = $env:RDCU_MSVC6
            if (-not $m -or -not (Test-Path -LiteralPath "$m\VC98\BIN\CL.EXE")) { Write-Host "$cc`: RDCU_MSVC6 not set"; $bad = $true; continue }
            $env:PATH = "$m\VC98\BIN;$m\Common\MSDev98\Bin;$($oldEnv['PATH'])"
            $env:INCLUDE = "$m\VC98\INCLUDE"
            $env:LIB = "$m\VC98\LIB"
            $script:KitDirs = @("$m\VC98\BIN", "$m\Common\MSDev98\Bin")
        } else {
            if (-not $env:WATCOM) { Write-Host "$cc`: WATCOM not set"; $bad = $true; continue }
            $bin = Join-Path $env:WATCOM "binnt64"
            if (-not (Test-Path -LiteralPath (Join-Path $bin "wcl386.exe"))) { $bin = Join-Path $env:WATCOM "binnt" }
            $env:PATH = "$bin;$($oldEnv['PATH'])"
            $env:INCLUDE = "$($env:WATCOM)\h;$($env:WATCOM)\h\nt"
            $env:LIB = ""
            $script:KitDirs = @($bin)
        }
        foreach ($p in $Programs) {
            if ($Part -notcontains $p.Part) { continue }
            if ($p.Only -ne "" -and $p.Only -ne $cc) { continue }
            $Ran[$p.Part]++
            if ((Invoke-Program $p $cc (Join-Path $Out $cc)) -ne 0) { $bad = $true }
        }
    } finally {
        foreach ($k in $oldEnv.Keys) { [Environment]::SetEnvironmentVariable($k, $oldEnv[$k]) }
    }
}
if ($Part -contains "mutants") {
    . (Join-Path $PSScriptRoot "audio-mutants.ps1")
    $cc = $Compiler[0]
    try {
        foreach ($k in @("LIBPATH", "CL", "_CL_", "LINK", "_LINK_")) { [Environment]::SetEnvironmentVariable($k, $null) }
        if ($cc -like "msvc6*") {
            $m = $env:RDCU_MSVC6
            $env:PATH = "$m\VC98\BIN;$m\Common\MSDev98\Bin;$($oldEnv['PATH'])"
            $env:INCLUDE = "$m\VC98\INCLUDE"
            $env:LIB = "$m\VC98\LIB"
        } else {
            $bin = Join-Path $env:WATCOM "binnt64"
            if (-not (Test-Path -LiteralPath (Join-Path $bin "wcl386.exe"))) { $bin = Join-Path $env:WATCOM "binnt" }
            $env:PATH = "$bin;$($oldEnv['PATH'])"
            $env:INCLUDE = "$($env:WATCOM)\h;$($env:WATCOM)\h\nt"
        }
        $script:KitDirs = @()
        # Each copy's verdict: "caught", else what went wrong (altpar.ps1).
        $verdicts = Invoke-AlteredCopies -Items $AudioMutants -Jobs $AltJobs -WorkDir (Join-Path $Out "mutants-altpar") -Body {
            param($mu)
            # The walk's unit is included by rdcuaubc.c, not compiled: its
            # altered copy is found first on the include path.
            $source = if ($mu[1] -eq "rdcuaucl.c") { $WalkUnit } else { Join-Path $S $mu[1] }
            $text = [System.IO.File]::ReadAllText($source)
            $at = $text.IndexOf($mu[3], [System.StringComparison]::Ordinal)
            if ($at -lt 0 -or $text.IndexOf($mu[3], $at + 1, [System.StringComparison]::Ordinal) -ge 0) {
                Write-Host "mutant $($mu[0]): its fragment is not in $($mu[1]) once"; return "not applied"
            }
            $mdir = Join-Path $Out "mutants\$($mu[0])"
            New-Item -ItemType Directory -Force -Path $mdir | Out-Null
            [System.IO.File]::WriteAllText((Join-Path $mdir $mu[1]), $text.Substring(0, $at) + $mu[4] + $text.Substring($at + $mu[3].Length),
                (New-Object System.Text.ASCIIEncoding))
            $of = @($Programs | Where-Object { $_.Name -eq $mu[2] })[0]
            $mp = @{} + $of
            $mp.Sources = @($of.Sources | ForEach-Object { if ($_ -eq $source) { Join-Path $mdir $mu[1] } else { $_ } })
            if ($source -eq $WalkUnit -and $mu[2] -eq "rdcuaubc") { $mp.Includes = @($mdir) + @($of.Includes) }
            elseif (($mp.Sources -join ";") -eq ($of.Sources -join ";")) { Write-Host "mutant $($mu[0]): $($mu[2]) does not use $($mu[1])"; return "not used" }
            $rc = Invoke-Program $mp $cc $mdir -Quiet
            if ($null -eq $rc) {
                Write-Host "mutant $($mu[0]): BUILD FAILED"
                Get-Content -LiteralPath (Join-Path $mdir "$($mu[2]).build.log") | Where-Object { $_ -match "error|Error|warning" } | Select-Object -First 3 | ForEach-Object { Write-Host "   $_" }
                return "build failed"
            }
            if ($rc -eq 0) { Write-Host "mutant $($mu[0]): NOT CAUGHT"; return "not caught" }
            return "caught"
        }
        $caught = @($verdicts | Where-Object { $_ -eq "caught" }).Count
        if ($caught -ne $AudioMutants.Count) { $bad = $true }
        Write-Host "$cc mutants: $caught of $($AudioMutants.Count) caught"
        $Ran["mutants"] = $AudioMutants.Count
    } finally {
        foreach ($k in $oldEnv.Keys) { [Environment]::SetEnvironmentVariable($k, $oldEnv[$k]) }
    }
}
function Find-ConstantCompares {
    # The unsigned compares of one listing whose answer is constant.
    param([string]$Asm)
    $l = @([System.IO.File]::ReadAllLines($Asm) | Where-Object { $_ -match "^\t" })
    for ($i = 0; $i + 1 -lt $l.Count; $i++) {
        if (($l[$i] -match "^\tcmp\t.*, -1(\s|;|$)" -and $l[$i + 1] -match "^\t(jbe|ja)\t") -or
            ($l[$i] -match "^\tcmp\t.*, 0(\s|;|$)" -and $l[$i + 1] -match "^\t(jb|jae)\t")) { "$($l[$i].Trim()) / $($l[$i + 1].Trim())" }
    }
}
if ($Part -contains "codegen" -and @($Compiler | Where-Object { $_ -like "msvc6*" }).Count -gt 0) {
    $m = $env:RDCU_MSVC6
    $dir = Join-Path $Out "codegen"
    New-Item -ItemType Directory -Force -Path $dir | Out-Null
    try {
        foreach ($k in @("LIBPATH", "CL", "_CL_", "LINK", "_LINK_")) { [Environment]::SetEnvironmentVariable($k, $null) }
        $env:PATH = "$m\VC98\BIN;$m\Common\MSDev98\Bin;$($oldEnv['PATH'])"
        $env:INCLUDE = "$m\VC98\INCLUDE"
        $ErrorActionPreference = "Continue"
        $read = 0; $hits = 0
        foreach ($opt in @("/O1", "/O2", "/Ox")) {
            # The stream engine is read by test-aues.ps1; its class table uses
            # this repository's contract headers, as do the DOS bridges. The WDM glue needs
            # wdm.h and is built by test-aufw.ps1.
            foreach ($f in @(Get-ChildItem -LiteralPath $S -Filter "*.c" | Where-Object { $_.Name -ne "rdcuaues.c" -and $_.Name -ne "rdcuauwg.c" })) {
                $fInc = @("/I$S")
                if ($f.Name -in @("rdcuaucl.c", "rdcuaufn.c", "rdcuaubr.c", "rdcuaumb.c")) {
                    $fInc = @("/I$S", "/I$Root\src\include", "/I$Root\src\class\midi")
                }
                $asm = Join-Path $dir ($f.BaseName + $opt.Substring(1) + ".asm")
                [System.IO.File]::WriteAllText($asm, "")
                Invoke-HostBuildTool "cl.exe" (@("/nologo", "/c", "/W4", "/WX", $opt, "/FAs") + $fInc + @("/Fa$asm", "/Fo$dir\x.obj") + $CodegenDefines + @($f.FullName)) "$dir\x.log" *> "$dir\x.log"; if ($LASTEXITCODE -ne 0 -and (Test-CompilerFault "$dir\x.log")) { Write-Host ("{0}: compiler fault ({1}), built once more" -f "$dir\x.log", (Get-CompilerFault "$dir\x.log")); Invoke-HostBuildTool "cl.exe" (@("/nologo", "/c", "/W4", "/WX", $opt, "/FAs") + $fInc + @("/Fa$asm", "/Fo$dir\x.obj") + $CodegenDefines + @($f.FullName)) "$dir\x.log" *> "$dir\x.log" }
                if ($LASTEXITCODE -ne 0 -or (Select-String -LiteralPath "$dir\x.log" -Pattern "warning|Warning!" -Quiet)) { Write-Host "codegen $($f.Name) $opt`: BUILD FAILED"; $bad = $true; continue }
                $read++
                foreach ($h1 in @(Find-ConstantCompares $asm)) { $hits++; Write-Host "codegen $($f.Name) $opt`: $h1" }
            }
        }
        $t1 = [System.IO.File]::ReadAllText("$H\rdcuautk.c").Replace('#pragma optimize("", off)', "")
        [System.IO.File]::WriteAllText("$dir\control.c", $t1, (New-Object System.Text.ASCIIEncoding))
        Invoke-HostBuildTool "cl.exe" @("/nologo", "/c", "/WX", "/O2", "/FAs", "/I$S", "/I$H", "/Fa$dir\control.asm", "/Fo$dir\x.obj", "$dir\control.c") "$dir\x.log" *> "$dir\x.log"; if ($LASTEXITCODE -ne 0 -and (Test-CompilerFault "$dir\x.log")) { Write-Host ("{0}: compiler fault ({1}), built once more" -f "$dir\x.log", (Get-CompilerFault "$dir\x.log")); Invoke-HostBuildTool "cl.exe" @("/nologo", "/c", "/WX", "/O2", "/FAs", "/I$S", "/I$H", "/Fa$dir\control.asm", "/Fo$dir\x.obj", "$dir\control.c") "$dir\x.log" *> "$dir\x.log" }
        if ($LASTEXITCODE -ne 0 -or (Select-String -LiteralPath "$dir\x.log" -Pattern "warning|Warning!" -Quiet)) { Write-Host "codegen control: BUILD FAILED"; $bad = $true }
        $control = @(Find-ConstantCompares "$dir\control.asm").Count
        Write-Host "codegen: $read listings read, $hits constant compares; the control: $control"
        if ($read -eq 0 -or $hits -ne 0 -or $control -eq 0) { $bad = $true }
        $env:LIB = "$m\VC98\LIB"
        foreach ($want in @(@("/Od", 0), @("/O2", 1))) {
            $exe = Join-Path $dir ("rdcuauto" + $want[0].Substring(1) + ".exe")
            Invoke-HostTestCl $exe /nologo /W4 /WX /MD $want[0] "/Fe$exe" "/Fo$dir\x.obj" "$H\rdcuauto.c" *> "$dir\x.log"; if ($LASTEXITCODE -ne 0 -and (Test-CompilerFault "$dir\x.log")) { Write-Host ("{0}: compiler fault ({1}), built once more" -f "$dir\x.log", (Get-CompilerFault "$dir\x.log")); Invoke-HostTestCl $exe /nologo /W4 /WX /MD $want[0] "/Fe$exe" "/Fo$dir\x.obj" "$H\rdcuauto.c" *> "$dir\x.log" }
            if ($LASTEXITCODE -ne 0 -or (Select-String -LiteralPath "$dir\x.log" -Pattern "warning|Warning!" -Quiet)) { Write-Host "codegen rdcuauto $($want[0]): BUILD FAILED"; $bad = $true; continue }
            $said = @(Invoke-SuiteTestImage $exe -RdcuBuildLog "$dir\x.log" 2>&1 | ForEach-Object { "$_" }); $rc = $LASTEXITCODE
            Write-Host "codegen rdcuauto $($want[0]): exit $rc (expected $($want[1])), $($said[-1])"
            if ($rc -ne $want[1]) { $bad = $true }
        }
        $Ran["codegen"]++
    } finally {
        $ErrorActionPreference = "Stop"
        foreach ($k in $oldEnv.Keys) { [Environment]::SetEnvironmentVariable($k, $oldEnv[$k]) }
    }
}
foreach ($x in $Part) {
    if ($Ran[$x] -ne 0) { continue }
    Write-Host "NOT RUN: the $x part ran nothing"
    $bad = $true
}
if ($bad) { exit 1 }
exit 0
