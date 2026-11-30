# build-msbv.ps1 - the build of RDCUMSBV.VXD, its probe build (design
# record 0049, section 8, unknowns U2 and U3; the name, section 9): the VxD
# src\basic\storage\rdcumsbv.c with its pure part rdcumsbp.c, compiled with
# MSVC 6.0 and linked by its LINK /VXD with rdcumsbv.def, as
# scripts\build-msfe.ps1 builds the port driver file rdcumsio.pdr. A script
# of its own rather than a leg of build-msfe.ps1: the VxD needs no WDM kit
# (build-msfe.ps1 needs the Windows 2000 DDK, the Windows 98 DDK and the
# WDK 7.1 for its three images), it is a separate image with its own
# loading (SYSTEM.INI, not an INF), and in this step it is a probe for the
# class rig alone (tests/guests/winwdm, run_clswdm.py w95 --msbv), never
# staged and not a step of scripts\build.ps1. Its pure part's host test is
# scripts\test-msbv.ps1.
#
#   powershell -NoProfile -ExecutionPolicy Bypass -File scripts\build-msbv.ps1
#       [-Msvc <MSVC 6.0 folder>] [-Out <dir>]
#
# -Msvc defaults to RDCU_MSVC6, else tools\MSVC600 or tools\msvc6; -Out to
# out\msbv-probe.
#
# Checks, those of build-msfe.ps1's port driver file: a VxD (DUMPBIN's file
# type), its LE header, no import module (the LE header's count at 74h), its
# module name RDCUMSBV and its one export _RDCUMSBV_DDB (the resident and
# non-resident names tables). It is linked as a static VxD (rdcumsbv.def's
# VXD line has no DYNAMIC).
#
# What it makes, in -Out: x86\RDCUMSBV.VXD with its map and build log.
# Exit 0 when it is built and every check passed; 1 otherwise.
#
# Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.

[CmdletBinding()]
param(
    [string]$Msvc = "",
    [string]$Out = ""
)

$ErrorActionPreference = "Stop"
Set-StrictMode -Version 2.0
$Root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot "..")).Path
if (-not $env:RDCU_MSVC6) { foreach ($kitName in @("MSVC600", "msvc6")) { $kitDir = Join-Path $Root "tools\$kitName"; if (Test-Path -LiteralPath (Join-Path $kitDir "VC98\BIN\CL.EXE")) { $env:RDCU_MSVC6 = $kitDir; break } } }
if ($Msvc -eq "") { $Msvc = $env:RDCU_MSVC6 }
if ($Out -eq "") { $Out = Join-Path $Root "out\msbv-probe" }
$Storage = Join-Path $Root "src\basic\storage"
$Name = "RDCUMSBV"

function Fail([string]$m) { Write-Host "build-msbv.ps1: $m"; exit 1 }

if (-not $Msvc) { Fail "no MSVC 6.0: -Msvc or RDCU_MSVC6" }
foreach ($f in @("$Msvc\VC98\BIN\CL.EXE", "$Msvc\VC98\BIN\LINK.EXE", "$Msvc\VC98\BIN\DUMPBIN.EXE", "$Msvc\Common\MSDev98\Bin\MSPDB60.DLL")) {
    if (-not (Test-Path -LiteralPath $f)) { Fail "missing $f" }
}
$Msvc = (Resolve-Path -LiteralPath $Msvc).Path
$Dir = Join-Path $Out "x86"
New-Item -ItemType Directory -Force -Path $Dir | Out-Null
$Dir = (Resolve-Path -LiteralPath $Dir).Path
Get-ChildItem -LiteralPath $Dir -File | Remove-Item -Force
$script:log = Join-Path $Dir "build.log"
[System.IO.File]::WriteAllText($script:log, "")
$old = @{}
foreach ($k in @("PATH", "INCLUDE", "LIB", "LIBPATH", "CL", "_CL_", "LINK", "_LINK_")) { $old[$k] = [Environment]::GetEnvironmentVariable($k) }

function Run([string]$Exe, [string[]]$Arguments) {
    [System.IO.File]::AppendAllText($script:log, "$Exe " + ($Arguments -join " ") + "`r`n")
    $e = $ErrorActionPreference
    $ErrorActionPreference = "Continue"
    $text = @(& $Exe @Arguments 2>&1 | ForEach-Object { "$_" })
    $code = $LASTEXITCODE
    $ErrorActionPreference = $e
    [System.IO.File]::AppendAllText($script:log, ($text -join "`r`n") + "`r`n")
    if ($code -ne 0) {
        $text | Select-Object -First 30 | ForEach-Object { Write-Host "   $_" }
        throw "$Exe exited $code (see $script:log)"
    }
    return $text
}

$vxd = Join-Path $Dir "$Name.VXD"
try {
    foreach ($k in @("INCLUDE", "LIB", "LIBPATH", "CL", "_CL_", "LINK", "_LINK_")) { [Environment]::SetEnvironmentVariable($k, $null) }
    $vc = "$Msvc\VC98\BIN"
    $env:PATH = "$vc;$Msvc\Common\MSDev98\Bin;$($old['PATH'])"
    # rdcumsio.pdr's flags (build-msfe.ps1): no kit header, no C library,
    # no stack probe; LINK's warnings of sections merged with other
    # attributes (4078) and of the module's own name for its output (4070)
    # are the VxD link's.
    $cf = @("/nologo", "/c", "/W4", "/WX", "/Gz", "/Gs", "/GF", "/Zp8", "/Zl", "/Oxs", "/I$Storage")
    $objs = @()
    foreach ($s in @("$Storage\rdcumsbv.c", "$Storage\rdcumsbp.c")) {
        $o = "$Dir\" + [System.IO.Path]::GetFileNameWithoutExtension($s) + ".obj"
        [void](Run "$vc\CL.EXE" ($cf + @("/Fo$o", $s)))
        $objs += $o
    }
    [void](Run "$vc\LINK.EXE" (@("/nologo", "/VXD", "/IGNORE:4078,4070", "/NODEFAULTLIB", "/DEF:$Storage\rdcumsbv.def",
        "/MAP:$Dir\$Name.map", "/OUT:$vxd") + $objs))
    foreach ($x in @("$Name.lib", "$Name.exp")) { if (Test-Path -LiteralPath "$Dir\$x") { Remove-Item -LiteralPath "$Dir\$x" -Force } }
    $head = (Run "$vc\LINK.EXE" @("/dump", "/headers", $vxd)) -join "`n"
    if ($head -notmatch "(?m)^File Type: VXD") { throw "${Name}.VXD: not a VxD" }
    $b = [System.IO.File]::ReadAllBytes($vxd)
    $le = [BitConverter]::ToInt32($b, 0x3C)
    if ([System.Text.Encoding]::ASCII.GetString($b, $le, 2) -ne "LE") { throw "${Name}.VXD: no LE header" }
    if ([BitConverter]::ToInt32($b, $le + 0x74) -ne 0) { throw "${Name}.VXD: imports a module" }
    $names = @()
    foreach ($rn in @(($le + [BitConverter]::ToInt32($b, $le + 0x58)), [BitConverter]::ToInt32($b, $le + 0x88))) {
        while ($rn -gt 0 -and $rn -lt $b.Length -and $b[$rn] -ne 0) {
            $names += [System.Text.Encoding]::ASCII.GetString($b, $rn + 1, $b[$rn])
            $rn += 1 + $b[$rn] + 2
        }
    }
    # the module's name; the description, then the one export
    if ($names.Count -ne 3 -or $names[0] -ne $Name -or $names[2] -ne "_${Name}_DDB") {
        throw "${Name}.VXD: its names are '$($names -join ', ')', not $Name, its description and _${Name}_DDB"
    }
} catch {
    Write-Host "build-msbv.ps1: $($_.Exception.Message)"
    exit 1
} finally {
    foreach ($k in $old.Keys) { [Environment]::SetEnvironmentVariable($k, $old[$k]) }
}
Write-Host ("  x86\{0}.VXD {1} bytes, SHA-256 {2}" -f $Name, (Get-Item -LiteralPath $vxd).Length, (Get-FileHash -Algorithm SHA256 -LiteralPath $vxd).Hash.ToLowerInvariant())
exit 0
