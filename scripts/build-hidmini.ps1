# build-hidmini.ps1 - the WDM build of this project's HID minidriver (design
# record 0036, sections 2.4 to 2.6; record 0023, step 4; question 691): the
# WDM file src\basic\hid\rdcuhdmw.c with the HID core's three files (its USB
# half for a minidriver, RdcuHidPassClass), the helper of src\common it uses
# (rdcuclut.c) and the URB adapter and the WDM host of src\adapt
# (rdcuclaw.c, rdcuclwh.c, rdcuclau.c, rdcuclwm.c), compiled with MSVC 6.0
# and the Windows 2000 DDK and linked into rdcuhdu.sys (the name proposed,
# question 690), for x86 alone: it serves Windows 95 and NT 3.1 to 4.0, the
# systems where the HID class is this project's stand-in. Not packaged by
# this script.
#
#   powershell -NoProfile -ExecutionPolicy Bypass -File scripts\build-hidmini.ps1
#       [-Msvc <MSVC 6.0 folder>] [-Ddk <Windows 2000 DDK>] [-Ddk98 <98 DDK>]
#       [-Out <dir>]
#
# -Msvc defaults to RDCU_MSVC6; -Ddk to RDCU_W2KDDK, else tools\ntddk; -Ddk98
# to RDCU_DDK98, else tools\win98ddk-extracted.
#
# The flags of scripts\build-msfe.ps1's x86 image: MSVC 6.0 with the Windows
# 2000 DDK's headers, wdm.lib, ntoskrnl.lib for the calls its wdm.lib lacks,
# and hidclass.lib for HidRegisterMinidriver (/W3 /WX).
#
# Checks: the URB adapter's number checks, in the compile (rdcuclaw.c); the
# PE headers (x86, subsystem 4.00, native); the imports against
# scripts\imports\rdcuhdu.imports and the Windows 98 first edition and
# Second Edition lists (scripts\check-imports.ps1); every kernel and HAL
# import a name the Windows 98 DDK's own import libraries declare and a name
# of scripts\imports\winwdm-surface.exports, which both of rdc-winwdm's
# loaders give, with one name beyond that list, ZwWaitForSingleObject, which
# both loaders give too (record 0036, section 2.6); its one import of
# hidclass.sys, HidRegisterMinidriver, the stand-in's one export
# (src\basic\standin\hidclass\hidclass.def), and no other of that module.
#
# What it makes, in -Out (default out\hidmini-wdm): x86\rdcuhdu.sys with its
# map and build log. Exit 0 when it is built and every check passed; 1
# otherwise.
#
# -CoreDir is accepted so that callers that still pass it are not refused;
# nothing of it is read (record 0051).
#
# Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.

[CmdletBinding()]
param(
    [string]$Msvc = "",
    [string]$Ddk = "",
    [string]$Ddk98 = "",
    [string]$CoreDir = "",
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
if ($Out -eq "") { $Out = Join-Path $Root "out\hidmini-wdm" }
$Adapt = Join-Path $Root "src\adapt"
$Common = Join-Path $Root "src\common"
$Hid = Join-Path $Root "src\basic\hid"
$Inc = Join-Path $Root "src\include"
$Sources = @("$Hid\rdcuhdmw.c", "$Hid\rdcuhdco.c", "$Hid\rdcuhdrp.c", "$Hid\rdcuhdtp.c", "$Common\rdcuclut.c", "$Common\rdcuplat.c",
             "$Adapt\rdcuclaw.c", "$Adapt\rdcuclwh.c", "$Adapt\rdcuclau.c", "$Adapt\rdcuclwm.c")
$Image = "rdcuhdu"
# The names beyond winwdm-surface.exports that both of rdc-winwdm's loaders give (record 0036, section 2.6)
$Beyond = @("ntoskrnl.exe!zwwaitforsingleobject")

function Fail([string]$m) { Write-Host "build-hidmini.ps1: $m"; exit 1 }

if (-not $Msvc) { Fail "no MSVC 6.0: -Msvc or RDCU_MSVC6" }
$W98Lib = "$Ddk98\all\LIBS_DDK"
$need = @("$Msvc\VC98\BIN\CL.EXE", "$Msvc\VC98\BIN\LINK.EXE", "$Msvc\Common\MSDev98\Bin\MSPDB60.DLL",
          "$Ddk\inc\wdm.h", "$Ddk\inc\usbdi.h", "$Ddk\inc\hidclass.h", "$Ddk\libfre\i386\wdm.lib",
          "$Ddk\libfre\i386\ntoskrnl.lib", "$Ddk\libfre\i386\hidclass.lib",
          "$W98Lib\LIB_I386_FREE_WDM.LIB", "$W98Lib\LIB_I386_FREE_HAL.LIB", "$W98Lib\LIB_I386_FREE_NTOSKRNL.LIB",
          "$Inc\rdcutypes.h", "$Root\scripts\imports\winwdm-surface.exports",
          "$Root\src\basic\standin\hidclass\hidclass.def")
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

function Read-List([string]$Path) {
    # The module!name lines of a list, comments and blank lines left out, in lower case.
    $set = @{}
    foreach ($l in [System.IO.File]::ReadAllLines($Path)) {
        $t = $l.Trim()
        if ($t -eq "" -or $t.StartsWith("#") -or $t.StartsWith(";")) { continue }
        $set[$t.ToLowerInvariant()] = 1
    }
    return $set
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
            "/D_WIN32_WINNT=0x0500", "/DWIN32_LEAN_AND_MEAN=1", "/DDEVL=1", "/Oxs", "/DDBG=0",
            "/I$Ddk\inc\ddk\wdm", "/I$Ddk\inc\ddk", "/I$Ddk\inc", "/I$Msvc\VC98\Include",
            "/I$Hid", "/I$Adapt", "/I$Common", "/I$Inc")
    $objs = @()
    foreach ($s in $Sources) {
        $o = "$Dir\" + [System.IO.Path]::GetFileNameWithoutExtension($s) + ".obj"
        [void](Run "$vc\CL.EXE" ($cf + @("/Fo$o", $s)))
        $objs += $o
    }
    [void](Run "$vc\LINK.EXE" (@("/nologo", "/DRIVER", "/SUBSYSTEM:NATIVE,4.00", "/ENTRY:DriverEntry@8", "/BASE:0x10000",
        "/ALIGN:0x20", "/NODEFAULTLIB", "/INCREMENTAL:NO", "/OPT:REF", "/OPT:ICF", "/MERGE:_PAGE=PAGE", "/MERGE:_TEXT=.text",
        "/MACHINE:IX86", "/RELEASE", "/MAP:$Dir\$Image.map", "/OUT:$Sys") + $objs +
        @("$Ddk\libfre\i386\wdm.lib", "$Ddk\libfre\i386\ntoskrnl.lib", "$Ddk\libfre\i386\hidclass.lib")))
    $headers = (Run "$vc\DUMPBIN.EXE" @("/headers", $Sys)) -join "`n"
    foreach ($w in @("(?m)^\s*14C machine", "(?m)^\s*4\.00 subsystem version", "(?m)^\s*1 subsystem \(Native\)")) {
        if ($headers -notmatch $w) { throw "${Image}.sys: its headers do not read $w" }
    }
    # The kernel and HAL imports of the list: each declared by the Windows 98 DDK's import
    # libraries (WDM, HAL and NTOSKRNL) and each given by both of rdc-winwdm's loaders; the
    # hidclass.sys imports: the stand-in's one export alone.
    $declared = @{}
    foreach ($l in @("WDM", "HAL", "NTOSKRNL")) {
        foreach ($t in (Run "$vc\DUMPBIN.EXE" @("/exports", "$W98Lib\LIB_I386_FREE_$l.LIB"))) {
            if ($t -match '^\s+[_@]?(\w+)(@\d+)?\s*$') { $declared[$Matches[1].ToLowerInvariant()] = 1 }
        }
    }
    $surface = Read-List "$Root\scripts\imports\winwdm-surface.exports"
    foreach ($b in $Beyond) { $surface[$b] = 1 }
    $standin = @{}
    $inExports = $false
    foreach ($l in [System.IO.File]::ReadAllLines("$Root\src\basic\standin\hidclass\hidclass.def")) {
        $t = $l.Trim()
        if ($t -eq "" -or $t.StartsWith(";")) { continue }
        if ($t -eq "EXPORTS") { $inExports = $true; continue }
        if ($inExports) { $standin["hidclass.sys!" + $t.ToLowerInvariant()] = 1 }
    }
    $listed = Read-List "$Root\scripts\imports\$Image.imports"
    foreach ($k in $listed.Keys) {
        if ($k.StartsWith("hidclass.sys!")) {
            if (-not $standin.ContainsKey($k)) { throw "${Image}.imports: $k is not an export of the stand-in (hidclass.def)" }
            continue
        }
        $n = $k.Substring($k.IndexOf("!") + 1)
        if (-not $declared.ContainsKey($n)) { throw "${Image}.imports: $k is in no Windows 98 DDK import library" }
        if (-not $surface.ContainsKey($k)) { throw "${Image}.imports: $k is not in winwdm-surface.exports nor named beyond it" }
    }
} catch {
    Write-Host "build-hidmini.ps1: $($_.Exception.Message)"
    exit 1
} finally {
    foreach ($k in $old.Keys) { [Environment]::SetEnvironmentVariable($k, $old[$k]) }
}
# The image's imports against its list and both Windows 98 lists (every import listed, every
# listed one in both).
$ps = (Get-Process -Id $PID).Path
& $ps -NoProfile -ExecutionPolicy Bypass -File (Join-Path $PSScriptRoot "check-imports.ps1") -BinDir $Dir
if ($LASTEXITCODE -ne 0) { Fail "the import check failed" }
Write-Host ("  x86\{0}.sys {1} bytes, SHA-256 {2}" -f $Image, (Get-Item -LiteralPath $Sys).Length, (Get-FileHash -Algorithm SHA256 -LiteralPath $Sys).Hash.ToLowerInvariant())
exit 0
