# build-video.ps1 - the WDM build of the webcam's stream class minidriver
# (design record 0044, section 16; roadmap task 8.2, step 5; question 842):
# the WDM file src\class\video\rdcuvdsm.c, the request policy rdcuvdfl.c, the
# formats and the conversion rdcuvdfm.c, the controls map rdcuvdpc.c, the
# video core rdcuvdco.c and its helper src\common\rdcuclut.c, and the URB
# adapter and WDM host of src\adapt (rdcuclaw.c, rdcuclwh.c, rdcuclau.c,
# rdcuclwm.c), compiled with MSVC 6.0 and the Windows 2000 DDK's headers, and
# linked into rdcuvdu.sys (the name proposed, question 842); its imports held
# to its list and to the Windows 98 first edition and Second Edition lists.
# Not packaged by this script; rdcuvdu.inf is written by rdc-usb-windows's
# installer (section 2).
#
#   powershell -NoProfile -ExecutionPolicy Bypass -File scripts\build-video.ps1
#       [-Msvc <MSVC 6.0 folder>] [-Ddk <Windows 2000 DDK>] [-Ddk98 <98 DDK>]
#       [-Out <dir>]
#
# -Msvc defaults to RDCU_MSVC6, else tools\MSVC600 or tools\msvc6; -Ddk to
# RDCU_W2KDDK, else tools\ntddk; -Ddk98 to RDCU_DDK98, else
# tools\win98ddk-extracted.
#
# The image is x86 alone (record 0044, section 2): Windows 98 first edition,
# 98 SE, ME, 2000 and XP before SP2, every x64 system having Windows' own
# driver, so no amd64 image is built (the four toolchains' rule is met by
# the core's own builds).
#
# The flags of scripts\build-msfe.ps1: MSVC 6.0 with the Windows 2000 DDK's
# headers, wdm.lib and, for the calls its wdm.lib lacks, ntoskrnl.lib
# (/W3 /WX), linked also with the Windows 98 DDK's STREAM.LIB for the four
# StreamClass names. The formats and the controls map are src\class\video's
# rdcuvdfm.c and rdcuvdpc.c (record 0044, section 16, question 918).
#
# Checks: the URB adapter's number checks, in the compile (rdcuclaw.c); the
# PE headers (x86, subsystem 4.00, native); the imports against
# scripts\imports\rdcuvdu.imports and the Windows 98 first edition and
# Second Edition lists (scripts\check-imports.ps1), and against the Windows
# 98 DDK's own import libraries (WDM, HAL, NTOSKRNL and STREAM).
#
# What it makes, in -Out (default out\video-wdm): x86\rdcuvdu.sys and
# x86\rdcucam.exe (record 0075), with their maps and build logs.
# Exit 0 when both are built and every check passed; 1 otherwise.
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
# Kits: RDCU_MSVC6 wins when set; else tools\MSVC600 or tools\msvc6.
if (-not $env:RDCU_MSVC6) { foreach ($kitName in @("MSVC600", "msvc6")) { $kitDir = Join-Path $Root "tools\$kitName"; if (Test-Path -LiteralPath (Join-Path $kitDir "VC98\BIN\CL.EXE")) { $env:RDCU_MSVC6 = $kitDir; break } } }
if ($Msvc -eq "") { $Msvc = $env:RDCU_MSVC6 }
if ($Ddk -eq "") { $Ddk = $env:RDCU_W2KDDK }
if (-not $Ddk) { $Ddk = Join-Path $Root "tools\ntddk" }
if ($Ddk98 -eq "") { $Ddk98 = $env:RDCU_DDK98 }
if (-not $Ddk98) { $Ddk98 = Join-Path $Root "tools\win98ddk-extracted" }
if ($Out -eq "") { $Out = Join-Path $Root "out\video-wdm" }
$Video = Join-Path $Root "src\class\video"
$Adapt = Join-Path $Root "src\adapt"
$Common = Join-Path $Root "src\common"
$Inc = Join-Path $Root "src\include"
$Sources = @("$Video\rdcuvdsm.c", "$Video\rdcuvdfl.c", "$Video\rdcuvdfm.c", "$Video\rdcuvdpc.c",
             "$Video\rdcuvdco.c", "$Common\rdcuclut.c", "$Common\rdcuplat.c", "$Adapt\rdcuclaw.c", "$Adapt\rdcuclwh.c", "$Adapt\rdcuclau.c", "$Adapt\rdcuclwm.c")
$Image = "rdcuvdu"

function Fail([string]$m) { Write-Host "build-video.ps1: $m"; exit 1 }

if (-not $Msvc) { Fail "no MSVC 6.0: -Msvc or RDCU_MSVC6" }
$W98Lib = "$Ddk98\all\LIBS_DDK"
$Stream98 = "$W98Lib\LIB_I386_FREE_STREAM.LIB"
if (-not (Test-Path -LiteralPath $Stream98)) { $Stream98 = "$Ddk98\lib\i386\free\STREAM.LIB" }
$need = @("$Msvc\VC98\BIN\CL.EXE", "$Msvc\VC98\BIN\LINK.EXE", "$Msvc\Common\MSDev98\Bin\MSPDB60.DLL",
          "$Ddk\bin\rc.exe", "$Ddk\inc\wdm.h", "$Ddk\inc\ksmedia.h", "$Ddk\inc\ddk\wdm\strmini.h",
          "$Ddk\libfre\i386\wdm.lib", "$Ddk\libfre\i386\ntoskrnl.lib",
          "$W98Lib\LIB_I386_FREE_WDM.LIB", "$W98Lib\LIB_I386_FREE_HAL.LIB", "$W98Lib\LIB_I386_FREE_NTOSKRNL.LIB",
          $Stream98, "$Inc\rdcutypes.h",
          "$Video\rdcuvdsm.c", "$Video\rdcuvdfl.c", "$Video\rdcuvdco.c", "$Common\rdcuclut.c", "$Common\rdcuplat.c",
          "$Adapt\rdcuclaw.c", "$Adapt\rdcuclwh.c", "$Adapt\rdcuclau.c", "$Adapt\rdcuclwm.c")
foreach ($f in $need) { if (-not (Test-Path -LiteralPath $f)) { Fail "missing $f" } }
foreach ($f in @("$Video\rdcuvdfm.c", "$Video\rdcuvdpc.c")) {
    if (-not (Test-Path -LiteralPath $f)) { Fail "missing $f" }
}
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

function Start-Dir([string]$Name) {
    # A fresh output folder: nothing of an earlier build is taken for this one's.
    $d = Join-Path $Out $Name
    New-Item -ItemType Directory -Force -Path $d | Out-Null
    Get-ChildItem -LiteralPath $d -File | Remove-Item -Force
    $script:log = Join-Path $d "build.log"
    [System.IO.File]::WriteAllText($script:log, "")
    return $d
}

function Check-Headers([string]$Exe, [string[]]$Pre, [string]$Sys, [string[]]$Want) {
    $headers = (Run $Exe ($Pre + @("/headers", $Sys))) -join "`n"
    foreach ($w in $Want) { if ($headers -notmatch $w) { throw "${Sys}: its headers do not read $w" } }
}

function Declared-98([string]$Vc, [string]$List) {
    # The Windows 98 DDK's own import libraries: what NTKERN, HAL and the
    # stream class declare for Windows 98 (a declaration; the export lists
    # are the check); its NTOSKRNL library beside WDM, for the calls WDM's
    # does not carry, and its STREAM library for the StreamClass names.
    $declared = @{}
    foreach ($l in @("WDM", "HAL", "NTOSKRNL")) {
        foreach ($t in (Run "$Vc\DUMPBIN.EXE" @("/exports", "$W98Lib\LIB_I386_FREE_$l.LIB"))) {
            if ($t -match '^\s+[_@]?(\w+)(@\d+)?\s*$') { $declared[$Matches[1]] = 1 }
        }
    }
    foreach ($t in (Run "$Vc\DUMPBIN.EXE" @("/exports", $Stream98))) {
        if ($t -match '^\s+[_@]?(\w+)(@\d+)?\s*$') { $declared[$Matches[1]] = 1 }
    }
    foreach ($l in [System.IO.File]::ReadAllLines($List)) {
        if ($l -match '^[^#!]+!(\w+)$' -and -not $declared.ContainsKey($Matches[1])) { throw "${Image}.imports: $($Matches[1]) is in no Windows 98 DDK import library" }
    }
}

$Dir = Start-Dir "x86"
try {
    foreach ($k in @("INCLUDE", "LIB", "LIBPATH", "CL", "_CL_", "LINK", "_LINK_")) { [Environment]::SetEnvironmentVariable($k, $null) }
    $vc = "$Msvc\VC98\BIN"
    $env:PATH = "$vc;$Msvc\Common\MSDev98\Bin;$($old['PATH'])"
    $cf = @("/nologo", "/c", "/W3", "/WX", "/Gz", "/Gy", "/GF", "/Zp8", "/Zl", "/D_X86_=1", "/Di386=1", "/DSTD_CALL",
            "/DCONDITION_HANDLING=1", "/DNT_UP=1", "/DNT_INST=0", "/DWIN32=100", "/D_NT1X_=100", "/DWINNT=1",
            "/D_WIN32_WINNT=0x0500", "/DWIN32_LEAN_AND_MEAN=1", "/DDEVL=1", "/Oxs", "/DDBG=0")
    $inc = @("/I$Ddk\inc\ddk\wdm", "/I$Ddk\inc\ddk", "/I$Ddk\inc", "/I$Msvc\VC98\Include",
             "/I$Video", "/I$Adapt", "/I$Common", "/I$Inc")
    $objs = @()
    foreach ($s in $Sources) {
        $o = "$Dir\" + [System.IO.Path]::GetFileNameWithoutExtension($s) + ".obj"
        [void](Run "$vc\CL.EXE" ($cf + $inc + @("/Fo$o", $s)))
        $objs += $o
    }
    [void](Run "$Ddk\bin\rc.exe" @("/fo$Dir\$Image.res", "$Video\$Image.rc"))
    [void](Run "$vc\LINK.EXE" (@("/nologo", "/DRIVER", "/SUBSYSTEM:NATIVE,4.00", "/ENTRY:DriverEntry@8", "/BASE:0x10000",
        "/ALIGN:0x20", "/NODEFAULTLIB", "/INCREMENTAL:NO", "/OPT:REF", "/OPT:ICF", "/MERGE:_PAGE=PAGE", "/MERGE:_TEXT=.text",
        "/MACHINE:IX86", "/RELEASE", "/MAP:$Dir\$Image.map", "/OUT:$Dir\$Image.sys") + $objs + @("$Dir\$Image.res") +
        @("$Ddk\libfre\i386\wdm.lib", "$Ddk\libfre\i386\ntoskrnl.lib", $Stream98)))
    Check-Headers "$vc\DUMPBIN.EXE" @() "$Dir\$Image.sys" @("(?m)^\s*14C machine", "(?m)^\s*4\.00 subsystem version", "(?m)^\s*1 subsystem \(Native\)")
    Declared-98 $vc "$Root\scripts\imports\$Image.imports"
} catch {
    Write-Host "build-video.ps1: $($_.Exception.Message)"
    exit 1
} finally {
    foreach ($k in $old.Keys) { [Environment]::SetEnvironmentVariable($k, $old[$k]) }
}
# The image's imports against its list and both Windows 98 lists (every
# import listed, every listed one in both).
$ps = (Get-Process -Id $PID).Path
& $ps -NoProfile -ExecutionPolicy Bypass -File (Join-Path $PSScriptRoot "check-imports.ps1") -BinDir $Dir
if ($LASTEXITCODE -ne 0) { Fail "the import check failed" }
& $ps -NoProfile -ExecutionPolicy Bypass -File (Join-Path $PSScriptRoot "build-viewer.ps1") -Msvc $Msvc -Out $Out
if ($LASTEXITCODE -ne 0) { Fail "the viewer build or import check failed" }
Write-Host ("  x86\rdcuvdu.sys {0} bytes, SHA-256 {1}" -f (Get-Item -LiteralPath "$Dir\$Image.sys").Length, (Get-FileHash -Algorithm SHA256 -LiteralPath "$Dir\$Image.sys").Hash.ToLowerInvariant())
exit 0
