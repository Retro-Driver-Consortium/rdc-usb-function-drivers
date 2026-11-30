# driverver.ps1 - stamp the build date and the release version in staged INFs.
# RDCU_DRIVERVER_DATE overrides the local build date (MM/dd/yyyy).
# The old placeholder is reserved by the existing -Release check.
#
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.

$script:DriverVerToken = "@DRIVERVER_DATE@"
$script:DriverVerPlaceholder = "01/01/2026"
$script:DriverVerToday = [datetime]::Today.ToString("MM/dd/yyyy", [Globalization.CultureInfo]::InvariantCulture)
$script:ReleaseVersionHeader = Join-Path $PSScriptRoot "..\src\include\rdcuver.h"

function Get-ReleaseVersion {
    $header = [IO.File]::ReadAllText($script:ReleaseVersionHeader, [Text.Encoding]::ASCII)
    $parts = foreach ($name in @("MAJOR", "MINOR", "BUILD", "REVISION")) {
        $match = [regex]::Matches($header, "(?m)^#define RDCU_VERSION_$name (0|[1-9][0-9]*)\r?$")
        if ($match.Count -ne 1) { throw "Invalid release version component $name in $script:ReleaseVersionHeader" }
        $match[0].Groups[1].Value
    }
    return ($parts -join ".")
}

function Test-DriverVerDate {
    # True when $Text is a calendar date written MM/dd/yyyy.
    param([string]$Text)
    if ($Text -notmatch '^[0-9]{2}/[0-9]{2}/[0-9]{4}$') { return $false }
    $d = [datetime]::MinValue
    return [datetime]::TryParseExact($Text, "MM/dd/yyyy", [Globalization.CultureInfo]::InvariantCulture, [Globalization.DateTimeStyles]::None, [ref]$d)
}

function Get-DriverVerDate {
    # The date of this build: RDCU_DRIVERVER_DATE, else the local build date. A
    # value that is not a date written MM/dd/yyyy stops the build.
    $v = $env:RDCU_DRIVERVER_DATE
    if ([string]::IsNullOrEmpty($v)) { return $script:DriverVerToday }
    if (-not (Test-DriverVerDate $v)) { throw "RDCU_DRIVERVER_DATE is '$v', not a date written MM/dd/yyyy" }
    return $v
}

function Set-InfReleaseVersion {
    # Stage legacy dated or tokenized INFs through the same path.
    param([string]$Text, [string]$Date)
    $version = Get-ReleaseVersion
    $pattern = '(?im)^([ \t]*DriverVer[ \t]*=[ \t]*)(?:@DRIVERVER_DATE@|[0-9]{2}/[0-9]{2}/[0-9]{4})[ \t]*,[ \t]*[0-9]+(?:\.[0-9]+){3}(?=[ \t]*(?:;|\r?$))'
    return [regex]::Replace($Text, $pattern, ('${1}' + $Date + ',' + $version))
}

function Get-InfDriverVer {
    # The date of each DriverVer line, with the version when -Full is set.
    param([string]$Text, [switch]$Full)
    $found = New-Object System.Collections.Generic.List[string]
    foreach ($l in ($Text -split "`r`n|`n")) {
        if ($l -match '^[ \t]*DriverVer[ \t]*=[ \t]*([^,;\r\n]*?)[ \t]*(?:,([^;\r\n]*))?(?:;|$)') {
            if ($Full) {
                $version = if ($Matches.ContainsKey(2)) { $Matches[2].Trim() } else { "" }
                $found.Add("$($Matches[1]),$version")
            } else { $found.Add($Matches[1]) }
        }
    }
    return $found.ToArray()
}

function Test-DriverVerDates {
    # The faults of the INFs (.inf and .inx) under $Dir, as strings; none when
    # they are right. A staged folder (default): no INF holds the token, each
    # DriverVer line is a date, every date is the same, it is $Date when
    # given, and with $Release it is not the placeholder. With $Source: the
    # tracked form instead, each DriverVer line is the token.
    param([string[]]$Dir, [string]$Date = "", [switch]$Release, [switch]$Source)
    $errs = New-Object System.Collections.Generic.List[string]
    $dates = @{}
    $count = 0
    $version = Get-ReleaseVersion
    foreach ($d in $Dir) {
        foreach ($f in @(Get-ChildItem -LiteralPath $d -Recurse -File | Where-Object { $_.Extension -in @(".inf", ".inx") } | Sort-Object FullName)) {
            $text = [System.IO.File]::ReadAllText($f.FullName, [System.Text.Encoding]::ASCII)
            $lines = @(Get-InfDriverVer $text -Full)
            foreach ($line in $lines) {
                $actual = ($line -split ',', 2)[1]
                if ($actual -cne $version) {
                    $errs.Add("$($f.FullName): DriverVer version '$actual', expected $version")
                }
            }
            $lines = @($lines | ForEach-Object { ($_ -split ',', 2)[0] })
            if ($Source) {
                foreach ($v in $lines) {
                    if ($v -ne $script:DriverVerToken) { $errs.Add("$($f.FullName): DriverVer is '$v', not $($script:DriverVerToken) (the tree holds the placeholder; the build stamps the date)") }
                }
                if ($lines.Count -gt 0) { $count++ }
                continue
            }
            if ($text.Contains($script:DriverVerToken)) { $errs.Add("$($f.FullName): still carries $($script:DriverVerToken) (the build did not stamp it)") }
            if ($lines.Count -eq 0) { continue }
            $count++
            if ($lines.Count -ne 1) { $errs.Add("$($f.FullName): $($lines.Count) DriverVer lines, not one"); continue }
            $v = $lines[0]
            if ($v -eq $script:DriverVerToken) { continue }
            if (-not (Test-DriverVerDate $v)) { $errs.Add("$($f.FullName): DriverVer date '$v' is not a date written MM/dd/yyyy"); continue }
            if (-not $dates.ContainsKey($v)) { $dates[$v] = New-Object System.Collections.Generic.List[string] }
            $dates[$v].Add($f.FullName)
        }
    }
    $script:DriverVerCounted = $count
    if ($Source) { return $errs.ToArray() }
    if ($dates.Count -gt 1) {
        $parts = @($dates.Keys | Sort-Object | ForEach-Object { "$_ in $($dates[$_].Count) INF(s), e.g. $($dates[$_][0])" })
        $errs.Add("the INFs carry $($dates.Count) different dates, not one: " + ($parts -join "; "))
    }
    if ($Date -ne "") {
        foreach ($k in $dates.Keys) { if ($k -ne $Date) { $errs.Add("$($dates[$k].Count) INF(s) carry $k, not $Date, e.g. $($dates[$k][0])") } }
    }
    if ($Release -and $dates.ContainsKey($script:DriverVerPlaceholder)) {
        $errs.Add("$($dates[$script:DriverVerPlaceholder].Count) INF(s) carry the placeholder date $($script:DriverVerPlaceholder), e.g. $($dates[$script:DriverVerPlaceholder][0]): a release is packaged with RDCU_DRIVERVER_DATE set")
    }
    return $errs.ToArray()
}

function Copy-InfStamped {
    # Copies the INF $From to $To with the build's DriverVer date written in it.
    param([string]$From, [string]$To)
    $text = [System.IO.File]::ReadAllText($From, [System.Text.Encoding]::ASCII)
    [System.IO.File]::WriteAllText($To, (Set-InfReleaseVersion $text (Get-DriverVerDate)), [System.Text.Encoding]::ASCII)
}
