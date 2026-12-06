# build-tnet.ps1 - the CDC-ECM miniport, rdcutnet.sys (src\class\net\
# rdcutnet; design record 0039, section 7.4; roadmap question 725): an NDIS
# 5.0 miniport with the WDM lower edge, one x86 image for the readings of
# record 0039, section 6 (Windows 2000's own stack, and rdc-winwdm's NDIS 5
# host on Windows NT 3.1 to 4.0 and Windows 95). A class member since
# design record 0096.
#
#   powershell -NoProfile -ExecutionPolicy Bypass -File scripts\build-tnet.ps1
#       [-Msvc <MSVC 6.0 folder>] [-Ddk <Windows 2000 DDK>] [-Out <dir>]
#
# -Msvc defaults to RDCU_MSVC6; -Ddk to RDCU_W2KDDK, else tools\ntddk;
#
# MSVC 6.0 with the Windows 2000 DDK's headers (NDIS_WDM, NDIS50_MINIPORT)
# and its ndis.lib, ntoskrnl.lib and hal.lib; subsystem 4.00, native.
#
# Checks: the PE headers (x86, subsystem 4.00, native); the imports, read by
# DUMPBIN, equal to scripts\imports\rdcutnet.imports, row for row; every row
# of that list in scripts\imports\usbndis5.measure, the imports of real USB
# NDIS 5 miniports (record 0039, section 4), so that the test asks
# rdc-winwdm's host for nothing such a miniport does not; of ndis.sys, only
# names RLTKLAN's build imports, the set rdc-winwdm's host takes as its
# measure too. The Windows 98
# lists of scripts\check-imports.ps1 are not read: the image is not for
# Windows 98.
#
# -Diag builds the reading image with the log lines on (DbgPrint, the one import added; the
# list check then expects exactly the list plus DbgPrint). It is for guest readings, never shipped.
# What it makes, in -Out (default out\class\net): rdcutnet.sys with
# rdcutnet.inf and its map. Nothing is signed. Exit 0 when it is built and
# every check passed; 1 otherwise.
#
# -CoreDir is accepted so that callers that still pass it are not refused;
# nothing of it is read (record 0051).
#
# Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.

[CmdletBinding()]
param(
    [string]$Msvc = "",
    [string]$Ddk = "",
    [string]$CoreDir = "",
    [string]$Out = "",
    [switch]$Diag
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
if ($Out -eq "") { $Out = Join-Path $Root "out\class\net" }
$Src = Join-Path $Root "src\class\net\rdcutnet"
$Lists = Join-Path $Root "scripts\imports"
$Sources = @("rdcutnet", "rdcutnep")

function Fail([string]$m) { Write-Host "build-tnet.ps1: $m"; exit 1 }

if (-not $Msvc) { Fail "no MSVC 6.0: -Msvc or RDCU_MSVC6" }
$need = @("$Msvc\VC98\BIN\CL.EXE", "$Msvc\VC98\BIN\LINK.EXE", "$Msvc\VC98\BIN\DUMPBIN.EXE", "$Msvc\Common\MSDev98\Bin\MSPDB60.DLL",
          "$Ddk\inc\ddk\ndis.h", "$Ddk\inc\usbdi.h", "$Ddk\libfre\i386\ndis.lib", "$Ddk\libfre\i386\ntoskrnl.lib", "$Ddk\libfre\i386\hal.lib",
          "$Root\src\include\rdcutypes.h", "$Lists\rdcutnet.imports", "$Lists\usbndis5.measure")
foreach ($f in $need) { if (-not (Test-Path -LiteralPath $f)) { Fail "missing $f" } }
$Msvc = (Resolve-Path -LiteralPath $Msvc).Path
$Ddk = (Resolve-Path -LiteralPath $Ddk).Path

New-Item -ItemType Directory -Force -Path $Out | Out-Null
$Out = (Resolve-Path -LiteralPath $Out).Path
Get-ChildItem -LiteralPath $Out -File | Remove-Item -Force
$log = Join-Path $Out "build.log"
[System.IO.File]::WriteAllText($log, "")
$old = @{}
foreach ($k in @("PATH", "INCLUDE", "LIB", "LIBPATH", "CL", "_CL_", "LINK", "_LINK_")) { $old[$k] = [Environment]::GetEnvironmentVariable($k) }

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

function Read-List([string]$Path) {
    # A list's rows, the module lower-cased and the name exact.
    $set = New-Object System.Collections.Generic.HashSet[string]
    foreach ($l in [System.IO.File]::ReadAllLines($Path)) {
        $t = $l.Trim()
        if ($t -eq "" -or $t.StartsWith("#")) { continue }
        $t = ($t -split '\s+')[0]
        $b = $t.IndexOf('!')
        if ($b -gt 0) { $t = $t.Substring(0, $b).ToLowerInvariant() + $t.Substring($b) }
        [void]$set.Add($t)
    }
    return ,$set
}

$sys = Join-Path $Out "rdcutnet.sys"
try {
    foreach ($k in @("INCLUDE", "LIB", "LIBPATH", "CL", "_CL_", "LINK", "_LINK_")) { [Environment]::SetEnvironmentVariable($k, $null) }
    $vc = "$Msvc\VC98\BIN"
    $env:PATH = "$vc;$Msvc\Common\MSDev98\Bin;$($old['PATH'])"
    $cf = @("/nologo", "/c", "/W3", "/WX", "/Gz", "/Gy", "/GF", "/Zp8", "/Zl", "/D_X86_=1", "/Di386=1", "/DSTD_CALL",
            "/DCONDITION_HANDLING=1", "/DNT_UP=1", "/DNT_INST=0", "/DWIN32=100", "/D_NT1X_=100", "/DWINNT=1",
            "/D_WIN32_WINNT=0x0500", "/DWIN32_LEAN_AND_MEAN=1", "/DDEVL=1", "/Oxs", "/DDBG=0",
            "/DNDIS_MINIPORT_DRIVER=1", "/DNDIS_WDM=1", "/DNDIS50_MINIPORT=1")
    # -Diag: the log lines of rdcutnet.c (TN_LOG) go to the kernel debugger; a reading image, never shipped.
    if ($Diag) { $cf += "/DTN_DIAG=1" }
    $inc = @("/I$Ddk\inc\ddk\wdm", "/I$Ddk\inc\ddk", "/I$Ddk\inc", "/I$Msvc\VC98\Include", "/I$Src", "/I$Root\src\include")
    $objs = @()
    foreach ($s in $Sources) {
        [void](Run "$vc\CL.EXE" ($cf + $inc + @("/Fo$Out\$s.obj", "$Src\$s.c")))
        $objs += "$Out\$s.obj"
    }
    [void](Run "$vc\LINK.EXE" (@("/nologo", "/DRIVER", "/SUBSYSTEM:NATIVE,4.00", "/ENTRY:DriverEntry@8", "/BASE:0x10000",
        "/ALIGN:0x20", "/NODEFAULTLIB", "/INCREMENTAL:NO", "/OPT:REF", "/OPT:ICF", "/MERGE:_PAGE=PAGE", "/MERGE:_TEXT=.text",
        "/MACHINE:IX86", "/RELEASE", "/MAP:$Out\rdcutnet.map", "/OUT:$sys") + $objs +
        @("$Ddk\libfre\i386\ndis.lib", "$Ddk\libfre\i386\ntoskrnl.lib", "$Ddk\libfre\i386\hal.lib")))
    $headers = (Run "$vc\DUMPBIN.EXE" @("/headers", $sys)) -join "`n"
    foreach ($w in @("(?m)^\s*14C machine", "(?m)^\s*4\.00 subsystem version", "(?m)^\s*1 subsystem \(Native\)")) {
        if ($headers -notmatch $w) { throw "rdcutnet.sys: its headers do not read $w" }
    }
    # The imports as DUMPBIN lists them: a module line, then "hint name" lines.
    $got = New-Object System.Collections.Generic.HashSet[string]
    $mod = ""
    foreach ($t in (Run "$vc\DUMPBIN.EXE" @("/imports", $sys))) {
        if ($t -match '^\s*Summary\s*$') { break }
        if ($t -match '^\s{4}(\S+\.(dll|sys|exe))\s*$') { $mod = $Matches[1].ToLowerInvariant(); continue }
        if ($mod -ne "" -and $t -match '^\s+Ordinal\s') { throw "rdcutnet.sys: imports by ordinal from ${mod}: $($t.Trim())" }
        if ($mod -ne "" -and $t -match '^\s+[0-9A-Fa-f]+\s+(\S+)\s*$') { [void]$got.Add("$mod!$($Matches[1])") }
    }
    if ($got.Count -eq 0) { throw "rdcutnet.sys: no import read" }
    $list = Read-List "$Lists\rdcutnet.imports"
    $measure = Read-List "$Lists\usbndis5.measure"
    $bad = @()
    # -Diag allows ntoskrnl.exe!DbgPrint beside the list, and nothing else.
    if ($Diag) { if (-not $got.Remove("ntoskrnl.exe!DbgPrint")) { $bad += "the -Diag image does not import DbgPrint" } }
    foreach ($i in $got) { if (-not $list.Contains($i)) { $bad += "imports $i, which rdcutnet.imports does not list" } }
    foreach ($i in $list) { if (-not $got.Contains($i)) { $bad += "rdcutnet.imports lists $i, which the image does not import" } }
    foreach ($i in $list) { if (-not $measure.Contains($i)) { $bad += "rdcutnet.imports lists $i, which no miniport of usbndis5.measure imports" } }
    $rltk = New-Object System.Collections.Generic.HashSet[string]
    foreach ($l in [System.IO.File]::ReadAllLines("$Lists\usbndis5.measure")) {
        if ($l -match '^(ndis\.sys!\w+)\s+#.*RLTKLAN') { [void]$rltk.Add($Matches[1]) }
    }
    foreach ($i in $list) { if ($i.StartsWith("ndis.sys!") -and -not $rltk.Contains($i)) { $bad += "rdcutnet.imports lists $i, which RLTKLAN's build does not import" } }
    if ($bad.Count -ne 0) { $bad | ForEach-Object { Write-Host "   $_" }; throw "the import check failed" }
    Write-Host ("  imports: {0}, each in rdcutnet.imports and usbndis5.measure" -f $got.Count)
} catch {
    Write-Host "build-tnet.ps1: $($_.Exception.Message)"
    exit 1
} finally {
    foreach ($k in $old.Keys) { [Environment]::SetEnvironmentVariable($k, $old[$k]) }
}
Copy-Item -LiteralPath "$Src\rdcutnet.inf" -Destination "$Out\rdcutnet.inf"
foreach ($p in @($sys, "$Out\rdcutnet.inf")) {
    Write-Host ("  {0} {1} bytes, SHA-256 {2}" -f [System.IO.Path]::GetFileName($p), (Get-Item -LiteralPath $p).Length, (Get-FileHash -Algorithm SHA256 -LiteralPath $p).Hash.ToLowerInvariant())
}
exit 0
