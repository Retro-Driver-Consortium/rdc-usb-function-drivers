# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.

function Assert-VxdObjectFlags([string]$Image, [byte[]]$Bytes, [long]$Table, [uint32]$Count) {
    $flags = @(0x2045, 0x2047, 0x2045) # R X, R W X, R X; all preloaded and locked.
    if ($Count -ne $flags.Count -or $Table -lt 0 -or $Table + 24 * $flags.Count -gt $Bytes.Length) {
        throw "$Image does not have a three-object LE table"
    }
    for ($i = 0; $i -lt $flags.Count; $i++) {
        if ([BitConverter]::ToUInt32($Bytes, $Table + 24 * $i + 8) -ne $flags[$i]) {
            throw "$Image has unexpected flags for LE object $($i + 1)"
        }
    }
}

function Assert-VxdLayout([string]$Image, [string]$Map, [switch]$NoBss) {
    # LINK lists every segment under "Start Length Name Class". Check the
    # complete table, including each segment's extent in its LE object.
    $layout = @(
        @{ Object = 1; Name = ".text"; Kind = "CODE" }
        if (-not $NoBss) { @{ Object = 2; Name = ".bss"; Kind = "DATA" } }
        @{ Object = 2; Name = ".data"; Kind = "DATA" }
        @{ Object = 3; Name = ".rdata"; Kind = "DATA" }
    )
    $lines = [IO.File]::ReadAllLines($Map)
    $at = 0
    while ($at -lt $lines.Length -and $lines[$at] -notmatch '^\s+Start\s+Length\s+Name\s+Class\s*$') { $at++ }
    $at++
    $ends = @(0L, 0L, 0L)
    foreach ($want in $layout) {
        if ($at -ge $lines.Length -or
            $lines[$at] -notmatch '^\s*([0-9a-f]{4}):([0-9a-f]{8})\s+([0-9a-f]{8})H\s+(\S+)\s+(\S+)\s*$') {
            throw "$Map does not list the expected $($want.Name) segment"
        }
        $obj = [Convert]::ToInt32($Matches[1], 16)
        $start = [Convert]::ToInt64($Matches[2], 16)
        $size = [Convert]::ToInt64($Matches[3], 16)
        if ($obj -ne $want.Object -or $Matches[4] -cne $want.Name -or $Matches[5] -cne $want.Kind -or
            $size -eq 0 -or $start -lt $ends[$obj - 1] -or ($ends[$obj - 1] -eq 0 -and $start -ne 0)) {
            throw "$Map has an unexpected segment: $($lines[$at])"
        }
        $ends[$obj - 1] = $start + $size
        $at++
    }
    if ($at -ge $lines.Length -or $lines[$at].Trim() -ne "") { throw "$Map has an unexpected segment after .rdata" }

    $bytes = [IO.File]::ReadAllBytes($Image)
    if ($bytes.Length -lt 0x40 -or [BitConverter]::ToUInt16($bytes, 0) -ne 0x5A4D) {
        throw "$Image has no MZ header"
    }
    $le = [long][BitConverter]::ToUInt32($bytes, 0x3C)
    if ($le -lt 0x40 -or $le + 0xC4 -gt $bytes.Length -or [BitConverter]::ToUInt32($bytes, $le) -ne 0x454C) {
        throw "$Image has no LE header"
    }
    $table = $le + [BitConverter]::ToUInt32($bytes, $le + 0x40)
    if ($table -lt $le + 0xC4) { throw "$Image has an invalid LE object table offset" }
    Assert-VxdObjectFlags $Image $bytes $table ([BitConverter]::ToUInt32($bytes, $le + 0x44))
    for ($i = 0; $i -lt $ends.Count; $i++) {
        if ([BitConverter]::ToUInt32($bytes, $table + 24 * $i) -lt $ends[$i]) {
            throw "$Image has unexpected size for LE object $($i + 1)"
        }
    }
}

function Link-CheckedVxd([string]$Linker, [string]$Image, [string]$Map, [string[]]$Arguments, [switch]$NoBss) {
    $checked = $false
    $stem = Join-Path ([IO.Path]::GetDirectoryName($Image)) ([IO.Path]::GetFileNameWithoutExtension($Image))
    try {
        # LINK 6 requires executable objects. Separate COFF attributes by
        # class first, then set the final LE permissions (record 0080).
        $diagnostics = @(Run $Linker (@("/nologo", "/VXD", "/NODEFAULTLIB",
            "/SECTION:LDATA_vxdpn,ERW", "/SECTION:LCONST_vxdpn,ER",
            "/MAP:$Map", "/OUT:$Image") + $Arguments))
        $warnings = @($diagnostics | Where-Object { $_ -match '\bwarning\s+LNK' })
        if ($warnings.Count) { throw ($warnings -join [Environment]::NewLine) }
        Assert-VxdLayout $Image $Map -NoBss:$NoBss
        $checked = $true
    } finally {
        foreach ($path in @("$stem.lib", "$stem.exp")) {
            if (Test-Path -LiteralPath $path) { Remove-Item -LiteralPath $path -Force }
        }
        if (-not $checked -and (Test-Path -LiteralPath $Image)) { Remove-Item -LiteralPath $Image -Force }
    }
    Write-Host "  $([IO.Path]::GetFileName($Image)): 0 linker warnings, three locked LE objects"
}
