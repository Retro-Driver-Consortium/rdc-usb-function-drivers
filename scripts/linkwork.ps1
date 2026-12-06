# linkwork.ps1 - a work folder of junctions that a build program is run in, and
# the removal of one a stopped build left behind (build-test.ps1 uses it to give
# the compiler one path layout in every checkout; scripts\test-stepsched.ps1 has
# its cases). Dot-sourced; no parameters of its own.
#
# New-LinkWork makes <Parent>\<Prefix><name> with a file owner.txt (the creating
# process's number and start time) and, for each Links entry (Name -> target
# folder), a junction of that name. Remove-LinkWork removes one: each junction
# is unlinked (the link goes, the folder it names is never entered or touched),
# then the files and the folder. Clear-StaleLinkWork removes every such folder
# under Parent whose owner is no longer running, so a build that was ended
# without its cleanup (killed with its process, or stopped with its job) is
# cleaned up by the next one that runs there, which is the process that
# survives; a folder whose owner is still running is left alone.
#
# Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.

Set-StrictMode -Version 2.0

function Get-LinkWorkOwner {
    $p = Get-Process -Id $PID
    try { return "{0} {1}" -f $PID, $p.StartTime.ToUniversalTime().Ticks }
    finally { $p.Dispose() }
}

$script:LinkWorkJunctions = @("checkout", "ddk", "msvc")
$script:LinkWorkFiles = @("owner.txt", "uacwdm.obj")

function New-LinkWork {
    param([string]$Parent, [string]$Prefix, [hashtable]$Links)
    foreach ($name in $Links.Keys) {
        if ($script:LinkWorkJunctions -notcontains $name) { throw "Unknown work junction name: $name" }
    }
    $work = Join-Path $Parent ($Prefix + [Guid]::NewGuid().ToString("N"))
    New-Item -ItemType Directory -Path $work -ErrorAction Stop | Out-Null
    try {
        [System.IO.File]::WriteAllText((Join-Path $work "owner.txt"), (Get-LinkWorkOwner), (New-Object System.Text.ASCIIEncoding))
        foreach ($name in $script:LinkWorkJunctions) {
            if ($Links.ContainsKey($name)) {
                New-Item -ItemType Junction -Path (Join-Path $work $name) -Target $Links[$name] -ErrorAction Stop | Out-Null
            }
        }
    } catch {
        # This invocation just created the root, even if it could not write its owner.
        foreach ($message in @(Remove-LinkWork $work -Creating)) { Write-Warning $message -WarningAction Continue }
        throw
    }
    return $work
}

function Remove-LinkWork {
    # Check the whole layout before deleting anything. Keep the marker if an entry is unexpected.
    param([string]$Work, [switch]$Creating, [switch]$Stale)
    try {
        $root = Get-Item -LiteralPath $Work -Force -ErrorAction Stop
        if (-not $root.PSIsContainer -or ($root.Attributes -band [System.IO.FileAttributes]::ReparsePoint)) {
            return "Unexpected work root: $Work"
        }
        if (-not $Creating) {
            $owner = Get-LinkWorkOwnerRecord $Work
            if ($Stale) {
                if ($null -eq $owner -or (Test-LinkWorkOwnerAlive $owner)) { return }
            } elseif ($null -eq $owner -or ("{0} {1}" -f $owner.Id, $owner.Ticks) -cne (Get-LinkWorkOwner)) {
                return "Cannot verify work folder owner: $Work"
            }
        }
        $entries = @(Get-ChildItem -LiteralPath $Work -Force -ErrorAction Stop)
        foreach ($entry in $entries) {
            if ($script:LinkWorkJunctions -contains $entry.Name -and $entry.PSIsContainer -and $entry.LinkType -eq "Junction") { continue }
            if ($script:LinkWorkFiles -contains $entry.Name -and -not $entry.PSIsContainer -and
                -not ($entry.Attributes -band [System.IO.FileAttributes]::ReparsePoint)) { continue }
            return "Unexpected work entry: $($entry.FullName)"
        }
        foreach ($entry in $entries) {
            if ($entry.PSIsContainer) {
                [System.IO.Directory]::Delete($entry.FullName)
            } elseif ($entry.Name -ne "owner.txt") {
                [System.IO.File]::Delete($entry.FullName)
            }
        }
        [System.IO.File]::Delete((Join-Path $Work "owner.txt"))
        [System.IO.Directory]::Delete($Work)
    } catch { return $_.Exception.Message }
}

function Get-LinkWorkOwnerRecord {
    param([string]$Work)
    try {
        $file = Get-Item -LiteralPath (Join-Path $Work "owner.txt") -Force -ErrorAction Stop
        if ($file.PSIsContainer -or ($file.Attributes -band [System.IO.FileAttributes]::ReparsePoint)) { return $null }
        $record = [System.Text.Encoding]::ASCII.GetString([System.IO.File]::ReadAllBytes($file.FullName))
        # Start times on supported systems have the full tick count of a current Windows date.
        if ($record -notmatch '\A([1-9][0-9]{0,9}) ([1-9][0-9]{17})\z') { return $null }
        return @{ Id = [int]$Matches[1]; Ticks = [int64]$Matches[2] }
    } catch { return $null }
}

function Test-LinkWorkOwnerAlive {
    param([hashtable]$Owner)
    try {
        $proc = Get-Process -Id $owner.Id -ErrorAction Stop
        try { return ($proc.StartTime.ToUniversalTime().Ticks -eq $owner.Ticks) }
        finally { $proc.Dispose() }
    } catch {
        return ($_.FullyQualifiedErrorId -ne "NoProcessFoundForGivenId,Microsoft.PowerShell.Commands.GetProcessCommand")
    }
}

function Clear-StaleLinkWork {
    param([string]$Parent, [string]$Prefix)
    if (-not [System.IO.Directory]::Exists($Parent)) { return }
    foreach ($d in @(Get-ChildItem -LiteralPath $Parent -Directory -Force -Filter ($Prefix + "*") -ErrorAction Stop)) {
        if ($d.Attributes -band [System.IO.FileAttributes]::ReparsePoint) { continue }
        foreach ($message in @(Remove-LinkWork $d.FullName -Stale)) { Write-Warning $message -WarningAction Continue }
    }
}
