# test-msnl.ps1 - the host test of the native NT DOS link export resolver,
# src\basic\storage\rdcumsnl.c (design record 0029, section 11.3), compiled
# over synthetic mapped PE32 images by tests\host\rdcumslt.c with MSVC 6.0,
# with the altered copies of the resolver it must catch. scripts\test-msnt.ps1
# runs it after its own legs.
#
#   powershell -NoProfile -ExecutionPolicy Bypass -File scripts\test-msnl.ps1
#       [-NoMutants] [-Out <dir>]
#
# Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.

[CmdletBinding()]
param(
    [switch]$NoMutants, [string]$Out = "",
    [ValidateRange(1, 2000000)][int]$TimeoutSec = 300,
    [ValidateRange(0, 2000000)][int]$MutantTimeoutSec = 0
)

$ErrorActionPreference = "Stop"
$Root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot "..")).Path
. (Join-Path $PSScriptRoot "host-test-manifest.ps1")
. (Join-Path $PSScriptRoot "altpar.ps1")
$HostSuiteTimes = @{}
$HostSuiteCopy = $null
if (-not $Out) { $Out = Join-Path $Root "out\msnl-test" }
$Out = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Out)
# Kits: RDCU_MSVC6 wins when set; else tools\MSVC600 or tools\msvc6.
if (-not $env:RDCU_MSVC6) { foreach ($kitName in @("MSVC600", "msvc6")) { $kitDir = Join-Path $Root "tools\$kitName"; if (Test-Path -LiteralPath (Join-Path $kitDir "VC98\BIN\CL.EXE")) { $env:RDCU_MSVC6 = $kitDir; break } } }
$Msvc = $env:RDCU_MSVC6
if (-not $Msvc -or -not (Test-Path -LiteralPath "$Msvc\VC98\BIN\CL.EXE")) {
    throw "test-msnl.ps1: set RDCU_MSVC6 to the compiler kit"
}

$Source = Join-Path $Root "src\basic\storage"
$Fake = Join-Path $Root "tests\host\msntk"
$Test = Join-Path $Root "tests\host\rdcumslt.c"
$Altered = @(
    @{ Name = "wrong-coff-offset"; Old = "coff + COFF_OPTIONAL_SIZE"; New = "coff + 12" },
    @{ Name = "optional-size-ignored"; Old = "*(USHORT *)(coff + COFF_OPTIONAL_SIZE) < PE_EXPORT_RVA + 8"; New = "*(USHORT *)(coff + COFF_OPTIONAL_SIZE) < PE_EXPORT_RVA" },
    @{ Name = "directory-span-ignored"; Old = "bytes > size - rva"; New = "bytes < PE_EXPORT_MIN" },
    @{ Name = "ordinal-unchecked"; Old = "if (ordinal >= funcs)"; New = "if (ordinal >= funcs + 1)" },
    @{ Name = "forwarder-accepted"; Old = "entry - Rva < Bytes"; New = "entry - Rva == Bytes" },
    @{ Name = "wrong-anchor-accepted"; Old = 'NtExport(Base, size, rva, bytes, AnchorName) != Anchor'; New = 'NtExport(Base, size, rva, bytes, AnchorName) == NULL' },
    @{ Name = "anchor-name-ignored"; Old = 'NtExport(Base, size, rva, bytes, AnchorName)'; New = '((void)AnchorName, NtExport(Base, size, rva, bytes, "ZwLoadDriver"))' },
    @{ Name = "load-driver-anchor"; Old = '(PUCHAR)ZwCreateFile, "ZwCreateFile"'; New = '(PUCHAR)ZwLoadDriver, "ZwLoadDriver"' },
    @{ Name = "load-driver-address-only"; Old = '(PUCHAR)ZwCreateFile, "ZwCreateFile"'; New = '(PUCHAR)ZwLoadDriver, "ZwCreateFile"' },
    @{ Name = "other-anchor-name"; Old = '(PUCHAR)ZwCreateFile, "ZwCreateFile"'; New = '(PUCHAR)ZwCreateFile, "ZwClose"' },
    @{ Name = "anchor-below-floor"; Old = "if (page < Floor)"; New = "if ((ULONG_PTR)Anchor < Floor)" },
    @{ Name = "floor-ignored"; Old = "if (page - Floor < PAGE_SIZE)"; New = "if (page - Floor > PAGE_SIZE)" },
    @{ Name = "floor-off-by-one"; Old = "if (page - Floor < PAGE_SIZE)"; New = "if (page - Floor <= PAGE_SIZE)" },
    @{ Name = "walk-too-short"; Old = "i < 256"; New = "i < 255" },
    @{ Name = "walk-too-far"; Old = "i < 256"; New = "i < 257" }
)

function Run([string]$Name, [string]$From, [int]$Expected) {
    $dir = Join-Path $Out $Name
    $null = New-Item -ItemType Directory -Force -Path $dir
    Push-Location -LiteralPath $dir
    try {
        $exe = Join-Path $dir "rdcumslt.exe"
        $log = Join-Path $dir "build.log"
        if (Test-Path -LiteralPath $exe) { Remove-Item -LiteralPath $exe }
        $compilerArgs = @("/nologo", "/W4", "/WX", "/MD", "/Od", "/I$Fake",
            "/I$From", "/I$Source", "/I$Msvc\VC98\INCLUDE", "/Fe$exe",
            $Test, "/link", "/LARGEADDRESSAWARE", "/LIBPATH:$Msvc\VC98\LIB", "kernel32.lib")
        $ErrorActionPreference = "Continue"
        try {
            Invoke-HostTestCl $exe @compilerArgs *> $log
            if ($LASTEXITCODE -ne 0 -and
                !(Select-String -LiteralPath $log -Pattern 'warning|Warning!' -Quiet) -and
                (Test-CompilerFault $log)) {
                Write-Host ("{0}: compiler fault ({1}), built once more" -f $log, (Get-CompilerFault $log))
                Invoke-HostTestCl $exe @compilerArgs *> $log
            }
        } finally {
            $ErrorActionPreference = "Stop"
        }
        if ($LASTEXITCODE -ne 0 -or !(Test-Path -LiteralPath $exe -PathType Leaf) -or
            (Select-String -LiteralPath $log -Pattern 'warning|Warning!' -Quiet)) {
            Get-Content -LiteralPath $log | Write-Host
            throw "$Name did not compile"
        }
        Invoke-SuiteTestImage $exe -RdcuBuildLog $log
        if ($LASTEXITCODE -ne $Expected) { throw "$Name exited $LASTEXITCODE, expected $Expected" }
    } finally {
        Pop-Location
    }
}

$oldPath = $env:PATH
try {
    $env:PATH = "$Msvc\VC98\BIN;$Msvc\Common\MSDev98\Bin;$oldPath"
    Run "baseline" $Source 0
    $original = [System.IO.File]::ReadAllText((Join-Path $Source "rdcumsnl.c"))
    if ($NoMutants) { $Altered = @() }
    foreach ($copy in $Altered) {
        $HostSuiteCopy = $copy
        if (-not $original.Contains($copy.Old)) { throw "No match for $($copy.Name)" }
        $dir = Join-Path $Out $copy.Name
        $null = New-Item -ItemType Directory -Force -Path $dir
        [System.IO.File]::WriteAllText((Join-Path $dir "rdcumsnl.c"), $original.Replace($copy.Old, $copy.New))
        Run $copy.Name $dir 1
        Write-Host "Caught $($copy.Name)"
    }
    $HostSuiteCopy = $null
    Write-Host "Altered copies: $($Altered.Count) of $($Altered.Count) caught"
} finally {
    $env:PATH = $oldPath
}
