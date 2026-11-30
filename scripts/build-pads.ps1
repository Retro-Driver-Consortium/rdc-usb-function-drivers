# build-pads.ps1 - the game pad driver, rdcupad.sys (src\manufacturer\gamepad\
# rdcupad; design record 0018, section 5; roadmap question 335), a HID
# minidriver: one x86 image for Windows 98 SE to Vista and one amd64 image for
# Windows XP x64 and Vista x64.
#
#   powershell -NoProfile -ExecutionPolicy Bypass -File scripts\build-pads.ps1
#       [-Msvc <MSVC 6.0 folder>] [-Ddk <Windows 2000 DDK>] [-Ddk98 <98 SE DDK>]
#       [-Wdk <WDK 7.1>] [-Out <dir>] [-Trace] [-Tools]
#
# -Msvc defaults to RDCU_MSVC6; -Ddk to RDCU_W2KDDK, else tools\ntddk; -Ddk98
# to RDCU_DDK98, else tools\win98ddk-extracted; -Wdk to RDCU_WDK71, else
# tools\WinDDK71 (docs\build-and-test.md).
#
# The free builds of usb-wdm-free's src/hid/xpad98/build.cmd (its wdmx86 and
# wdm64 profiles) with their flags, the same files in the same order: x86 with
# MSVC 6.0 and the Windows 2000 DDK's wdm.lib and hidclass.lib, amd64 with WDK
# 7.1's compiler and its Windows Server 2003 libraries. Nothing of the source's
# command lines is changed but the paths and the output's name. -Trace builds
# the x86 image alone with XP_TRACE_E9, which writes a trace to QEMU's debug
# console port: for readings on guests, never packaged. -Tools also builds the
# guest tools of tests\pads, JOYTEST.EXE and HIDTEST.EXE (Win32, MSVC 6.0).
#
# Checks: the PE headers (x86, subsystem 4.00; amd64, 5.02; both native); the
# x86 imports against scripts\imports\rdcupad.imports and the Windows 98 first
# edition and Second Edition lists, and against the Windows 98 DDK's own import
# libraries; the amd64 imports against scripts\imports\rdcupad.amd64.imports.
#
# What it makes, in -Out (default out\manufacturer\gamepad): x86\rdcupad.sys
# with rdcupad9.inf, rdcupad2.inf and rdcupadx.inf; amd64\rdcupad.sys with
# rdcupadx.inf; each with its map; -Trace: trace\rdcupad.sys; -Tools: tools\.
# Nothing is signed. Exit 0 when all is built and every check passed; 1
# otherwise.
#
# Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.

[CmdletBinding()]
param(
    [string]$Msvc = "",
    [string]$Ddk = "",
    [string]$Ddk98 = "",
    [string]$Wdk = "",
    [string]$Out = "",
    [switch]$Trace,
    [switch]$Tools
)

$ErrorActionPreference = "Stop"
Set-StrictMode -Version 2.0
. (Join-Path $PSScriptRoot "driverver.ps1")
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
if ($Out -eq "") { $Out = Join-Path $Root "out\manufacturer\gamepad" }
$Pad = Join-Path $Root "src\manufacturer\gamepad\rdcupad"
$Common = Join-Path $Root "src\common"
$Sources = @("rdcupdmd", "rdcupdub", "rdcupdxu", "rdcupdgi", "rdcupddt", "rdcupdcf", "rdcupdrp")

function Fail([string]$m) { Write-Host "build-pads.ps1: $m"; exit 1 }

if (-not $Msvc) { Fail "no MSVC 6.0: -Msvc or RDCU_MSVC6" }
$W98Lib = "$Ddk98\all\LIBS_DDK"
$need = @("$Msvc\VC98\BIN\CL.EXE", "$Msvc\VC98\BIN\LINK.EXE", "$Msvc\Common\MSDev98\Bin\MSPDB60.DLL", "$Msvc\Common\MSDev98\Bin\RC.EXE",
          "$Ddk\inc\wdm.h", "$Ddk\inc\hidclass.h", "$Ddk\libfre\i386\wdm.lib", "$Ddk\libfre\i386\hidclass.lib",
          "$W98Lib\LIB_I386_FREE_WDM.LIB", "$W98Lib\LIB_I386_FREE_HAL.LIB", "$W98Lib\LIB_I386_FREE_HIDCLASS.LIB")
if (-not $Trace) {
    $need += @("$Wdk\bin\x86\amd64\cl.exe", "$Wdk\bin\x86\rc.exe", "$Wdk\inc\ddk\wdm.h",
               "$Wdk\lib\wnet\amd64\ntoskrnl.lib", "$Wdk\lib\wnet\amd64\hidclass.lib")
}
foreach ($f in $need) { if (-not (Test-Path -LiteralPath $f)) { Fail "missing $f" } }
$Msvc = (Resolve-Path -LiteralPath $Msvc).Path
$Ddk = (Resolve-Path -LiteralPath $Ddk).Path
if (-not $Trace) { $Wdk = (Resolve-Path -LiteralPath $Wdk).Path }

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
    $headers = (Run $Exe ($Pre + @("/nologo", "/headers", $Sys))) -join "`n"
    foreach ($w in $Want) { if ($headers -notmatch $w) { throw "${Sys}: its headers do not read $w" } }
}

$DirX86 = if ($Trace) { Start-Dir "trace" } else { Start-Dir "x86" }
try {
    foreach ($k in @("INCLUDE", "LIB", "LIBPATH", "CL", "_CL_", "LINK", "_LINK_")) { [Environment]::SetEnvironmentVariable($k, $null) }
    $vc = "$Msvc\VC98\BIN"
    $env:PATH = "$vc;$Msvc\Common\MSDev98\Bin;$($old['PATH'])"
    $cf = @("/nologo", "/c", "/W3", "/WX", "/Gz", "/Gy", "/GF", "/Zp8", "/Zl", "/D_X86_=1", "/Di386=1", "/DSTD_CALL",
            "/DCONDITION_HANDLING=1", "/DNT_UP=1", "/DNT_INST=0", "/DWIN32=100", "/D_NT1X_=100", "/DWINNT=1",
            "/D_WIN32_WINNT=0x0500", "/DWIN32_LEAN_AND_MEAN=1", "/DDEVL=1", "/Oxs", "/DDBG=0")
    if ($Trace) { $cf += "/DXP_TRACE_E9=1" }
    $inc = @("/I$Ddk\inc\ddk\wdm", "/I$Ddk\inc\ddk", "/I$Ddk\inc", "/I$Msvc\VC98\Include", "/I$Pad", "/I$Common")
    $objs = @()
    foreach ($s in $Sources) {
        [void](Run "$vc\CL.EXE" ($cf + $inc + @("/Fo$DirX86\$s.obj", "$Pad\$s.c")))
        $objs += "$DirX86\$s.obj"
    }
    # The platform answer, one object of the image (design record 0021).
    [void](Run "$vc\CL.EXE" ($cf + $inc + @("/Fo$DirX86\rdcuplat.obj", "$Common\rdcuplat.c")))
    $objs += "$DirX86\rdcuplat.obj"
    [void](Run "$Msvc\Common\MSDev98\Bin\RC.EXE" @("/l", "0x409", "/i$Msvc\VC98\Include", "/fo$DirX86\rdcupad.res", "$Pad\rdcupad.rc"))
    [void](Run "$vc\LINK.EXE" (@("/nologo", "/DRIVER", "/SUBSYSTEM:NATIVE,4.00", "/ENTRY:DriverEntry@8", "/BASE:0x10000",
        "/ALIGN:0x20", "/NODEFAULTLIB", "/INCREMENTAL:NO", "/OPT:REF", "/OPT:ICF", "/MERGE:_PAGE=PAGE", "/MERGE:_TEXT=.text",
        "/MACHINE:IX86", "/RELEASE", "/MAP:$DirX86\rdcupad.map", "/OUT:$DirX86\rdcupad.sys") + $objs +
        @("$DirX86\rdcupad.res", "$Ddk\libfre\i386\wdm.lib", "$Ddk\libfre\i386\hidclass.lib")))
    Check-Headers "$vc\DUMPBIN.EXE" @() "$DirX86\rdcupad.sys" @("(?m)^\s*14C machine", "(?m)^\s*4\.00 subsystem version", "(?m)^\s*1 subsystem \(Native\)")
    # The Windows 98 DDK's own import libraries: what NTKERN, HAL and HIDCLASS
    # declare for Windows 98 (a declaration; the export lists are the check).
    $declared = @{}
    foreach ($l in @("WDM", "HAL", "HIDCLASS")) {
        foreach ($t in (Run "$vc\DUMPBIN.EXE" @("/nologo", "/exports", "$W98Lib\LIB_I386_FREE_$l.LIB"))) {
            if ($t -match '^\s+[_@]?(\w+)(@\d+)?\s*$') { $declared[$Matches[1]] = 1 }
        }
    }
    foreach ($l in [System.IO.File]::ReadAllLines("$Root\scripts\imports\rdcupad.imports")) {
        if ($l -match '^[^#!]+!(\w+)$' -and -not $declared.ContainsKey($Matches[1])) { throw "rdcupad.imports: $($Matches[1]) is in no Windows 98 DDK import library" }
    }
    if ($Tools) {
        $dt = Start-Dir "tools"
        $env:INCLUDE = "$Msvc\VC98\Include"
        $env:LIB = "$Msvc\VC98\Lib"
        foreach ($t in @(@{ N = "JOYTEST"; S = "joytest.c"; L = "winmm.lib" }, @{ N = "HIDTEST"; S = "hidtest.c"; L = "setupapi.lib" })) {
            [void](Run "$vc\CL.EXE" @("/nologo", "/W3", "/WX", "/O1", "/MD", "/Fe$dt\$($t.N).EXE", "/Fo$dt\", "$Root\tests\pads\$($t.S)",
                $t.L, "user32.lib", "/link", "/SUBSYSTEM:WINDOWS,4.0"))
        }
        $env:INCLUDE = $null
        $env:LIB = $null
    }
    if (-not $Trace) {
        $Dir64 = Start-Dir "amd64"
        $wb = "$Wdk\bin\x86\amd64"
        $env:PATH = "$wb;$Wdk\bin\x86;$($old['PATH'])"
        $cf = @("/nologo", "/c", "/W3", "/WX", "/GS-", "/Gy", "/GF", "/Zl", "/D_AMD64_=1", "/DAMD64=1", "/D_WIN64=1",
                "/DNTDDI_VERSION=0x05020000", "/D_WIN32_WINNT=0x0502", "/DWINVER=0x0502", "/DWIN32_LEAN_AND_MEAN=1", "/Oxs", "/DDBG=0",
                "/I$Wdk\inc\ddk", "/I$Wdk\inc\api", "/I$Wdk\inc\crt", "/I$Pad", "/I$Common")
        $objs = @()
        foreach ($s in $Sources) {
            [void](Run "$wb\cl.exe" ($cf + @("/Fo$Dir64\$s.obj", "$Pad\$s.c")))
            $objs += "$Dir64\$s.obj"
        }
        [void](Run "$wb\cl.exe" ($cf + @("/Fo$Dir64\rdcuplat.obj", "$Common\rdcuplat.c")))
        $objs += "$Dir64\rdcuplat.obj"
        [void](Run "$Wdk\bin\x86\rc.exe" @("/l", "0x409", "/i$Wdk\inc\api", "/fo$Dir64\rdcupad.res", "$Pad\rdcupad.rc"))
        [void](Run "$wb\link.exe" (@("/nologo", "/DRIVER", "/SUBSYSTEM:NATIVE,5.02", "/ENTRY:DriverEntry", "/BASE:0x10000",
            "/NODEFAULTLIB", "/INCREMENTAL:NO", "/OPT:REF", "/OPT:ICF", "/MERGE:_PAGE=PAGE", "/MERGE:_TEXT=.text",
            "/MACHINE:AMD64", "/RELEASE", "/MAP:$Dir64\rdcupad.map", "/OUT:$Dir64\rdcupad.sys") + $objs +
            @("$Dir64\rdcupad.res", "$Wdk\lib\wnet\amd64\ntoskrnl.lib", "$Wdk\lib\wnet\amd64\hal.lib", "$Wdk\lib\wnet\amd64\hidclass.lib")))
        Check-Headers "$wb\link.exe" @("/dump") "$Dir64\rdcupad.sys" @("(?m)^\s*8664 machine", "(?m)^\s*5\.02 subsystem version", "(?m)^\s*1 subsystem \(Native\)")
    }
} catch {
    Write-Host "build-pads.ps1: $($_.Exception.Message)"
    exit 1
} finally {
    foreach ($k in $old.Keys) { [Environment]::SetEnvironmentVariable($k, $old[$k]) }
}
$made = @("$DirX86\rdcupad.sys")
if (-not $Trace) {
    foreach ($i in @("rdcupad9.inf", "rdcupad2.inf", "rdcupadx.inf")) {
        Copy-InfStamped "$Pad\$i" "$DirX86\$i"
        $made += "$DirX86\$i"
    }
    Copy-InfStamped "$Pad\rdcupadx.inf" "$Dir64\rdcupadx.inf"
    $made += @("$Dir64\rdcupad.sys")
}
if ($Tools) { $made += @("$dt\JOYTEST.EXE", "$dt\HIDTEST.EXE") }
$ps = (Get-Process -Id $PID).Path
& $ps -NoProfile -ExecutionPolicy Bypass -File (Join-Path $PSScriptRoot "check-imports.ps1") -BinDir $DirX86
if ($LASTEXITCODE -ne 0) { Fail "the import check failed" }
if (-not $Trace) {
    & $ps -NoProfile -ExecutionPolicy Bypass -File (Join-Path $PSScriptRoot "check-imports.ps1") -BinDir $Dir64 -Amd64
    if ($LASTEXITCODE -ne 0) { Fail "the amd64 import check failed" }
}
foreach ($p in $made) {
    Write-Host ("  {0} {1} bytes, SHA-256 {2}" -f $p.Substring($Out.Length + 1), (Get-Item -LiteralPath $p).Length, (Get-FileHash -Algorithm SHA256 -LiteralPath $p).Hash.ToLowerInvariant())
}
exit 0
