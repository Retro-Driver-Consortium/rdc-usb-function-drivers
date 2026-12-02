# build-test.ps1 - the drivers of the test set (src\test; design record 0015,
# section 5.5; roadmap question 234): today uac1, USB Audio Class 1.0 for
# Windows 98 Second Edition only, as rdcuuac1.sys.
#
#   powershell -NoProfile -ExecutionPolicy Bypass -File scripts\build-test.ps1
#       [-Msvc <MSVC 6.0 folder>] [-Ddk <Windows 2000 DDK>] [-Out <dir>]
#
# -Msvc defaults to RDCU_MSVC6; -Ddk to RDCU_W2KDDK, else tools\ntddk: the
# folder holding inc\portcls.h, libfre\i386\wdm.lib and bin\rc.exe
# (docs\build-and-test.md).
#
# x86 only, the free build of usb-wdm-free's src/audio/uac1/build.cmd (its
# wdmx86 profile) with its flags, UAC_V1 and the build stamp UAC1_BUILD 5
# among them, the same files in the same order, linked with the DDK's wdm.lib
# and portcls.lib. Nothing of the source's command lines is changed but the
# paths and the output's name, and the platform answer, src\common\rdcuplat.c
# (design record 0021), compiled and linked with them.
#
# Checks: each counted string of uacwdm.cpp ({ bytes, bytes, L"..." }) has
# its string's length; the PE header (x86, native, subsystem 4.00); the
# imports, by scripts\check-imports.ps1, against scripts\imports\
# rdcuuac1.imports and the Windows 98 first edition and Second Edition lists.
#
# What it makes, in -Out (default out\test\uac1): rdcuuac1.sys, its map, and
# rdcuuac1.inf, a copy of src\test\audio\uac1\uac1wdm.inf. Exit 0 when all
# is built and every check passed; 1 otherwise.
#
# Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.

[CmdletBinding()]
param(
    [string]$Msvc = "",
    [string]$Ddk = "",
    [string]$Out = ""
)

$ErrorActionPreference = "Stop"
Set-StrictMode -Version 2.0
. (Join-Path $PSScriptRoot "driverver.ps1")
$Root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot "..")).Path
# Kits: RDCU_MSVC6 and WATCOM win when set; else tools\MSVC600 or tools\msvc6, and tools\watcom.
if (-not $env:RDCU_MSVC6) { foreach ($kitName in @("MSVC600", "msvc6")) { $kitDir = Join-Path $Root "tools\$kitName"; if (Test-Path -LiteralPath (Join-Path $kitDir "VC98\BIN\CL.EXE")) { $env:RDCU_MSVC6 = $kitDir; break } } }
if (-not $env:WATCOM) { $kitDir = Join-Path $Root "tools\watcom"; if (Test-Path -LiteralPath $kitDir) { $env:WATCOM = $kitDir } }
if ($Msvc -eq "") { $Msvc = $env:RDCU_MSVC6 }
if ($Ddk -eq "") { $Ddk = $env:RDCU_W2KDDK }
if (-not $Ddk) { $Ddk = Join-Path $Root "tools\ntddk" }
if ($Out -eq "") { $Out = Join-Path $Root "out\test\uac1" }
$Uac1 = Join-Path $Root "src\test\audio\uac1"
$Common = Join-Path $Root "src\test\audio\common"
$Shared = Join-Path $Root "src\common"

function Fail([string]$m) { Write-Host "build-test.ps1: $m"; exit 1 }

if (-not $Msvc) { Fail "no MSVC 6.0: -Msvc or RDCU_MSVC6" }
foreach ($f in @("$Msvc\VC98\BIN\CL.EXE", "$Msvc\VC98\BIN\LINK.EXE", "$Msvc\Common\MSDev98\Bin\MSPDB60.DLL",
                 "$Ddk\inc\wdm.h", "$Ddk\inc\portcls.h", "$Ddk\libfre\i386\wdm.lib",
                 "$Ddk\libfre\i386\portcls.lib", "$Ddk\bin\rc.exe", "$Ddk\bin\rcdll.dll")) {
    if (-not (Test-Path -LiteralPath $f)) { Fail "missing $f" }
}
$Msvc = (Resolve-Path -LiteralPath $Msvc).Path
$Ddk = (Resolve-Path -LiteralPath $Ddk).Path

# The counted strings.
$counted = 0
foreach ($mt in [regex]::Matches([System.IO.File]::ReadAllText("$Common\uacwdm.cpp"), '\{ (\d+), (\d+), L"([^"]*)" \}')) {
    $n = 2 * $mt.Groups[3].Value.Length
    if ([int]$mt.Groups[1].Value -ne $n -or [int]$mt.Groups[2].Value -ne $n + 2) { Fail "uacwdm.cpp: the lengths of $($mt.Value) are not its string's" }
    $counted++
}
if ($counted -eq 0) { Fail "uacwdm.cpp: no counted string found" }

New-Item -ItemType Directory -Force -Path $Out | Out-Null
$Out = (Resolve-Path -LiteralPath $Out).Path
foreach ($f in @("rdcuuac1.sys", "rdcuuac1.inf", "rdcuuac1.res")) {
    if (Test-Path -LiteralPath (Join-Path $Out $f)) { Remove-Item -LiteralPath (Join-Path $Out $f) -Force }
}

$old = @{}
foreach ($k in @("PATH", "INCLUDE", "LIB", "LIBPATH", "CL", "_CL_", "LINK", "_LINK_")) { $old[$k] = [Environment]::GetEnvironmentVariable($k) }
$log = Join-Path $Out "build.log"
[System.IO.File]::WriteAllText($log, "")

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
        throw "$Exe exited $code (see build.log)"
    }
    return $text
}

function Build-UacWdm([string]$Obj, [string[]]$Flags) {
    # MSVC 6 emits the adjustor thunks in a different order with different
    # source and include paths. Give it the same path layout in every checkout.
    $work = Join-Path $Out ("uacwdm-" + [Guid]::NewGuid().ToString("N"))
    New-Item -ItemType Directory -Path $work | Out-Null
    $drive = $null
    $buildFailed = $false
    $links = @{ checkout = $Root; ddk = $Ddk; msvc = $Msvc }
    $subst = Join-Path ([Environment]::SystemDirectory) "subst.exe"
    try {
        foreach ($name in $links.Keys) {
            New-Item -ItemType Junction -Path (Join-Path $work $name) -Target $links[$name] | Out-Null
        }
        # A unique target per build lets parallel builds use different letters.
        foreach ($letter in "R", "S", "T", "U", "V", "W", "X", "Y", "Z") {
            $candidate = "${letter}:"
            $null = & $subst $candidate $work
            if ($LASTEXITCODE -eq 0) { $drive = $candidate; break }
        }
        if (-not $drive) { throw "uacwdm.cpp needs a free drive letter from R to Z" }
        $checkout = "$drive\checkout"
        $inc = @("/I$checkout\src\test\audio\uac1", "/I$checkout\src\test\audio\common", "/I$checkout\src\common",
                 "/I$drive\ddk\inc\ddk", "/I$drive\ddk\inc", "/I$drive\msvc\VC98\Include")
        Push-Location -LiteralPath $checkout
        try {
            [void](Run "$Msvc\VC98\BIN\CL.EXE" ($Flags + $inc + @("/Fo$drive\uacwdm.obj", "$checkout\src\test\audio\common\uacwdm.cpp")))
        } finally { Pop-Location }
        Move-Item -LiteralPath (Join-Path $work "uacwdm.obj") -Destination $Obj -Force
    } catch {
        $buildFailed = $true
        throw
    } finally {
        $cleanupErrors = @()
        if ($drive) {
            try {
                $null = & $subst $drive /d
                if ($LASTEXITCODE -ne 0) { throw "could not remove temporary drive $drive (exit $LASTEXITCODE)" }
            } catch { $cleanupErrors += $_.Exception.Message }
        }
        foreach ($name in $links.Keys) {
            $link = Join-Path $work $name
            try {
                if ([IO.Directory]::Exists($link)) { [IO.Directory]::Delete($link) }
            } catch { $cleanupErrors += $_.Exception.Message }
        }
        try { [IO.File]::Delete((Join-Path $work "uacwdm.obj")) }
        catch { $cleanupErrors += $_.Exception.Message }
        try { [IO.Directory]::Delete($work) }
        catch { $cleanupErrors += $_.Exception.Message }
        if ($cleanupErrors.Count -gt 0) {
            $message = $cleanupErrors -join ", "
            if (-not $buildFailed) { throw $message }
            Write-Warning $message -WarningAction Continue
        }
    }
}

try {
    foreach ($k in @("INCLUDE", "LIB", "LIBPATH", "CL", "_CL_", "LINK", "_LINK_")) { [Environment]::SetEnvironmentVariable($k, $null) }
    $env:PATH = "$Msvc\VC98\BIN;$Msvc\Common\MSDev98\Bin;$($old['PATH'])"
    $inc = @("/I$Uac1", "/I$Common", "/I$Shared", "/I$Ddk\inc\ddk", "/I$Ddk\inc", "/I$Msvc\VC98\Include")
    $flags = @("/nologo", "/c", "/DUAC_V1=1", "/DUAC1_BUILD=5", "/GR-", "/W3", "/WX", "/Gz", "/Gy", "/GF", "/Zp8", "/Zl",
               "/D_X86_=1", "/Di386=1", "/DSTD_CALL", "/DCONDITION_HANDLING=1", "/DNT_UP=1", "/DNT_INST=0", "/DWIN32=100",
               "/D_NT1X_=100", "/DWINNT=1", "/D_WIN32_WINNT=0x0500", "/DWIN32_LEAN_AND_MEAN=1", "/DDEVL=1", "/Oxs", "/DDBG=0")
    $srcs = @("$Common\uacwdm.cpp", "$Common\uacdesc.c", "$Common\uacrate.c", "$Common\uacusb.c", "$Common\uactopo.c",
              "$Common\uacplan.c", "$Common\uacvol.c", "$Common\uaclevel.c", "$Common\uacctl.c", "$Common\uaccap.c",
              "$Uac1\uac1desc.c", "$Uac1\uacfmt.c", "$Uac1\uac1model.c", "$Common\uacconv.c", "$Shared\rdcuplat.c")
    $objs = @()
    foreach ($s in $srcs) {
        $obj = Join-Path $Out ([System.IO.Path]::GetFileNameWithoutExtension($s) + ".obj")
        if ($s -eq "$Common\uacwdm.cpp") {
            Build-UacWdm $obj $flags
        } else {
            [void](Run "$Msvc\VC98\BIN\CL.EXE" ($flags + $inc + @("/Fo$obj", $s)))
        }
        $objs += $obj
    }
    [void](Run "$Ddk\bin\rc.exe" @("/fo$Out\rdcuuac1.res", "$Uac1\uac1wdm.rc"))
    [void](Run "$Msvc\VC98\BIN\LINK.EXE" (@("/nologo", "/DRIVER", "/SUBSYSTEM:NATIVE,4.00", "/ENTRY:DriverEntry@8",
        "/BASE:0x10000", "/ALIGN:0x20", "/NODEFAULTLIB", "/INCREMENTAL:NO", "/OPT:REF", "/OPT:ICF", "/MERGE:_PAGE=PAGE",
        "/MERGE:_TEXT=.text", "/MACHINE:IX86", "/RELEASE", "/MAP:$Out\rdcuuac1.map", "/OUT:$Out\rdcuuac1.sys") + $objs +
        @("$Out\rdcuuac1.res", "$Ddk\libfre\i386\wdm.lib", "$Ddk\libfre\i386\portcls.lib")))
    $headers = (Run "$Msvc\VC98\BIN\DUMPBIN.EXE" @("/headers", "$Out\rdcuuac1.sys")) -join "`n"
    foreach ($want in @("(?m)^\s*14C machine", "(?m)^\s*4\.00 subsystem version", "(?m)^\s*1 subsystem \(Native\)")) {
        if ($headers -notmatch $want) { throw "rdcuuac1.sys: its headers do not read $want" }
    }
} catch {
    Write-Host "build-test.ps1: $($_.Exception.Message)"
    exit 1
} finally {
    foreach ($k in $old.Keys) { [Environment]::SetEnvironmentVariable($k, $old[$k]) }
}
Copy-InfStamped "$Uac1\uac1wdm.inf" (Join-Path $Out "rdcuuac1.inf")
& (Get-Process -Id $PID).Path -NoProfile -ExecutionPolicy Bypass -File (Join-Path $PSScriptRoot "check-imports.ps1") -BinDir $Out
if ($LASTEXITCODE -ne 0) { Fail "the import check failed" }
Write-Host "build-test.ps1: $counted counted strings, each its string's length"
foreach ($f in @("rdcuuac1.sys", "rdcuuac1.inf")) {
    $p = Join-Path $Out $f
    Write-Host ("  {0} {1} bytes, SHA-256 {2}" -f $f, (Get-Item -LiteralPath $p).Length, (Get-FileHash -Algorithm SHA256 -LiteralPath $p).Hash.ToLowerInvariant())
}
exit 0
