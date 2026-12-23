# test-hid.ps1 - the host tests of the HID core (src\basic\hid; design record 0005,
# sections 9 and 10) built and run with the project's compilers on the build host
# (Windows), as console programs with each compiler's own C library (a host
# test is not driver code), each compiler with plain char signed and with
# plain char unsigned:
#
#   msvc6     MSVC 6.0 /WX (RDCU_MSVC6), x86: plain char signed, its default
#   msvc6-J   the same with -J: plain char unsigned
#   ow        Open Watcom 2's wcl386 -we (WATCOM), x86: plain char unsigned, its default
#   ow-j      the same with -j: plain char signed
#
#   powershell -NoProfile -ExecutionPolicy Bypass -File scripts\test-hid.ps1
#       [-Compiler msvc6,msvc6-J,ow,ow-j] [-Out <dir>] [-Rebuild]
#       [-TimeoutSec <seconds>]
#
# Each test program is given TimeoutSec seconds to run (300 by default); one
# still running then is ended and counted a failure (TIMEOUT), so a wait in
# the HID core or its fake that never ends fails the suite instead of
# holding it.
#
# The tests: tests\host\rdcuhdtr.c (the report parser, record 0005,
# section 11), which includes src\basic\hid\rdcuhdrp.c and is linked with
# src\common\rdcuclut.c, with the parser's two services its own. And
# tests\host\rdcuhdth.c (the core's report half, design record 0023, step
# 1), linked with the core's three files and src\common's helpers, with a
# fake host of its own and no fake of the lower edge. And
# tests\host\rdcuhdtm.c (the core's USB half for a minidriver, design
# record 0036), linked the same way, with a fake lower edge and host of
# its own. And tests\host\rdcuhdts.c (the core's device reset on a host
# with no thread, design record 0112, section 7, I1), linked the same way,
# with a fake lower edge and host of its own whose pipe reset and submit
# run a reset nested beneath them; its fake sleep ends a wait with no
# bound at a harness limit of its own. And tests\host\rdcuhcst.c (the HID class stand-in's own part,
# design record 0023, step 2), linked with
# src\basic\standin\hidclass\rdcuhcsp.c, the core's three files and
# src\common's helpers, with a fake of what the stand-in's WDM file gives,
# a fake minidriver and a fake upper side of its own. The base types are supplied by src\include\rdcutypes.h. The suites that ran the core over
# the fake host of the interim seam (tests\host\fakeseam.c)
# through tests\host\rdcuhdtx.h, and through the glue, the seam host and
# the adapter over the seam, were removed with the seam (record 0016, section 20). Exit 0 when the test built and passed every way
# asked for; 1 otherwise.
#
# Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.

[CmdletBinding()]
param(
    [ValidateSet("msvc6", "msvc6-J", "ow", "ow-j")]
    [string[]]$Compiler = @("msvc6", "msvc6-J", "ow", "ow-j"),
    [switch]$Rebuild,
    [string]$Out = "",
    [ValidateRange(1, 86400)]
    [int]$TimeoutSec = 300
)

$ErrorActionPreference = "Stop"
Set-StrictMode -Version 2.0
. (Join-Path $PSScriptRoot "altpar.ps1")
$Root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot "..")).Path
. (Join-Path $PSScriptRoot "host-test-manifest.ps1")
# Kits: RDCU_MSVC6 and WATCOM win when set; else tools\MSVC600 or tools\msvc6, and tools\watcom.
if (-not $env:RDCU_MSVC6) { foreach ($kitName in @("MSVC600", "msvc6")) { $kitDir = Join-Path $Root "tools\$kitName"; if (Test-Path -LiteralPath (Join-Path $kitDir "VC98\BIN\CL.EXE")) { $env:RDCU_MSVC6 = $kitDir; break } } }
if (-not $env:WATCOM) { $kitDir = Join-Path $Root "tools\watcom"; if (Test-Path -LiteralPath $kitDir) { $env:WATCOM = $kitDir } }
. (Join-Path $PSScriptRoot "testcache.ps1")
if ($Out -eq "") { $Out = Join-Path $Root "out\hid-test" }
$Out = Resolve-HostTestOut $Out

$Tests = [ordered]@{
    "rdcuhdtr" = @("$Root\tests\host\rdcuhdtr.c", "$Root\src\common\rdcuclut.c")
    "rdcuhdth" = @("$Root\tests\host\rdcuhdth.c", "$Root\src\basic\hid\rdcuhdco.c", "$Root\src\basic\hid\rdcuhdrp.c",
        "$Root\src\basic\hid\rdcuhdtp.c", "$Root\src\common\rdcuclut.c")
    "rdcuhdtm" = @("$Root\tests\host\rdcuhdtm.c", "$Root\src\basic\hid\rdcuhdco.c", "$Root\src\basic\hid\rdcuhdrp.c",
        "$Root\src\basic\hid\rdcuhdtp.c", "$Root\src\common\rdcuclut.c")
    "rdcuhdts" = @("$Root\tests\host\rdcuhdts.c", "$Root\src\basic\hid\rdcuhdco.c", "$Root\src\basic\hid\rdcuhdrp.c",
        "$Root\src\basic\hid\rdcuhdtp.c", "$Root\src\common\rdcuclut.c")
    "rdcuhcst" = @("$Root\tests\host\rdcuhcst.c", "$Root\src\basic\standin\hidclass\rdcuhcsp.c",
        "$Root\src\basic\hid\rdcuhdco.c", "$Root\src\basic\hid\rdcuhdrp.c", "$Root\src\basic\hid\rdcuhdtp.c",
        "$Root\src\common\rdcuclut.c")
}

$bad = $false
foreach ($c in $Compiler) {
    $dir = Join-Path $Out $c
    New-Item -ItemType Directory -Force -Path $dir | Out-Null
    $oldPath = $env:PATH
    $oldInc = $env:INCLUDE
    $oldLib = $env:LIB
    try {
        if ($c -like "msvc6*") {
            if (-not $env:RDCU_MSVC6) { Write-Host "$c`: RDCU_MSVC6 not set"; $bad = $true; continue }
            $m = $env:RDCU_MSVC6
            $env:PATH = "$m\VC98\BIN;$m\Common\MSDev98\Bin;$oldPath"
            $env:INCLUDE = "$m\VC98\INCLUDE"
            $env:LIB = "$m\VC98\LIB"
            $kitDirs = @("$m\VC98\BIN", "$m\Common\MSDev98\Bin")
        } else {
            if (-not $env:WATCOM) { Write-Host "$c`: WATCOM not set"; $bad = $true; continue }
            $bin = Join-Path $env:WATCOM "binnt64"
            if (-not (Test-Path -LiteralPath (Join-Path $bin "wcl386.exe"))) { $bin = Join-Path $env:WATCOM "binnt" }
            $env:PATH = "$bin;$oldPath"
            $env:INCLUDE = "$($env:WATCOM)\h;$($env:WATCOM)\h\nt"
            $env:LIB = ""
            $kitDirs = @($bin)
        }
        foreach ($t in $Tests.Keys) {
            $exe = Join-Path $dir "$t.exe"
            $log = Join-Path $dir "$t.build.log"
            $srcs = $Tests[$t]
            $inc = @("$Root\src\basic\hid", "$Root\src\basic\standin\hidclass", "$Root\src\include", "$Root\src\common",
                "$Root\src\adapt",
                "$Root\tests\host", "$Root\src\include")
            $since = [DateTime]::UtcNow
            $built = 0
            # The image's lock, taken by the reuse check, is held through the
            # build, the stamp and the test program's run, so the image built
            # or checked is the one run, and let go on every path, a throw
            # included.
            try {
                $ErrorActionPreference = "Continue"
                if ($c -like "msvc6*") {
                    $mode = @()
                    if ($c -ceq "msvc6-J") { $mode = @("-J") }
                    $i = @($inc | ForEach-Object { "-I$_" })
                    $stamp = Get-TestStamp "cl.exe" (@($srcs) + $HostTestManifestInputs) $inc "-nologo -W3 /WX $($mode -join ' ') $($i -join ' ') -Fe$exe -Fo$dir\" -ToolDirs $kitDirs
                    $reuse = Test-TestReuse $exe $stamp $log -Rebuild:$Rebuild -Hold
                    if (-not $reuse) { Invoke-HostTestCl $exe -nologo -W3 /WX @mode @i "-Fe$exe" "-Fo$dir\" @srcs *> $log; if ($LASTEXITCODE -ne 0 -and (Test-CompilerFault $log)) { Write-Host ("{0}: compiler fault ({1}), built once more" -f $log, (Get-CompilerFault $log)); Invoke-HostTestCl $exe -nologo -W3 /WX @mode @i "-Fe$exe" "-Fo$dir\" @srcs *> $log }; $built = $LASTEXITCODE }
                } else {
                    $mode = @()
                    if ($c -ceq "ow-j") { $mode = @("-j") }
                    $i = @($inc | ForEach-Object { "-i=$_" })
                    $stamp = Get-TestStamp "wcl386.exe" (@($srcs) + $HostTestManifestInputs) $inc "-zq -w3 -we -bt=nt $($mode -join ' ') $($i -join ' ') -fe=$exe -fo=$dir\" -ToolDirs $kitDirs
                    $reuse = Test-TestReuse $exe $stamp $log -Rebuild:$Rebuild -Hold
                    if (-not $reuse) { Invoke-HostTestWcl $exe -zq -w3 -we -bt=nt @mode @i "-fe=$exe" "-fo=$dir\" @srcs *> $log; $built = $LASTEXITCODE }
                }
                $ErrorActionPreference = "Stop"
                $warn = @(Get-Content -LiteralPath $log | Where-Object { $_ -match "warning|Warning!" })
                # The stamp, written only when this build made the image. An
                # image this build did not make (a failed build that could not
                # replace an older one) is a failed build.
                if ($warn.Count -ne 0) { $built = 1 }
                if (-not $reuse -or $warn.Count -ne 0) { Set-TestStamp $exe $stamp $since $built $log -Hold }
                if ($built -ne 0 -or (-not $reuse -and -not (Test-TestBuilt $exe $since $built))) {
                    Write-Host "$c $t`: BUILD FAILED"
                    Get-Content -LiteralPath $log | Select-Object -First 15 | ForEach-Object { Write-Host "   $_" }
                    $bad = $true
                    continue
                }
                # run with a bound: the program's output to a file, read
                # after it ends; the program alone is ended at the bound
                $runOut = Join-Path $dir "$t.run.log"
                $runErr = Join-Path $dir "$t.run.err"
                Assert-HostTestManifest $exe
                $p = Start-Process -FilePath $exe -NoNewWindow -PassThru `
                    -RedirectStandardOutput $runOut -RedirectStandardError $runErr
                $null = $p.Handle
                if ($p.WaitForExit($TimeoutSec * 1000)) {
                    $p.WaitForExit()
                    $rc = $p.ExitCode
                } else {
                    # a failed Kill is let pass only when the program
                    # has ended by itself meanwhile; one not seen to end
                    # within 30 s of the Kill stops the suite with an
                    # error (the lock let go in finally)
                    try { $p.Kill() } catch { if (-not $p.HasExited) { throw } }
                    if (-not $p.WaitForExit(30000)) {
                        throw "$c $t`: still running after $TimeoutSec s and not ended by Kill"
                    }
                    $p.WaitForExit()
                    $rc = -1
                    Write-Host "$c $t`: TIMEOUT, still running after $TimeoutSec s, ended"
                }
                $outText = @(Get-Content -LiteralPath $runOut) + @(Get-Content -LiteralPath $runErr)
            } finally {
                $ErrorActionPreference = "Stop"
                Exit-TestLock $exe
            }
            $outText | ForEach-Object { Write-Host "   $_" }
            Write-Host ("{0} {1}: exit {2}, {3} build warnings" -f $c, $t, $rc, $warn.Count)
            if ($rc -ne 0) { $bad = $true }
        }
    } finally {
        $env:PATH = $oldPath
        $env:INCLUDE = $oldInc
        $env:LIB = $oldLib
    }
}
if ($bad) { exit 1 }
exit 0
