# build-hidclass.ps1 - HIDCLASS.SYS, the HID class stand-in (src\basic\standin\
# hidclass; design record 0023, section 10, step 3; record 0032, section 11,
# step 2): one x86 image for Windows 95 (rdc-winwdm's WINWDM.386) and Windows
# NT 3.1 to 4.0 (rdc-winwdm's WDMHOST.SYS), the systems with no HID class of
# their own.
#
#   powershell -NoProfile -ExecutionPolicy Bypass -File scripts\build-hidclass.ps1
#       [-Msvc <MSVC 6.0 folder>] [-Ddk <Windows 2000 DDK>]
#       [-Ddk98 <98 SE DDK>] [-Out <dir>]
#
# -Msvc defaults to RDCU_MSVC6; -Ddk to RDCU_W2KDDK, else
# tools\ntddk; -Ddk98 to RDCU_DDK98, else tools\win98ddk-extracted
# (docs\build-and-test.md).
#
# Built as scripts\build-pads.ps1 builds the game pad driver's x86 image: MSVC
# 6.0 with the Windows 2000 DDK's wdm.h and wdm.lib, the same compiler flags,
# a driver image of subsystem 4.00, its one export from hidclass.def. The
# image holds the WDM file (rdcuhcwd.c), its part with no system header
# (rdcuhcwm.c), the stand-in's own part (rdcuhcsp.c), the NT port part
# (rdcuhcnp.c, rdcuhcnk.c), the Windows 95 side (rdcuhc9p.c, its VxD calls in
# rdcuhc9v.c; record 0035), the HID core's three files and src\common's helper
# and platform answer.
#
# Checks: the PE headers (x86, subsystem 4.00, native); the exports, exactly
# HidRegisterMinidriver; the imports against scripts\imports\hidclass.imports
# and the Windows 98 first edition and Second Edition lists
# (scripts\check-imports.ps1); every import a name the Windows 98 DDK's own
# import libraries declare; every import a name of
# scripts\imports\winwdm-surface.exports, which both of rdc-winwdm's loaders
# give.
#
# What it makes, in -Out (default out\basic\standin): x86\hidclass.sys with
# its map and build.log. Nothing is signed. Exit 0 when it is built and every
# check passed; 1 otherwise.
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
if ($Out -eq "") { $Out = Join-Path $Root "out\basic\standin" }
$Part = Join-Path $Root "src\basic\standin\hidclass"
$Hid = Join-Path $Root "src\basic\hid"
$Common = Join-Path $Root "src\common"
$Sources = @("$Part\rdcuhcwd.c", "$Part\rdcuhcwm.c", "$Part\rdcuhcsp.c", "$Part\rdcuhcnp.c", "$Part\rdcuhcnk.c",
             "$Part\rdcuhc9p.c", "$Part\rdcuhc9v.c",
             "$Hid\rdcuhdco.c", "$Hid\rdcuhdrp.c", "$Hid\rdcuhdtp.c", "$Common\rdcuclut.c", "$Common\rdcuplat.c")

function Fail([string]$m) { Write-Host "build-hidclass.ps1: $m"; exit 1 }

if (-not $Msvc) { Fail "no MSVC 6.0: -Msvc or RDCU_MSVC6" }
$W98Lib = "$Ddk98\all\LIBS_DDK"
$need = @("$Msvc\VC98\BIN\CL.EXE", "$Msvc\VC98\BIN\LINK.EXE", "$Msvc\Common\MSDev98\Bin\MSPDB60.DLL",
          "$Ddk\inc\wdm.h", "$Ddk\libfre\i386\wdm.lib",
          "$W98Lib\LIB_I386_FREE_WDM.LIB", "$W98Lib\LIB_I386_FREE_HAL.LIB")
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
    # The module!name lines of a list, comments and blank lines left out.
    $set = @{}
    foreach ($l in [System.IO.File]::ReadAllLines($Path)) {
        $t = $l.Trim()
        if ($t -eq "" -or $t.StartsWith("#")) { continue }
        $set[$t.ToLowerInvariant()] = 1
    }
    return $set
}

$Dir = Join-Path $Out "x86"
New-Item -ItemType Directory -Force -Path $Dir | Out-Null
Get-ChildItem -LiteralPath $Dir -File | Remove-Item -Force
$script:log = Join-Path $Dir "build.log"
[System.IO.File]::WriteAllText($script:log, "")
$Sys = "$Dir\hidclass.sys"
try {
    foreach ($k in @("INCLUDE", "LIB", "LIBPATH", "CL", "_CL_", "LINK", "_LINK_")) { [Environment]::SetEnvironmentVariable($k, $null) }
    $vc = "$Msvc\VC98\BIN"
    $env:PATH = "$vc;$Msvc\Common\MSDev98\Bin;$($old['PATH'])"
    $cf = @("/nologo", "/c", "/W3", "/WX", "/Gz", "/Gy", "/GF", "/Zp8", "/Zl", "/D_X86_=1", "/Di386=1", "/DSTD_CALL",
            "/DCONDITION_HANDLING=1", "/DNT_UP=1", "/DNT_INST=0", "/DWIN32=100", "/D_NT1X_=100", "/DWINNT=1",
            "/D_WIN32_WINNT=0x0500", "/DWIN32_LEAN_AND_MEAN=1", "/DDEVL=1", "/Oxs", "/DDBG=0")
    $inc = @("/I$Ddk\inc\ddk\wdm", "/I$Ddk\inc\ddk", "/I$Ddk\inc", "/I$Msvc\VC98\Include", "/I$Part", "/I$Hid",
             "/I$Root\src\include", "/I$Common", "/I$Root\src\include")
    $objs = @()
    foreach ($s in $Sources) {
        $o = "$Dir\" + [System.IO.Path]::GetFileNameWithoutExtension($s) + ".obj"
        [void](Run "$vc\CL.EXE" ($cf + $inc + @("/Fo$o", $s)))
        $objs += $o
    }
    [void](Run "$vc\LINK.EXE" (@("/nologo", "/DRIVER", "/SUBSYSTEM:NATIVE,4.00", "/ENTRY:DriverEntry@8", "/BASE:0x10000",
        "/ALIGN:0x20", "/NODEFAULTLIB", "/INCREMENTAL:NO", "/OPT:REF", "/OPT:ICF", "/MERGE:_PAGE=PAGE", "/MERGE:_TEXT=.text",
        "/MACHINE:IX86", "/RELEASE", "/DEF:$Part\hidclass.def", "/MAP:$Dir\hidclass.map", "/OUT:$Sys") + $objs +
        @("$Ddk\libfre\i386\wdm.lib")))
    # The import library and export file the link writes beside the image are not the build's.
    foreach ($x in @("hidclass.lib", "hidclass.exp")) { if (Test-Path -LiteralPath "$Dir\$x") { Remove-Item -LiteralPath "$Dir\$x" -Force } }
    $headers = (Run "$vc\DUMPBIN.EXE" @("/nologo", "/headers", $Sys)) -join "`n"
    foreach ($w in @("(?m)^\s*14C machine", "(?m)^\s*4\.00 subsystem version", "(?m)^\s*1 subsystem \(Native\)")) {
        if ($headers -notmatch $w) { throw "hidclass.sys: its headers do not read $w" }
    }
    # The exports: HidRegisterMinidriver alone (record 0023, section 2.1).
    $names = @()
    $inTable = $false
    foreach ($t in (Run "$vc\DUMPBIN.EXE" @("/nologo", "/exports", $Sys))) {
        if ($t -match '^\s+ordinal\s+hint\s+RVA\s+name') { $inTable = $true; continue }
        if ($inTable -and $t -match '^\s+\d+\s+[0-9A-Fa-f]+\s+[0-9A-Fa-f]{8}\s+(\S+)') { $names += $Matches[1] }
        elseif ($inTable -and $t -match '^\s*Summary') { $inTable = $false }
    }
    if ($names.Count -ne 1 -or $names[0] -ne "HidRegisterMinidriver") { throw "hidclass.sys: exports '$($names -join ', ')', not HidRegisterMinidriver alone" }
    # The imports: each declared by the Windows 98 DDK's import libraries, each in the surface
    # both of rdc-winwdm's loaders give.
    $declared = @{}
    foreach ($l in @("WDM", "HAL")) {
        foreach ($t in (Run "$vc\DUMPBIN.EXE" @("/nologo", "/exports", "$W98Lib\LIB_I386_FREE_$l.LIB"))) {
            if ($t -match '^\s+[_@]?(\w+)(@\d+)?\s*$') { $declared[$Matches[1]] = 1 }
        }
    }
    $surface = Read-List "$Root\scripts\imports\winwdm-surface.exports"
    $listed = Read-List "$Root\scripts\imports\hidclass.imports"
    foreach ($k in $listed.Keys) {
        $n = $k.Substring($k.IndexOf("!") + 1)
        $hit = $false
        foreach ($d in $declared.Keys) { if ($d.ToLowerInvariant() -eq $n) { $hit = $true; break } }
        if (-not $hit) { throw "hidclass.imports: $k is in no Windows 98 DDK import library" }
        if (-not $surface.ContainsKey($k)) { throw "hidclass.imports: $k is not in winwdm-surface.exports" }
    }
} catch {
    Write-Host "build-hidclass.ps1: $($_.Exception.Message)"
    exit 1
} finally {
    foreach ($k in $old.Keys) { [Environment]::SetEnvironmentVariable($k, $old[$k]) }
}
# The image's imports against its list and both Windows 98 lists (every import listed, every
# listed one in both).
$ps = (Get-Process -Id $PID).Path
& $ps -NoProfile -ExecutionPolicy Bypass -File (Join-Path $PSScriptRoot "check-imports.ps1") -BinDir $Dir
if ($LASTEXITCODE -ne 0) { Fail "the import check failed" }
Write-Host ("  x86\hidclass.sys {0} bytes, SHA-256 {1}" -f (Get-Item -LiteralPath $Sys).Length, (Get-FileHash -Algorithm SHA256 -LiteralPath $Sys).Hash.ToLowerInvariant())
exit 0
