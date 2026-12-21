# check-driverver.ps1 - the DriverVer check: every INF a release ships carries
# the same date, and the release version, with neither field left unstamped (scripts\driverver.ps1
# states the rule).
#
#   powershell -NoProfile -ExecutionPolicy Bypass -File scripts\check-driverver.ps1
#       [-Root <tree>] [-Path <folder> ...] [-Date <MM/dd/yyyy>] [-Release] [-Source] [-SelfTest]
#
# What is read: every .inf and .inx under each -Path (relative to -Root, the
# repository by default; default folder out\images, the staged images),
# recursively. An INF with no DriverVer line carries no date and is not
# counted. The x86 serial build stages rdcuser9.inf, rdcuser2.inf and
# rdcuserc.inf, so all three are checked by the recursive scan. It fails when a staged INF still holds @DRIVERVER_DATE@, when a
# DriverVer line is not a date written MM/dd/yyyy or there is more than one,
# when the INFs carry different dates, when -Date is given and an INF carries
# another, and with -Release when the common date is the placeholder date (a
# release is packaged with the environment variable RDCU_DRIVERVER_DATE set).
# Pass a package tree with -Release -Path to also check its image version
# resources. Without -Path, -Release checks the staged INFs in out\images.
#
# -Source reads the tracked form instead (default folder src): every
# DriverVer line is DriverVer=@DRIVERVER_DATE@,<version>. This covers
# rdcurtsm.inf, which rdc-usb-windows packages directly from the source tree.
#
# -SelfTest runs the check on trees it plants, a fault in each, and requires
# the verdicts.
#
# Exit 0 when the INFs are right, 1 otherwise. Its last line on success says
# how many INFs it read and the one date.
#
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.

[CmdletBinding()]
param(
    [string]$Root = "",
    [string[]]$Path = @(),
    [string]$Date = "",
    [switch]$Release,
    [switch]$Source,
    [switch]$SelfTest
)

$ErrorActionPreference = "Stop"
Set-StrictMode -Version 2.0
. (Join-Path $PSScriptRoot "driverver.ps1")

function Invoke-Check {
    # Returns @{ Code; Lines }: the exit code the check would give and what it prints.
    param([string]$Base, [string[]]$Folders, [string]$Want, [bool]$Rel, [bool]$Src)
    $lines = New-Object System.Collections.Generic.List[string]
    $dirs = @()
    foreach ($p in $Folders) {
        $full = if ([System.IO.Path]::IsPathRooted($p)) { $p } else { Join-Path $Base $p }
        if (-not (Test-Path -LiteralPath $full -PathType Container)) {
            $lines.Add("check-driverver.ps1: $full is not a folder")
            return @{ Code = 1; Lines = $lines.ToArray() }
        }
        $dirs += (Resolve-Path -LiteralPath $full).Path
    }
    $errs = @(Test-DriverVerDates -Dir $dirs -Date $Want -Release:$Rel -Source:$Src)
    if ($errs.Count -gt 0) {
        foreach ($e in $errs) { $lines.Add("check-driverver.ps1: $e") }
        $lines.Add("check-driverver.ps1: $($errs.Count) fault(s)")
        return @{ Code = 1; Lines = $lines.ToArray() }
    }
    if ($Src) {
        $lines.Add("check-driverver.ps1: $($script:DriverVerCounted) tracked INF(s) with DriverVer=$($script:DriverVerToken)")
    } else {
        $found = @()
        foreach ($d in $dirs) {
            foreach ($f in @(Get-ChildItem -LiteralPath $d -Recurse -File | Where-Object { $_.Extension -in @(".inf", ".inx") })) {
                $found += @(Get-InfDriverVer ([System.IO.File]::ReadAllText($f.FullName, [System.Text.Encoding]::ASCII)))
            }
        }
        $one = @($found | Sort-Object -Unique)
        $lines.Add(("check-driverver.ps1: {0} staged INF(s), one date{1}" -f $script:DriverVerCounted, $(if ($one.Count -eq 1) { " " + $one[0] } else { " (none carries one)" })))
    }
    return @{ Code = 0; Lines = $lines.ToArray() }
}

if ($SelfTest) {
    $tmp = Join-Path ([System.IO.Path]::GetTempPath()) ("rdcu-driverver-" + [guid]::NewGuid().ToString("N"))
    New-Item -ItemType Directory -Path $tmp | Out-Null
    $fails = 0
    $version = Get-ReleaseVersion
    try {
        $w = {
            param([string]$Rel, [string]$Body)
            $f = Join-Path $tmp $Rel
            New-Item -ItemType Directory -Force -Path (Split-Path -Parent $f) | Out-Null
            [System.IO.File]::WriteAllText($f, $Body.Replace("`n", "`r`n"), [System.Text.Encoding]::ASCII)
        }
        $ver = { param([string]$Value) "[Version]`nSignature=`"`$Windows NT`$`"`nDriverVer=$Value,$version`n" }
        $badVersion = if ($version -eq '9.9.9.9') { '8.8.8.8' } else { '9.9.9.9' }
        $ph = $script:DriverVerPlaceholder
        # Dates of the cases, taken from the placeholder date: none is written here.
        $base = [datetime]::ParseExact($ph, "MM/dd/yyyy", [Globalization.CultureInfo]::InvariantCulture)
        $d1 = $base.AddDays(31).ToString("MM/dd/yyyy", [Globalization.CultureInfo]::InvariantCulture)
        $d2 = $base.AddDays(32).ToString("MM/dd/yyyy", [Globalization.CultureInfo]::InvariantCulture)
        $dOld = $base.AddYears(-1).ToString("MM/dd/yyyy", [Globalization.CultureInfo]::InvariantCulture)
        $dBad = $ph.Replace("/", "-")
        $chicago = "[Version]`nSignature=`"`$CHICAGO`$`"`nDriverVer=@DRIVERVER_DATE@,$version`n"
        $stampedChicago = Set-InfReleaseVersion $chicago $d1
        if ($stampedChicago -cne $chicago.Replace("@DRIVERVER_DATE@", $d1)) {
            Write-Host 'check-driverver.ps1: self-test: stamping changed more than the $CHICAGO$ INF date or left its token'
            $fails++
        }
        $cases = @(
            @{ Name = 'tracked $CHICAGO$ INF'; Files = @{ "a\x.inf" = $chicago }; Args = @{ Source = $true }; Code = 0; Has = "1 tracked INF(s)" },
            @{ Name = 'stamped $CHICAGO$ INF'; Files = @{ "a\x.inf" = $stampedChicago }; Args = @{ Date = $d1; Release = $true }; Code = 0; Has = "1 staged INF(s), one date $d1" },
            @{ Name = "one date"; Files = @{ "a\x.inf" = (& $ver "$d1"); "a\y.inf" = (& $ver "$d1"); "a\n.inf" = "[Version]`n" }; Args = @{}; Code = 0; Has = "2 staged INF(s), one date $d1" },
            @{ Name = "the token still in a staged INF"; Files = @{ "a\x.inf" = (& $ver "@DRIVERVER_DATE@") }; Args = @{}; Code = 1; Has = "still carries @DRIVERVER_DATE@" },
            @{ Name = "wrong staged version"; Files = @{ "a\x.inf" = ((& $ver "$d1").Replace($version, $badVersion)) }; Args = @{}; Code = 1; Has = "DriverVer version '$badVersion'" },
            @{ Name = "wrong source version"; Files = @{ "a\x.inf" = ((& $ver "@DRIVERVER_DATE@").Replace($version, $badVersion)) }; Args = @{ Source = $true }; Code = 1; Has = "DriverVer version '$badVersion'" },
            @{ Name = "two dates"; Files = @{ "a\x.inf" = (& $ver "$d1"); "a\y.inf" = (& $ver "$d2") }; Args = @{}; Code = 1; Has = "2 different dates, not one" },
            @{ Name = "a date other than -Date"; Files = @{ "a\x.inf" = (& $ver "$d1") }; Args = @{ Date = "$d2" }; Code = 1; Has = "carry $d1, not $d2" },
            @{ Name = "a line that is not a date"; Files = @{ "a\x.inf" = (& $ver "99/99/9999") }; Args = @{}; Code = 1; Has = "is not a date written MM/dd/yyyy" },
            @{ Name = "two DriverVer lines"; Files = @{ "a\x.inf" = ((& $ver "$d1") + "DriverVer=$d1,$version`n") }; Args = @{}; Code = 1; Has = "2 DriverVer lines, not one" },
            @{ Name = "the placeholder date, no -Release"; Files = @{ "a\x.inf" = (& $ver $ph) }; Args = @{}; Code = 0; Has = "one date $ph" },
            @{ Name = "the placeholder date, -Release"; Files = @{ "a\x.inf" = (& $ver $ph) }; Args = @{ Release = $true }; Code = 1; Has = "carry the placeholder date" },
            @{ Name = "another date, -Release"; Files = @{ "a\x.inf" = (& $ver "$d1") }; Args = @{ Release = $true }; Code = 0; Has = "one date $d1" },
            @{ Name = "no folder"; Files = @{}; Args = @{ Path = "missing" }; Code = 1; Has = "is not a folder" },
            @{ Name = "tracked token"; Files = @{ "a\x.inf" = (& $ver "@DRIVERVER_DATE@") }; Args = @{ Source = $true }; Code = 0; Has = "1 tracked INF(s)" },
            @{ Name = "tracked date"; Files = @{ "a\x.inf" = (& $ver "$d1") }; Args = @{ Source = $true }; Code = 1; Has = "not @DRIVERVER_DATE@" }
        )
        $n = 0
        foreach ($c in $cases) {
            $n++
            $case = Join-Path $tmp "c$n"
            New-Item -ItemType Directory -Path $case | Out-Null
            foreach ($k in $c.Files.Keys) { & $w "c$n\$($k)" $c.Files[$k] }
            $folders = if ($c.Args.ContainsKey("Path")) { @($c.Args.Path) } else { @("a") }
            if (-not $c.Args.ContainsKey("Path") -and $c.Files.Count -eq 0) { $folders = @("a") }
            $want = if ($c.Args.ContainsKey("Date")) { $c.Args.Date } else { "" }
            $rel = $c.Args.ContainsKey("Release")
            $src = $c.Args.ContainsKey("Source")
            $r = Invoke-Check $case $folders $want $rel $src
            $text = $r.Lines -join "`n"
            if ($r.Code -ne $c.Code -or -not $text.Contains($c.Has)) {
                Write-Host "check-driverver.ps1: self-test: $($c.Name): exit $($r.Code) (want $($c.Code)), output '$text' (want '$($c.Has)')"
                $fails++
            }
        }
        $savedDate = $env:RDCU_DRIVERVER_DATE
        try {
            $env:RDCU_DRIVERVER_DATE = $null
            if ((Get-DriverVerDate) -ne $script:DriverVerToday) { Write-Host "check-driverver.ps1: self-test: unset, the date is not the build day"; $fails++ }
            $env:RDCU_DRIVERVER_DATE = "$d1"
            if ((Get-DriverVerDate) -ne "$d1") { Write-Host "check-driverver.ps1: self-test: set, the date is not the one given"; $fails++ }
            $env:RDCU_DRIVERVER_DATE = "$dBad"
            $threw = $false
            try { [void](Get-DriverVerDate) } catch { $threw = $true }
            if (-not $threw) { Write-Host "check-driverver.ps1: self-test: a date not written MM/dd/yyyy was taken"; $fails++ }
        } finally { $env:RDCU_DRIVERVER_DATE = $savedDate }
        if ((Set-InfReleaseVersion "DriverVer=@DRIVERVER_DATE@,$version`r`n" "$d1") -cne "DriverVer=$d1,$version`r`n") { Write-Host "check-driverver.ps1: self-test: the token was not replaced"; $fails++ }
        if ((Set-InfReleaseVersion "DriverVer=$dOld,$version`r`n" "$d1") -cne "DriverVer=$d1,$version`r`n") { Write-Host "check-driverver.ps1: self-test: a dated line was not rewritten"; $fails++ }
        if ((Set-InfReleaseVersion "; DriverVer=$dOld,$version`r`n" "$d1") -cne "; DriverVer=$dOld,$version`r`n") { Write-Host "check-driverver.ps1: self-test: a comment was rewritten"; $fails++ }
        foreach ($inputDate in @("@DRIVERVER_DATE@", $dOld)) {
            if ((Set-InfReleaseVersion "DriverVer=$inputDate,$badVersion" $d1) -cne "DriverVer=$d1,$version") {
                Write-Host "check-driverver.ps1: self-test: the release version and date were not stamped"
                $fails++
            }
        }
    } finally {
        Remove-Item -LiteralPath $tmp -Recurse -Force
    }
    if ($fails -ne 0) { exit 1 }
    Write-Host "check-driverver.ps1: self-test passed"
    exit 0
}

if ($Root -eq "") { $Root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot "..")).Path }
if ($Source -and ($Date -ne "" -or $Release)) { Write-Host "check-driverver.ps1: -Source reads the tracked form: -Date and -Release do not go with it"; exit 2 }
if ($Date -ne "" -and -not (Test-DriverVerDate $Date)) { Write-Host "check-driverver.ps1: -Date '$Date' is not a date written MM/dd/yyyy"; exit 2 }
$checkImages = $Release -and $Path.Count -gt 0
if ($Path.Count -eq 0) { $Path = @($(if ($Source) { "src" } else { "out\images" })) }
$r = Invoke-Check $Root $Path $Date $Release.IsPresent $Source.IsPresent
foreach ($l in $r.Lines) { Write-Host $l }
if ($r.Code -eq 0 -and $checkImages) {
    $python = if ($env:RDCU_PYTHON) { $env:RDCU_PYTHON } else { "python" }
    foreach ($p in $Path) {
        $full = if ([IO.Path]::IsPathRooted($p)) { $p } else { Join-Path $Root $p }
        & $python -B (Join-Path $PSScriptRoot "check-image-version.py") -- $full
        if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    }
}
exit $r.Code
