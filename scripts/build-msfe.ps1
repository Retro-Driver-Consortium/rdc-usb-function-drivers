# build-msfe.ps1 - the WDM build of the storage front end's image (design
# record 0029, section 9; roadmap task 5.1; question 635): the front end
# src\basic\storage\rdcumswd.c with the unit core rdcumsco.c, the helpers
# of src\common it uses (rdcuclut.c, rdcuclsx.c, rdcuplat.c, and the SCSI
# command helpers rdcuscmd.c, design record 0025, section 7) and the URB
# adapter and the WDM host of src\adapt (rdcuclaw.c, rdcuclwh.c,
# rdcuclau.c, rdcuclwm.c), compiled with the repository's WDM toolchains
# and linked into rdcumsc.sys (the name proposed, question 633),
# with the Realtek reader module rdcurtsx.c and rdcusdcd.c and its block
# check rdcuscbk.c (record 0022, section 15; question 1230); its
# imports held to its lists, to the Windows 98 first edition and Second
# Edition lists and, on x86, to the names both of rdc-winwdm's loaders give
# (question 664). The x86 image also carries the upper side on Windows NT
# 3.1 to 4.0, the virtual SCSI port (rdcumsnp.c, with the slot layer built
# for it, rdcumsns.c; record 0029, section 11; task 5.2), and the storage
# upper side to the I/O Supervisor (design record 0034; roadmap task 5.3):
# rdcumsis.c, rdcumsip.c, the bridge's pure part rdcumsib.c and its VxD
# part rdcumsiv.c with the formatter rdcumsfs.c (src\common\rdcuscmd.c and
# the medium watch rdcumscw.c, which they use too, are in both images, the
# unit core keeping a watch for each unit, design record 0022, section 13),
# compiled with RDCUMS_WD_IOS so that the front end chooses that side under
# VMM; the amd64 image carries neither. Beside the x86 image, the side's
# port driver file rdcumsio.pdr (rdcumsio.c and rdcumsib.c; record 0034,
# section 2.12, question 885), compiled with MSVC 6.0 and linked by its
# LINK /VXD with rdcumsio.def. Not packaged by this script.
#
#   powershell -NoProfile -ExecutionPolicy Bypass -File scripts\build-msfe.ps1
#       [-Msvc <MSVC 6.0 folder>] [-Ddk <Windows 2000 DDK>] [-Ddk98 <98 DDK>]
#       [-Wdk <WDK 7.1>] [-WinWdm <rdc-winwdm>]
#       [-Out <dir>] [-Probe] [-LogE9] [-ReadOnlyProbe] [-PublishMode <0|1|2>]
#
# -Probe makes the test-only probe image and port driver file of
# tests/guests/msprobe (design record 0027, section 5): the x86 sources
# compiled with RDCUMS_PROBE and RDCUCL_LOG_E9, so that the VxD part and
# the port driver file log each crossing with the I/O Supervisor and every
# log line also goes to port 0xE9; -Out then defaults to out\msfe-probe.
# Its files are never staged; the checks are the same.
#
# -LogE9 makes the test-only image of the class rig's storage cases
# (tests/guests/winwdm, run_clswdm.py wdm): the x86 sources compiled with
# RDCUCL_LOG_E9 alone, every log line also written to port 0xE9, since
# Windows 98, ME, 2000 and XP show no DbgPrint without a debugger; -Out
# then defaults to out\msfe-loge9. Never staged; the checks are the same.
#
# -ReadOnlyProbe restricts the x86 storage image to the read-only probe
# commands and gives its virtual SCSI port a private link (record 0068).
# Requires -LogE9 and a separate -Out. Used only by the real storage rig.
#
# -Msvc defaults to RDCU_MSVC6; -Ddk to RDCU_W2KDDK, else tools\ntddk; -Ddk98
# to RDCU_DDK98, else tools\win98ddk-extracted; -Wdk to RDCU_WDK71, else
# tools\WinDDK71.
# -WinWdm to RDCU_WINWDM, else ..\rdc-winwdm, its check skipped (and said
# so) when that folder has no coverage file.
#
# The flags of scripts\build-urbad.ps1: x86 with MSVC 6.0 and the Windows
# 2000 DDK's headers, wdm.lib and, for the contiguous memory calls that its
# wdm.lib lacks, ntoskrnl.lib (/W3 /WX); amd64 with WDK 7.1's compiler,
# headers and Windows Server 2003 libraries (/W3 /WX). The amd64 image is
# built for the four toolchains' rule (AGENTS.md, "Coding style"); the
# front end is installed on 32-bit systems alone (task 5.1).
#
# Checks: the URB adapter's number checks, in the compile (rdcuclaw.c); the
# PE headers (x86, subsystem 4.00; amd64, 5.02; both native); the x86
# imports against scripts\imports\rdcumsc.imports and the Windows 98 first
# edition and Second Edition lists, against the Windows 98 DDK's own
# import libraries, and against scripts\imports\winwdm-surface.exports, the
# names both of rdc-winwdm's loaders give a driver (WDMHOST.SYS hosts the
# image on NT 3.1 to 4.0, WINWDM.386 on Windows 95); each x86 import also
# supplied by rdc-winwdm's WINWDM.386 (its docs\testing\wdm-10-surface\coverage.csv,
# the column "WINWDM.386 stage 2" yes, or a name of src\kernel\vxd_sched.c's
# export table: record 0034, section 1). If ZwLoadDriver is imported,
# the WINWDM.386 check also requires its export entry and verifies that
# the rdc-winwdm checkout includes the commit that supplied the binding.
# The amd64 imports are checked against
# scripts\imports\rdcumsc.amd64.imports. The port driver file: a VxD
# (DUMPBIN's file type and its LE header), its module RDCUMSIO exporting
# its DDB _RDCUMSIO_DDB alone, importing no module.
#
# What it makes, in -Out (default out\msfe-wdm): x86\rdcumsc.sys,
# x86\rdcumsio.pdr and amd64\rdcumsc.sys with their maps and build logs.
# -BootReceipt stages the effective INFs and writes RDCUMSBT.TXT in x86
# after building and checking the ordinary images from a clean FD pin.
# Use the release's RDCU_DRIVERVER_DATE for this build.
# Exit 0 when all three are built and every check passed; 1 otherwise.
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
    [string]$WinWdm = "",
    [string]$Out = "",
    [switch]$Probe,
    [switch]$LogE9,
    [switch]$ReadOnlyProbe,
    [switch]$BootReceipt,
    [switch]$NoPublishRaiseIrql,
    [ValidateRange(0, 2)][int]$PublishMode = 2
)

$ErrorActionPreference = "Stop"
if ($NoPublishRaiseIrql) {
    if ($PSBoundParameters.ContainsKey("PublishMode") -and $PublishMode -ne 0) {
        throw "-NoPublishRaiseIrql requires publication mode 0"
    }
    $PublishMode = 0
}
Set-StrictMode -Version 2.0
. (Join-Path $PSScriptRoot "vxd-link.ps1")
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
if ($WinWdm -eq "") { $WinWdm = $env:RDCU_WINWDM }
if (-not $WinWdm) { $WinWdm = Join-Path $Root "..\rdc-winwdm" }
if ($Probe -and $LogE9) { throw "-Probe already writes every log line to port 0xE9: give -Probe or -LogE9, not both" }
if ($ReadOnlyProbe -and -not $LogE9) { throw "-ReadOnlyProbe requires -LogE9" }
if ($ReadOnlyProbe -and -not $Out) { throw "-ReadOnlyProbe requires a separate -Out" }
if ($Out -eq "") { $Out = Join-Path $Root $(if ($Probe) { "out\msfe-probe" } elseif ($LogE9) { "out\msfe-loge9" } else { "out\msfe-wdm" }) }
# The probe build (tests/guests/msprobe): RDCUMS_PROBE's lines in the VxD
# part and RDCUCL_LOG_E9's copy of every log line to port 0xE9, x86 alone.
$ProbeFlags = @()
if ($Probe) { $ProbeFlags = @("/DRDCUMS_PROBE", "/DRDCUCL_LOG_E9") }
# -LogE9 (the class rig's storage cases): the copy to port 0xE9 alone.
if ($LogE9) { $ProbeFlags = @("/DRDCUCL_LOG_E9") }
if ($ReadOnlyProbe) { $ProbeFlags += @("/DRDCUMS_READ_ONLY_PROBE") }
$Adapt = Join-Path $Root "src\adapt"
$Common = Join-Path $Root "src\common"
$Storage = Join-Path $Root "src\basic\storage"
$Uas = Join-Path $Root "src\basic\uas"
$Cdrom = Join-Path $Root "src\basic\cdrom"
$Rtsx = Join-Path $Root "src\manufacturer\storage\rtsxusb"
$Inc = Join-Path $Root "src\include"
$Sources = @("$Storage\rdcumswd.c", "$Storage\rdcumsco.c", "$Common\rdcuclut.c", "$Common\rdcuclsx.c",
             "$Common\rdcuscmd.c", "$Common\rdcuplat.c", "$Adapt\rdcuclaw.c", "$Adapt\rdcuclwh.c",
             "$Adapt\rdcuclau.c", "$Adapt\rdcuclwm.c", "$Storage\rdcumscw.c",
             "$Rtsx\rdcurtsx.c", "$Rtsx\rdcusdcd.c", "$Common\rdcuscbk.c")
# The x86 image alone: the NT side (record 0029, section 11) and the I/O
# Supervisor side (record 0034), with the UAS engine and its two-host
# path under RDCUMS_WD_UAS (record 0057).
$Sources86 = $Sources + @("$Storage\rdcumsnp.c", "$Storage\rdcumsnl.c", "$Storage\rdcumsns.c", "$Storage\rdcumsfs.c",
                          "$Storage\rdcumsis.c", "$Storage\rdcumsip.c", "$Storage\rdcumsiv.c",
                          "$Storage\rdcumsib.c", "$Storage\rdcumsbr.c", "$Storage\rdcumsbk.c", "$Storage\rdcumsuw.c", "$Uas\rdcuasxp.c",
                          "$Uas\rdcuasiu.c", "$Uas\rdcuasdc.c", "$Uas\rdcuasmu.c",
                          "$Uas\rdcuaswp.c", "$Uas\rdcuasbw.c", "$Uas\rdcuasrp.c", "$Cdrom\rdcuomc.c")
$Image = "rdcumsc"

function Fail([string]$m) { Write-Host "build-msfe.ps1: $m"; exit 1 }

if (-not $Msvc) { Fail "no MSVC 6.0: -Msvc or RDCU_MSVC6" }
$W98Lib = "$Ddk98\all\LIBS_DDK"
$python = if ($env:RDCU_PYTHON) { $env:RDCU_PYTHON } else { "python" }
$python = (Get-Command $python -CommandType Application -ErrorAction Stop).Source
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
    # ZwLoadDriver binds to the native NT export or Windows 95's refusal stub.
    # The NT resolver's exception handler calls RtlUnwind. WINWDM supplies
    # it in its own SEH table; the hosted NT kernels export it themselves.
    $surface = @{ "ntoskrnl.exe!zwwaitforsingleobject" = 1; "ntoskrnl.exe!zwloaddriver" = 1; "ntoskrnl.exe!rtlunwind" = 1 }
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

function Supplied-95([string]$List) {
    # What WINWDM.386 supplies on Windows 95 (record 0034, section 1): the
    # stage-2 column of rdc-winwdm's surface and the tables supplying
    # the storage image's additional imports.
    $csv = Join-Path $WinWdm "docs\testing\wdm-10-surface\coverage.csv"
    $sched = Join-Path $WinWdm "src\kernel\vxd_sched.c"
    if (-not (Test-Path -LiteralPath $csv) -or -not (Test-Path -LiteralPath $sched)) {
        Write-Host "build-msfe.ps1: no rdc-winwdm at $WinWdm; the WINWDM.386 import check not run"
        return
    }
    $yes = @{}
    foreach ($l in [System.IO.File]::ReadAllLines($csv)) {
        $f = $l.Split(",")
        if ($f.Count -ge 3 -and $f[2] -eq "yes") { $yes[$f[1]] = 1 }
    }
    $wdm = Join-Path $WinWdm "src\kernel\vxd_wdm.c"
    $table = [System.IO.File]::ReadAllText($sched)
    $loadStub = (Test-Path -LiteralPath $wdm) -and
        ([System.IO.File]::ReadAllText($wdm) -match '\{\s*"ZwLoadDriver",\s*\(PVOID\)zwLoadDriver\s*\}')
    $seh = Join-Path $WinWdm "src\kernel\vxd_sehx.c"
    $loader = Join-Path $WinWdm "src\kernel\vxd_loader.c"
    $sehHandler = (Test-Path -LiteralPath $seh) -and (Test-Path -LiteralPath $loader) -and
        ([System.IO.File]::ReadAllText($seh) -match '\bWkSehExports\[\]\s*=\s*\{(?:(?!\}\s*;)[\s\S])*?\{\s*"RtlUnwind",\s*\(PVOID\)WkRtlUnwind\s*\}') -and
        ([System.IO.File]::ReadAllText($loader) -match '\bstage2Exports\[\]\s*=\s*\{[^}]*\bWkSehExports\s*,') -and
        ([System.IO.File]::ReadAllText($loader) -match '\bWkLoaderLookupTables\(stage2Exports\s*,')
    $n = 0
    foreach ($l in [System.IO.File]::ReadAllLines($List)) {
        if ($l -notmatch '^[^#!]+!(\w+)$') { continue }
        $name = $Matches[1]
        if ($name -eq "ZwLoadDriver") {
            $loadCommit = "7d86fa9b5afe149de93731ff1078ae89889c231d"
            $git = Get-Command git -CommandType Application -ErrorAction SilentlyContinue | Select-Object -First 1
            if (-not $git) {
                throw "build-msfe.ps1: cannot verify rdc-winwdm ancestry without git"
            }
            & $git.Source -C $WinWdm merge-base --is-ancestor $loadCommit HEAD
            $ancestry = $LASTEXITCODE
            if ($ancestry -eq 1) {
                throw "build-msfe.ps1: rdc-winwdm HEAD does not contain $loadCommit; use a checkout that includes the ZwLoadDriver binding"
            }
            if ($ancestry -ne 0) {
                throw "build-msfe.ps1: cannot verify rdc-winwdm ancestry for $loadCommit; use a checkout with the commit history available"
            }
            if (-not $loadStub) {
                throw "build-msfe.ps1: rdc-winwdm source lacks the ZwLoadDriver export entry"
            }
        }
        if ($name -eq "RtlUnwind" -and -not $sehHandler) {
            throw "build-msfe.ps1: rdc-winwdm stage-2 imports lack the RtlUnwind binding"
        }
        if (-not $yes.ContainsKey($name) -and $table -notmatch ('\{\s*"' + $name + '"') -and
            -not ($name -eq "ZwLoadDriver" -and $loadStub) -and
            -not ($name -eq "RtlUnwind" -and $sehHandler)) {
            throw "${Image}.imports: $name is not supplied by WINWDM.386 (coverage.csv, vxd_sched.c, vxd_wdm.c, vxd_sehx.c, vxd_loader.c)"
        }
        $n++
    }
    Write-Host "  WINWDM.386 supplies the $n imports of ${Image}.imports"
}

if ($BootReceipt) {
    if ($Probe -or $LogE9 -or $ReadOnlyProbe) { throw 'Boot receipts require the ordinary image build' }
    . (Join-Path $PSScriptRoot 'msboot-receipt.ps1')
    . (Join-Path $PSScriptRoot 'driverver.ps1')
    $bootRevision = & git -C $Root rev-parse --verify HEAD
    if ($LASTEXITCODE -or $bootRevision -cnotmatch '\A[0-9a-f]{40}\z') { throw 'Cannot resolve the FD source revision' }
    $dirty = & git -C $Root status --porcelain --untracked-files=normal
    if ($LASTEXITCODE -or $dirty) { throw 'Boot receipts require a clean FD source tree' }
}

$Dir86 = Start-Dir "x86"
if ($BootReceipt -and (Test-Path -LiteralPath "$Dir86\RDCUMSBT.TXT")) {
    Remove-Item -LiteralPath "$Dir86\RDCUMSBT.TXT"
}
try {
    foreach ($k in @("INCLUDE", "LIB", "LIBPATH", "CL", "_CL_", "LINK", "_LINK_")) { [Environment]::SetEnvironmentVariable($k, $null) }
    $vc = "$Msvc\VC98\BIN"
    $env:PATH = "$vc;$Msvc\Common\MSDev98\Bin;$($old['PATH'])"
    $cf86 = @("/nologo", "/c", "/W3", "/WX", "/Gz", "/Gy", "/GF", "/Zp8", "/Zl", "/D_X86_=1", "/Di386=1", "/DSTD_CALL",
              "/DCONDITION_HANDLING=1", "/DNT_UP=1", "/DNT_INST=0", "/DWIN32=100", "/D_NT1X_=100", "/DWINNT=1",
              "/D_WIN32_WINNT=0x0500", "/DWIN32_LEAN_AND_MEAN=1", "/DDEVL=1", "/Oxs", "/DDBG=0",
              "/I$Ddk\inc\ddk\wdm", "/I$Ddk\inc\ddk", "/I$Ddk\inc", "/I$Msvc\VC98\Include",
              "/I$Storage", "/I$Adapt", "/I$Common", "/I$Inc")
    # Only x86 includes the IOS ingress path.
    $cf86 += "/DRDCU_IV_PUBLISH_MODE=$PublishMode"
    $objs = @()
    foreach ($s in $Sources86) {
        $o = "$Dir86\" + [System.IO.Path]::GetFileNameWithoutExtension($s) + ".obj"
        [void](Run "$vc\CL.EXE" ($cf86 + @("/DRDCUMS_WD_IOS", "/DRDCUMS_WD_BOOT", "/DRDCUMS_WD_UAS", "/I$Uas", "/I$Cdrom", "/Fo$o", $s) + $ProbeFlags))
        $objs += $o
    }
    [void](Run "$Ddk\bin\rc.exe" @("/fo$Dir86\$Image.res", "$Storage\$Image.rc"))
    [void](Run "$vc\LINK.EXE" (@("/nologo", "/DRIVER", "/SUBSYSTEM:NATIVE,4.00", "/ENTRY:DriverEntry@8", "/BASE:0x10000",
        "/ALIGN:0x20", "/NODEFAULTLIB", "/INCREMENTAL:NO", "/OPT:REF", "/OPT:ICF", "/MERGE:_PAGE=PAGE", "/MERGE:_TEXT=.text",
        "/MACHINE:IX86", "/RELEASE", "/INCLUDE:_RdcuMsBootSys", "/MAP:$Dir86\$Image.map", "/OUT:$Dir86\$Image.sys") + $objs + @("$Dir86\$Image.res") + @("$Ddk\libfre\i386\wdm.lib", "$Ddk\libfre\i386\ntoskrnl.lib")))
    Check-Headers "$vc\DUMPBIN.EXE" @() "$Dir86\$Image.sys" @("(?m)^\s*14C machine", "(?m)^\s*4\.00 subsystem version", "(?m)^\s*1 subsystem \(Native\)")
    Declared-98 $vc "$Root\scripts\imports\$Image.imports"
    Surface "$Root\scripts\imports\$Image.imports"
    Supplied-95 "$Root\scripts\imports\$Image.imports"

    # The port driver file (record 0034, section 2.12): its own C files,
    # no kit header, three locked LE objects (record 0080).
    $cfio = @("/nologo", "/c", "/W4", "/WX", "/Gz", "/Gs", "/GF", "/Zp8", "/Zl", "/Oxs", "/I$Storage", "/I$Inc", "/I$Common", "/DRDCUMS_PDR_BOOT")
    $pobjs = @()
    foreach ($s in @("$Storage\rdcumsio.c", "$Storage\rdcumsib.c", "$Storage\rdcumsbr.c", "$Storage\rdcumsbk.c", "$Storage\rdcumsip.c", "$Common\rdcuscmd.c")) {
        $o = "$Dir86\pdr-" + [System.IO.Path]::GetFileNameWithoutExtension($s) + ".obj"
        [void](Run "$vc\CL.EXE" ($cfio + @("/Fo$o", $s) + $ProbeFlags))
        $pobjs += $o
    }
    $linked = "$Dir86\RDCUMSIO.VXD"
    Link-CheckedVxd "$vc\LINK.EXE" $linked "$Dir86\rdcumsio.map" (
        @("/DEF:$Storage\rdcumsio.def", "/INCLUDE:_RdcuMsBootPdr") + $pobjs)
    Move-Item -LiteralPath $linked -Destination "$Dir86\rdcumsio.le"
    [void](Run "$Ddk\bin\rc.exe" @("/fo$Dir86\rdcumsio.res", "$Storage\rdcumsio.rc"))
    [void](Run $python @("-B", "$PSScriptRoot\vxd-version.py", "$Dir86\rdcumsio.le", "$Dir86\rdcumsio.res", "$Dir86\rdcumsio.pdr"))
    $pdrHead = (Run "$vc\DUMPBIN.EXE" @("/headers", "$Dir86\rdcumsio.pdr")) -join "`n"
    if ($pdrHead -notmatch "(?m)^File Type: VXD") { throw "rdcumsio.pdr: not a VxD" }
    # DUMPBIN reads no LE tables: the LE header's own, by its offsets (the
    # count of import modules at 74h; the resident names table at 58h from
    # the header, the module's name; the non-resident names table at 88h
    # from the file's start, the DDB's export).
    $pdr = [System.IO.File]::ReadAllBytes("$Dir86\rdcumsio.pdr")
    $le = [BitConverter]::ToInt32($pdr, 0x3C)
    if ([System.Text.Encoding]::ASCII.GetString($pdr, $le, 2) -ne "LE") { throw "rdcumsio.pdr: no LE header" }
    if ([BitConverter]::ToInt32($pdr, $le + 0x74) -ne 0) { throw "rdcumsio.pdr: imports a module" }
    $names = @()
    foreach ($rn in @(($le + [BitConverter]::ToInt32($pdr, $le + 0x58)), [BitConverter]::ToInt32($pdr, $le + 0x88))) {
        while ($rn -gt 0 -and $rn -lt $pdr.Length -and $pdr[$rn] -ne 0) {
            $names += [System.Text.Encoding]::ASCII.GetString($pdr, $rn + 1, $pdr[$rn])
            $rn += 1 + $pdr[$rn] + 2
        }
    }
    # the module's name; the description, then the one export
    if ($names.Count -ne 3 -or $names[0] -ne "RDCUMSIO" -or $names[2] -ne "_RDCUMSIO_DDB") {
        throw "rdcumsio.pdr: its names are '$($names -join ', ')', not RDCUMSIO, its description and _RDCUMSIO_DDB"
    }

    $Dir64 = Start-Dir "amd64"
    $wb = "$Wdk\bin\x86\amd64"
    $env:PATH = "$wb;$Wdk\bin\x86;$($old['PATH'])"
    $cf64 = @("/nologo", "/c", "/W3", "/WX", "/GS-", "/Gy", "/GF", "/Zl", "/D_AMD64_=1", "/DAMD64=1", "/D_WIN64=1",
              "/DNTDDI_VERSION=0x05020000", "/D_WIN32_WINNT=0x0502", "/DWINVER=0x0502", "/DWIN32_LEAN_AND_MEAN=1", "/Oxs", "/DDBG=0",
              "/I$Wdk\inc\ddk", "/I$Wdk\inc\api", "/I$Wdk\inc\crt", "/I$Storage", "/I$Adapt", "/I$Common", "/I$Inc")
    $objs = @()
    foreach ($s in $Sources) {
        $o = "$Dir64\" + [System.IO.Path]::GetFileNameWithoutExtension($s) + ".obj"
        [void](Run "$wb\cl.exe" ($cf64 + @("/Fo$o", $s)))
        $objs += $o
    }
    [void](Run "$Wdk\bin\x86\rc.exe" @("/fo$Dir64\$Image.res", "$Storage\$Image.rc"))
    [void](Run "$wb\link.exe" (@("/nologo", "/DRIVER", "/SUBSYSTEM:NATIVE,5.02", "/ENTRY:DriverEntry", "/BASE:0x10000",
        "/NODEFAULTLIB", "/INCREMENTAL:NO", "/OPT:REF", "/OPT:ICF", "/MERGE:_PAGE=PAGE", "/MERGE:_TEXT=.text",
        "/MACHINE:AMD64", "/RELEASE", "/MAP:$Dir64\$Image.map", "/OUT:$Dir64\$Image.sys") + $objs + @("$Dir64\$Image.res") +
        @("$Wdk\lib\wnet\amd64\ntoskrnl.lib", "$Wdk\lib\wnet\amd64\hal.lib")))
    Check-Headers "$wb\link.exe" @("/dump") "$Dir64\$Image.sys" @("(?m)^\s*8664 machine", "(?m)^\s*5\.02 subsystem version", "(?m)^\s*1 subsystem \(Native\)")
} catch {
    if (Test-Path -LiteralPath "$Dir86\rdcumsio.pdr") {
        Remove-Item -LiteralPath "$Dir86\rdcumsio.pdr" -Force
    }
    Write-Host "build-msfe.ps1: $($_.Exception.Message)"
    exit 1
} finally {
    foreach ($k in $old.Keys) { [Environment]::SetEnvironmentVariable($k, $old[$k]) }
}
$ps = (Get-Process -Id $PID).Path
& $ps -NoProfile -ExecutionPolicy Bypass -File (Join-Path $PSScriptRoot "check-imports.ps1") -BinDir $Dir86
if ($LASTEXITCODE -ne 0) { Fail "the import check failed" }
& $ps -NoProfile -ExecutionPolicy Bypass -File (Join-Path $PSScriptRoot "check-imports.ps1") -BinDir $Dir64 -Amd64
if ($LASTEXITCODE -ne 0) { Fail "the amd64 import check failed" }
if ($BootReceipt) {
    $endRevision = & git -C $Root rev-parse --verify HEAD
    if ($LASTEXITCODE -or $endRevision -cne $bootRevision) { throw 'FD revision changed during build' }
    $dirty = & git -C $Root status --porcelain --untracked-files=normal
    if ($LASTEXITCODE -or $dirty) { throw 'FD source tree changed during build' }
    foreach ($name in @('rdcumsc.inf', 'rdcumsio.inf')) {
        Copy-InfStamped (Join-Path $Storage $name) (Join-Path $Dir86 $name)
    }
    $faults = @(Test-DriverVerDates -Dir $Dir86 -Date (Get-DriverVerDate))
    if ($faults.Count) { throw ($faults -join "`r`n") }
    $receipt = Get-MsBootReceipt $Dir86 $bootRevision
    [IO.File]::WriteAllText((Join-Path $Dir86 'RDCUMSBT.TXT'), $receipt, [Text.Encoding]::ASCII)
    Confirm-MsBootReceipt $Dir86 $bootRevision
}

foreach ($p in @("$Dir86\$Image.sys", "$Dir86\rdcumsio.pdr", "$Dir64\$Image.sys")) {
    Write-Host ("  {0} {1} bytes, SHA-256 {2}" -f $p.Substring($Out.Length + 1), (Get-Item -LiteralPath $p).Length, (Get-FileHash -Algorithm SHA256 -LiteralPath $p).Hash.ToLowerInvariant())
}
exit 0
