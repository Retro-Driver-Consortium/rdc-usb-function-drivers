# build-aufe.ps1 - the WDM build of the audio core's PortCls front end
# (design record 0043, section 12; roadmap task 7.10, step 3; question
# 1046): the PortCls file src\class\audio\rdcuauwd.cpp, its glue rdcuauwg.c
# and pure part rdcuaufe.c, the audio core's class table, stream engine and
# the arrived modules they call, and the URB adapter and the WDM host of
# src\adapt (rdcuclaw.c, rdcuclwh.c, rdcuclau.c, rdcuclwm.c), compiled with
# the repository's WDM toolchains, with the version resource rdcuaud.rc,
# and linked into rdcuaud.sys (the name proposed, question 1045); its
# imports held to its lists and to the Windows 98 first edition and Second
# Edition lists. Not packaged by this script; rdcuaud.inf is copied beside
# each image, and the manufacturer set's src\manufacturer\inf\rdcumidm.inf
# beside the x86 one (record 0050, section 10).
#
#   powershell -NoProfile -ExecutionPolicy Bypass -File scripts\build-aufe.ps1
#       [-Msvc <MSVC 6.0 folder>] [-Ddk <Windows 2000 DDK>] [-Ddk98 <98 DDK>]
#       [-Wdk <WDK 7.1>] [-Out <dir>] [-LogE9]
#
# -Msvc defaults to RDCU_MSVC6, else tools\MSVC600 or tools\msvc6; -Ddk to
# RDCU_W2KDDK, else tools\ntddk; -Ddk98 to RDCU_DDK98, else
# tools\win98ddk-extracted; -Wdk to RDCU_WDK71, else tools\WinDDK71.
#
# The flags of scripts\build-aufe.ps1: x86 with MSVC 6.0 and the Windows
# 2000 DDK's headers, wdm.lib, portcls.lib and ntoskrnl.lib (/W3 /WX; the
# C++ file with /GR-, as uac2 was built); amd64 with WDK 7.1's compiler,
# headers and Windows Server 2003 libraries (/W3 /WX). Audio is for Windows
# 98 Second Edition and later (README.md: kernel streaming and the audio
# port layers have no stand-in), so the image is not held to rdc-winwdm's
# surface.
#
# Checks: the URB adapter's number checks and the C++ file's layout checks,
# in the compile; the PE headers (x86, subsystem 4.00; amd64, 5.02; both
# native); the x86 imports against scripts\imports\rdcuaud.imports and the
# Windows 98 first edition and Second Edition lists
# (scripts\check-imports.ps1), and against the Windows 98 DDK's own import
# libraries (its WDM, HAL, NTOSKRNL and PORTCLS libraries); the amd64
# imports against scripts\imports\rdcuaud.amd64.imports.
#
# What it makes, in -Out (default out\audio-wdm): x86\rdcuaud.sys and
# amd64\rdcuaud.sys with their maps, build logs and rdcuaud.inf, and
# x86\rdcumidm.inf. Exit 0 when both are built and every check passed; 1
# otherwise.
#
# -LogE9 builds the x86 start probe (record 0063) in out\audio-wdm-e9
# by default. The amd64 image uses the regular flags.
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
    [string]$Wdk = "",
    [string]$CoreDir = "",
    [string]$Out = "",
    [switch]$LogE9
)

$ErrorActionPreference = "Stop"
Set-StrictMode -Version 2.0
. (Join-Path $PSScriptRoot "driverver.ps1")
$Root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot "..")).Path
# Kits: RDCU_MSVC6 and WATCOM win when set; else tools\MSVC600 or tools\msvc6, and tools\watcom.
if (-not $env:RDCU_MSVC6) { foreach ($kitName in @("MSVC600", "msvc6")) { $kitDir = Join-Path $Root "tools\$kitName"; if (Test-Path -LiteralPath (Join-Path $kitDir "VC98\BIN\CL.EXE")) { $env:RDCU_MSVC6 = $kitDir; break } } }
# RDCU_WDK71 wins when set; else tools\WinDDK71.
if (-not $env:RDCU_WDK71) { $kitDir = Join-Path $Root "tools\WinDDK71"; if (Test-Path -LiteralPath (Join-Path $kitDir "bin\x86\amd64\cl.exe")) { $env:RDCU_WDK71 = $kitDir } }
if ($Msvc -eq "") { $Msvc = $env:RDCU_MSVC6 }
if ($Ddk -eq "") { $Ddk = $env:RDCU_W2KDDK }
if (-not $Ddk) { $Ddk = Join-Path $Root "tools\ntddk" }
if ($Ddk98 -eq "") { $Ddk98 = $env:RDCU_DDK98 }
if (-not $Ddk98) { $Ddk98 = Join-Path $Root "tools\win98ddk-extracted" }
if ($Wdk -eq "") { $Wdk = $env:RDCU_WDK71 }
if (-not $Wdk) { $Wdk = Join-Path $Root "tools\WinDDK71" }
if ($Out -eq "") {
    $Out = Join-Path $Root $(if ($LogE9) { "out\audio-wdm-e9" } else { "out\audio-wdm" })
}
$Adapt = Join-Path $Root "src\adapt"
$Common = Join-Path $Root "src\common"
$Audio = Join-Path $Root "src\class\audio"
$Midi = Join-Path $Root "src\class\midi"
$Inc = Join-Path $Root "src\include"
$Sources = @("$Midi\rdcumdwd.cpp", "$Midi\rdcumdwg.c", "$Midi\rdcumden.c", "$Midi\rdcumdpk.c", "$Midi\rdcumdds.c", "$Midi\rdcumdum.c", "$Audio\rdcuaufn.c", "$Audio\rdcuauwd.cpp", "$Audio\rdcuauwg.c", "$Audio\rdcuaufe.c", "$Audio\rdcuaucl.c", "$Audio\rdcuaues.c",
             "$Audio\rdcuaupl.c", "$Audio\rdcuaura.c", "$Audio\rdcuaufb.c", "$Audio\rdcuaupc.c", "$Audio\rdcuaucv.c",
             "$Audio\rdcuauck.c", "$Audio\rdcuaudv.c", "$Audio\rdcuaudd.c", "$Audio\rdcuaud1.c", "$Audio\rdcuaum1.c",
             "$Audio\rdcuaufm.c", "$Audio\rdcuaud3.c", "$Audio\rdcuaulv.c", "$Audio\rdcuaucp.c", "$Audio\rdcuauca.c", "$Audio\rdcuauvo.c", "$Audio\rdcuauct.c",
             "$Common\rdcuplat.c", "$Adapt\rdcuclaw.c", "$Adapt\rdcuclwh.c", "$Adapt\rdcuclau.c", "$Adapt\rdcuclwm.c")
$Image = "rdcuaud"
# The Windows 2000 DDK calls its IUnknown header unknown.h while its portcls.h
# includes punknown.h: the test set's punknown.h, which includes the kit's
# unknown.h unchanged, is found last, after every kit folder (x86 only).
$PUnknown = Join-Path $Root "src\test\audio\common"

function Fail([string]$m) { Write-Host "build-aufe.ps1: $m"; exit 1 }

if (-not $Msvc) { Fail "no MSVC 6.0: -Msvc or RDCU_MSVC6" }
$W98Lib = "$Ddk98\all\LIBS_DDK"
$need = @("$Msvc\VC98\BIN\CL.EXE", "$Msvc\VC98\BIN\LINK.EXE", "$Msvc\Common\MSDev98\Bin\MSPDB60.DLL",
          "$Ddk\inc\wdm.h", "$Ddk\inc\portcls.h", "$Ddk\bin\rc.exe", "$Ddk\libfre\i386\wdm.lib",
          "$Ddk\libfre\i386\ntoskrnl.lib", "$Ddk\libfre\i386\portcls.lib",
          "$W98Lib\LIB_I386_FREE_WDM.LIB", "$W98Lib\LIB_I386_FREE_HAL.LIB", "$W98Lib\LIB_I386_FREE_NTOSKRNL.LIB",
          "$W98Lib\LIB_I386_FREE_PORTCLS.LIB",
          "$Wdk\bin\x86\amd64\cl.exe", "$Wdk\bin\x86\rc.exe", "$Wdk\inc\ddk\wdm.h", "$Wdk\inc\ddk\portcls.h",
          "$Wdk\inc\ddk\usbbusif.h", "$Wdk\inc\api\usbdi.h", "$Wdk\lib\wnet\amd64\ntoskrnl.lib",
          "$Wdk\lib\wnet\amd64\hal.lib", "$Wdk\lib\wnet\amd64\portcls.lib", "$Inc\rdcutypes.h",
          "$Audio\rdcuaud.rc", "$Audio\rdcuaud.inf")
foreach ($f in $need) { if (-not (Test-Path -LiteralPath $f)) { Fail "missing $f" } }
$Msvc = (Resolve-Path -LiteralPath $Msvc).Path
$Ddk = (Resolve-Path -LiteralPath $Ddk).Path
$Wdk = (Resolve-Path -LiteralPath $Wdk).Path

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
    # The Windows 98 DDK's own import libraries: what NTKERN, HAL and PortCls
    # declare for Windows 98 (a declaration; the export lists are the
    # check); its NTOSKRNL library beside WDM, for the calls WDM's does not
    # carry.
    $declared = @{}
    foreach ($l in @("WDM", "HAL", "NTOSKRNL", "PORTCLS")) {
        foreach ($t in (Run "$Vc\DUMPBIN.EXE" @("/exports", "$W98Lib\LIB_I386_FREE_$l.LIB"))) {
            if ($t -match '^\s+[_@]?(\w+)(@\d+)?\s*$') { $declared[$Matches[1]] = 1 }
        }
    }
    foreach ($l in [System.IO.File]::ReadAllLines($List)) {
        if ($l -match '^[^#!]+!(\w+)$' -and -not $declared.ContainsKey($Matches[1])) { throw "${Image}.imports: $($Matches[1]) is in no Windows 98 DDK import library" }
    }
}

$Dir86 = Start-Dir "x86"
try {
    foreach ($k in @("INCLUDE", "LIB", "LIBPATH", "CL", "_CL_", "LINK", "_LINK_")) { [Environment]::SetEnvironmentVariable($k, $null) }
    $vc = "$Msvc\VC98\BIN"
    $env:PATH = "$vc;$Msvc\Common\MSDev98\Bin;$($old['PATH'])"
    $cf86 = @("/nologo", "/c", "/W3", "/WX", "/Gz", "/Gy", "/GF", "/Zp8", "/Zl", "/D_X86_=1", "/Di386=1", "/DSTD_CALL",
              "/DCONDITION_HANDLING=1", "/DNT_UP=1", "/DNT_INST=0", "/DWIN32=100", "/D_NT1X_=100", "/DWINNT=1",
              "/D_WIN32_WINNT=0x0500", "/DWIN32_LEAN_AND_MEAN=1", "/DDEVL=1", "/Oxs", "/DDBG=0",
              "/I$Ddk\inc\ddk\wdm", "/I$Ddk\inc\ddk", "/I$Ddk\inc", "/I$Msvc\VC98\Include",
              "/DRDCUMD_SHARED_AUDIO=1", "/I$Midi", "/I$Audio", "/I$Adapt", "/I$Common", "/I$Inc", "/I$PUnknown")
    if ($LogE9) { $cf86 += @("/DRDCUCL_LOG_E9", "/DRDCUAU_START_TRACE") }
    $objs = @()
    foreach ($s in $Sources) {
        $o = "$Dir86\" + [System.IO.Path]::GetFileNameWithoutExtension($s) + ".obj"
        $extra = if ($s.EndsWith(".cpp")) { @("/GR-") } else { @() }
        [void](Run "$vc\CL.EXE" ($cf86 + $extra + @("/Fo$o", $s)))
        $objs += $o
    }
    [void](Run "$Ddk\bin\rc.exe" @("/fo$Dir86\$Image.res", "$Audio\rdcuaud.rc"))
    [void](Run "$vc\LINK.EXE" (@("/nologo", "/DRIVER", "/SUBSYSTEM:NATIVE,4.00", "/ENTRY:DriverEntry@8", "/BASE:0x10000",
        "/ALIGN:0x20", "/NODEFAULTLIB", "/INCREMENTAL:NO", "/OPT:REF", "/OPT:ICF", "/MERGE:_PAGE=PAGE", "/MERGE:_TEXT=.text",
        "/MACHINE:IX86", "/RELEASE", "/MAP:$Dir86\$Image.map", "/OUT:$Dir86\$Image.sys") + $objs +
        @("$Dir86\$Image.res", "$Ddk\libfre\i386\wdm.lib", "$Ddk\libfre\i386\ntoskrnl.lib", "$Ddk\libfre\i386\portcls.lib")))
    Check-Headers "$vc\DUMPBIN.EXE" @() "$Dir86\$Image.sys" @("(?m)^\s*14C machine", "(?m)^\s*4\.00 subsystem version", "(?m)^\s*1 subsystem \(Native\)")
    Declared-98 $vc "$Root\scripts\imports\$Image.imports"
    Copy-InfStamped "$Audio\rdcuaud.inf" "$Dir86\rdcuaud.inf"
    # the manufacturer set's MIDI device list for the same image (record
    # 0050, section 10), x86 only: its rows are for 98 SE, ME and 2000
    Copy-InfStamped "$Root\src\manufacturer\inf\rdcumidm.inf" "$Dir86\rdcumidm.inf"

    $Dir64 = Start-Dir "amd64"
    $wb = "$Wdk\bin\x86\amd64"
    $env:PATH = "$wb;$Wdk\bin\x86;$($old['PATH'])"
    $cf64 = @("/nologo", "/c", "/W3", "/WX", "/GS-", "/Gy", "/GF", "/Zl", "/D_AMD64_=1", "/DAMD64=1", "/D_WIN64=1",
              "/DNTDDI_VERSION=0x05020000", "/D_WIN32_WINNT=0x0502", "/DWINVER=0x0502", "/DWIN32_LEAN_AND_MEAN=1", "/Oxs", "/DDBG=0",
              "/I$Wdk\inc\ddk", "/I$Wdk\inc\api", "/I$Wdk\inc\crt", "/DRDCUMD_SHARED_AUDIO=1", "/I$Midi", "/I$Audio", "/I$Adapt", "/I$Common", "/I$Inc")
    $objs = @()
    foreach ($s in $Sources) {
        $o = "$Dir64\" + [System.IO.Path]::GetFileNameWithoutExtension($s) + ".obj"
        $extra = if ($s.EndsWith(".cpp")) { @("/GR-") } else { @() }
        [void](Run "$wb\cl.exe" ($cf64 + $extra + @("/Fo$o", $s)))
        $objs += $o
    }
    [void](Run "$Wdk\bin\x86\rc.exe" @("/i$Wdk\inc\api", "/fo$Dir64\$Image.res", "$Audio\rdcuaud.rc"))
    [void](Run "$wb\link.exe" (@("/nologo", "/DRIVER", "/SUBSYSTEM:NATIVE,5.02", "/ENTRY:DriverEntry", "/BASE:0x10000",
        "/NODEFAULTLIB", "/INCREMENTAL:NO", "/OPT:REF", "/OPT:ICF", "/MERGE:_PAGE=PAGE", "/MERGE:_TEXT=.text",
        "/MACHINE:AMD64", "/RELEASE", "/MAP:$Dir64\$Image.map", "/OUT:$Dir64\$Image.sys") + $objs +
        @("$Dir64\$Image.res", "$Wdk\lib\wnet\amd64\ntoskrnl.lib", "$Wdk\lib\wnet\amd64\hal.lib", "$Wdk\lib\wnet\amd64\portcls.lib")))
    Check-Headers "$wb\link.exe" @("/dump") "$Dir64\$Image.sys" @("(?m)^\s*8664 machine", "(?m)^\s*5\.02 subsystem version", "(?m)^\s*1 subsystem \(Native\)")
    Copy-InfStamped "$Audio\rdcuaud.inf" "$Dir64\rdcuaud.inf"
} catch {
    Write-Host "build-aufe.ps1: $($_.Exception.Message)"
    exit 1
} finally {
    foreach ($k in $old.Keys) { [Environment]::SetEnvironmentVariable($k, $old[$k]) }
}
$ps = (Get-Process -Id $PID).Path
& $ps -NoProfile -ExecutionPolicy Bypass -File (Join-Path $PSScriptRoot "check-imports.ps1") -BinDir $Dir86
if ($LASTEXITCODE -ne 0) { Fail "the import check failed" }
& $ps -NoProfile -ExecutionPolicy Bypass -File (Join-Path $PSScriptRoot "check-imports.ps1") -BinDir $Dir64 -Amd64
if ($LASTEXITCODE -ne 0) { Fail "the amd64 import check failed" }
foreach ($p in @("$Dir86\$Image.sys", "$Dir64\$Image.sys")) {
    Write-Host ("  {0} {1} bytes, SHA-256 {2}" -f $p.Substring($Out.Length + 1), (Get-Item -LiteralPath $p).Length, (Get-FileHash -Algorithm SHA256 -LiteralPath $p).Hash.ToLowerInvariant())
}
exit 0
