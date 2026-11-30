# Run rdcucam.exe's JPEG marker, render and snapshot tests and catch disabled insertion (record 0075).
# -Out defaults to out\viewer-test.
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

if (-not $Out) { $Out = Join-Path $Root "out\viewer-test" }
$Dir = (New-Item -ItemType Directory -Force -Path $Out).FullName
$Video = Join-Path $Root "src\class\video"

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
        & "$vc\Bin\CL.EXE" /nologo /W3 /WX /O1 /MT "/I$Video" /Ferdcuvwjt.exe "$Root\tests\host\rdcuvwjt.c" "$Video\rdcuvwjp.c"
        if ($LASTEXITCODE -ne 0) { throw "Viewer host test failed to build" }
        & ".\rdcuvwjt.exe"
        if ($LASTEXITCODE -ne 0) { throw "Viewer host test failed" }

        & "$vc\Bin\CL.EXE" /nologo /W3 /WX /O1 /MT /Ferdcuvwrt.exe "$Root\tests\host\rdcuvwrt.c" "$Video\rdcuvwjp.c" kernel32.lib user32.lib gdi32.lib vfw32.lib comdlg32.lib /link /subsystem:console /ignore:4089
        if ($LASTEXITCODE -ne 0) { throw "Viewer render test failed to build" }
        & ".\rdcuvwrt.exe"
        if ($LASTEXITCODE -ne 0) { throw "Viewer render test failed" }

        $source = [IO.File]::ReadAllText((Join-Path $Video "rdcuvwjp.c"))
        $insertion = "extra = hasDht ? 0 : sizeof(AnnexKDht);"
        if (-not $source.Contains($insertion)) { throw "JPEG insertion mutation no longer matches" }
        $altered = Join-Path $Dir "rdcuvwjp-no-insert.c"
        # A volatile read keeps the condition and table referenced in the altered build.
        [IO.File]::WriteAllText($altered, $source.Replace($insertion,
            "extra = *(volatile int *)&hasDht ? 0 : sizeof(AnnexKDht); extra = 0;"), [Text.Encoding]::ASCII)
        & "$vc\Bin\CL.EXE" /nologo /W3 /WX /O1 /MT "/I$Video" /Ferdcuvwjt-no-insert.exe "$Root\tests\host\rdcuvwjt.c" $altered
        if ($LASTEXITCODE -ne 0) { throw "Altered viewer JPEG test failed to build" }
        & ".\rdcuvwjt-no-insert.exe"
        if ($LASTEXITCODE -ne 1) { throw "Viewer JPEG test did not reject disabled insertion" }
        Write-Host "OK: viewer JPEG test rejected disabled insertion"
        $global:LASTEXITCODE = 0
    } finally {
        Pop-Location
    }
} finally {
    foreach ($key in $old.Keys) { [Environment]::SetEnvironmentVariable($key, $old[$key]) }
}
