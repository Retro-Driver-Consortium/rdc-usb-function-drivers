# build-vcomm-probe.ps1 - the VCOMM probe build of rdcuser.sys and its test
# program (tests\vcomm-probe; design record 0013, section 7.1;
# docs\testing\serial-vcomm-probe.md). Test code only: nothing it builds is
# shipped.
#
#   powershell -NoProfile -ExecutionPolicy Bypass -File scripts\build-vcomm-probe.ps1
#       [-Msvc <MSVC 6.0 folder>] [-Ddk98 <Windows 98 DDK, extracted>] [-Out <dir>]
#
# -Msvc defaults to RDCU_MSVC6, -Ddk98 to RDCU_DDK98, else tools\win98ddk-extracted:
# the folder holding all\INCS_DDK\INC_WIN98_WDM.H, incs\INC_WIN98_VCOMM.H and
# all\LIBS_DDK\LIB_I386_FREE_WDM.LIB (docs\build-and-test.md, the 98 SE DDK).
#
# What it makes, in -Out (default out\vcomm-probe):
#   rdcuser.sys   rdcuvpw.c against the 98 DDK's WDM headers with /Gz, and
#                 rdcuvpx.c against its basedef.h, vmm.h and vcomm.h without
#                 it, linked /DRIVER with the 98 DDK's wdm.lib
#   rdcuvp.inf    tests\vcomm-probe\rdcuvp.inf with the DriverVer date written
#   rdcuvpt.exe   the test program, with MSVC 6.0's kernel32.lib and advapi32.lib
#   imports.txt   the image's imports, each held to tests\vcomm-probe\rdcuser.imports
#
# Exit 0 when everything built and every import is in the list; 1 otherwise.
#
# Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.

[CmdletBinding()]
param(
    [string]$Msvc = "",
    [string]$Ddk98 = "",
    [string]$Out = ""
)

$ErrorActionPreference = "Stop"
Set-StrictMode -Version 2.0
. (Join-Path $PSScriptRoot "driverver.ps1")
$Root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot "..")).Path
# Kits: RDCU_MSVC6 and WATCOM win when set; else tools\MSVC600 or tools\msvc6, and tools\watcom.
if (-not $env:RDCU_MSVC6) { foreach ($kitName in @("MSVC600", "msvc6")) { $kitDir = Join-Path $Root "tools\$kitName"; if (Test-Path -LiteralPath (Join-Path $kitDir "VC98\BIN\CL.EXE")) { $env:RDCU_MSVC6 = $kitDir; break } } }
if (-not $env:WATCOM) { $kitDir = Join-Path $Root "tools\watcom"; if (Test-Path -LiteralPath $kitDir) { $env:WATCOM = $kitDir } }
$Src = Join-Path $Root "tests\vcomm-probe"
if ($Msvc -eq "") { $Msvc = $env:RDCU_MSVC6 }
if ($Ddk98 -eq "") { $Ddk98 = $env:RDCU_DDK98 }
if (-not $Ddk98) { $Ddk98 = Join-Path $Root "tools\win98ddk-extracted" }
if ($Out -eq "") { $Out = Join-Path $Root "out\vcomm-probe" }

function Fail([string]$m) { Write-Host "build-vcomm-probe.ps1: $m"; exit 1 }

foreach ($f in @("$Msvc\VC98\BIN\CL.EXE", "$Msvc\VC98\BIN\LINK.EXE",
                 "$Ddk98\all\INCS_DDK\INC_WIN98_WDM.H", "$Ddk98\incs\INC_WIN98_VCOMM.H",
                 "$Ddk98\all\LIBS_DDK\LIB_I386_FREE_WDM.LIB")) {
    if (-not (Test-Path -LiteralPath $f)) { Fail "missing $f" }
}

New-Item -ItemType Directory -Force -Path $Out | Out-Null
$inc98 = Join-Path $Out "inc98"
$incvx = Join-Path $Out "incvx"
New-Item -ItemType Directory -Force -Path $inc98, $incvx | Out-Null
# The 98 DDK keeps its headers under flattened names (INC_WIN98_<NAME>.H).
foreach ($n in @("WDM", "NTDEF", "NTSTATUS", "BUGCODES", "NTIOLOGC", "BASETSD", "DEVIOCTL")) {
    $p = "$Ddk98\all\INCS_DDK\INC_WIN98_$n.H"
    if (Test-Path -LiteralPath $p) { Copy-Item -LiteralPath $p -Destination (Join-Path $inc98 ($n.ToLowerInvariant() + ".h")) }
}
foreach ($n in @("BASEDEF", "VMM", "VCOMM")) {
    Copy-Item -LiteralPath "$Ddk98\incs\INC_WIN98_$n.H" -Destination (Join-Path $incvx ($n.ToLowerInvariant() + ".h"))
}

$env:PATH = "$Msvc\VC98\BIN;$Msvc\Common\MSDev98\Bin;$env:PATH"
foreach ($k in @("INCLUDE", "LIB", "LIBPATH", "CL", "_CL_", "LINK", "_LINK_")) {
    Remove-Item -LiteralPath "Env:$k" -ErrorAction SilentlyContinue
}

function Run([string]$exe, [string[]]$a, [string]$log) {
    $p = Start-Process -FilePath $exe -ArgumentList $a -NoNewWindow -Wait -PassThru `
        -RedirectStandardOutput $log -RedirectStandardError "$log.err" -WorkingDirectory $Out
    if ($p.ExitCode -ne 0) {
        Get-Content -LiteralPath $log | Select-Object -First 40 | ForEach-Object { Write-Host $_ }
        Fail "$exe exited $($p.ExitCode) (see $log)"
    }
}

$common = @("/nologo", "/c", "/W3", "/WX", "/O1", "/Gy", "/GF", "/Zp8", "/Zl", "/GX-", "/Gs99999",
            "/D_X86_=1", "/Di386=1", "/DSTD_CALL", "/DNT_UP=1", "/DWIN32=100", "/DWINNT=1", "/DDBG=0")
Run "$Msvc\VC98\BIN\CL.EXE" ($common + @("/Gz", "/I`"$inc98`"", "/I`"$Msvc\VC98\INCLUDE`"",
    "/Fordcuvpw.obj", "`"$Src\rdcuvpw.c`"")) (Join-Path $Out "cl-w.log")
Run "$Msvc\VC98\BIN\CL.EXE" ($common + @("/I`"$incvx`"", "/I`"$Src`"",
    "/Fordcuvpx.obj", "`"$Src\rdcuvpx.c`"")) (Join-Path $Out "cl-x.log")
Run "$Msvc\VC98\BIN\LINK.EXE" @("/nologo", "/DRIVER", "/SUBSYSTEM:NATIVE,4.00", "/ENTRY:DriverEntry@8",
    "/BASE:0x10000", "/ALIGN:0x20", "/NODEFAULTLIB", "/INCREMENTAL:NO", "/OPT:REF", "/RELEASE",
    "/MACHINE:IX86", "/MAP:rdcuser.map", "/OUT:rdcuser.sys", "rdcuvpw.obj", "rdcuvpx.obj",
    "`"$Ddk98\all\LIBS_DDK\LIB_I386_FREE_WDM.LIB`"") (Join-Path $Out "link-sys.log")

Run "$Msvc\VC98\BIN\CL.EXE" @("/nologo", "/c", "/W3", "/WX", "/O1", "/GF", "/Zl", "/GX-", "/Gs99999",
    "/D_X86_=1", "/DWIN32", "/DNDEBUG", "/I`"$Msvc\VC98\INCLUDE`"", "/Fordcuvpt.obj",
    "`"$Src\rdcuvpt.c`"") (Join-Path $Out "cl-t.log")
Run "$Msvc\VC98\BIN\LINK.EXE" @("/nologo", "/ENTRY:mainCRTStartup", "/NODEFAULTLIB", "/RELEASE",
    "/SUBSYSTEM:CONSOLE,4.00", "/OUT:rdcuvpt.exe", "rdcuvpt.obj",
    "`"$Msvc\VC98\LIB\KERNEL32.LIB`"", "`"$Msvc\VC98\LIB\ADVAPI32.LIB`"") (Join-Path $Out "link-t.log")

# Stamp the build date and the release version.
Copy-InfStamped (Join-Path $Src "rdcuvp.inf") (Join-Path $Out "rdcuvp.inf")

# The imports, each held to the list.
Run "$Msvc\VC98\BIN\DUMPBIN.EXE" @("/imports", "rdcuser.sys") (Join-Path $Out "imports.txt")
$allow = @{}
foreach ($l in [System.IO.File]::ReadAllLines((Join-Path $Src "rdcuser.imports"))) {
    $t = $l.Trim()
    if ($t -eq "" -or $t.StartsWith("#")) { continue }
    $allow[($t -split "\s+")[0].ToLowerInvariant()] = $true
}
$module = ""
$found = @()
foreach ($l in [System.IO.File]::ReadAllLines((Join-Path $Out "imports.txt"))) {
    if ($l -match "^\s+Summary\s*$") { break }
    if ($l -match "^\s{4}(\S+\.(dll|exe|sys))\s*$") { $module = $Matches[1].ToLowerInvariant(); continue }
    if ($module -ne "" -and $l -match "^\s+[0-9A-Fa-f]+\s+(\S+)\s*$") { $found += "$module!$($Matches[1])" }
}
$bad = @($found | Where-Object { -not $allow.ContainsKey($_.ToLowerInvariant()) })
if ($found.Count -eq 0) { Fail "no import read from imports.txt" }
if ($bad.Count -gt 0) { Fail ("imports not in rdcuser.imports: " + ($bad -join ", ")) }
Write-Host "build-vcomm-probe.ps1: rdcuser.sys, $((Get-Item -LiteralPath (Join-Path $Out 'rdcuser.sys')).Length) bytes, $($found.Count) imports, each in rdcuser.imports"
foreach ($f in @("rdcuser.sys", "rdcuvpt.exe", "rdcuvp.inf")) {
    $h = (Get-FileHash -Algorithm SHA256 -LiteralPath (Join-Path $Out $f)).Hash.ToLowerInvariant()
    Write-Host "  $f $h"
}
exit 0
