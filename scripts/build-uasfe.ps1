# build-uasfe.ps1 - the WDM build of the UAS driver's image (design record
# 0030; record 0037, sections 1 and 11; roadmap task 4.3; question 705):
# the front end src\basic\uas\rdcuasfd.c and rdcuaspd.c with its field
# map rdcuasfm.c, ids rdcuaswp.c and the bus's records rdcuasbr.c (record
# 0037, section 17.5), the UAS engine rdcuasxp.c with its
# decisions rdcuasdc.c and pure part rdcuasiu.c, the storage front end's
# SRB part src\basic\storage\rdcumsfs.c, the helpers of src\common it uses
# (rdcuclut.c, rdcuclsx.c, rdcuplat.c) and the URB adapter and the WDM host
# of src\adapt (rdcuclaw.c, rdcuclwh.c, rdcuclau.c, rdcuclwm.c), compiled
# with the repository's WDM toolchains and linked into rdcuas.sys (the name
# proposed, question 595); its imports held to its lists and to the Windows
# 98 first edition and Second Edition lists. In the x86 image alone, the
# units on Windows 98 and ME (design record 0047): rdcuasfv.c and the
# transport rdcuasmu.c, the storage unit core src\basic\storage\rdcumsco.c
# with its medium watch rdcumscw.c and src\common\rdcuscmd.c, and the
# storage upper side to the I/O Supervisor (rdcumsis.c, rdcumsip.c, the
# bridge's rdcumsib.c and its VxD part rdcumsiv.c), every x86 source
# compiled with RDCUMS_IB_UAS for the UAS image's names (rdcumsib.h); and
# the port driver file rdcuasio.pdr, rdcumsio.c and rdcumsib.c compiled
# with RDCUMS_IB_UAS and linked by LINK /VXD with src\basic\uas\
# rdcuasio.def. Not packaged by this script.
#
#   powershell -NoProfile -ExecutionPolicy Bypass -File scripts\build-uasfe.ps1
#       [-Msvc <MSVC 6.0 folder>] [-Ddk <Windows 2000 DDK>] [-Ddk98 <98 DDK>]
#       [-Wdk <WDK 7.1>] [-Out <dir>] [-LogE9] [-PublishMode <0|1|2>] [-NoTickClock]
#       [-DirectRequest | -DirectRaise] [-InlineRetire] [-NoPerf]
#
# -NoTickClock disables the tick clock.
# -NoPerf omits x86 IOS counters. With support built in, collection still
# requires the RdcUsbUasPerf registry value.
# Direct IOS request handling defaults to mode 0 (off).
# In the x86 image, -DirectRequest selects mode 1 (already at DISPATCH_LEVEL).
# -DirectRaise selects mode 2, allowing a raise from below DISPATCH_LEVEL.
# Both switches are for measurement builds.
# -InlineRetire compiles in inline URB retirement. Only x86 native IOS can use it.
#
# -LogE9 makes the test-only image of the class rig's UAS cases
# (tests/guests/winwdm, run_clswdm.py wdm --case uas --log-e9), as
# build-msfe.ps1 -LogE9 does for the storage image: the x86 sources
# compiled with RDCUCL_LOG_E9, every log line also written to port 0xE9,
# since Windows 2000 and XP show no DbgPrint without a debugger; -Out then
# defaults to out\uasfe-loge9. Never staged; the checks are the same.
#
# -Msvc defaults to RDCU_MSVC6; -Ddk to RDCU_W2KDDK, else tools\ntddk; -Ddk98
# to RDCU_DDK98, else tools\win98ddk-extracted; -Wdk to RDCU_WDK71, else
# tools\WinDDK71.
#
# The flags of scripts\build-uasfe.ps1: x86 with MSVC 6.0 and the Windows
# 2000 DDK's headers, wdm.lib and ntoskrnl.lib (/W3 /WX); amd64 with WDK
# 7.1's compiler, headers and Windows Server 2003 libraries (/W3 /WX). The
# amd64 image is built for the four toolchains' rule (AGENTS.md, "Coding
# style").
#
# Checks: the URB adapter's number checks and the front end's (rdcuaspd.c,
# the field map's numbers against the kit's), in the compile; the PE
# headers (x86, subsystem 4.00; amd64, 5.02; both native); the port driver
# file a VxD (DUMPBIN's file type and its LE header), its module RDCUASIO
# exporting its DDB _RDCUMSIO_DDB alone, importing no module; the x86 imports
# against scripts\imports\rdcuas.imports and the Windows 98 first edition
# and Second Edition lists, and against the Windows 98 DDK's own import
# libraries; the amd64 imports against scripts\imports\rdcuas.amd64.imports.
#
# What it makes, in -Out (default out\uasfe-wdm): x86\rdcuas.sys,
# x86\rdcuasio.pdr and amd64\rdcuas.sys with their maps and build logs. Exit 0 when both are
# built and every check passed; 1 otherwise.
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
    [switch]$LogE9,
    [switch]$NoTickClock,
    [switch]$NoPerf,
    [switch]$DirectRequest,
    [switch]$DirectRaise,
    [switch]$InlineRetire,
    [switch]$NoPublishRaiseIrql,
    [ValidateRange(0, 2)][int]$PublishMode = 2
)

$ErrorActionPreference = "Stop"
if ($DirectRequest -and $DirectRaise) { throw "-DirectRequest and -DirectRaise are mutually exclusive" }
if ($NoPublishRaiseIrql) {
    if ($PSBoundParameters.ContainsKey("PublishMode") -and $PublishMode -ne 0) {
        throw "-NoPublishRaiseIrql requires publication mode 0"
    }
    $PublishMode = 0
}
Set-StrictMode -Version 2.0
. (Join-Path $PSScriptRoot "vxd-link.ps1")
$Root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot "..")).Path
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
if ($Out -eq "") { $Out = Join-Path $Root $(if ($LogE9) { "out\uasfe-loge9" } else { "out\uasfe-wdm" }) }
# -LogE9 (the class rig's UAS cases): the copy to port 0xE9, x86 alone.
$LogFlags = @()
if ($LogE9) { $LogFlags = @("/DRDCUCL_LOG_E9") }
$Adapt = Join-Path $Root "src\adapt"
$Common = Join-Path $Root "src\common"
$Cdrom = Join-Path $Root "src\basic\cdrom"
$Storage = Join-Path $Root "src\basic\storage"
$Uas = Join-Path $Root "src\basic\uas"
$Inc = Join-Path $Root "src\include"
$Sources = @("$Cdrom\rdcuomc.c", "$Uas\rdcuasrp.c", "$Uas\rdcuasfd.c", "$Uas\rdcuaspd.c", "$Uas\rdcuasfm.c", "$Uas\rdcuaswp.c", "$Uas\rdcuasbw.c", "$Uas\rdcuasbr.c", "$Uas\rdcuasxp.c",
             "$Uas\rdcuasdc.c", "$Uas\rdcuasiu.c", "$Storage\rdcumsfs.c", "$Common\rdcuclut.c", "$Common\rdcuclsx.c",
             "$Common\rdcuplat.c", "$Adapt\rdcuclaw.c", "$Adapt\rdcuclwh.c", "$Adapt\rdcuclau.c", "$Adapt\rdcuclwm.c")
# The x86 image alone: the units on 98 and ME (record 0047).
$Sources86 = $Sources + @("$Uas\rdcuasfv.c", "$Uas\rdcuasmu.c", "$Storage\rdcumsco.c", "$Storage\rdcumscw.c",
                          "$Common\rdcuscmd.c", "$Storage\rdcumsis.c", "$Storage\rdcumsip.c", "$Storage\rdcumsiv.c",
                          "$Storage\rdcumsib.c")
$Image = "rdcuas"
$Pdr = "rdcuasio"

function Fail([string]$m) { Write-Host "build-uasfe.ps1: $m"; exit 1 }

if (-not $Msvc) { Fail "no MSVC 6.0: -Msvc or RDCU_MSVC6" }
$W98Lib = "$Ddk98\all\LIBS_DDK"
$python = if ($env:RDCU_PYTHON) { $env:RDCU_PYTHON } else { "python" }
# The first match on PATH, as the shell would run it: more than one would join into one name.
$python = @(Get-Command $python -CommandType Application -ErrorAction Stop)[0].Source
$need = @("$Msvc\VC98\BIN\CL.EXE", "$Msvc\VC98\BIN\LINK.EXE", "$Msvc\Common\MSDev98\Bin\MSPDB60.DLL",
          "$Ddk\bin\rc.exe", "$Ddk\inc\wdm.h", "$Ddk\inc\usbdi.h", "$Ddk\libfre\i386\wdm.lib", "$Ddk\libfre\i386\ntoskrnl.lib",
          "$W98Lib\LIB_I386_FREE_WDM.LIB", "$W98Lib\LIB_I386_FREE_HAL.LIB", "$W98Lib\LIB_I386_FREE_NTOSKRNL.LIB",
          "$Wdk\bin\x86\amd64\cl.exe", "$Wdk\bin\x86\rc.exe", "$Wdk\inc\ddk\wdm.h", "$Wdk\inc\ddk\usbbusif.h", "$Wdk\inc\api\usbdi.h",
          "$Wdk\lib\wnet\amd64\ntoskrnl.lib", "$Wdk\lib\wnet\amd64\hal.lib", "$Inc\rdcutypes.h")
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
    # The Windows 98 DDK's own import libraries: what NTKERN and HAL declare
    # for Windows 98 (a declaration; the export lists are the check); its
    # NTOSKRNL library beside WDM, for the calls WDM's does not carry.
    $declared = @{}
    foreach ($l in @("WDM", "HAL", "NTOSKRNL")) {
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
              "/I$Uas", "/I$Cdrom", "/I$Storage", "/I$Adapt", "/I$Common", "/I$Inc")
    # Only x86 includes the IOS ingress path.
    if (-not $NoTickClock) { $cf86 += "/DRDCU_CLOCK_TICKS" }
    if ($DirectRequest) { $cf86 += "/DRDCU_IV_DIRECT=1" }
    if ($DirectRaise) { $cf86 += "/DRDCU_IV_DIRECT=2" }
    if ($InlineRetire) { $cf86 += "/DRDCU_AW_INLINE_RETIRE=1" }
    $cf86 += "/DRDCU_IV_PUBLISH_MODE=$PublishMode"
    if (-not $NoPerf) { $cf86 += @("/DRDCU_IOS_INSTRUMENT", "/DRDCU_IOS_PERF") }
    $objs = @()
    foreach ($s in $Sources86) {
        $o = "$Dir86\" + [System.IO.Path]::GetFileNameWithoutExtension($s) + ".obj"
        [void](Run "$vc\CL.EXE" ($cf86 + @("/DRDCUMS_IB_UAS", "/Fo$o", $s) + $LogFlags))
        $objs += $o
    }
    [void](Run "$Ddk\bin\rc.exe" @("/fo$Dir86\$Image.res", "$Uas\$Image.rc"))
    [void](Run "$vc\LINK.EXE" (@("/nologo", "/DRIVER", "/SUBSYSTEM:NATIVE,4.00", "/ENTRY:DriverEntry@8", "/BASE:0x10000",
        "/ALIGN:0x20", "/NODEFAULTLIB", "/INCREMENTAL:NO", "/OPT:REF", "/OPT:ICF", "/MERGE:_PAGE=PAGE", "/MERGE:_TEXT=.text",
        "/MACHINE:IX86", "/RELEASE", "/MAP:$Dir86\$Image.map", "/OUT:$Dir86\$Image.sys") + $objs + @("$Dir86\$Image.res") + @("$Ddk\libfre\i386\wdm.lib", "$Ddk\libfre\i386\ntoskrnl.lib")))
    Check-Headers "$vc\DUMPBIN.EXE" @() "$Dir86\$Image.sys" @("(?m)^\s*14C machine", "(?m)^\s*4\.00 subsystem version", "(?m)^\s*1 subsystem \(Native\)")
    Declared-98 $vc "$Root\scripts\imports\$Image.imports"

    # The port driver file (record 0047, section 7): the storage image's
    # rdcumsio.c and rdcumsib.c under the UAS image's names, no kit header,
    # three locked LE objects (record 0080).
    $cfio = @("/nologo", "/c", "/W4", "/WX", "/Gz", "/Gs", "/GF", "/Zp8", "/Zl", "/Oxs", "/I$Storage", "/I$Inc", "/I$Common", "/DRDCUMS_IB_UAS")
    $pobjs = @()
    foreach ($s in @("$Storage\rdcumsio.c", "$Storage\rdcumsib.c")) {
        $o = "$Dir86\pdr-" + [System.IO.Path]::GetFileNameWithoutExtension($s) + ".obj"
        [void](Run "$vc\CL.EXE" ($cfio + @("/Fo$o", $s) + $LogFlags))
        $pobjs += $o
    }
    $linked = "$Dir86\RDCUASIO.VXD"
    Link-CheckedVxd "$vc\LINK.EXE" $linked "$Dir86\$Pdr.map" (@("/DEF:$Uas\$Pdr.def") + $pobjs)
    Move-Item -LiteralPath $linked -Destination "$Dir86\$Pdr.le"
    [void](Run "$Ddk\bin\rc.exe" @("/fo$Dir86\$Pdr.res", "$Uas\$Pdr.rc"))
    [void](Run $python @("-B", "$PSScriptRoot\vxd-version.py", "$Dir86\$Pdr.le", "$Dir86\$Pdr.res", "$Dir86\$Pdr.pdr"))
    $pdrHead = (Run "$vc\DUMPBIN.EXE" @("/headers", "$Dir86\$Pdr.pdr")) -join "`n"
    if ($pdrHead -notmatch "(?m)^File Type: VXD") { throw "$Pdr.pdr: not a VxD" }
    # DUMPBIN reads no LE tables: the LE header's own, by its offsets (the
    # count of import modules at 74h; the resident names table at 58h from
    # the header, the module's name; the non-resident names table at 88h
    # from the file's start, the DDB's export).
    $pdrBytes = [System.IO.File]::ReadAllBytes("$Dir86\$Pdr.pdr")
    $le = [BitConverter]::ToInt32($pdrBytes, 0x3C)
    if ([System.Text.Encoding]::ASCII.GetString($pdrBytes, $le, 2) -ne "LE") { throw "$Pdr.pdr: no LE header" }
    if ([BitConverter]::ToInt32($pdrBytes, $le + 0x74) -ne 0) { throw "$Pdr.pdr: imports a module" }
    $names = @()
    foreach ($rn in @(($le + [BitConverter]::ToInt32($pdrBytes, $le + 0x58)), [BitConverter]::ToInt32($pdrBytes, $le + 0x88))) {
        while ($rn -gt 0 -and $rn -lt $pdrBytes.Length -and $pdrBytes[$rn] -ne 0) {
            $names += [System.Text.Encoding]::ASCII.GetString($pdrBytes, $rn + 1, $pdrBytes[$rn])
            $rn += 1 + $pdrBytes[$rn] + 2
        }
    }
    # the module's name; the description, then the one export
    if ($names.Count -ne 3 -or $names[0] -ne "RDCUASIO" -or $names[2] -ne "_RDCUMSIO_DDB") {
        throw "$Pdr.pdr: its names are '$($names -join ', ')', not RDCUASIO, its description and _RDCUMSIO_DDB"
    }

    $Dir64 = Start-Dir "amd64"
    $wb = "$Wdk\bin\x86\amd64"
    $env:PATH = "$wb;$Wdk\bin\x86;$($old['PATH'])"
    $cf64 = @("/nologo", "/c", "/W3", "/WX", "/GS-", "/Gy", "/GF", "/Zl", "/D_AMD64_=1", "/DAMD64=1", "/D_WIN64=1",
              "/DNTDDI_VERSION=0x05020000", "/D_WIN32_WINNT=0x0502", "/DWINVER=0x0502", "/DWIN32_LEAN_AND_MEAN=1", "/Oxs", "/DDBG=0",
              "/I$Wdk\inc\ddk", "/I$Wdk\inc\api", "/I$Wdk\inc\crt", "/I$Uas", "/I$Cdrom", "/I$Storage", "/I$Adapt", "/I$Common", "/I$Inc")
    if (-not $NoTickClock) { $cf64 += "/DRDCU_CLOCK_TICKS" }
    if ($InlineRetire) { $cf64 += "/DRDCU_AW_INLINE_RETIRE=1" }
    $objs = @()
    foreach ($s in $Sources) {
        $o = "$Dir64\" + [System.IO.Path]::GetFileNameWithoutExtension($s) + ".obj"
        [void](Run "$wb\cl.exe" ($cf64 + @("/Fo$o", $s)))
        $objs += $o
    }
    [void](Run "$Wdk\bin\x86\rc.exe" @("/fo$Dir64\$Image.res", "$Uas\$Image.rc"))
    [void](Run "$wb\link.exe" (@("/nologo", "/DRIVER", "/SUBSYSTEM:NATIVE,5.02", "/ENTRY:DriverEntry", "/BASE:0x10000",
        "/NODEFAULTLIB", "/INCREMENTAL:NO", "/OPT:REF", "/OPT:ICF", "/MERGE:_PAGE=PAGE", "/MERGE:_TEXT=.text",
        "/MACHINE:AMD64", "/RELEASE", "/MAP:$Dir64\$Image.map", "/OUT:$Dir64\$Image.sys") + $objs + @("$Dir64\$Image.res") +
        @("$Wdk\lib\wnet\amd64\ntoskrnl.lib", "$Wdk\lib\wnet\amd64\hal.lib")))
    Check-Headers "$wb\link.exe" @("/dump") "$Dir64\$Image.sys" @("(?m)^\s*8664 machine", "(?m)^\s*5\.02 subsystem version", "(?m)^\s*1 subsystem \(Native\)")
} catch {
    if (Test-Path -LiteralPath "$Dir86\$Pdr.pdr") {
        Remove-Item -LiteralPath "$Dir86\$Pdr.pdr" -Force
    }
    Write-Host "build-uasfe.ps1: $($_.Exception.Message)"
    exit 1
} finally {
    foreach ($k in $old.Keys) { [Environment]::SetEnvironmentVariable($k, $old[$k]) }
}
$ps = (Get-Process -Id $PID).Path
& $ps -NoProfile -ExecutionPolicy Bypass -File (Join-Path $PSScriptRoot "check-imports.ps1") -BinDir $Dir86
if ($LASTEXITCODE -ne 0) { Fail "the import check failed" }
& $ps -NoProfile -ExecutionPolicy Bypass -File (Join-Path $PSScriptRoot "check-imports.ps1") -BinDir $Dir64 -Amd64
if ($LASTEXITCODE -ne 0) { Fail "the amd64 import check failed" }
foreach ($p in @("$Dir86\$Image.sys", "$Dir86\$Pdr.pdr", "$Dir64\$Image.sys")) {
    Write-Host ("  {0} {1} bytes, SHA-256 {2}" -f $p.Substring($Out.Length + 1), (Get-Item -LiteralPath $p).Length, (Get-FileHash -Algorithm SHA256 -LiteralPath $p).Hash.ToLowerInvariant())
}
exit 0
