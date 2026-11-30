# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
#
# Build the combo rig's boot provider using rdc-usb-windows's builder.
# Only the private source copy's carried resource list changes.
[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)][string]$Windows,
    [Parameter(Mandatory = $true)][string]$Winwdm,
    [Parameter(Mandatory = $true)][string]$Out,
    [string]$Msvc = "",
    [string]$Ddk = ""
)
$ErrorActionPreference = "Stop"
$Windows = (Resolve-Path -LiteralPath $Windows).Path
$Winwdm = (Resolve-Path -LiteralPath $Winwdm).Path
foreach ($name in @("rdcuxhci.sys", "rdcuxhcw.inf", "rdcumsc.sys", "rdcuhdu.sys", "hidclass.sys", "rdcuser.sys")) {
    if (-not (Test-Path -LiteralPath (Join-Path $Winwdm $name) -PathType Leaf)) {
        throw "The combo package lacks $name"
    }
}
if ($Msvc -eq "") { $Msvc = if ($env:RDCU_MSVC6) { $env:RDCU_MSVC6 } else { Join-Path $Windows "tools\MSVC600" } }
if ($Ddk -eq "") { $Ddk = if ($env:RDCU_NT4DDK) { $env:RDCU_NT4DDK } else { Join-Path $Windows "tools\nt4ddk" } }
[void](New-Item -ItemType Directory -Path $Out -Force)
$Out = (Resolve-Path -LiteralPath $Out).Path
# A fresh private tree keeps the shared builder's stage and all writes here.
$root = Join-Path $Out ("source-" + [Guid]::NewGuid().ToString("N"))
foreach ($dir in @("scripts", "src\ntboot", "src\installer")) {
    [void](New-Item -ItemType Directory -Path (Join-Path $root $dir) -Force)
}
Copy-Item -Path (Join-Path $Windows "src\ntboot\*") -Destination (Join-Path $root "src\ntboot")
foreach ($name in @("rdcu_inst_nt.c", "rdcu_inst_nt.h")) {
    Copy-Item -LiteralPath (Join-Path $Windows "src\installer\$name") -Destination (Join-Path $root "src\installer")
}
Copy-Item -LiteralPath (Join-Path $Windows "scripts\common.psm1") -Destination (Join-Path $root "scripts")
$builder = [IO.File]::ReadAllText((Join-Path $Windows "scripts\build-ntboot.ps1"))
$pattern = '(?m)^\$carried = @\([^\r\n]+\)\r?$'
$matches = [regex]::Matches($builder, $pattern)
if ($matches.Count -ne 1) { throw "The provider builder must have one carried resource list" }
$list = $matches[0].Value.TrimEnd([char]13)
if ($list -notmatch '"rdcuser\.sys"') {
    $builder = $builder.Replace($list, $list.Substring(0, $list.Length - 1) + ', "rdcuser.sys")')
}
$script = Join-Path $root "scripts\build-ntboot.ps1"
[IO.File]::WriteAllText($script, $builder, [Text.Encoding]::ASCII)
& powershell -NoProfile -ExecutionPolicy Bypass -File $script -Root $root -Winwdm $Winwdm -Out $Out -Msvc $Msvc -Ddk $Ddk
exit $LASTEXITCODE
