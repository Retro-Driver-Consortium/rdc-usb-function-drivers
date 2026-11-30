# Read the storage boot descriptor and bind the staged artifacts.
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.

function Read-MsBootDescriptor([byte[]]$Bytes, [int]$Role) {
    $image = [Text.Encoding]::ASCII.GetString($Bytes)
    $magic = 'RDCU9XFD'
    $at = $image.IndexOf($magic, [StringComparison]::Ordinal)
    if ($at -lt 0 -or $at -gt $Bytes.Length - 28 -or
        $image.IndexOf($magic, $at + 1, [StringComparison]::Ordinal) -ge 0) {
        throw 'Expected one complete boot capability descriptor'
    }
    if ([BitConverter]::ToUInt32($Bytes, $at + 8) -ne 28 -or
        [BitConverter]::ToUInt32($Bytes, $at + 12) -ne 1 -or
        [BitConverter]::ToUInt32($Bytes, $at + 16) -ne $Role) {
        throw 'Unsupported boot capability descriptor'
    }
    $bridge = [BitConverter]::ToUInt32($Bytes, $at + 20)
    $handoff = [BitConverter]::ToUInt32($Bytes, $at + 24)
    if ($bridge -gt 1 -or $handoff -gt 1) { throw 'Unsupported boot capability version' }
    @{ Bridge = $bridge; Handoff = $handoff }
}

function Get-MsBootReceipt([string]$Dir, [string]$Revision) {
    if ($Revision -cnotmatch '\A[0-9a-f]{40}\z') { throw 'Invalid storage source revision' }
    $sys = Read-MsBootDescriptor ([IO.File]::ReadAllBytes((Join-Path $Dir 'RDCUMSC.SYS'))) 1
    $pdr = Read-MsBootDescriptor ([IO.File]::ReadAllBytes((Join-Path $Dir 'RDCUMSIO.PDR'))) 2
    if ($sys.Bridge -ne $pdr.Bridge -or $sys.Handoff -ne $pdr.Handoff) {
        throw 'SYS and PDR boot capability versions disagree'
    }
    $lines = @('RDCU9XFD 1', "FD $Revision", "BRIDGE $($sys.Bridge)", "HANDOFF $($sys.Handoff)")
    foreach ($file in @('RDCUMSC.SYS', 'RDCUMSIO.PDR', 'RDCUMSC.INF', 'RDCUMSIO.INF')) {
        $digest = (Get-FileHash -Algorithm SHA256 -LiteralPath (Join-Path $Dir $file) -ErrorAction Stop).Hash
        $lines += "$file $($digest.ToLowerInvariant())"
    }
    ($lines -join "`r`n") + "`r`n"
}

function Confirm-MsBootReceipt([string]$Dir, [string]$Revision) {
    $expected = Get-MsBootReceipt $Dir $Revision
    # Read bytes so that a BOM, non-ASCII byte or alternate line ending
    # cannot be accepted by automatic text decoding.
    $bytes = [IO.File]::ReadAllBytes((Join-Path $Dir 'RDCUMSBT.TXT'))
    if ([Text.Encoding]::ASCII.GetString($bytes) -cne $expected) {
        throw 'Storage boot receipt differs from the artifacts or source revision'
    }
}
