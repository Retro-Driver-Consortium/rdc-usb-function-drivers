# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 Yeo Kheng Meng
#
# Checks the three rdcupad INFs against rdcupddt.c (through rdcupdts.exe ids):
# each model section lists exactly the ids its folder is meant to serve
# (design record 0018, section 1), the x360c list here is rdcupddt.c's and
# 19 of it are claimed, no id repeats, the files are ASCII and the install
# sections exist.
param([Parameter(Mandatory)][string]$Test)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot "host-test-manifest.ps1")
$fail = @()

function Ids([string]$set) {
    $r = Invoke-HostTestImage $Test ids $set
    if ($LASTEXITCODE) { throw "rdcupdts ids $set failed" }
    return @($r | ForEach-Object { $_.Trim().ToUpperInvariant() } | Where-Object { $_ })
}
$want = @{ X360 = Ids 'x360'; X360W = Ids 'x360w'; GIP = Ids 'gip' }

# The 25 ids x360c lists, as rdcupddt.c has them: those with a row there
# claimed in rdcupad9.inf and rdcupad2.inf, the six with none in no INF
# (questions 337 and 338).
$x360c = @('045E:028E','046D:C242','0738:CB02','0738:4716','0738:4718','0738:4726',
    '0738:4728','0738:4736','0738:4738','0738:A728','1BAD:F028','1BAD:F029','1BAD:F039',
    '0F0D:000A','0F0D:000B','0F0D:000C','0F0D:000D','0F0D:000F','0F0D:0016','0F0D:0031',
    '1BAD:F500','1BAD:F501','1BAD:F502','1BAD:F504','1BAD:F506') |
    ForEach-Object { $p = $_.Split(':'); "USB\VID_$($p[0])&PID_$($p[1])" }
if ($x360c.Count -ne 25) { $fail += 'x360c list is not 25 ids' }

function Sections([string]$path) {
    $bytes = [IO.File]::ReadAllBytes($path)
    if ($bytes | Where-Object { $_ -gt 0x7E -or ($_ -lt 0x20 -and $_ -ne 9 -and $_ -ne 10 -and $_ -ne 13) }) {
        $script:fail += "$path is not plain ASCII"
    }
    $s = @{}; $cur = $null
    foreach ($l in [IO.File]::ReadAllLines($path)) {
        $t = $l.Trim()
        if ($t -eq '' -or $t.StartsWith(';')) { continue }
        if ($t -match '^\[(.+)\]$') { $cur = $Matches[1]; $s[$cur] = @(); continue }
        if ($null -ne $cur) { $s[$cur] += $t }
    }
    return $s
}

function Models($lines, [string]$path, [string]$section) {
    $m = @{}
    foreach ($l in $lines) {
        if ($l -notmatch '^%(\w+)%\s*=\s*RDCUPAD\s*,\s*(USB\\VID_[0-9A-F]{4}&PID_[0-9A-F]{4})$') {
            $script:fail += "${path} [$section]: unexpected line $l"; continue
        }
        $k = $Matches[1]; $id = $Matches[2].ToUpperInvariant()
        if (-not $m.ContainsKey($k)) { $m[$k] = @() }
        if ($m.Values | ForEach-Object { $_ } | Where-Object { $_ -eq $id }) { $script:fail += "${path} [$section]: $id repeats" }
        $m[$k] += $id
    }
    return $m
}

function Same($got, $exp, [string]$what) {
    $g = @($got | Sort-Object); $e = @($exp | Sort-Object)
    if (($g -join ',') -ne ($e -join ',')) {
        $missing = $e | Where-Object { $g -notcontains $_ }
        $extra = $g | Where-Object { $e -notcontains $_ }
        $script:fail += "${what}: missing [$($missing -join ' ')] extra [$($extra -join ' ')]"
    }
}

function Expect([string]$file, [string[]]$modelSections, [string[]]$families, [string[]]$installs) {
    $path = Join-Path (Join-Path $PSScriptRoot '..\src\manufacturer\gamepad\rdcupad') $file
    $s = Sections $path
    foreach ($ms in $modelSections) {
        if (-not $s.ContainsKey($ms)) { $script:fail += "${file}: no [$ms]"; continue }
        $m = Models $s[$ms] $file $ms
        foreach ($k in $m.Keys) { if ($families -notcontains $k) { $script:fail += "${file} [$ms]: family $k not served here" } }
        foreach ($f in $families) { Same $m[$f] $want[$f] "$file [$ms] $f" }
    }
    foreach ($i in $installs) { if (-not $s.ContainsKey($i)) { $script:fail += "${file}: no [$i]" } }
    if (-not (($s['SourceDisksFiles'] -join ' ') -match '^rdcupad\.sys=1$')) { $script:fail += "${file}: SourceDisksFiles" }
}

Expect 'rdcupad9.inf' @('Models') @('X360','X360W','GIP') @('RDCUPAD','RDCUPAD.Copy','RDCUPAD.AddReg')
Expect 'rdcupad2.inf' @('Models') @('X360','X360W','GIP') @('RDCUPAD.NT','RDCUPAD.NT.Services','RDCUPAD.Service','RDCUPAD.Copy')
Expect 'rdcupadx.inf' @('Models.NTx86','Models.NTamd64') @('GIP') @('RDCUPAD.NT','RDCUPAD.NT.Services','RDCUPAD.Service','RDCUPAD.Copy')

# The list here against rdcupddt.c's, one by one, and how many of it the
# 360 family's ids hold: a row added or taken away changes the claim.
Same (Ids 'x360c') $x360c 'x360c list against rdcupddt.c'
$claimed = @($x360c | Where-Object { $want.X360 -contains $_ })
if ($claimed.Count -ne 19) { $fail += "x360c ids with a row in rdcupddt.c: $($claimed.Count), not 19" }

if ($fail.Count) {
    $fail | ForEach-Object { Write-Output "FAIL $_" }
    exit 1
}
Write-Output "PASS check-padinf: rdcupad9 $($want.X360.Count)+$($want.X360W.Count)+$($want.GIP.Count), rdcupad2 the same, rdcupadx $($want.GIP.Count) x2 ids; x360c's 25 as rdcupddt.c has them, $($claimed.Count) claimed, $(25 - $claimed.Count) with no row in no INF"
exit 0
