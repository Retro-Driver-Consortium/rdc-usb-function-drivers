# build-prnmon.ps1 - the Windows 98 build of rdcuprmn.dll, the printer
# port monitor (design record 0040, section 4.2; questions 790, 867 and 868):
# src\class\printer\rdcuprmn.c with its part with no system header,
# rdcuprmp.c, and the printer core's pure part, rdcuprco.c, compiled with
# MSVC 6.0 and linked from its own export table rdcuprmn.def into
# rdcuprmn.dll (the name the record proposes). Not packaged by this script.
#
#   powershell -NoProfile -ExecutionPolicy Bypass -File scripts\build-prnmon.ps1
#       [-Msvc <MSVC 6.0 folder>] [-Ddk98 <Windows 98 DDK>] [-Out <dir>]
#       [-Trace]
#
# -Msvc defaults to RDCU_MSVC6, else tools\MSVC600 or tools\msvc6; -Ddk98 to
# RDCU_DDK98, else tools\win98ddk-extracted, else tools\win98ddk; -Out to
# out\prnmon.
#
# The port monitor is Win32 user-mode code (a DLL the spooler loads), so it
# takes no WDM header: the Windows 98 DDK is read for its WINSPLP.H alone,
# INC_WIN98_WINSPLP.H, the MONITOR table and InitializeMonitorEx (the DDK's
# inc\win98, or an extracted kit's all\INC32). The compiler's own windows.h
# and winspool.h are the SDK's.
#
# Flags: /W3 /WX, /O1 /Gy /GF /Zl; linked /DLL /NODEFAULTLIB
# /ENTRY:DllEntryPoint, with the image's own export table and kernel32,
# user32, advapi32 and winspool. No C run-time (design record 0040, section
# 4.2). -Trace adds RDCUPM_TRACE, whose log is RDCUPMN.LOG in the Windows
# folder.
#
# Checks: the PE headers (x86, 4.00, a DLL, Windows GUI); the exports, which
# are exactly InitializeMonitorEx and InstallMonitor; the imports, held to
# scripts\imports\rdcuprmn.imports by check-imports.ps1 -Dll -NoFloors (a
# user-mode DLL's modules are no kernel's, so the Windows 98 kernel export
# lists do not apply; the list is the check, as it is for the test miniport's
# usbndis5.measure).
#
# What it makes, in -Out (default out\prnmon): rdcuprmn.dll, its map and its
# build log. Exit 0 when it is built and every check passed; 1 otherwise.
#
# Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.

[CmdletBinding()]
param(
    [string]$Msvc = "",
    [string]$Ddk98 = "",
    [string]$Out = "",
    [switch]$Trace
)

$ErrorActionPreference = "Stop"
Set-StrictMode -Version 2.0
$Root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot "..")).Path
# Kits: RDCU_MSVC6 and WATCOM win when set; else tools\MSVC600 or tools\msvc6, and tools\watcom.
if (-not $env:RDCU_MSVC6) { foreach ($kitName in @("MSVC600", "msvc6")) { $kitDir = Join-Path $Root "tools\$kitName"; if (Test-Path -LiteralPath (Join-Path $kitDir "VC98\BIN\CL.EXE")) { $env:RDCU_MSVC6 = $kitDir; break } } }
if ($Msvc -eq "") { $Msvc = $env:RDCU_MSVC6 }
if ($Ddk98 -eq "") { $Ddk98 = $env:RDCU_DDK98 }
if (-not $Ddk98) {
    foreach ($kitName in @("win98ddk-extracted", "win98ddk", "win98ddk-extracted-urb32")) {
        $kitDir = Join-Path $Root "tools\$kitName"
        # the first kit that holds WINSPLP.H (the extracted kit of the USB headers alone does not)
        foreach ($sub in @("inc\win98", "all\INC32", "INC32")) {
            if (Test-Path -LiteralPath (Join-Path $kitDir (Join-Path $sub "WINSPLP.H"))) { $Ddk98 = $kitDir; break }
        }
        if ($Ddk98) { break }
    }
}
if ($Out -eq "") { $Out = Join-Path $Root "out\prnmon" }
$Printer = Join-Path $Root "src\class\printer"
$Image = "rdcuprmn"

function Fail([string]$m) { Write-Host "build-prnmon.ps1: $m"; exit 1 }

if (-not $Msvc) { Fail "no MSVC 6.0: -Msvc or RDCU_MSVC6" }
if (-not $Ddk98) { Fail "no Windows 98 DDK: -Ddk98 or RDCU_DDK98" }
$need = @("$Msvc\VC98\BIN\CL.EXE", "$Msvc\VC98\BIN\LINK.EXE", "$Msvc\VC98\INCLUDE\WINDOWS.H",
          "$Msvc\Common\MSDev98\Bin\RC.EXE",
          "$Msvc\VC98\INCLUDE\WINSPOOL.H", "$Msvc\VC98\LIB\WINSPOOL.LIB",
          "$Printer\rdcuprmn.c", "$Printer\rdcuprmn.def", "$Printer\rdcuprmp.c", "$Printer\rdcuprgw.c", "$Printer\rdcuprco.c")
foreach ($f in $need) { if (-not (Test-Path -LiteralPath $f)) { Fail "missing $f" } }
# The Windows 98 DDK's WINSPLP.H: the kit as it arrives here, or an extracted one.
$SplDir = $null
foreach ($d in @("$Ddk98\inc\win98", "$Ddk98\all\INC32", "$Ddk98\INC32")) {
    if (Test-Path -LiteralPath (Join-Path $d "WINSPLP.H")) { $SplDir = $d; break }
}
if (-not $SplDir) { Fail "no WINSPLP.H under $Ddk98 (inc\win98, all\INC32 or INC32)" }
$Msvc = (Resolve-Path -LiteralPath $Msvc).Path
$SplDir = (Resolve-Path -LiteralPath $SplDir).Path

New-Item -ItemType Directory -Force -Path $Out | Out-Null
$Out = (Resolve-Path -LiteralPath $Out).Path
$old = @{}
foreach ($k in @("PATH", "INCLUDE", "LIB", "LIBPATH", "CL", "_CL_", "LINK", "_LINK_")) { $old[$k] = [Environment]::GetEnvironmentVariable($k) }
$log = Join-Path $Out "build.log"
[System.IO.File]::WriteAllText($log, "")

function Run([string]$Exe, [string[]]$Arguments) {
    [System.IO.File]::AppendAllText($log, "$Exe " + ($Arguments -join " ") + "`r`n")
    $e = $ErrorActionPreference
    $ErrorActionPreference = "Continue"
    $text = @(& $Exe @Arguments 2>&1 | ForEach-Object { "$_" })
    $code = $LASTEXITCODE
    $ErrorActionPreference = $e
    [System.IO.File]::AppendAllText($log, ($text -join "`r`n") + "`r`n")
    if ($code -ne 0) {
        $text | Select-Object -First 30 | ForEach-Object { Write-Host "   $_" }
        throw "$Exe exited $code (see $log)"
    }
    return $text
}

try {
    foreach ($k in @("INCLUDE", "LIB", "LIBPATH", "CL", "_CL_", "LINK", "_LINK_")) { [Environment]::SetEnvironmentVariable($k, $null) }
    $vc = "$Msvc\VC98\BIN"
    $env:PATH = "$vc;$Msvc\Common\MSDev98\Bin;$($old['PATH'])"
    $defs = @()
    if ($Trace) { $defs += "/DRDCUPM_TRACE=1" }
    $cf = @("/nologo", "/c", "/W3", "/WX", "/O1", "/Gy", "/GF", "/Zl", "/DWIN32=100", "/D_WIN32_WINNT=0x0400",
            "/DWIN32_LEAN_AND_MEAN=1", "/I$Msvc\VC98\Include", "/I$SplDir", "/I$Printer") + $defs
    $objs = @()
    foreach ($s in @("$Printer\rdcuprmn.c", "$Printer\rdcuprmp.c", "$Printer\rdcuprgw.c", "$Printer\rdcuprco.c")) {
        $o = Join-Path $Out ([System.IO.Path]::GetFileNameWithoutExtension($s) + ".obj")
        [void](Run "$vc\CL.EXE" ($cf + @("/Fo$o", $s)))
        $objs += $o
    }
    [void](Run "$Msvc\Common\MSDev98\Bin\RC.EXE" @("/fo$Out\$Image.res", "$Printer\$Image.rc"))
    [void](Run "$vc\LINK.EXE" (@("/nologo", "/DLL", "/NODEFAULTLIB", "/SUBSYSTEM:WINDOWS,4.00", "/ENTRY:DllEntryPoint",
        "/BASE:0x10000000", "/INCREMENTAL:NO", "/OPT:REF", "/OPT:ICF", "/MACHINE:IX86", "/RELEASE",
        "/DEF:$Printer\rdcuprmn.def", "/MAP:$Out\$Image.map", "/OUT:$Out\$Image.dll") + $objs + @("$Out\$Image.res") +
        @("$Msvc\VC98\LIB\KERNEL32.LIB", "$Msvc\VC98\LIB\USER32.LIB", "$Msvc\VC98\LIB\ADVAPI32.LIB", "$Msvc\VC98\LIB\WINSPOOL.LIB")))
    $headers = (Run "$vc\DUMPBIN.EXE" @("/headers", "$Out\$Image.dll")) -join "`n"
    foreach ($w in @("(?m)^\s*14C machine", "(?m)^\s*4\.00 subsystem version", "(?m)^\s*2 subsystem \(Windows GUI\)", "(?m)^File Type: DLL")) {
        if ($headers -notmatch $w) { throw "${Image}.dll: its headers do not read $w" }
    }
    $exports = @()
    foreach ($t in (Run "$vc\DUMPBIN.EXE" @("/exports", "$Out\$Image.dll"))) {
        if ($t -match '^\s+\d+\s+[0-9A-Fa-f]+\s+[0-9A-Fa-f]+\s+(\S+)\s*$') { $exports += $Matches[1] }
    }
    $want = @("InitializeMonitorEx", "InstallMonitor") | Sort-Object
    if ((@($exports | Sort-Object) -join ",") -ne ($want -join ",")) {
        throw "${Image}.dll: its exports are $($exports -join ', '), not $($want -join ', ')"
    }
} catch {
    Write-Host "build-prnmon.ps1: $($_.Exception.Message)"
    exit 1
} finally {
    foreach ($k in $old.Keys) { [Environment]::SetEnvironmentVariable($k, $old[$k]) }
}
$ps = (Get-Process -Id $PID).Path
& $ps -NoProfile -ExecutionPolicy Bypass -File (Join-Path $PSScriptRoot "check-imports.ps1") -BinDir $Out -Dll -NoFloors
if ($LASTEXITCODE -ne 0) { Fail "the import check failed" }
$p = Join-Path $Out "$Image.dll"
Write-Host ("  {0} {1} bytes, SHA-256 {2}" -f $p.Substring($Out.Length + 1), (Get-Item -LiteralPath $p).Length, (Get-FileHash -Algorithm SHA256 -LiteralPath $p).Hash.ToLowerInvariant())
exit 0
