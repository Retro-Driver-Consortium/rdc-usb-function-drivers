# build-prn.ps1 - the WDM build of rdcuprn.sys, the printer Windows 98 front
# end's image (design record 0040, section 4.2; roadmap task 11.1): the front
# end src\class\printer\rdcuprwd.c with the printer engine rdcupren.c and its
# pure part rdcuprco.c, the helper of src\common it uses (rdcuclut.c) and the
# URB adapter and the WDM host of src\adapt (rdcuclaw.c, rdcuclwh.c,
# rdcuclau.c, rdcuclwm.c), compiled with MSVC 6.0 and linked into rdcuprn.sys
# (the name proposed, record 0040, section 4.2); its imports held to its list
# and to the Windows 98 first edition and Second Edition lists (questions 25
# and 26). One x86 image: the front end serves Windows 98 first edition and
# Second Edition alone, where Windows has no usbprint.sys (record 0040,
# section 4.1), and on Windows 95 and NT 3.1 to 4.0 under rdc-winwdm
# (record 0058). Not packaged
# by this script. The form of scripts\build-hidclass.ps1's x86 build.
#
#   powershell -NoProfile -ExecutionPolicy Bypass -File scripts\build-prn.ps1
#       [-Msvc <MSVC 6.0 folder>] [-Ddk <Windows 2000 DDK>]
#       [-Ddk98 <98 DDK>] [-Out <dir>]
#
# -Msvc defaults to RDCU_MSVC6; -Ddk to RDCU_W2KDDK, else
# tools\ntddk; -Ddk98 to RDCU_DDK98, else tools\win98ddk-extracted
# (docs\build-and-test.md).
#
# Built with MSVC 6.0 and the Windows 2000 DDK's wdm.h, wdm.lib and
# ntoskrnl.lib, the front ends' flags (/W3 /WX), a driver image of subsystem
# 4.00. Checks: the PE headers (x86, subsystem 4.00, native); the imports
# against scripts\imports\rdcuprn.imports and the Windows 98 first edition and
# Second Edition lists (scripts\check-imports.ps1); every listed import a name
# the Windows 98 DDK's own import libraries declare.
#
# What it makes, in -Out (default out\prn-wdm): x86\rdcuprn.sys with its map
# and build.log. Nothing is signed. Exit 0 when it is built and every check
# passed; 1 otherwise.
#
# -CoreDir is accepted so that callers that still pass it are not refused;
# nothing of it is read (record 0051).
#
# Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.

[CmdletBinding()]
param(
    [string]$CoreDir = "",
    [string]$Msvc = "",
    [string]$Ddk = "",
    [string]$Ddk98 = "",
    [string]$Out = ""
)

$ErrorActionPreference = "Stop"
Set-StrictMode -Version 2.0
$Root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot "..")).Path
# Kits: RDCU_MSVC6 and WATCOM win when set; else tools\MSVC600 or tools\msvc6, and tools\watcom.
if (-not $env:RDCU_MSVC6) { foreach ($kitName in @("MSVC600", "msvc6")) { $kitDir = Join-Path $Root "tools\$kitName"; if (Test-Path -LiteralPath (Join-Path $kitDir "VC98\BIN\CL.EXE")) { $env:RDCU_MSVC6 = $kitDir; break } } }
if (-not $env:WATCOM) { $kitDir = Join-Path $Root "tools\watcom"; if (Test-Path -LiteralPath $kitDir) { $env:WATCOM = $kitDir } }
if ($Msvc -eq "") { $Msvc = $env:RDCU_MSVC6 }
if ($Ddk -eq "") { $Ddk = $env:RDCU_W2KDDK }
if (-not $Ddk) { $Ddk = Join-Path $Root "tools\ntddk" }
if ($Ddk98 -eq "") { $Ddk98 = $env:RDCU_DDK98 }
if (-not $Ddk98) { $Ddk98 = Join-Path $Root "tools\win98ddk-extracted" }
if ($Out -eq "") { $Out = Join-Path $Root "out\prn-wdm" }
$Printer = Join-Path $Root "src\class\printer"
$Common = Join-Path $Root "src\common"
$Adapt = Join-Path $Root "src\adapt"
$Inc = Join-Path $Root "src\include"
$Image = "rdcuprn"
$Sources = @("$Printer\rdcuprwd.c", "$Printer\rdcupren.c", "$Printer\rdcuprco.c",
             "$Common\rdcuclut.c", "$Common\rdcuplat.c", "$Adapt\rdcuclaw.c", "$Adapt\rdcuclwh.c",
             "$Adapt\rdcuclau.c", "$Adapt\rdcuclwm.c")

function Fail([string]$m) { Write-Host "build-prn.ps1: $m"; exit 1 }

if (-not $Msvc) { Fail "no MSVC 6.0: -Msvc or RDCU_MSVC6" }
$W98Lib = "$Ddk98\all\LIBS_DDK"
$need = @("$Msvc\VC98\BIN\CL.EXE", "$Msvc\VC98\BIN\LINK.EXE", "$Msvc\Common\MSDev98\Bin\MSPDB60.DLL",
          "$Ddk\bin\rc.exe", "$Ddk\inc\wdm.h", "$Ddk\inc\usbdi.h", "$Ddk\libfre\i386\wdm.lib", "$Ddk\libfre\i386\ntoskrnl.lib",
          "$W98Lib\LIB_I386_FREE_WDM.LIB", "$W98Lib\LIB_I386_FREE_HAL.LIB", "$W98Lib\LIB_I386_FREE_NTOSKRNL.LIB")
foreach ($f in $need) { if (-not (Test-Path -LiteralPath $f)) { Fail "missing $f" } }
$Msvc = (Resolve-Path -LiteralPath $Msvc).Path
$Ddk = (Resolve-Path -LiteralPath $Ddk).Path

New-Item -ItemType Directory -Force -Path $Out | Out-Null
$Out = (Resolve-Path -LiteralPath $Out).Path
$old = @{}
foreach ($k in @("PATH", "INCLUDE", "LIB", "LIBPATH", "CL", "_CL_", "LINK", "_LINK_")) { $old[$k] = [Environment]::GetEnvironmentVariable($k) }
$script:log = ""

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

$Dir = Join-Path $Out "x86"
New-Item -ItemType Directory -Force -Path $Dir | Out-Null
Get-ChildItem -LiteralPath $Dir -File | Remove-Item -Force
$script:log = Join-Path $Dir "build.log"
[System.IO.File]::WriteAllText($script:log, "")
$Sys = "$Dir\$Image.sys"
try {
    foreach ($k in @("INCLUDE", "LIB", "LIBPATH", "CL", "_CL_", "LINK", "_LINK_")) { [Environment]::SetEnvironmentVariable($k, $null) }
    $vc = "$Msvc\VC98\BIN"
    $env:PATH = "$vc;$Msvc\Common\MSDev98\Bin;$($old['PATH'])"
    $cf = @("/nologo", "/c", "/W3", "/WX", "/Gz", "/Gy", "/GF", "/Zp8", "/Zl", "/D_X86_=1", "/Di386=1", "/DSTD_CALL",
            "/DCONDITION_HANDLING=1", "/DNT_UP=1", "/DNT_INST=0", "/DWIN32=100", "/D_NT1X_=100", "/DWINNT=1",
            "/D_WIN32_WINNT=0x0500", "/DWIN32_LEAN_AND_MEAN=1", "/DDEVL=1", "/Oxs", "/DDBG=0")
    $inc = @("/I$Ddk\inc\ddk\wdm", "/I$Ddk\inc\ddk", "/I$Ddk\inc", "/I$Msvc\VC98\Include",
             "/I$Printer", "/I$Adapt", "/I$Common", "/I$Inc")
    $objs = @()
    foreach ($s in $Sources) {
        $o = "$Dir\" + [System.IO.Path]::GetFileNameWithoutExtension($s) + ".obj"
        [void](Run "$vc\CL.EXE" ($cf + $inc + @("/Fo$o", $s)))
        $objs += $o
    }
    [void](Run "$Ddk\bin\rc.exe" @("/fo$Dir\$Image.res", "$Printer\$Image.rc"))
    [void](Run "$vc\LINK.EXE" (@("/nologo", "/DRIVER", "/SUBSYSTEM:NATIVE,4.00", "/ENTRY:DriverEntry@8", "/BASE:0x10000",
        "/ALIGN:0x20", "/NODEFAULTLIB", "/INCREMENTAL:NO", "/OPT:REF", "/OPT:ICF", "/MERGE:_PAGE=PAGE", "/MERGE:_TEXT=.text",
        "/MACHINE:IX86", "/RELEASE", "/MAP:$Dir\$Image.map", "/OUT:$Sys") + $objs + @("$Dir\$Image.res") +
        @("$Ddk\libfre\i386\wdm.lib", "$Ddk\libfre\i386\ntoskrnl.lib")))
    $headers = (Run "$vc\DUMPBIN.EXE" @("/headers", $Sys)) -join "`n"
    foreach ($w in @("(?m)^\s*14C machine", "(?m)^\s*4\.00 subsystem version", "(?m)^\s*1 subsystem \(Native\)")) {
        if ($headers -notmatch $w) { throw "${Image}.sys: its headers do not read $w" }
    }
    $surface = @{ "ntoskrnl.exe!zwwaitforsingleobject" = 1 }
    foreach ($l in [System.IO.File]::ReadAllLines("$Root\scripts\imports\winwdm-surface.exports")) {
        $t = $l.Trim()
        if ($t -ne "" -and -not $t.StartsWith("#")) { $surface[$t.ToLowerInvariant()] = 1 }
    }
    foreach ($l in [System.IO.File]::ReadAllLines("$Root\scripts\imports\$Image.imports")) {
        $t = $l.Trim()
        if ($t -eq "" -or $t.StartsWith("#")) { continue }
        if (-not $surface.ContainsKey($t.ToLowerInvariant())) { throw "${Image}.imports: $t is not in winwdm-surface.exports" }
    }
    # Every listed import a name the Windows 98 DDK's own import libraries
    # declare (a declaration; the export lists are the check); its NTOSKRNL
    # library beside WDM, for the calls WDM's does not carry.
    $declared = @{}
    foreach ($l in @("WDM", "HAL", "NTOSKRNL")) {
        foreach ($t in (Run "$vc\DUMPBIN.EXE" @("/exports", "$W98Lib\LIB_I386_FREE_$l.LIB"))) {
            if ($t -match '^\s+[_@]?(\w+)(@\d+)?\s*$') { $declared[$Matches[1]] = 1 }
        }
    }
    foreach ($l in [System.IO.File]::ReadAllLines("$Root\scripts\imports\$Image.imports")) {
        if ($l -match '^[^#!]+!(\w+)$' -and -not $declared.ContainsKey($Matches[1])) { throw "${Image}.imports: $($Matches[1]) is in no Windows 98 DDK import library" }
    }
} catch {
    Write-Host "build-prn.ps1: $($_.Exception.Message)"
    exit 1
} finally {
    foreach ($k in $old.Keys) { [Environment]::SetEnvironmentVariable($k, $old[$k]) }
}
$ps = (Get-Process -Id $PID).Path
& $ps -NoProfile -ExecutionPolicy Bypass -File (Join-Path $PSScriptRoot "check-imports.ps1") -BinDir $Dir
if ($LASTEXITCODE -ne 0) { Fail "the import check failed" }
Write-Host ("  x86\$Image.sys {0} bytes, SHA-256 {1}" -f (Get-Item -LiteralPath $Sys).Length, (Get-FileHash -Algorithm SHA256 -LiteralPath $Sys).Hash.ToLowerInvariant())
exit 0
