# test-cdrom.ps1 - the host test of the CD and DVD command set (src\basic\cdrom;
# design record 0007, section 6) built and run with the project's compilers
# on the build host (Windows), as console programs with each compiler's own
# C library (a host test is not driver code):
#
#   msvc6     MSVC 6.0 /WX (RDCU_MSVC6), x86
#   ow        Open Watcom 2's wcl386 -we (WATCOM), x86
#
#   powershell -NoProfile -ExecutionPolicy Bypass -File scripts\test-cdrom.ps1
#       [-Compiler msvc6,ow] [-Out <dir>] [-Rebuild]
#
# The test: tests\host\rdcucdtm.c with the fake MMC drive
# tests\host\rdcucdtf.c, linked with src\basic\cdrom\rdcucdco.c and rdcucdmc.c.
# tests\host\rdcuomct.c exercises the MMC policy in rdcuomc.c. With both host
# compilers selected, also compile that module without a CRT on the DDK legs.
# The command set uses only this repository's interfaces. Exit 0
# when the test built and passed every way asked for; 1 otherwise.
#
# Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.

[CmdletBinding()]
param(
    [ValidateSet("msvc6", "ow")]
    [string[]]$Compiler = @("msvc6", "ow"),
    [switch]$Rebuild,
    [string]$Out = "",
    [ValidateRange(1, 2000000)][int]$TimeoutSec = 300
)

$ErrorActionPreference = "Stop"
Set-StrictMode -Version 2.0
. (Join-Path $PSScriptRoot "altpar.ps1")
$MutantTimeoutSec = 0
$HostSuiteTimes = @{}
$HostSuiteCopy = $null
$Root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot "..")).Path
. (Join-Path $PSScriptRoot "host-test-manifest.ps1")
# Kits: RDCU_MSVC6 and WATCOM win when set; else tools\MSVC600 or tools\msvc6, and tools\watcom.
if (-not $env:RDCU_MSVC6) { foreach ($kitName in @("MSVC600", "msvc6")) { $kitDir = Join-Path $Root "tools\$kitName"; if (Test-Path -LiteralPath (Join-Path $kitDir "VC98\BIN\CL.EXE")) { $env:RDCU_MSVC6 = $kitDir; break } } }
if (-not $env:WATCOM) { $kitDir = Join-Path $Root "tools\watcom"; if (Test-Path -LiteralPath $kitDir) { $env:WATCOM = $kitDir } }
if (-not $env:RDCU_WDK71) { $kitDir = Join-Path $Root "tools\WinDDK71"; if (Test-Path -LiteralPath (Join-Path $kitDir "bin\x86\amd64\cl.exe")) { $env:RDCU_WDK71 = $kitDir } }
. (Join-Path $PSScriptRoot "testcache.ps1")
. (Join-Path $PSScriptRoot "review.ps1")
$Compiler = Select-ReviewCompiler $Compiler $PSBoundParameters.ContainsKey("Compiler")
if ($Out -eq "") { $Out = Join-Path $Root "out\cdrom-test" }
$Out = Resolve-HostTestOut $Out

$Tests = @{
    "rdcucdtm" = @("$Root\tests\host\rdcucdtm.c", "$Root\tests\host\rdcucdtf.c",
                   "$Root\src\basic\cdrom\rdcucdco.c", "$Root\src\basic\cdrom\rdcucdmc.c")
    "rdcuomct" = @("$Root\tests\host\rdcuomct.c", "$Root\src\basic\cdrom\rdcuomc.c")
}

$bad = $false
foreach ($c in $Compiler) {
    $dir = Join-Path $Out $c
    New-Item -ItemType Directory -Force -Path $dir | Out-Null
    $oldPath = $env:PATH
    $oldInc = $env:INCLUDE
    $oldLib = $env:LIB
    try {
        if ($c -eq "msvc6") {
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
            $inc = @("$Root\src\basic\cdrom", "$Root\src\include", "$Root\tests\host")
            $since = [DateTime]::UtcNow
            $built = 0
            # The image's lock, taken by the reuse check, is held through the
            # build, the stamp and the test program's run, so the image built
            # or checked is the one run, and let go on every path, a throw
            # included.
            try {
                $ErrorActionPreference = "Continue"
                if ($c -eq "msvc6") {
                    $i = @($inc | ForEach-Object { "-I$_" })
                    $stamp = Get-TestStamp "cl.exe" (@($srcs) + $HostTestManifestInputs) $inc "-nologo -W3 /WX $($i -join ' ') -Fe$exe -Fo$dir\" -ToolDirs $kitDirs
                    $reuse = Test-TestReuse $exe $stamp $log -Rebuild:$Rebuild -Hold
                    if (-not $reuse) { Invoke-HostTestCl $exe -nologo -W3 /WX @i "-Fe$exe" "-Fo$dir\" @srcs *> $log; if ($LASTEXITCODE -ne 0 -and (Test-CompilerFault $log)) { Write-Host ("{0}: compiler fault ({1}), built once more" -f $log, (Get-CompilerFault $log)); Invoke-HostTestCl $exe -nologo -W3 /WX @i "-Fe$exe" "-Fo$dir\" @srcs *> $log }; $built = $LASTEXITCODE }
                } else {
                    $i = @($inc | ForEach-Object { "-i=$_" })
                    $stamp = Get-TestStamp "wcl386.exe" (@($srcs) + $HostTestManifestInputs) $inc "-zq -w3 -we -bt=nt $($i -join ' ') -fe=$exe -fo=$dir\" -ToolDirs $kitDirs
                    $reuse = Test-TestReuse $exe $stamp $log -Rebuild:$Rebuild -Hold
                    if (-not $reuse) { Invoke-HostTestWcl $exe -zq -w3 -we -bt=nt @i "-fe=$exe" "-fo=$dir\" @srcs *> $log; $built = $LASTEXITCODE }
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
                $outText = Invoke-SuiteTestImage $exe 2>&1
                $rc = $LASTEXITCODE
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
# The pure MMC module also builds without a CRT on the DDK legs.
$kits = @(
    @{ Name = "w2k"; Root = $env:RDCU_W2KDDK; Fallback = "ntddk"; Header = "inc\ddk\ntddk.h" },
    @{ Name = "nt4"; Root = $env:RDCU_NT4DDK; Fallback = "nt4ddk"; Header = "inc\ntddk.h" },
    @{ Name = "wdk71-amd64"; Root = $env:RDCU_WDK71; Fallback = "WinDDK71"; Header = "inc\ddk\wdm.h" }
)
if ($Compiler -notcontains "msvc6" -or $Compiler -notcontains "ow") { $kits = @() }
foreach ($kit in $kits) {
    $d = $kit.Root
    if (-not $d) { $d = Join-Path $Root ("tools\" + $kit.Fallback) }
    if (-not (Test-Path -LiteralPath (Join-Path $d $kit.Header))) {
        Write-Host "compile leg $($kit.Name): NOT FOUND (its kit)"
        $bad = $true
        continue
    }
    $m = $env:RDCU_MSVC6
    $bin = "$m\VC98\BIN"
    $kitPath = "$bin;$m\Common\MSDev98\Bin"
    $args_ = @("/D_X86_=1", "/Di386=1", "/Gz", "/I$d\inc", "/I$d\inc\ddk")
    if ($kit.Name -eq "wdk71-amd64") {
        $bin = "$d\bin\x86\amd64"
        $kitPath = "$bin;$d\bin\x86"
        $args_ = @("/D_AMD64_", "/D_WIN64", "/GS-", "/I$d\inc\ddk", "/I$d\inc\api")
    }
    $leg = Join-Path $Out ("legs\" + $kit.Name)
    New-Item -ItemType Directory -Force -Path $leg | Out-Null
    $obj = Join-Path $leg "rdcuomc.obj"
    $log = Join-Path $leg "rdcuomc.log"
    $oldPath = $env:PATH; $oldInc = $env:INCLUDE; $oldLib = $env:LIB
    try {
        $env:PATH = "$kitPath;$oldPath"; $env:INCLUDE = ""; $env:LIB = ""
        $ErrorActionPreference = "Continue"
        Invoke-HostBuildTool "$bin\cl.exe" (@("/nologo", "/c", "/W4", "/WX", "/Zl") + $args_ + @("/I$Root\src\include", "/Fo$obj", "$Root\src\basic\cdrom\rdcuomc.c")) $log *> $log
        $rc = $LASTEXITCODE
    } finally {
        $ErrorActionPreference = "Stop"
        $env:PATH = $oldPath; $env:INCLUDE = $oldInc; $env:LIB = $oldLib
    }
    if ($rc -ne 0 -or -not (Test-Path -LiteralPath $obj) -or
        (Select-String -LiteralPath $log -Pattern "warning|Warning!" -Quiet)) {
        Write-Host "compile leg $($kit.Name) rdcuomc: FAILED"
        Get-Content -LiteralPath $log
        $bad = $true
    } else {
        Write-Host "compile leg $($kit.Name) rdcuomc: 0 warnings"
    }
}
if ($bad) { exit 1 }
exit 0
