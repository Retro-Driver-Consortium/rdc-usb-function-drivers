# build-srfe.ps1 - the WDM build of rdcuser.sys, the serial front end's
# image (design record 0038, sections 2 and 7; question 716): the front end
# src\class\serial\rdcusrwd.c with the serial core (rdcusrac.c,
# rdcusrch.c, rdcusrpt.c, rdcusrcl.c), the bridges' modules of
# src\manufacturer\serial and their list (rdcusrml.c), the helpers of
# src\common it uses (rdcuclut.c, rdcuclsx.c, rdcuplat.c) and the URB
# adapter and the WDM host of src\adapt (rdcuclaw.c, rdcuclwh.c,
# rdcuclau.c, rdcuclwm.c), the NT side in both images (rdcusrnt.c with
# its part with no system header, rdcusrnp.c, the port identity rdcusrid.c
# and the Ports children of rdcusrvw.c; record 0038, sections 3 to 5, 12
# and 13): on NT 3.1 to 4.0 and Windows 2000 and later in the x86 image,
# on XP x64 and 7 x64 in the amd64 image; and in the x86 image alone the
# VCOMM side on Windows 95, 98 and ME (the rest of rdcusrvw.c, rdcusrvp.c,
# and rdcusrvx.c, compiled apart against the Windows 98 DDK's basedef.h,
# vmm.h and vcomm.h without /Gz; record 0038, section 10), compiled with the
# repository's WDM toolchains and linked into rdcuser.sys (the name the
# maintainers decided, record 0013, question 176); its imports held to its
# lists, to the Windows 98 first edition and Second Edition lists and, on
# x86, to the names both of rdc-winwdm's loaders give. Not packaged by this
# script. The form of scripts\build-msfe.ps1 as the storage NT side's
# branch has it.
#
#   powershell -NoProfile -ExecutionPolicy Bypass -File scripts\build-srfe.ps1
#       [-Msvc <MSVC 6.0 folder>] [-Ddk <Windows 2000 DDK>] [-Ddk98 <98 DDK>]
#       [-Wdk <WDK 7.1>] [-Out <dir>]
#
# -Msvc defaults to RDCU_MSVC6; -Ddk to RDCU_W2KDDK, else tools\ntddk; -Ddk98
# to RDCU_DDK98, else tools\win98ddk-extracted; -Wdk to RDCU_WDK71, else
# tools\WinDDK71.
#
# The flags of scripts\build-msfe.ps1: x86 with MSVC 6.0 and the Windows
# 2000 DDK's headers, wdm.lib and ntoskrnl.lib (/W3 /WX); amd64 with WDK
# 7.1's compiler, headers and Windows Server 2003 libraries (/W3 /WX), the
# base XP x64 shares (record 0038, section 13).
#
# Checks: the URB adapter's number checks, the NT side's checks against
# ntddser.h and the VCOMM side's against vcomm.h, in the compile; the PE
# headers (x86, subsystem 4.00; amd64,
# 5.02; both native); the x86 imports against scripts\imports\rdcuser.imports
# and the Windows 98 first edition and Second Edition lists, against the
# Windows 98 DDK's own import libraries, and against
# scripts\imports\winwdm-surface.exports; the amd64 imports against
# scripts\imports\rdcuser.amd64.imports. rdcusrpd.vxd: its LE layout, DDB
# and service list (Check-Vxd), then the version resource of
# src\class\serial\rdcusrpd.rc, attached by scripts\vxd-version.py as the
# port driver files' are, with the LE checks run again on the result; both
# x86 images' FileVersion and ProductVersion (string and fixed) by
# scripts\check-image-version.py, which must refuse two altered copies of
# the stub (no resource; another fixed FileVersion).
#
# What it makes, in -Out (default out\srfe-wdm): rdcuser.sys for x86 and
# amd64, rdcusrpd.vxd and the three serial INFs for x86, and the two
# Windows 2000 and later INFs beside the amd64 image. The build leaves
# maps and logs, and the stub as linked (rdcusrpd.le) and its compiled
# resource (rdcusrpd.res). Exit 0 when all files and checks passed; 1 otherwise.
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
    [string]$Out = ""
)

$ErrorActionPreference = "Stop"
Set-StrictMode -Version 2.0
$Root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot "..")).Path
# Kits: RDCU_MSVC6 and WATCOM win when set; else tools\MSVC600 or tools\msvc6, and tools\watcom.
if (-not $env:RDCU_MSVC6) { foreach ($kitName in @("MSVC600", "msvc6")) { $kitDir = Join-Path $Root "tools\$kitName"; if (Test-Path -LiteralPath (Join-Path $kitDir "VC98\BIN\CL.EXE")) { $env:RDCU_MSVC6 = $kitDir; break } } }
if (-not $env:WATCOM) { $kitDir = Join-Path $Root "tools\watcom"; if (Test-Path -LiteralPath $kitDir) { $env:WATCOM = $kitDir } }
# RDCU_WDK71 wins when set; else tools\WinDDK71.
if (-not $env:RDCU_WDK71) { $kitDir = Join-Path $Root "tools\WinDDK71"; if (Test-Path -LiteralPath (Join-Path $kitDir "bin\x86\amd64\cl.exe")) { $env:RDCU_WDK71 = $kitDir } }
if ($Msvc -eq "") { $Msvc = $env:RDCU_MSVC6 }
if ($Ddk -eq "") { $Ddk = $env:RDCU_W2KDDK }
if (-not $Ddk) { $Ddk = Join-Path $Root "tools\ntddk" }
if ($Ddk98 -eq "") { $Ddk98 = $env:RDCU_DDK98 }
if (-not $Ddk98) { $Ddk98 = Join-Path $Root "tools\win98ddk-extracted" }
if ($Wdk -eq "") { $Wdk = $env:RDCU_WDK71 }
if (-not $Wdk) { $Wdk = Join-Path $Root "tools\WinDDK71" }
if ($Out -eq "") { $Out = Join-Path $Root "out\srfe-wdm" }
# An altered copy a killed earlier run left goes first, before any check can stop this run.
if (Test-Path -LiteralPath (Join-Path $Out "x86-altered")) { Remove-Item -LiteralPath (Join-Path $Out "x86-altered") -Recurse -Force }
$Adapt = Join-Path $Root "src\adapt"
$Common = Join-Path $Root "src\common"
$Serial = Join-Path $Root "src\class\serial"
$Maker = Join-Path $Root "src\manufacturer\serial"
$Inc = Join-Path $Root "src\include"
$Sources = @("$Serial\rdcusrwd.c", "$Serial\rdcusrac.c", "$Serial\rdcusrch.c", "$Serial\rdcusrpt.c", "$Serial\rdcusrcl.c",
             "$Serial\rdcusrml.c", "$Maker\ftdi\rdcusrft.c", "$Maker\ftdi\rdcusrfb.c", "$Maker\pl2303\rdcusrpl.c",
             "$Maker\cp210x\rdcusrcp.c", "$Maker\ch34x\rdcusrcx.c", "$Common\rdcuclut.c", "$Common\rdcuclsx.c", "$Common\rdcuplat.c",
             "$Maker\mct_u232\rdcusrmt.c", "$Maker\belkin_sa\rdcusrbs.c", "$Maker\ark3116\rdcusrar.c", "$Maker\oti6858\rdcusrot.c",
             "$Maker\f81232\rdcusrfn.c", "$Maker\moschip\rdcusrmc.c", "$Maker\xr_serial\rdcusrxr.c",
             "$Adapt\rdcuclaw.c", "$Adapt\rdcuclwh.c", "$Adapt\rdcuclau.c", "$Adapt\rdcuclwm.c")
# The NT side and its Ports children, in both images (rdcusrwd.h).
$SourcesNt = @("$Serial\rdcusrnt.c", "$Serial\rdcusrid.c", "$Serial\rdcusrnp.c", "$Serial\rdcusrvw.c")
$Sources86 = $Sources + $SourcesNt + @("$Serial\rdcusrvp.c")
$Sources64 = $Sources + $SourcesNt
# The VCOMM side's int 20h part: VMM and VCOMM call it with the C
# convention, and vmm.h does not mix with wdm.h in one file.
$SourceVx = "$Serial\rdcusrvx.c"
$Image = "rdcuser"

function Fail([string]$m) { Write-Host "build-srfe.ps1: $m"; exit 1 }

if (-not $Msvc) { Fail "no MSVC 6.0: -Msvc or RDCU_MSVC6" }
$W98Lib = "$Ddk98\all\LIBS_DDK"
$python = if ($env:RDCU_PYTHON) { $env:RDCU_PYTHON } else { "python" }
# The first match on PATH, as the shell would run it: more than one would join into one name.
$python = @(Get-Command $python -CommandType Application -ErrorAction Stop)[0].Source
$VxIncs = @("BASEDEF", "VMM", "VCOMM", "VMMREG")
$need = @("$Msvc\VC98\BIN\CL.EXE", "$Msvc\VC98\BIN\LINK.EXE", "$Msvc\Common\MSDev98\Bin\MSPDB60.DLL",
          "$Ddk98\incs\INC_WIN98_BASEDEF.H", "$Ddk98\incs\INC_WIN98_VMM.H", "$Ddk98\incs\INC_WIN98_VCOMM.H", "$Ddk98\incs\INC_WIN98_VMMREG.H",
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
$altered = Join-Path $Out "x86-altered"
$old = @{}
foreach ($k in @("PATH", "INCLUDE", "LIB", "LIBPATH", "CL", "_CL_", "LINK", "_LINK_")) { $old[$k] = [Environment]::GetEnvironmentVariable($k) }
$script:log = ""
. (Join-Path $PSScriptRoot "vxd-link.ps1")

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

function Check-HandoverSections([string]$Map) {
    # The 9x loader keeps the callback and its identity for the whole boot.
    # Resolve both map symbols to their sections by segment and offset.
    $lines = Get-Content -LiteralPath $Map
    foreach ($name in @('_RdcuVpDriverControl', '_VxIdentity')) {
        $symbol = @($lines | Select-String -Pattern ('^\s*([0-9a-f]+):([0-9a-f]+)\s+' + [regex]::Escape($name) + '\s'))
        if ($symbol.Count -ne 1) { throw "${Map}: missing or ambiguous hand-over symbol $name" }
        $segment, $offset = $symbol[0].Matches[0].Groups[1].Value, [Convert]::ToUInt32($symbol[0].Matches[0].Groups[2].Value, 16)
        $section = @(foreach ($line in $lines) {
            if ($line -match "^\s*${segment}:([0-9a-f]+)\s+([0-9a-f]+)H\s+(\S+)\s+(CODE|DATA)\s*$") {
                $first = [Convert]::ToUInt32($Matches[1], 16)
                $length = [Convert]::ToUInt32($Matches[2], 16)
                if ($offset -ge $first -and $offset -lt ($first + $length)) { $Matches[3] }
            }
        })
        $allowed = if ($name -eq '_VxIdentity') { '^\.(rdata|data)$' } else { '^\.text$' }
        if ($section.Count -ne 1 -or $section[0] -notmatch $allowed) {
            throw "${Map}: $name must be in a resident section, found '$section'"
        }
        Write-Host "$name is in $section"
    }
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

function Surface([string]$List) {
    # Every x86 import a name both of rdc-winwdm's loaders give a driver
    # (scripts\imports\winwdm-surface.exports, the WDM 1.0 rows of its
    # coverage; module names in lower case there and here), or a name
    # beside those rows that both give, each read in rdc-winwdm's source at
    # commit a88f8667e6ba1443215acfe495f215477589563e: ZwWaitForSingleObject
    # (the WDM host's wait for a thread's end, src\adapt\rdcuclwh.c), the
    # kernel's own export on NT 3.5 to 4.0 and the host's on NT 3.1
    # (src/host/hkernel3.c, lines 1-4 and 225), WINWDM.386's own
    # (src/kernel/vxd_sched.c, line 1089).
    $surface = @{ "ntoskrnl.exe!zwwaitforsingleobject" = 1 }
    foreach ($l in [System.IO.File]::ReadAllLines("$Root\scripts\imports\winwdm-surface.exports")) {
        $t = $l.Trim()
        if ($t -ne "" -and -not $t.StartsWith("#")) { $surface[$t.ToLowerInvariant()] = 1 }
    }
    foreach ($l in [System.IO.File]::ReadAllLines($List)) {
        $t = $l.Trim()
        if ($t -eq "" -or $t.StartsWith("#")) { continue }
        if (-not $surface.ContainsKey($t.ToLowerInvariant())) { throw "${Image}.imports: $t is not in winwdm-surface.exports" }
    }
}

function Check-Vxd([string]$Path, [uint16]$SdkVersion) {
    $d = [IO.File]::ReadAllBytes($Path)
    $h = [BitConverter]::ToInt32($d, 0x3c)
    $u32 = { param($at) [BitConverter]::ToUInt32($d, $at) }
    if ($d[0] -ne 0x4d -or $d[1] -ne 0x5a -or
        $d[$h] -ne 0x4c -or $d[$h + 1] -ne 0x45 -or (& $u32 ($h + 0x74)) -ne 0) {
        throw "rdcusrpd.vxd: expected an LE image with inline services only"
    }
    $objects = $h + (& $u32 ($h + 0x40))
    Assert-VxdObjectFlags $Path $d $objects (& $u32 ($h + 0x44))
    $pages = $h + (& $u32 ($h + 0x48))
    $pageSize = & $u32 ($h + 0x28)
    $data = & $u32 ($h + 0x80)
    # Ordinal 1 is the DDB, and the module flags identify a dynamic VxD.
    $entry = $h + (& $u32 ($h + 0x5c))
    if (((& $u32 ($h + 0x10)) -band 0x38000) -ne 0x38000 -or
        $d[$entry] -ne 1 -or $d[$entry + 1] -ne 3) {
        throw "rdcusrpd.vxd: expected a dynamic VxD with a 32-bit DDB export"
    }
    if ([BitConverter]::ToUInt16($d, $entry + 2) -ne 2) {
        throw "rdcusrpd.vxd: expected the DDB in LE object 2"
    }
    $ddbObj = $objects + 24
    $ddbOffset = & $u32 ($entry + 5)
    $page = $pages + 4 * ((& $u32 ($ddbObj + 12)) - 1 + [Math]::Floor($ddbOffset / $pageSize))
    $number = ([int]$d[$page] -shl 16) + ([int]$d[$page + 1] -shl 8) + $d[$page + 2]
    $ddb = $data + ($number - 1) * $pageSize + $ddbOffset % $pageSize
    if (((& $u32 ($ddbObj + 8)) -band 2) -eq 0 -or
        [Text.Encoding]::ASCII.GetString($d, $ddb + 12, 8) -cne "RDCUSRPD" -or
        [BitConverter]::ToUInt16($d, $ddb + 6) -ne 0 -or
        (& $u32 ($ddb + 48)) -ne 0 -or (& $u32 ($ddb + 52)) -ne 0) {
        throw "rdcusrpd.vxd: expected the RDCUSRPD DDB with no device id or services"
    }

    # Windows 95's loader refuses an LE header stamped outside 0300h to 0400h.
    foreach ($stamp in @(@("DDB_SDK_Version", ($ddb + 4)), @("the LE header's version", ($h + 0xc2)))) {
        $actualVersion = [BitConverter]::ToUInt16($d, $stamp[1])
        if ($actualVersion -lt 0x0300 -or $actualVersion -gt 0x0400) {
            throw ("rdcusrpd.vxd: {0} is 0x{1:X4}, outside the 0x0300 to 0x0400 Windows 95 loads" -f
                $stamp[0], $actualVersion)
        }
        if ($actualVersion -ne $SdkVersion) {
            throw ("rdcusrpd.vxd: {0} is 0x{1:X4}, expected the source's 0x{2:X4}" -f
                $stamp[0], $actualVersion, $SdkVersion)
        }
    }
    # With 0400h the same loader refuses a DDB without 'Prev' in DDB_Prev.
    # The size and the reserved words are VMM.INC's.
    foreach ($field in @(@("DDB_Prev", 0x3c, 0x50726576), @("DDB_Size", 0x40, 80), @("DDB_Reserved1", 0x44, 0x52737631),
                         @("DDB_Reserved2", 0x48, 0x52737632), @("DDB_Reserved3", 0x4c, 0x52737633))) {
        $value = & $u32 ($ddb + $field[1])
        if ($value -ne $field[2]) {
            throw ("rdcusrpd.vxd: {0} is 0x{1:X8}, expected 0x{2:X8}" -f $field[0], $value, $field[2])
        }
    }

    # Only object 1 holds code. The loader also requires execute permission
    # on the data and const objects.
    $services = @{}
    $first = & $u32 ($objects + 12)
    $length = & $u32 $objects
    $code = New-Object byte[] $length
    for ($offset = 0; $offset -lt $length; $offset += $pageSize) {
        $page = $pages + 4 * ($first - 1 + $offset / $pageSize)
        $number = ([int]$d[$page] -shl 16) + ([int]$d[$page + 1] -shl 8) + $d[$page + 2]
        $src = $data + ($number - 1) * $pageSize
        [Array]::Copy($d, $src, $code, $offset, [Math]::Min($pageSize, $length - $offset))
    }
    for ($offset = 0; $offset -lt $length - 1; $offset++) {
        if ($code[$offset] -ne 0xcd -or $code[$offset + 1] -ne 0x20) { continue }
        $id = [BitConverter]::ToUInt32($code, $offset + 2)
        $services[("{0:X8}" -f $id)] = $true
        $offset += 5
    }
    $lists = Join-Path $PSScriptRoot "imports"
    $allow = @(Get-Content -LiteralPath "$lists\rdcusrpd.services" | Where-Object { $_ -match '^[0-9A-F]{8} ' })
    $want = @($allow | ForEach-Object { ($_ -split ' ', 2)[0] })
    if (Compare-Object @($services.Keys | Sort-Object) @($want | Sort-Object)) {
        throw "rdcusrpd.vxd: service ids differ from rdcusrpd.services"
    }
    foreach ($edition in @("first", "second")) {
        $floor = Get-Content -LiteralPath "$lists\win98-$edition.vxd-exports"
        foreach ($name in $allow) {
            if ($name -cnotin $floor) { throw "rdcusrpd.vxd: Windows 98 $edition has no $name" }
        }
    }
    Write-Host "OK: LE services match the stub's list and both Windows 98 floors"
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
              "/I$Serial", "/I$Adapt", "/I$Common", "/I$Inc")
    $objs = @()
    foreach ($s in $Sources86) {
        $o = "$Dir86\" + [System.IO.Path]::GetFileNameWithoutExtension($s) + ".obj"
        [void](Run "$vc\CL.EXE" ($cf86 + @("/Fo$o", $s)))
        $objs += $o
    }
    # The 98 DDK keeps its VxD headers under flattened names (INC_WIN98_<NAME>.H).
    $incvx = Join-Path $Dir86 "incvx"
    New-Item -ItemType Directory -Force -Path $incvx | Out-Null
    foreach ($n in $VxIncs) { Copy-Item -LiteralPath "$Ddk98\incs\INC_WIN98_$n.H" -Destination (Join-Path $incvx ($n.ToLowerInvariant() + ".h")) -Force }
    $cfvx = @("/nologo", "/c", "/W3", "/WX", "/Gy", "/GF", "/Zp8", "/Zl", "/Gs99999", "/D_X86_=1", "/Di386=1", "/DSTD_CALL",
              "/DNT_UP=1", "/DWIN32=100", "/DWINNT=1", "/Oxs", "/DDBG=0", "/I$incvx", "/I$Serial")
    $o = "$Dir86\rdcusrvx.obj"
    [void](Run "$vc\CL.EXE" ($cfvx + @("/Fo$o", $SourceVx)))
    $objs += $o
    $stub = "$Dir86\rdcusrpd"
    # Link the publisher's pure validator without the port engine.
    [void](Run "$vc\CL.EXE" ($cfvx + @("/DRDCUSR_ENTRY_ONLY", "/Fo$Dir86\rdcusrpe.obj", "$Serial\rdcusrvp.c")))
    $stubCompile = Run "$vc\CL.EXE" ($cfvx + @("/DRDCUSRPD_VXD", "/Fo$stub.obj", "$Serial\rdcusrpd.c"))
    $sdkLine = @($stubCompile -cmatch '^RDCUSRPD SDK_VERSION=0x[0-9A-Fa-f]+$')
    if ($sdkLine.Count -ne 1) { throw "rdcusrpd.vxd: missing or ambiguous SDK_VERSION" }
    $sdkVersion = [Convert]::ToUInt16(($sdkLine[0] -split '=')[1], 16)
    Link-CheckedVxd "$vc\LINK.EXE" "$stub.vxd" "$stub.map" (
        @("/OPT:REF", "/DEF:$Serial\rdcusrpd.def", "$stub.obj", "$Dir86\rdcusrpe.obj")) -NoBss
    Check-Vxd "$stub.vxd" $sdkVersion
    # The version resource the port driver files carry (docs/testing/vxd-version.md),
    # by the same converter. It is appended after the pages, so the loader's
    # tables are unchanged; the final image is checked again.
    Move-Item -LiteralPath "$stub.vxd" -Destination "$stub.le"
    [void](Run "$Ddk\bin\rc.exe" @("/fo$stub.res", "$Serial\rdcusrpd.rc"))
    [void](Run $python @("-B", "$PSScriptRoot\vxd-version.py", "$stub.le", "$stub.res", "$stub.vxd"))
    Check-Vxd "$stub.vxd" $sdkVersion
    Write-Host ("  x86\rdcusrpd.vxd {0} bytes, SHA-256 {1}" -f
        (Get-Item -LiteralPath "$stub.vxd").Length,
        (Get-FileHash -Algorithm SHA256 -LiteralPath "$stub.vxd").Hash.ToLowerInvariant())

    [void](Run "$Ddk\bin\rc.exe" @("/fo$Dir86\$Image.res", "$Serial\$Image.rc"))
    [void](Run "$vc\LINK.EXE" (@("/nologo", "/DRIVER", "/SUBSYSTEM:NATIVE,4.00", "/ENTRY:DriverEntry@8", "/BASE:0x10000",
        "/ALIGN:0x20", "/NODEFAULTLIB", "/INCREMENTAL:NO", "/OPT:REF", "/OPT:ICF", "/MERGE:_PAGE=PAGE", "/MERGE:_TEXT=.text",
        "/MACHINE:IX86", "/RELEASE", "/MAP:$Dir86\$Image.map", "/OUT:$Dir86\$Image.sys") + $objs + @("$Dir86\$Image.res") + @("$Ddk\libfre\i386\wdm.lib", "$Ddk\libfre\i386\ntoskrnl.lib")))
    Check-Headers "$vc\DUMPBIN.EXE" @() "$Dir86\$Image.sys" @("(?m)^\s*14C machine", "(?m)^\s*4\.00 subsystem version", "(?m)^\s*1 subsystem \(Native\)")
    Check-HandoverSections "$Dir86\$Image.map"
    Declared-98 $vc "$Root\scripts\imports\$Image.imports"
    Surface "$Root\scripts\imports\$Image.imports"

    $Dir64 = Start-Dir "amd64"
    $wb = "$Wdk\bin\x86\amd64"
    $env:PATH = "$wb;$Wdk\bin\x86;$($old['PATH'])"
    $cf64 = @("/nologo", "/c", "/W3", "/WX", "/GS-", "/Gy", "/GF", "/Zl", "/D_AMD64_=1", "/DAMD64=1", "/D_WIN64=1",
              "/DNTDDI_VERSION=0x05020000", "/D_WIN32_WINNT=0x0502", "/DWINVER=0x0502", "/DWIN32_LEAN_AND_MEAN=1", "/Oxs", "/DDBG=0",
              "/I$Wdk\inc\ddk", "/I$Wdk\inc\api", "/I$Wdk\inc\crt", "/I$Serial", "/I$Adapt", "/I$Common", "/I$Inc")
    $objs = @()
    foreach ($s in $Sources64) {
        $o = "$Dir64\" + [System.IO.Path]::GetFileNameWithoutExtension($s) + ".obj"
        [void](Run "$wb\cl.exe" ($cf64 + @("/Fo$o", $s)))
        $objs += $o
    }
    [void](Run "$Wdk\bin\x86\rc.exe" @("/fo$Dir64\$Image.res", "$Serial\$Image.rc"))
    [void](Run "$wb\link.exe" (@("/nologo", "/DRIVER", "/SUBSYSTEM:NATIVE,5.02", "/ENTRY:DriverEntry", "/BASE:0x10000",
        "/NODEFAULTLIB", "/INCREMENTAL:NO", "/OPT:REF", "/OPT:ICF", "/MERGE:_PAGE=PAGE", "/MERGE:_TEXT=.text",
        "/MACHINE:AMD64", "/RELEASE", "/MAP:$Dir64\$Image.map", "/OUT:$Dir64\$Image.sys") + $objs + @("$Dir64\$Image.res") +
        @("$Wdk\lib\wnet\amd64\ntoskrnl.lib", "$Wdk\lib\wnet\amd64\hal.lib")))
    Check-Headers "$wb\link.exe" @("/dump") "$Dir64\$Image.sys" @("(?m)^\s*8664 machine", "(?m)^\s*5\.02 subsystem version", "(?m)^\s*1 subsystem \(Native\)")
} catch {
    Write-Host "build-srfe.ps1: $($_.Exception.Message)"
    exit 1
} finally {
    foreach ($k in $old.Keys) { [Environment]::SetEnvironmentVariable($k, $old[$k]) }
}
$ps = (Get-Process -Id $PID).Path
& $ps -NoProfile -ExecutionPolicy Bypass -File (Join-Path $PSScriptRoot "check-imports.ps1") -BinDir $Dir86
if ($LASTEXITCODE -ne 0) { Fail "the import check failed" }
& $ps -NoProfile -ExecutionPolicy Bypass -File (Join-Path $PSScriptRoot "check-imports.ps1") -BinDir $Dir64 -Amd64
if ($LASTEXITCODE -ne 0) { Fail "the amd64 import check failed" }
# The release version in both x86 images' resources, as the release package
# checks them. An altered copy of each kind must be refused: the stub as
# linked, with no resource, and one whose fixed FileVersion differs.
$versionCheck = Join-Path $PSScriptRoot "check-image-version.py"
& $python -B $versionCheck $Dir86
if ($LASTEXITCODE -ne 0) { Fail "the image version check failed" }
try {
    foreach ($case in @(@("missing version resource", $null), @("fixed FileVersion is", 8))) {
        if (Test-Path -LiteralPath $altered) { Remove-Item -LiteralPath $altered -Recurse -Force }
        New-Item -ItemType Directory -Force -Path $altered | Out-Null
        if ($null -eq $case[1]) {
            Copy-Item -LiteralPath "$Dir86\rdcusrpd.le" -Destination "$altered\rdcusrpd.vxd"
        } else {
            $bytes = [IO.File]::ReadAllBytes("$Dir86\rdcusrpd.vxd")
            $h = [BitConverter]::ToInt32($bytes, 0x3c)
            $res = [BitConverter]::ToInt32($bytes, $h + 0xb8)
            # The record's 12-byte header, the block's 4, "VS_VERSION_INFO" and
            # its NUL (16), then the signature and structure version (8): the
            # fixed FileVersion's high word pair.
            $at = $res + 12 + 4 + 16 + $case[1]
            if ([BitConverter]::ToInt32($bytes, $at - 8) -ne 0xfeef04bd) { Fail "rdcusrpd.vxd: VS_FIXEDFILEINFO not where expected" }
            $bytes[$at] = $bytes[$at] -bxor 1
            [IO.File]::WriteAllBytes("$altered\rdcusrpd.vxd", $bytes)
        }
        $said = @(& $python -B $versionCheck $altered 2>&1 | ForEach-Object { "$_" })
        $code = $LASTEXITCODE
        if ($code -eq 0 -or ($said -join "`n") -notmatch ("FAIL rdcusrpd[.]vxd: " + [regex]::Escape($case[0]))) {
            Fail "the image version check passed an altered rdcusrpd.vxd ($($case[0])): $($said -join ' ')"
        }
        Write-Host "OK: altered rdcusrpd.vxd refused ($($case[0]))"
    }
} finally {
    # No altered copy outlives its check, whatever stopped the loop.
    if (Test-Path -LiteralPath $altered) { Remove-Item -LiteralPath $altered -Recurse -Force }
}
foreach ($p in @("$Dir86\$Image.sys", "$Dir64\$Image.sys")) {
    Write-Host ("  {0} {1} bytes, SHA-256 {2}" -f $p.Substring($Out.Length + 1), (Get-Item -LiteralPath $p).Length, (Get-FileHash -Algorithm SHA256 -LiteralPath $p).Hash.ToLowerInvariant())
}
# Stage the Windows 9x INF and both Windows 2000 and XP INFs for x86, and
# the two Windows 2000 and later INFs, which carry NTamd64 models, for amd64.
. (Join-Path $PSScriptRoot "driverver.ps1")
foreach ($inf in @("rdcuser9.inf", "rdcuser2.inf", "rdcuserc.inf")) {
    Copy-InfStamped (Join-Path $Serial $inf) (Join-Path $Dir86 $inf)
}
foreach ($inf in @("rdcuser2.inf", "rdcuserc.inf")) {
    Copy-InfStamped (Join-Path $Serial $inf) (Join-Path $Dir64 $inf)
}
exit 0
