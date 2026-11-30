# check-text.ps1 - the text check (roadmap task 0.4): every tracked file, and
# every file not yet added that .gitignore does not exclude, is ASCII with
# CRLF line endings, with no control byte other than TAB, CR and LF
# (AGENTS.md, "Commits and tracked text"). Documents, scripts and candidate
# files are held to the same rule; no kind of file is left out.
#
#   powershell -NoProfile -ExecutionPolicy Bypass -File scripts\check-text.ps1
#       [-Root <tree>] [-SelfTest]
#
# The bytes of the working tree are read, the bytes the compilers read. When
# -Root is not a git work tree every file under it is read. -SelfTest runs
# the scanner over cases held in memory and exits 0 when each is judged as
# expected.
#
# This file is written for this repository; it copies no other repository's
# script.
#
# Exit 0 when every file is clean; 1 otherwise.
#
# Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.

[CmdletBinding()]
param(
    [string]$Root = "",
    [switch]$SelfTest
)

$ErrorActionPreference = "Stop"
Set-StrictMode -Version 2.0

Add-Type -TypeDefinition @"
using System;
using System.Collections.Generic;
public static class RdcuTextScan {
    // The faults of one file's bytes, each as "what at offset N (line L, column C)".
    public static List<string> Faults(byte[] d, int limit) {
        List<string> found = new List<string>();
        int line = 1, lineStart = 0, n = d.Length;
        for (int i = 0; i < n; i++) {
            int b = d[i];
            string what = null;
            if (b >= 0x80) what = String.Format("byte 0x{0:X2}, not ASCII", b);
            else if (b == 0x0D) { if (i + 1 >= n || d[i + 1] != 0x0A) what = "CR not followed by LF"; }
            else if (b == 0x0A) { if (i == 0 || d[i - 1] != 0x0D) what = "LF not preceded by CR"; }
            else if (b < 0x20 && b != 0x09) what = String.Format("control byte 0x{0:X2}", b);
            else if (b == 0x7F) what = "control byte 0x7F";
            if (what != null && found.Count < limit)
                found.Add(String.Format("{0} at offset {1} (line {2}, column {3})", what, i, line, i - lineStart + 1));
            if (b == 0x0A) { line++; lineStart = i + 1; }
        }
        return found;
    }
}
"@

function Get-GitFileList {
    # The files git lists under Root (tracked, and untracked but not ignored),
    # or $null when git ls-files fails (a nonzero exit code, as with a corrupt
    # index): a failing list is never taken for an empty one.
    param([string]$Root)
    $saved = $ErrorActionPreference
    $ErrorActionPreference = "Continue"
    try {
        $list = & git -C $Root ls-files -z --cached --others --exclude-standard 2>$null
        $code = $LASTEXITCODE
    } finally {
        $ErrorActionPreference = $saved
    }
    if ($code -ne 0) { return $null }
    return ,@(([string]::Join("", @($list))) -split "`0" | Where-Object { $_ -ne "" } | Sort-Object -Unique)
}

function Find-ByteFaults {
    param([byte[]]$Data, [int]$Limit = 5)
    return @([RdcuTextScan]::Faults($Data, $Limit))
}

if ($SelfTest) {
    $A = [System.Text.Encoding]::ASCII
    $cases = @(
        @{ What = "clean CRLF text";           Bytes = $A.GetBytes("a`r`nb`tc`r`n"); Faults = 0 },
        @{ What = "empty file";                Bytes = [byte[]]@();                    Faults = 0 },
        @{ What = "no final newline";          Bytes = $A.GetBytes("abc");             Faults = 0 },
        @{ What = "LF alone";                  Bytes = $A.GetBytes("a`nb`r`n");        Faults = 1 },
        @{ What = "CR alone";                  Bytes = $A.GetBytes("a`rb`r`n");        Faults = 1 },
        @{ What = "a byte of 0x80 or above";   Bytes = [byte[]]@(0x61, 0xC3, 0xA9, 0x0D, 0x0A); Faults = 2 },
        @{ What = "a form feed";               Bytes = [byte[]]@(0x61, 0x0C, 0x0D, 0x0A); Faults = 1 },
        @{ What = "a NUL byte";                Bytes = [byte[]]@(0x00, 0x0D, 0x0A);    Faults = 1 },
        @{ What = "DEL";                       Bytes = [byte[]]@(0x7F, 0x0D, 0x0A);    Faults = 1 }
    )
    $failures = 0
    foreach ($c in $cases) {
        $got = @(Find-ByteFaults -Data $c.Bytes -Limit 100).Count
        if ($got -ne $c.Faults) {
            Write-Host ("self-test FAILED: {0}: {1} faults found, {2} expected" -f $c.What, $got, $c.Faults)
            $failures++
        }
    }
    # A failing git ls-files (a corrupt index) must give $null, not an empty list.
    $total = $cases.Count + 1
    $base = Join-Path ([System.IO.Path]::GetTempPath()) ("rdcu-txt-" + [guid]::NewGuid().ToString("N"))
    try {
        New-Item -ItemType Directory -Force -Path $base | Out-Null
        $sv = $ErrorActionPreference; $ErrorActionPreference = "Continue"
        & git -C $base init -q 2>$null | Out-Null
        $ErrorActionPreference = $sv
        [System.IO.File]::WriteAllBytes((Join-Path $base "a.txt"), $A.GetBytes("a`r`n"))
        $ok = @(Get-GitFileList $base)
        if ($ok.Count -ne 1 -or $ok[0] -ne "a.txt") { Write-Host "self-test FAILED: ls-files of a good scratch repo gave: $($ok -join ', ')"; $failures++ }
        [System.IO.File]::WriteAllBytes((Join-Path $base ".git\index"), [byte[]](1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16))
        if ($null -ne (Get-GitFileList $base)) { Write-Host "self-test FAILED: a failing git ls-files (corrupt index) was not reported"; $failures++ }
    } finally {
        Remove-Item -LiteralPath $base -Recurse -Force -ErrorAction SilentlyContinue
    }
    Write-Host "check-text self-test: $total cases, $failures failures"
    if ($failures -gt 0) { exit 1 }
    exit 0
}

if ($Root -eq "") { $Root = Join-Path $PSScriptRoot ".." }
$Root = (Resolve-Path -LiteralPath $Root).Path

# The files to read: git's list (tracked, and untracked but not ignored)
# when Root is a work tree of its own, else every file under Root.
$files = @()
$top = ""
$ErrorActionPreference = "Continue"
$top = "$(& git -C $Root rev-parse --show-toplevel 2>$null)".Trim()
$gitOk = ($LASTEXITCODE -eq 0 -and $top -ne "")
if ($gitOk) {
    $topFull = [System.IO.Path]::GetFullPath($top)
    $rootFull = [System.IO.Path]::GetFullPath($Root)
    if ($topFull.TrimEnd('\') -ne $rootFull.TrimEnd('\')) { $gitOk = $false }
}
if ($gitOk) {
    $listed = Get-GitFileList $Root
    if ($null -eq $listed) {
        Write-Host "ERROR: text check: git ls-files failed under $Root"
        exit 1
    }
    $files = @($listed)
} else {
    $files = @(Get-ChildItem -LiteralPath $Root -Recurse -File -Force | ForEach-Object { $_.FullName.Substring($Root.Length).TrimStart('\') })
}
$ErrorActionPreference = "Stop"

$bad = 0
$count = 0
foreach ($rel in $files) {
    $path = Join-Path $Root $rel
    # A tracked file deleted in the working tree is not a file to read.
    if (-not (Test-Path -LiteralPath $path -PathType Leaf)) { continue }
    # The latest release keeps its binaries as shipped under releases/.
    if (($rel -replace '\\', '/') -match '^releases/.+\.(sys|cat|cer|dll|exe|pdr|vxd|mpd|386)$') { continue }
    $count++
    $faults = @(Find-ByteFaults -Data ([System.IO.File]::ReadAllBytes($path)))
    if ($faults.Count -gt 0) {
        $bad++
        foreach ($f in $faults) { Write-Host "ERROR: text check: ${rel}: $f" }
    }
}
if ($bad -gt 0) {
    Write-Host "text check: $bad of $count files fail"
    exit 1
}
Write-Host "OK: text check: $count files, all ASCII with CRLF"
exit 0
