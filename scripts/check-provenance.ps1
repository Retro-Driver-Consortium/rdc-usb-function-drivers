# check-provenance.ps1 - the build-input pin rules and the retired MSI pin.
#
#   powershell -NoProfile -ExecutionPolicy Bypass -File scripts\check-provenance.ps1
#       [-Root <Git work tree>] [-SelfTest]
#
# The two rule statements stay as standalone sentences. Add details in
# a separate sentence. The pin scan reads working copies of tracked files.
#
# Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.

[CmdletBinding()]
param(
    [string]$Root = "",
    [switch]$SelfTest
)

$ErrorActionPreference = "Stop"
Set-StrictMode -Version 2.0

$Rules = [ordered]@{
    "AGENTS.md" = 'Keep all build-input pins.'
    "docs/legal-provenance.md" = 'Build inputs retain their pins.'
}
# Keep the search terms split so the scanner does not flag its own source.
$Repo = 'rdc-lib-' + 'msi4nt'
$OldPin = 'faf23e1b9ae95dfe4c72' + '139ca8d6f1e8d0daebc7'
$RepoName = '(?<![0-9a-z-])' + [regex]::Escape($Repo) + '(?![0-9a-z-])'
$Commit = '(?<![0-9a-z])[0-9a-f]{40}(?![0-9a-z])'
$NearbyPin = "(?s)(?:${RepoName}.{0,120}${Commit}|${Commit}.{0,120}${RepoName})"

function Get-RuleFaults {
    param([hashtable]$Docs)
    foreach ($rel in $Rules.Keys) {
        $sentence = [regex]::Escape($Rules[$rel]).Replace('\ ', '\s+')
        if ($Docs[$rel] -cnotmatch $sentence) {
            "${rel}: missing `"$($Rules[$rel])`""
        }
    }
}

function Test-MsiPin {
    param([string]$Text)
    if ($Text -match $OldPin) { return $true }
    # Also catch other full commit IDs close to the repository name, including
    # the earlier pin. A citation can wrap but stays in the same paragraph.
    foreach ($paragraph in ($Text -split '\r?\n[ \t]*\r?\n')) {
        if ($paragraph -match $NearbyPin) { return $true }
    }
    return $false
}

if ($SelfTest) {
    $count = 0
    $good = @{
        "AGENTS.md" = 'Keep all build-input pins. Add new pin details here.'
        "docs/legal-provenance.md" = "Build inputs retain their`r`npins."
    }
    if (@(Get-RuleFaults $good).Count -ne 0) { throw "Valid rules rejected" }
    $count++
    foreach ($rel in $Rules.Keys) {
        $missing = $good.Clone()
        $missing.Remove($rel)
        $faults = @(Get-RuleFaults $missing)
        if ($faults.Count -ne 1 -or -not $faults[0].StartsWith("${rel}:")) {
            throw "Missing rule fixture failed for $rel"
        }
        $count++
    }
    $commitId = '0123456789abcdef0123456789abcdef01234567'
    $sha256 = '0123456789abcdef' * 4
    $cases = @(
        @{ Text = "The published $Repo pin is`r`n$commitId."; Pin = $true },
        @{ Text = "https://example.org/$Repo/commit/$commitId"; Pin = $true },
        @{ Text = "commit = $commitId`r`nrepository = $Repo"; Pin = $true },
        @{ Text = "https://example.org/$Repo/commit/0123456"; Pin = $false },
        @{ Text = "$Repo file SHA-256 is $sha256"; Pin = $false },
        @{ Text = "$Repo$(' ' * 120)$commitId"; Pin = $true },
        @{ Text = "$Repo$(' ' * 121)$commitId"; Pin = $false },
        @{ Text = "$commitId$(' ' * 120)$Repo"; Pin = $true },
        @{ Text = "$commitId$(' ' * 121)$Repo"; Pin = $false },
        @{ Text = "$Repo is documented. $('Other information. ' * 7)Another commit is $commitId"; Pin = $false },
        @{ Text = "Commit $OldPin"; Pin = $true },
        @{ Text = "msi4nt stays 1.0.0"; Pin = $false },
        @{ Text = "$Repo version 1.0.0`r`n`r`nOther repo commit $commitId"; Pin = $false }
    )
    foreach ($case in $cases) {
        if ((Test-MsiPin $case.Text) -ne $case.Pin) { throw "Unexpected pin result: $($case.Text)" }
        $count++
    }
    Write-Host "OK: provenance check self-test: $count cases"
    exit 0
}

if ($Root -eq "") { $Root = Join-Path $PSScriptRoot ".." }
$Root = (Resolve-Path -LiteralPath $Root).Path

$docs = @{}
foreach ($rel in $Rules.Keys) {
    $path = Join-Path $Root $rel
    if (Test-Path -LiteralPath $path -PathType Leaf) {
        $docs[$rel] = [System.IO.File]::ReadAllText($path)
    }
}
$faults = @(Get-RuleFaults $docs)

# Git searches the working copies of tracked files. Exit 1 means no matches.
if (-not (Get-Command git -CommandType Application -ErrorAction SilentlyContinue)) {
    Write-Host "ERROR: provenance check: Git is required"
    exit 1
}
$paths = & git -C $Root grep -ailz -e $Repo -e $OldPin --
if ($LASTEXITCODE -gt 1) {
    Write-Host "ERROR: provenance check: git grep failed under $Root"
    exit 1
}
foreach ($rel in (([string]::Join("", @($paths))) -split "`0" | Where-Object { $_ -ne "" })) {
    if (Test-MsiPin ([System.IO.File]::ReadAllText((Join-Path $Root $rel)))) {
        $faults += "${rel}: $Repo commit pin"
    }
}

foreach ($fault in $faults) { Write-Host "ERROR: provenance check: $fault" }
if ($faults.Count -gt 0) { exit 1 }
Write-Host "OK: provenance check"
exit 0
