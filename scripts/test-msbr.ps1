# Host and artifact checks for design record 0049, section 14.
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
[CmdletBinding()]
param([string]$Out = "")

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version 2.0
$Root = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
. (Join-Path $PSScriptRoot 'msboot-receipt.ps1')
if (!$Out) { $Out = Join-Path $Root 'out/msbr-test' }
New-Item -ItemType Directory -Force -Path $Out | Out-Null
$Out = (Resolve-Path -LiteralPath $Out).Path

if (-not $env:RDCU_MSVC6) { foreach ($kitName in @("MSVC600", "msvc6")) { $kitDir = Join-Path $Root "tools\$kitName"; if (Test-Path -LiteralPath (Join-Path $kitDir "VC98\BIN\CL.EXE")) { $env:RDCU_MSVC6 = $kitDir; break } } }
if (-not $env:WATCOM) { $kitDir = Join-Path $Root "tools\watcom"; if (Test-Path -LiteralPath $kitDir) { $env:WATCOM = $kitDir } }

$m = $env:RDCU_MSVC6
$w = $env:WATCOM
$ow = "$w/binnt64"
if (!(Test-Path "$ow/wcl386.exe")) { $ow = "$w/binnt" }
if (!$m -or !$w -or !(Test-Path "$m/VC98/BIN/CL.EXE") -or !(Test-Path "$ow/wcl386.exe")) {
    throw 'The MSVC 6.0 and Open Watcom kits are required'
}

$storage = Join-Path $Root 'src/basic/storage'
$inc = Join-Path $Root 'src/include'
$common = Join-Path $Root 'src/common'
$planner = "$storage/rdcumsip.c"
$commands = "$common/rdcuscmd.c"
$source = Join-Path $storage 'rdcumsbr.c'
$test = Join-Path $Root 'tests/host/rdcumsrt.c'
$base = [IO.File]::ReadAllText($source)
$alterations = @(
    @{ Old = 'RdcuMsIpNextDirect(Ior, 512, MaxXfer, &cur, &piece)'; New = 'RdcuMsIpNext(Ior, 512, MaxXfer, &cur, &piece)' },
    @{ Old = 'RdcuMsBrLine(&Route->Match, RDCUMS_BR_LATE_DRAINED, Out);'; New = 'RdcuMsBrLine(&Route->Match, RDCUMS_BR_HANDED_BACK, Out);' },
    @{ Old = 'if (!RdcuMsBrFlush(Route, Service, Context))'; New = 'if (RdcuMsBrFlush(Route, Service, Context) && Route->Failed)' },
    @{ Old = 'Route->Pending != 0 || !RdcuMsBrDrain(Route, 1)'; New = '!RdcuMsBrDrain(Route, 1)' },
    @{ Old = 'request.LbaHigh = Ior->StartHigh + (request.LbaLow < Ior->StartLow);'; New = 'request.LbaHigh = Ior->StartHigh;' },
    @{ Old = 'request.Operation = Ior->Func == RDCUMS_IP_WRITE ? RDCU_MSBV_WRITE : RDCU_MSBV_READ;'; New = 'request.Operation = RDCU_MSBV_WRITE;' },
    @{ Old = 'request.Buffer == NULL || Service(Context, &request) != RDCU_MSBV_ACCEPTED'; New = 'request.Buffer == NULL || Service(Context, &request) == RDCU_MSBV_NOT_OURS' },
    @{ Old = 'Logical != Physical'; New = 'Logical != NULL' },
    @{ Old = 'Owner == Physical'; New = 'Owner != NULL' },
    @{ Old = 'Drive == Designator'; New = 'Designator < 26' },
    @{ Old = '!Close(Context) || !RdcuMsBrResume'; New = 'Close(Context) || !RdcuMsBrResume' },
    @{ Old = 'Open(Context, &Route->Match) && RdcuMsBrResume'; New = 'Open(Context, &Route->Match) || RdcuMsBrResume' },
    @{ Old = 'link->Version != RDCU_MSBV_VERSION'; New = 'link->Version == 0' },
    @{ Old = 'link->Size != RDCU_MSBV_LINK_SIZE'; New = 'link->Size < 2' },
    @{ Old = '(link->Capabilities & RDCU_MSBV_BOOT_CAPS) != RDCU_MSBV_BOOT_CAPS'; New = 'link->Capabilities == 0' },
    @{ Old = 'Letter != Route->Match.Letter'; New = 'Letter == 0' },
    @{ Old = 'match.Serial != Pdo->Serial'; New = 'match.Serial == 0' },
    @{ Old = 'Route->State != RDCUMS_BR_DRAINING || Route->Pending != 0'; New = 'Route->State != RDCUMS_BR_DRAINING' },
    @{ Old = 'answer == RDCU_MSBV_REFUSED'; New = 'answer == RDCU_MSBV_NOT_OURS' },
    @{ Old = 'answer != RDCU_MSBV_ACCEPTED || service == NULL'; New = 'answer != RDCU_MSBV_ACCEPTED' },
    @{ Old = 'Link->CriticalExit(&Route->Match) != RDCU_MSBV_ACCEPTED'; New = 'Link->CriticalExit(&Route->Match) == RDCU_MSBV_NOT_OURS' },
    @{ Old = 'Route->State = RDCUMS_BR_DONE;'; New = 'Route->State = RDCUMS_BR_FINAL;' },
    @{ Old = 'return RDCU_MSBV_NOT_OURS;'; New = 'return RDCU_MSBV_REFUSED;' }
)

$oldPath = $env:PATH
Push-Location $Out
try {
    foreach ($tool in @('msvc6','ow')) {
        $dir = Join-Path $Out $tool
        New-Item -ItemType Directory -Force -Path $dir | Out-Null
        $index = 0
        foreach ($variant in @($null) + $alterations) {
            $index++
            $copy = Join-Path $dir 'rdcumsbr.c'
            $exe = Join-Path $dir 'rdcumsbr.exe'
            if (Test-Path -LiteralPath $exe) { Remove-Item -LiteralPath $exe }
            $unit = $source
            if ($null -ne $variant) {
                $pieces = $base.Split([string[]]@($variant.Old), [StringSplitOptions]::None)
                if ($pieces.Length -ne 2) { throw "Altered copy $index did not change exactly one site" }
                [IO.File]::WriteAllText($copy, ($pieces -join $variant.New), [Text.Encoding]::ASCII)
                $unit = $copy
            }
            if ($tool -eq 'msvc6') {
                $env:PATH = "$m/VC98/BIN;$m/Common/MSDev98/Bin;$oldPath"
                $env:INCLUDE = "$m/VC98/INCLUDE"
                $env:LIB = "$m/VC98/LIB"
                & cl.exe /nologo /W4 /WX /Za /MD "/I$inc" "/I$storage" "/I$common" "/Fo$dir\" "/Fe$exe" $unit $test $planner $commands
            } else {
                $env:PATH = "$ow;$w/binw;$oldPath"
                $env:INCLUDE = "$w/h;$w/h/nt"
                $env:LIB = $null
                & wcl386.exe -zq -w3 -we -bt=nt "-i=$inc" "-i=$storage" "-i=$common" "-fo=$dir\" "-fe=$exe" $unit $test $planner $commands
            }
            if ($LASTEXITCODE -ne 0 -or !(Test-Path -LiteralPath $exe)) { throw "$tool variant $index failed to build" }
            $lines = @(& $exe)
            if ($null -eq $variant) {
                if ($LASTEXITCODE -ne 0 -or $lines[-1] -notmatch '^rdcumsbr: [0-9]+ checks, 0 failures$') {
                    $lines | Write-Host
                    throw "$tool host checks failed"
                }
                Write-Host "${tool}: $($lines[-1])"
            } elseif ($LASTEXITCODE -ne 1 -or !($lines | Where-Object { $_ -match '^FAIL at ' })) {
                throw "$tool altered copy $index escaped"
            }
        }
        Write-Host "${tool}: $($alterations.Count) altered copies caught"
    }
} finally {
    Pop-Location
}

function Must-Reject([scriptblock]$Body) {
    try { & $Body | Out-Null } catch { return }
    throw 'An altered artifact or receipt was accepted'
}

$dir = Join-Path $Out 'receipt'
New-Item -ItemType Directory -Force -Path $dir | Out-Null
$sys = Join-Path $dir 'RDCUMSC.SYS'
$pdr = Join-Path $dir 'RDCUMSIO.PDR'
$inf = Join-Path $dir 'RDCUMSIO.INF'
$mf = Join-Path $dir 'RDCUMSBT.TXT'
$a = [byte[]]([Text.Encoding]::ASCII.GetBytes('RDCU9XFD') + @(28,0,0,0,1,0,0,0,1,0,0,0,0,0,0,0,0,0,0,0))
$b = [byte[]]$a.Clone()
$b[16] = 2
[IO.File]::WriteAllBytes($sys, $a)
[IO.File]::WriteAllBytes($pdr, $b)
[IO.File]::WriteAllBytes($inf, [byte[]]@(49))
[IO.File]::WriteAllBytes((Join-Path $dir 'RDCUMSC.INF'), [byte[]]@(50))
$pin = '0123456789abcdef0123456789abcdef01234567'
$receipt = Get-MsBootReceipt $dir $pin
[IO.File]::WriteAllText($mf, $receipt, [Text.Encoding]::ASCII)
Confirm-MsBootReceipt $dir $pin
Must-Reject { Read-MsBootDescriptor ([byte[]]@(0)) 1 }
Must-Reject { Read-MsBootDescriptor ([byte[]]$a[0..26]) 1 }
Must-Reject { Read-MsBootDescriptor ([byte[]]($a + $a)) 1 }
Must-Reject { Read-MsBootDescriptor $b 1 }
$wrong = [byte[]]$a.Clone()
$wrong[12] = 2
Must-Reject { Read-MsBootDescriptor $wrong 1 }
$b[24] = 1
[IO.File]::WriteAllBytes($pdr, $b)
Must-Reject { Confirm-MsBootReceipt $dir $pin }
$b[24] = 0
[IO.File]::WriteAllBytes($pdr, $b)
Must-Reject { Confirm-MsBootReceipt $dir ('f' * 40) }
[IO.File]::WriteAllBytes($inf, [byte[]]@(51))
Must-Reject { Confirm-MsBootReceipt $dir $pin }
[IO.File]::WriteAllBytes($inf, [byte[]]@(49))
[IO.File]::WriteAllBytes($sys, [byte[]]($a + @(0)))
Must-Reject { Confirm-MsBootReceipt $dir $pin }
[IO.File]::WriteAllBytes($sys, $a)
[IO.File]::WriteAllText($mf, $receipt.Replace("`r`n", "`n"), [Text.Encoding]::ASCII)
Must-Reject { Confirm-MsBootReceipt $dir $pin }
[IO.File]::WriteAllText($mf, $receipt, [Text.Encoding]::ASCII)
Confirm-MsBootReceipt $dir $pin
$a[20] = $a[24] = $b[20] = $b[24] = 1
[IO.File]::WriteAllBytes($sys, $a)
[IO.File]::WriteAllBytes($pdr, $b)
$one = Get-MsBootReceipt $dir $pin
if (-not $one.Contains("`r`nBRIDGE 1`r`nHANDOFF 1`r`n")) { throw 'Expected version one capabilities' }
[IO.File]::WriteAllText($mf, $one, [Text.Encoding]::ASCII)
Confirm-MsBootReceipt $dir $pin
$b[20] = 0
[IO.File]::WriteAllBytes($pdr, $b)
Must-Reject { Get-MsBootReceipt $dir $pin }
$wrong = [byte[]]$a.Clone()
$wrong[20] = 2
Must-Reject { Read-MsBootDescriptor $wrong 1 }
$wrong[20] = 1
$wrong[24] = 2
Must-Reject { Read-MsBootDescriptor $wrong 1 }
Write-Host 'Receipt: 3 matched reads, 13 altered copies caught'
