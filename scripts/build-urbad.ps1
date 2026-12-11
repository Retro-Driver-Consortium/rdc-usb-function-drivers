# build-urbad.ps1 - the WDM build of the URB adapter's kernel part and the
# WDM host (design record 0031, section 12; roadmap task 1.4; question 617):
# src\adapt\rdcuclaw.c, rdcuclwh.c and rdcuclau.c (with rdcuclwm.c, which
# rdcuclwh.c calls; record 0029, section 9.1) compiled with the
# repository's WDM toolchains and linked, with tests\wdm\rdcuclwk.c, into a
# check image, rdcuclwk.sys, that is never packaged; its imports held to the
# Windows 98 first edition and Second Edition lists.
#
#   powershell -NoProfile -ExecutionPolicy Bypass -File scripts\build-urbad.ps1
#       [-Msvc <MSVC 6.0 folder>] [-Ddk <Windows 2000 DDK>] [-Ddk98 <98 DDK>]
#       [-Wdk <WDK 7.1>] [-Out <dir>]
#
# -Msvc defaults to RDCU_MSVC6; -Ddk to RDCU_W2KDDK, else tools\ntddk; -Ddk98
# to RDCU_DDK98, else tools\win98ddk-extracted; -Wdk to RDCU_WDK71, else
# tools\WinDDK71.
#
# The flags of scripts\build-pads.ps1: x86 with MSVC 6.0 and the Windows
# 2000 DDK's headers, wdm.lib and, for the contiguous memory calls that
# its wdm.lib lacks, ntoskrnl.lib (/W3 /WX), amd64 with WDK 7.1's compiler,
# headers and Windows Server 2003 libraries (/W3 /WX).
#
# Checks: each number of rdcuclau.h against the kit's own name, in the
# compile (rdcuclaw.c); the PE headers (x86, subsystem 4.00; amd64, 5.02;
# both native); the x86 imports against scripts\imports\rdcuclwk.imports and
# the Windows 98 first edition and Second Edition lists, and against the
# Windows 98 DDK's own import libraries; the amd64 imports against
# scripts\imports\rdcuclwk.amd64.imports. Then altered copies, each of which
# must fail its compile at a number check (a negative subscript): numbers of
# rdcuclau.h changed on x86 and on amd64, and the bus interface's layout
# changed on amd64.
#
# What it makes, in -Out (default out\adapt-wdm): x86\rdcuclwk.sys and
# amd64\rdcuclwk.sys with their maps and build logs. Exit 0 when all is
# built, every check passed and every altered copy failed; 1 otherwise.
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
if ($Out -eq "") { $Out = Join-Path $Root "out\adapt-wdm" }
$Adapt = Join-Path $Root "src\adapt"
$Inc = Join-Path $Root "src\include"
$Stub = Join-Path $Root "tests\wdm\rdcuclwk.c"
$Sources = @("$Root\src\common\rdcuplat.c", "$Adapt\rdcuclaw.c", "$Adapt\rdcuclwh.c", "$Adapt\rdcuclau.c", "$Adapt\rdcuclwm.c", $Stub)

function Fail([string]$m) { Write-Host "build-urbad.ps1: $m"; exit 1 }

if (-not $Msvc) { Fail "no MSVC 6.0: -Msvc or RDCU_MSVC6" }
$W98Lib = "$Ddk98\all\LIBS_DDK"
$need = @("$Msvc\VC98\BIN\CL.EXE", "$Msvc\VC98\BIN\LINK.EXE", "$Msvc\Common\MSDev98\Bin\MSPDB60.DLL",
          "$Ddk\inc\wdm.h", "$Ddk\inc\usbdi.h", "$Ddk\libfre\i386\wdm.lib", "$Ddk\libfre\i386\ntoskrnl.lib",
          "$W98Lib\LIB_I386_FREE_WDM.LIB", "$W98Lib\LIB_I386_FREE_HAL.LIB", "$W98Lib\LIB_I386_FREE_NTOSKRNL.LIB",
          "$Wdk\bin\x86\amd64\cl.exe", "$Wdk\inc\ddk\wdm.h", "$Wdk\inc\ddk\usbbusif.h", "$Wdk\inc\api\usbdi.h",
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

function Run([string]$Exe, [string[]]$Arguments, [switch]$MayFail) {
    [System.IO.File]::AppendAllText($script:log, "$Exe " + ($Arguments -join " ") + "`r`n")
    $e = $ErrorActionPreference
    $ErrorActionPreference = "Continue"
    $text = @(& $Exe @Arguments 2>&1 | ForEach-Object { "$_" })
    $code = $LASTEXITCODE
    $ErrorActionPreference = $e
    [System.IO.File]::AppendAllText($script:log, ($text -join "`r`n") + "`r`n")
    if ($MayFail) { return @{ Code = $code; Text = ($text -join "`n") } }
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

# An altered copy: one fragment of a file replaced, the copy put first on the
# include path (or compiled in place of the file); its compile must fail at
# a number check, MSVC's and WDK 7.1's C2118, a negative subscript.
function Altered([string]$Dir, [string]$Name, [string]$Exe, [string[]]$Flags, [string]$File, [string]$OldText, [string]$NewText) {
    $d = Join-Path $Dir "altered\$Name"
    New-Item -ItemType Directory -Force -Path $d | Out-Null
    $src = [System.IO.File]::ReadAllText($File)
    $i = $src.IndexOf($OldText)
    if ($i -lt 0 -or $src.IndexOf($OldText, $i + 1) -ge 0) { throw "altered copy ${Name}: the fragment is not found once in $File" }
    $leaf = Split-Path -Leaf $File
    # the unit compiled from beside the copy, since a quoted include is
    # looked for in the including file's own folder first
    if ($leaf -ne "rdcuclaw.c") { Copy-Item -LiteralPath "$Adapt\rdcuclaw.c" -Destination (Join-Path $d "rdcuclaw.c") -Force }
    [System.IO.File]::WriteAllText((Join-Path $d $leaf), $src.Replace($OldText, $NewText))
    $r = Run $Exe (@("/I$d") + $Flags + @("/Fo$d\rdcuclaw.obj", (Join-Path $d "rdcuclaw.c"))) -MayFail
    if ($r.Code -eq 0) { throw "altered copy ${Name}: it compiled" }
    if ($r.Text -notmatch "C2118") { throw "altered copy ${Name}: it failed, but not at a number check (see $script:log)" }
    Write-Host "  altered copy $Name failed at a number check, as it must"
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
        if ($l -match '^[^#!]+!(\w+)$' -and -not $declared.ContainsKey($Matches[1])) { throw "rdcuclwk.imports: $($Matches[1]) is in no Windows 98 DDK import library" }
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
              "/I$Ddk\inc\ddk\wdm", "/I$Ddk\inc\ddk", "/I$Ddk\inc", "/I$Msvc\VC98\Include", "/I$Adapt", "/I$Inc", "/I$Root\src\common")
    $objs = @()
    foreach ($s in $Sources) {
        $o = "$Dir86\" + [System.IO.Path]::GetFileNameWithoutExtension($s) + ".obj"
        [void](Run "$vc\CL.EXE" ($cf86 + @("/Fo$o", $s)))
        $objs += $o
    }
    [void](Run "$vc\LINK.EXE" (@("/nologo", "/DRIVER", "/SUBSYSTEM:NATIVE,4.00", "/ENTRY:DriverEntry@8", "/BASE:0x10000",
        "/ALIGN:0x20", "/NODEFAULTLIB", "/INCREMENTAL:NO", "/OPT:REF", "/OPT:ICF", "/MERGE:_PAGE=PAGE", "/MERGE:_TEXT=.text",
        "/MACHINE:IX86", "/RELEASE", "/MAP:$Dir86\rdcuclwk.map", "/OUT:$Dir86\rdcuclwk.sys") + $objs + @("$Ddk\libfre\i386\wdm.lib", "$Ddk\libfre\i386\ntoskrnl.lib")))
    Check-Headers "$vc\DUMPBIN.EXE" @() "$Dir86\rdcuclwk.sys" @("(?m)^\s*14C machine", "(?m)^\s*4\.00 subsystem version", "(?m)^\s*1 subsystem \(Native\)")
    Declared-98 $vc "$Root\scripts\imports\rdcuclwk.imports"
    Altered $Dir86 "fn-reset-pipe" "$vc\CL.EXE" $cf86 "$Adapt\rdcuclau.h" "RDCUCL_AU_FN_RESET_PIPE                 0x001EUL" "RDCUCL_AU_FN_RESET_PIPE                 0x001FUL"
    Altered $Dir86 "canceled-98" "$vc\CL.EXE" $cf86 "$Adapt\rdcuclau.h" "RDCUCL_AU_US_CANCELED_98        0x00010000UL" "RDCUCL_AU_US_CANCELED_98        0x00030000UL"
    Altered $Dir86 "nt-cancelled" "$vc\CL.EXE" $cf86 "$Adapt\rdcuclau.h" "RDCUCL_AU_NT_CANCELLED          0xC0000120UL" "RDCUCL_AU_NT_CANCELLED          0xC0000121UL"
    Altered $Dir86 "tf-short" "$vc\CL.EXE" $cf86 "$Adapt\rdcuclau.h" "RDCUCL_AU_TF_SHORT_OK                   0x00000002UL" "RDCUCL_AU_TF_SHORT_OK                   0x00000004UL"

    $Dir64 = Start-Dir "amd64"
    $wb = "$Wdk\bin\x86\amd64"
    $env:PATH = "$wb;$Wdk\bin\x86;$($old['PATH'])"
    $cf64 = @("/nologo", "/c", "/W3", "/WX", "/GS-", "/Gy", "/GF", "/Zl", "/D_AMD64_=1", "/DAMD64=1", "/D_WIN64=1",
              "/DNTDDI_VERSION=0x05020000", "/D_WIN32_WINNT=0x0502", "/DWINVER=0x0502", "/DWIN32_LEAN_AND_MEAN=1", "/Oxs", "/DDBG=0",
              "/I$Wdk\inc\ddk", "/I$Wdk\inc\api", "/I$Wdk\inc\crt", "/I$Adapt", "/I$Inc", "/I$Root\src\common")
    $objs = @()
    foreach ($s in $Sources) {
        $o = "$Dir64\" + [System.IO.Path]::GetFileNameWithoutExtension($s) + ".obj"
        [void](Run "$wb\cl.exe" ($cf64 + @("/Fo$o", $s)))
        $objs += $o
    }
    [void](Run "$wb\link.exe" (@("/nologo", "/DRIVER", "/SUBSYSTEM:NATIVE,5.02", "/ENTRY:DriverEntry", "/BASE:0x10000",
        "/NODEFAULTLIB", "/INCREMENTAL:NO", "/OPT:REF", "/OPT:ICF", "/MERGE:_PAGE=PAGE", "/MERGE:_TEXT=.text",
        "/MACHINE:AMD64", "/RELEASE", "/MAP:$Dir64\rdcuclwk.map", "/OUT:$Dir64\rdcuclwk.sys") + $objs +
        @("$Wdk\lib\wnet\amd64\ntoskrnl.lib", "$Wdk\lib\wnet\amd64\hal.lib")))
    Check-Headers "$wb\link.exe" @("/dump") "$Dir64\rdcuclwk.sys" @("(?m)^\s*8664 machine", "(?m)^\s*5\.02 subsystem version", "(?m)^\s*1 subsystem \(Native\)")
    Altered $Dir64 "device-gone" "$wb\cl.exe" $cf64 "$Adapt\rdcuclau.h" "RDCUCL_AU_US_DEVICE_GONE        0xC0007000UL" "RDCUCL_AU_US_DEVICE_GONE        0xC0008000UL"
    Altered $Dir64 "canceled-71" "$wb\cl.exe" $cf64 "$Adapt\rdcuclau.h" "RDCUCL_AU_US_CANCELED           0xC0010000UL" "RDCUCL_AU_US_CANCELED           0x00010000UL"
    Altered $Dir64 "usbdi-layout" "$wb\cl.exe" $cf64 "$Adapt\rdcuclaw.c" "    PVOID                   SubmitIsoOutUrb;`r`n" ""
    Altered $Dir64 "fn-bulk" "$wb\cl.exe" $cf64 "$Adapt\rdcuclau.h" "RDCUCL_AU_FN_BULK_OR_INTERRUPT          0x0009UL" "RDCUCL_AU_FN_BULK_OR_INTERRUPT          0x000AUL"
} catch {
    Write-Host "build-urbad.ps1: $($_.Exception.Message)"
    exit 1
} finally {
    foreach ($k in $old.Keys) { [Environment]::SetEnvironmentVariable($k, $old[$k]) }
}
$ps = (Get-Process -Id $PID).Path
& $ps -NoProfile -ExecutionPolicy Bypass -File (Join-Path $PSScriptRoot "check-imports.ps1") -BinDir $Dir86
if ($LASTEXITCODE -ne 0) { Fail "the import check failed" }
& $ps -NoProfile -ExecutionPolicy Bypass -File (Join-Path $PSScriptRoot "check-imports.ps1") -BinDir $Dir64 -Amd64
if ($LASTEXITCODE -ne 0) { Fail "the amd64 import check failed" }
foreach ($p in @("$Dir86\rdcuclwk.sys", "$Dir64\rdcuclwk.sys")) {
    Write-Host ("  {0} {1} bytes, SHA-256 {2}" -f $p.Substring($Out.Length + 1), (Get-Item -LiteralPath $p).Length, (Get-FileHash -Algorithm SHA256 -LiteralPath $p).Hash.ToLowerInvariant())
}
exit 0
