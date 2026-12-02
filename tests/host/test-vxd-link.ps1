# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.

$ErrorActionPreference = "Stop"
Set-StrictMode -Version 2.0
. (Join-Path $PSScriptRoot "..\..\scripts\vxd-link.ps1")

$work = Join-Path ([IO.Path]::GetTempPath()) ([Guid]::NewGuid().ToString())
New-Item -ItemType Directory -Path $work | Out-Null
$image = Join-Path $work "fixture.VXD"
$map = Join-Path $work "fixture.map"
$lib = Join-Path $work "fixture.lib"
$exp = Join-Path $work "fixture.exp"
$le = 0x40
$table = $le + 0xC4
$good = New-Object byte[] ($table + 72)
$good[0] = 0x4D
$good[1] = 0x5A
$good[0x3C] = $le
$good[$le] = 0x4C
$good[($le + 1)] = 0x45
$good[($le + 0x40)] = 0xC4
$good[($le + 0x44)] = 3
foreach ($i in 0, 1, 2) {
    $good[($table + 24 * $i)] = 16
    $good[($table + 24 * $i + 8)] = if ($i -eq 1) { 0x47 } else { 0x45 }
    $good[($table + 24 * $i + 9)] = 0x20
}

$rows = @(
    " Start         Length     Name                   Class",
    " 0001:00000000 00000010H .text                   CODE",
    " 0002:00000000 00000004H .bss                    DATA",
    " 0002:00000008 00000008H .data                   DATA",
    " 0003:00000000 00000010H .rdata                  DATA",
    ""
)
function Reject([scriptblock]$Action, [string]$Reason) {
    try { & $Action } catch {
        if ($_.Exception.Message -notmatch $Reason) { throw }
        return
    }
    throw "accepted fault: $Reason"
}

# Stub the native link wrapper to exercise warning handling and cleanup.
function Run([string]$Exe, [string[]]$Arguments) {
    if ($Exe -cne "fixture-link" -or $Arguments -notcontains "/OUT:$image" -or
        $Arguments -notcontains "/SECTION:LDATA_vxdpn,ERW" -or
        $Arguments -notcontains "/SECTION:LCONST_vxdpn,ER") { throw "unexpected link invocation" }
    [IO.File]::WriteAllBytes($image, $good)
    [IO.File]::WriteAllText($lib, "")
    [IO.File]::WriteAllText($exp, "")
    if ($warn) { "LINK : warning LNK4070: output name differs" }
}

try {
    [IO.File]::WriteAllLines($map, $rows)
    $warn = $false
    Link-CheckedVxd "fixture-link" $image $map @()
    if (-not (Test-Path -LiteralPath $image)) { throw "accepted link lost the image" }

    $bad = $good.Clone()
    $bad[($le + 0x44)] = 2
    [IO.File]::WriteAllBytes($image, $bad)
    Reject { Assert-VxdLayout $image $map } "three-object LE table"

    $bad = $good.Clone()
    $bad[($table + 24 + 8)] = 0x43
    [IO.File]::WriteAllBytes($image, $bad)
    Reject { Assert-VxdLayout $image $map } "flags or size for LE object 2"

    [IO.File]::WriteAllBytes($image, $good)
    [IO.File]::WriteAllLines($map, ($rows -replace '0003:', '0002:'))
    Reject { Assert-VxdLayout $image $map } "unexpected segment"

    [IO.File]::WriteAllLines($map, ($rows[0..4] + @(" 0003:00000010 00000004H .extra DATA", "")))
    Reject { Assert-VxdLayout $image $map } "unexpected segment after"

    [IO.File]::WriteAllLines($map, $rows)
    $warn = $true
    Reject { Link-CheckedVxd "fixture-link" $image $map @() } "warning LNK4070"
    foreach ($file in $image, $lib, $exp) {
        if (Test-Path -LiteralPath $file) { throw "failed link left $file" }
    }
    Write-Host "VxD link checks: valid layout accepted, five faults caught"
} finally {
    foreach ($file in $image, $map, $lib, $exp) {
        if (Test-Path -LiteralPath $file) { Remove-Item -LiteralPath $file -Force }
    }
    Remove-Item -LiteralPath $work
}
