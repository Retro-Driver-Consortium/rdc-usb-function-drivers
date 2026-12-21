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

# Load the serial build's image check without running its build.
$build = Join-Path $PSScriptRoot "..\..\scripts\build-srfe.ps1"
$tokens = $errors = $null
$ast = [System.Management.Automation.Language.Parser]::ParseFile($build, [ref]$tokens, [ref]$errors)
$check = $ast.Find({
    param($node)
    $node -is [System.Management.Automation.Language.FunctionDefinitionAst] -and $node.Name -eq "Check-Vxd"
}, $false)
$checkStub = {
    $buildScripts = Split-Path -Parent $build
    . ([scriptblock]::Create($check.Extent.Text.Replace('$PSScriptRoot', '$buildScripts')))
    Check-Vxd $image $sdkVersion
}

# A dynamic serial stub with the DDB in object 2 and one page per object.
$pages = $table + 72
$entry = $pages + 12
$data = $entry + 10
$pageSize = 128
$stub = New-Object byte[] ($data + 3 * $pageSize)
$good.CopyTo($stub, 0)
foreach ($field in @{
    0x10 = 0x38000; 0x28 = $pageSize; 0x48 = $pages - $le
    0x5c = $entry - $le; 0x80 = $data
}.GetEnumerator()) {
    [BitConverter]::GetBytes([uint32]$field.Value).CopyTo($stub, $le + $field.Key)
}
$stub[$entry] = 1
$stub[($entry + 1)] = 3
$stub[($entry + 2)] = 2
foreach ($i in 0, 1, 2) {
    $stub[($table + 24 * $i)] = $pageSize
    $stub[($table + 24 * $i + 12)] = $i + 1
    $stub[($pages + 4 * $i + 2)] = $i + 1
}
$ddb = $data + $pageSize
$sdkVersion = [uint16]0x0400
[BitConverter]::GetBytes($sdkVersion).CopyTo($stub, $ddb + 4)
[BitConverter]::GetBytes($sdkVersion).CopyTo($stub, $le + 0xc2)
$tail = 0x50726576, 80, 0x52737631, 0x52737632, 0x52737633
foreach ($i in 0..4) { [BitConverter]::GetBytes([uint32]$tail[$i]).CopyTo($stub, $ddb + 0x3c + 4 * $i) }
[Text.Encoding]::ASCII.GetBytes("RDCUSRPD").CopyTo($stub, $ddb + 12)
$at = $data
foreach ($id in 0x00010061, 0x000100C2, 0x00010148, 0x00010149, 0x00010151, 0x002B0001) {
    $stub[$at] = 0xcd
    $stub[($at + 1)] = 0x20
    [BitConverter]::GetBytes($id).CopyTo($stub, $at + 2)
    $at += 6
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
    [IO.File]::WriteAllBytes($image, $stub)
    & $checkStub
    # 0, the plain DDK declaration's; 030Ah, not the source's; 0401h and
    # 040Ah, the Windows 98 kit's, which Windows 95 refuses.
    foreach ($stamp in @(@(($ddb + 4), "DDB_SDK_Version"), @(($le + 0xc2), "LE header's version"))) {
        foreach ($version in 0, 0x030a, 0x0401, 0x040a) {
            $bad = $stub.Clone()
            [BitConverter]::GetBytes([uint16]$version).CopyTo($bad, $stamp[0])
            [IO.File]::WriteAllBytes($image, $bad)
            Reject $checkStub $stamp[1]
        }
    }
    # A source stamped with the kit's value fails even where all agree.
    $bad = $stub.Clone()
    $kept = $sdkVersion
    $sdkVersion = [uint16]0x040a
    foreach ($at in ($ddb + 4), ($le + 0xc2)) { [BitConverter]::GetBytes($sdkVersion).CopyTo($bad, $at) }
    [IO.File]::WriteAllBytes($image, $bad)
    Reject $checkStub "outside the 0x0300 to 0x0400"
    $sdkVersion = $kept
    foreach ($field in @(@("DDB_Prev", 0x3c), @("DDB_Size", 0x40), @("DDB_Reserved1", 0x44),
                         @("DDB_Reserved2", 0x48), @("DDB_Reserved3", 0x4c))) {
        $bad = $stub.Clone()
        [BitConverter]::GetBytes([uint32]0).CopyTo($bad, $ddb + $field[1])
        [IO.File]::WriteAllBytes($image, $bad)
        Reject $checkStub ($field[0] + " is 0x00000000")
    }

    $stub[($table + 24 + 8)] = 0x43
    [IO.File]::WriteAllBytes($image, $stub)
    Reject $checkStub "flags for LE object 2"

    [IO.File]::WriteAllLines($map, $rows)
    $warn = $false
    Link-CheckedVxd "fixture-link" $image $map @()
    if (-not (Test-Path -LiteralPath $image)) { throw "accepted link lost the image" }

    $stubRows = $rows[0..1] + ($rows[3] -replace '0002:00000008', '0002:00000000') + $rows[4..5]
    [IO.File]::WriteAllLines($map, $stubRows)
    Link-CheckedVxd "fixture-link" $image $map @() -NoBss
    Reject { Assert-VxdLayout $image $map } "unexpected segment"
    [IO.File]::WriteAllLines($map, $rows)

    $bad = $good.Clone()
    $bad[($le + 0x44)] = 2
    [IO.File]::WriteAllBytes($image, $bad)
    Reject { Assert-VxdLayout $image $map } "three-object LE table"

    $bad = $good.Clone()
    $bad[($table + 24 + 8)] = 0x43
    [IO.File]::WriteAllBytes($image, $bad)
    Reject { Assert-VxdLayout $image $map } "flags for LE object 2"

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
    Write-Host "VxD link checks: valid layout accepted, twenty-one faults caught"
} finally {
    foreach ($file in $image, $map, $lib, $exp) {
        if (Test-Path -LiteralPath $file) { Remove-Item -LiteralPath $file -Force }
    }
    Remove-Item -LiteralPath $work
}
