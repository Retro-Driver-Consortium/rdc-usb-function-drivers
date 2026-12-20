# Run rdcucam.exe's JPEG marker, render and snapshot tests and catch disabled insertion (record 0075).
# -Out defaults to out\viewer-test.
#
#   powershell -NoProfile -ExecutionPolicy Bypass -File scripts\test-viewer.ps1
#       [-Msvc <dir>] [-Rebuild] [-Out <dir>]
#
# Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.

[CmdletBinding()]
param(
    [string]$Msvc = "", [string]$Out = "", [switch]$Rebuild,
    [ValidateRange(1, 2000000)][int]$TimeoutSec = 300,
    [ValidateRange(0, 2000000)][int]$MutantTimeoutSec = 0
) # This suite always rebuilds.

$ErrorActionPreference = "Stop"
Set-StrictMode -Version 2.0
$Root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot "..")).Path
. (Join-Path $PSScriptRoot "host-test-manifest.ps1")
. (Join-Path $PSScriptRoot "altpar.ps1")
$HostSuiteTimes = @{}
$HostSuiteCopy = $null
if (-not $env:RDCU_MSVC6) { foreach ($kitName in @("MSVC600", "msvc6")) { $kitDir = Join-Path $Root "tools\$kitName"; if (Test-Path -LiteralPath (Join-Path $kitDir "VC98\BIN\CL.EXE")) { $env:RDCU_MSVC6 = $kitDir; break } } }
if (-not $Msvc) { $Msvc = $env:RDCU_MSVC6 }
if (-not $Msvc) { throw "No MSVC 6.0: use -Msvc or RDCU_MSVC6" }
$Msvc = (Resolve-Path -LiteralPath $Msvc).Path

if (-not $Out) { $Out = Join-Path $Root "out\viewer-test" }
$Dir = (New-Item -ItemType Directory -Force -Path $Out).FullName
$Video = Join-Path $Root "src\class\video"

$python = Get-Command python -CommandType Application -ErrorAction Stop | Select-Object -First 1
$pythonDir = Split-Path -Parent $python.Source
$old = @{}
foreach ($key in @("PATH", "INCLUDE", "LIB", "LIBPATH", "CL", "_CL_", "LINK", "_LINK_")) {
    $old[$key] = [Environment]::GetEnvironmentVariable($key)
}
$vc = Join-Path $Msvc "VC98"
function Build-ViewerTest([string]$Exe, [string]$Name, [string[]]$CompilerArgs) {
    $log = [IO.Path]::ChangeExtension($Exe, "build.log")
    if (Test-Path -LiteralPath $Exe) { Remove-Item -LiteralPath $Exe }
    # A failed launch can leave the previous native exit code in place.
    $global:LASTEXITCODE = -1
    $ErrorActionPreference = "Continue"
    try {
        Invoke-HostTestCl (Join-Path $Dir $Exe) /nologo /W3 /WX /O1 /MT "/Fe$Exe" @CompilerArgs *> $log
    } catch {
        Set-Content -LiteralPath $log -Value "$_" -ErrorAction Stop
        $global:LASTEXITCODE = -1
    } finally {
        $ErrorActionPreference = "Stop"
    }
    if ($LASTEXITCODE -ne 0 -or -not (Test-Path -LiteralPath $Exe -PathType Leaf) -or
        (Select-String -LiteralPath $log -Pattern "warning|Warning!" -Quiet)) {
        Get-Content -LiteralPath $log | ForEach-Object { Write-Host "   $_" }
        throw "$Name failed to build"
    }
}

try {
    foreach ($key in $old.Keys) { [Environment]::SetEnvironmentVariable($key, $null) }
    $env:PATH = "$vc\Bin;$Msvc\Common\MSDev98\Bin;$env:SystemRoot\System32;$pythonDir"
    $env:INCLUDE = "$vc\Include"
    $env:LIB = "$vc\Lib"
    Push-Location -LiteralPath $Dir
    try {
        Build-ViewerTest "rdcuvwjt.exe" "Viewer host test" @(
            "/I$Video", "$Root\tests\host\rdcuvwjt.c", "$Video\rdcuvwjp.c")
        Invoke-SuiteTestImage ".\rdcuvwjt.exe"
        if ($LASTEXITCODE -ne 0) { throw "Viewer host test failed" }

        Build-ViewerTest "rdcuvwrt.exe" "Viewer render test" @(
            "$Root\tests\host\rdcuvwrt.c", "$Video\rdcuvwjp.c",
            "kernel32.lib", "user32.lib", "gdi32.lib", "vfw32.lib", "comdlg32.lib",
            "/link", "/subsystem:console", "/opt:noref")
        Invoke-SuiteTestImage ".\rdcuvwrt.exe"
        if ($LASTEXITCODE -ne 0) { throw "Viewer render test failed" }

        $source = [IO.File]::ReadAllText((Join-Path $Video "rdcuvwjp.c"))
        $insertion = "extra = hasDht ? 0 : sizeof(AnnexKDht);"
        if (-not $source.Contains($insertion)) { throw "JPEG insertion mutation no longer matches" }
        $altered = Join-Path $Dir "rdcuvwjp-no-insert.c"
        # A volatile read keeps the condition and table referenced in the altered build.
        [IO.File]::WriteAllText($altered, $source.Replace($insertion,
            "extra = *(volatile int *)&hasDht ? 0 : sizeof(AnnexKDht); extra = 0;"), [Text.Encoding]::ASCII)
        Build-ViewerTest "rdcuvwjt-no-insert.exe" "Altered viewer JPEG test" @(
            "/I$Video", "$Root\tests\host\rdcuvwjt.c", $altered)
        $HostSuiteTimes["rdcuvwjt-no-insert.exe"] = $HostSuiteTimes["rdcuvwjt.exe"]
        $HostSuiteCopy = @{ Name = "no-insert" }
        Invoke-SuiteTestImage ".\rdcuvwjt-no-insert.exe"
        if ($LASTEXITCODE -ne 1) { throw "Viewer JPEG test did not reject disabled insertion" }
        Write-Host "OK: viewer JPEG test rejected disabled insertion"
        $global:LASTEXITCODE = 0
    } finally {
        Pop-Location
    }
} finally {
    foreach ($key in $old.Keys) { [Environment]::SetEnvironmentVariable($key, $old[$key]) }
}
