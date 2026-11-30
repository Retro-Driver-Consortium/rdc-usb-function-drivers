# Build the ANSI x86 camera viewer with MSVC 6.0 (record 0075).
# -Out defaults to out\video-viewer. The x86 folder holds rdcucam.exe,
# rdcucam.map and build.log, or viewer-build.log beside the video driver.
#
# Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.

[CmdletBinding()]
param([string]$Msvc = "", [string]$Out = "")

$ErrorActionPreference = "Stop"
Set-StrictMode -Version 2.0
$Root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot "..")).Path
if (-not $env:RDCU_MSVC6) { foreach ($kitName in @("MSVC600", "msvc6")) { $kitDir = Join-Path $Root "tools\$kitName"; if (Test-Path -LiteralPath (Join-Path $kitDir "VC98\BIN\CL.EXE")) { $env:RDCU_MSVC6 = $kitDir; break } } }
if (-not $Msvc) { $Msvc = $env:RDCU_MSVC6 }
if (-not $Msvc) { throw "No MSVC 6.0: use -Msvc or RDCU_MSVC6" }
$Msvc = (Resolve-Path -LiteralPath $Msvc).Path
$Rc = Join-Path $Msvc "Common\MSDev98\Bin\RC.EXE"
if (-not (Test-Path -LiteralPath $Rc)) { throw "missing $Rc" }

if (-not $Out) { $Out = Join-Path $Root "out\video-viewer" }
$Dir = (New-Item -ItemType Directory -Force -Path (Join-Path $Out "x86")).FullName
$Video = Join-Path $Root "src\class\video"
$LogName = if (Test-Path -LiteralPath (Join-Path $Dir "rdcuvdu.sys")) { "viewer-build.log" } else { "build.log" }
$log = Join-Path $Dir $LogName
[System.IO.File]::WriteAllText($log, "")

function Run([string]$Command, [string[]]$Arguments) {
    $savedPreference = $ErrorActionPreference
    $ErrorActionPreference = "Continue"
    try {
        $output = @(& $Command @Arguments 2>&1 | ForEach-Object { "$_" })
        $code = $LASTEXITCODE
    } finally {
        $ErrorActionPreference = $savedPreference
    }
    [System.IO.File]::AppendAllLines($log, [string[]](@("$Command $($Arguments -join ' ')") + $output))
    if ($code -ne 0) {
        $output | ForEach-Object { Write-Host $_ }
        throw "$Command exited $code (see $log)"
    }
    return $output
}

$old = @{}
foreach ($key in @("PATH", "INCLUDE", "LIB", "LIBPATH", "CL", "_CL_", "LINK", "_LINK_")) {
    $old[$key] = [Environment]::GetEnvironmentVariable($key)
}
$vc = Join-Path $Msvc "VC98"
try {
    foreach ($key in $old.Keys) { [Environment]::SetEnvironmentVariable($key, $null) }
    $env:PATH = "$vc\Bin;$Msvc\Common\MSDev98\Bin;$env:SystemRoot\System32"
    $env:INCLUDE = "$vc\Include"
    $env:LIB = "$vc\Lib"
    Push-Location -LiteralPath $Dir
    try {
        [void](Run "$vc\Bin\CL.EXE" @("/nologo", "/W3", "/WX", "/O1", "/Oi", "/MT", "/Zl", "/c",
            "$Video\rdcucam.c", "$Video\rdcuvwjp.c"))
        [void](Run $Rc @("/fordcucam.res", "$Video\rdcucam.rc"))
        [void](Run "$vc\Bin\LINK.EXE" @("/nologo", "/NODEFAULTLIB", "/INCREMENTAL:NO", "/MACHINE:IX86",
            "/SUBSYSTEM:WINDOWS,4.00", "/ENTRY:ViewerEntry@0", "/MAP:rdcucam.map", "/OUT:rdcucam.exe",
            "rdcucam.obj", "rdcuvwjp.obj", "rdcucam.res", "kernel32.lib", "user32.lib", "gdi32.lib",
            "vfw32.lib", "comdlg32.lib"))
        $headers = (Run "$vc\Bin\DUMPBIN.EXE" @("/headers", "rdcucam.exe")) -join [Environment]::NewLine
        foreach ($pattern in @("(?m)^\s*14C machine", "(?m)^\s*10B magic", "(?m)^\s*4\.00 subsystem version",
                               "(?m)^\s*2 subsystem \(Windows GUI\)",
                               "(?m)^\s*0 \[\s*0\] RVA \[size\] of Delay Import Directory")) {
            if ($headers -notmatch $pattern) { throw "rdcucam.exe: missing PE header $pattern (see $log)" }
        }
        [void](Run "$vc\Bin\DUMPBIN.EXE" @("/imports", "rdcucam.exe"))
        $list = @(Get-Content -LiteralPath (Join-Path $PSScriptRoot "imports\rdcucam.imports"))
        if (!$list.Count -or ($list -notmatch '^(KERNEL32|USER32|GDI32|AVICAP32|COMDLG32)\.DLL![A-Za-z_]\w*$')) {
            throw "rdcucam.imports is empty or names a disallowed DLL or function"
        }
        $ps = (Get-Process -Id $PID).Path
        [void](Run $ps @("-NoProfile", "-ExecutionPolicy", "Bypass", "-File",
            (Join-Path $PSScriptRoot "check-imports.ps1"), "-ExactExe", (Join-Path $Dir "rdcucam.exe")))
        Write-Host "OK: rdcucam.exe, i386 GUI subsystem 4.00, $($list.Count) exact imports, no MSVCRT"
    } finally {
        Pop-Location
    }
} finally {
    foreach ($key in $old.Keys) { [Environment]::SetEnvironmentVariable($key, $old[$key]) }
}
