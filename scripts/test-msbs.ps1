# test-msbs.ps1 - host tests and altered copies of one served INT 13h call,
# record 0049. Four build legs; each altered copy must build and fail.
#
#   powershell -NoProfile -ExecutionPolicy Bypass -File scripts\test-msbs.ps1
#       [-NoMutants] [-AlterJobs <n>] [-Rebuild] [-Out <dir>]
#
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
[CmdletBinding()]
param(
    [switch]$Rebuild, # This suite always rebuilds.
    [switch]$NoMutants,
    [string]$Out = "",
    [int]$AlterJobs = 0
)

$ErrorActionPreference = "Stop"
Set-StrictMode -Version 2.0
$Root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot "..")).Path
. (Join-Path $PSScriptRoot "host-test-manifest.ps1")
# The altered copies run on -AlterJobs workers (altpar.ps1): half the processors, at most 4, when not given; 1 runs them one after another.
. (Join-Path $PSScriptRoot "altpar.ps1")
$AltJobs = Get-AlterJobs $AlterJobs
# Kits: RDCU_MSVC6 and WATCOM win when set; else tools\MSVC600 or tools\msvc6, and tools\watcom.
if (-not $env:RDCU_MSVC6) { foreach ($kitName in @("MSVC600", "msvc6")) { $kitDir = Join-Path $Root "tools\$kitName"; if (Test-Path -LiteralPath (Join-Path $kitDir "VC98\BIN\CL.EXE")) { $env:RDCU_MSVC6 = $kitDir; break } } }
if (-not $env:WATCOM) { $kitDir = Join-Path $Root "tools\watcom"; if (Test-Path -LiteralPath $kitDir) { $env:WATCOM = $kitDir } }
# RDCU_WDK71 wins when set; else tools\WinDDK71 (the amd64 legs run without an environment variable).
if (-not $env:RDCU_WDK71) { $kitDir = Join-Path $Root "tools\WinDDK71"; if (Test-Path -LiteralPath (Join-Path $kitDir "bin\x86\amd64\cl.exe")) { $env:RDCU_WDK71 = $kitDir } }
if ($Out -eq "") { $Out = Join-Path $Root "out\msbs-test" }
# A full path: the altered copies run in working folders of their own (altpar.ps1).
$Out = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Out)
$Storage = Join-Path $Root "src\basic\storage"
$Test = Join-Path $Root "tests\host\rdcumsbs.c"
$Units = @{ "rdcumsbs.c" = $Storage; "rdcumsbi.c" = $Storage }

$m = $env:RDCU_MSVC6
if (-not $m) { Write-Host "test-msbs.ps1: RDCU_MSVC6 not set"; exit 1 }
if (-not (Test-Path -LiteralPath "$m\VC98\BIN\CL.EXE")) { Write-Host "test-msbs.ps1: no MSVC 6.0 at $m"; exit 1 }

# Each altered copy changes one answer or address rule.
$Mutants = @(
    @{ Name = "init-last"; Old = "S->Last[i] = 0;"; New = "S->Last[i] = 1;" },
    @{ Name = "init-gone"; Old = "S->Gone[i] = 0;"; New = "S->Gone[i] = 1;" },
    @{ Name = "drive-limit"; Old = "Drive >= RDCUMS_BS_DRIVES"; New = "Drive > RDCUMS_BS_DRIVES" },
    @{ Name = "nested"; Old = "int busy = Nested != 0;"; New = "int busy = Nested == 0;" },
    @{ Name = "prepare-nested"; Old = "if (!busy)"; New = "if (busy)" },
    @{ Name = "prepare-drive"; Old = "O->Prepare(O->Context, Drive)"; New = "O->Prepare(O->Context, 0)" },
    @{ Name = "prepare-gone"; Old = "prep == RDCUMS_BS_GONE"; New = "prep == 9U" },
    @{ Name = "prepare-busy"; Old = "prep == RDCUMS_BS_BUSY"; New = "prep == 9U" },
    @{ Name = "gone-latch"; Old = "S->Gone[Drive] = 1;`r`n        } else"; New = "S->Gone[Drive] = 0;`r`n        } else" },
    @{ Name = "gone-input"; Old = "busy, S->Gone[Drive],"; New = "busy, 0," },
    @{ Name = "last-input"; Old = "Bi, S->Last[Drive],"; New = "Bi, 0," },
    @{ Name = "bounce-exact"; Old = "> O->BounceBytes"; New = ">= O->BounceBytes" },
    @{ Name = "bounce-limit"; Old = "> O->BounceBytes"; New = "> O->BounceBytes + 1UL" },
    @{ Name = "bounce-refusal"; Old = "result = a.Kind == RDCUMS_BI_WRITE ? RDCUMS_BI_WRITE_FAILED : RDCUMS_BI_READ_FAILED;`r`n        } else"; New = "result = RDCUMS_BI_OK;`r`n        } else" },
    @{ Name = "source-kind"; Old = "a.Kind == RDCUMS_BI_WRITE &&"; New = "a.Kind == RDCUMS_BI_READ &&" },
    @{ Name = "source-fault"; Old = "!O->Mem.Read"; New = "O->Mem.Read" },
    @{ Name = "source-count"; Old = "O->Bounce, a.Count * 512U"; New = "O->Bounce, a.Count * 256U" },
    @{ Name = "source-refusal"; Old = "result = RDCUMS_BI_WRITE_FAILED;"; New = "result = RDCUMS_BI_OK;" },
    @{ Name = "io-after-refusal"; Old = "if (result == RDCUMS_BI_OK)"; New = "if (result != 99U)" },
    @{ Name = "io-drive"; Old = "O->Io(O->Context, Drive,"; New = "O->Io(O->Context, 0," },
    @{ Name = "io-kind"; Old = "Drive, a.Kind, a.LbaLow"; New = "Drive, RDCUMS_BI_READ, a.LbaLow" },
    @{ Name = "io-lba"; Old = "a.LbaLow, a.LbaHigh,"; New = "a.LbaLow + 1UL, a.LbaHigh," },
    @{ Name = "io-high"; Old = "a.LbaLow, a.LbaHigh,"; New = "a.LbaLow, 1UL," },
    @{ Name = "io-count"; Old = "a.LbaHigh, a.Count, &done"; New = "a.LbaHigh, a.Count - 1U, &done" },
    @{ Name = "done-clamp"; Old = "if (done > a.Count)"; New = "if (done < a.Count)" },
    @{ Name = "io-gone"; Old = "io == RDCUMS_BS_IO_GONE"; New = "io == 9U" },
    @{ Name = "io-gone-latch"; Old = "S->Gone[Drive] = 1;`r`n                (void)"; New = "S->Gone[Drive] = 0;`r`n                (void)" },
    @{ Name = "gone-count"; Old = "&O->Mem, done, RDCUMS_BI_READ_FAILED"; New = "&O->Mem, 0, RDCUMS_BI_READ_FAILED" },
    @{ Name = "gone-ah"; Old = "| 0x8000U"; New = "| 0xAA00U" },
    @{ Name = "gone-carry"; Old = "R->Flags | 1U"; New = "R->Flags & 0xFFFEU" },
    @{ Name = "gone-last"; Old = "S->Last[Drive] = status;"; New = "S->Last[Drive] = 0;" },
    @{ Name = "io-error"; Old = "io != RDCUMS_BS_IO_OK"; New = "io == RDCUMS_BS_IO_OK" },
    @{ Name = "io-error-refusal"; Old = "result = a.Kind == RDCUMS_BI_WRITE ? RDCUMS_BI_WRITE_FAILED : RDCUMS_BI_READ_FAILED;`r`n            }"; New = "result = RDCUMS_BI_OK;`r`n            }" },
    @{ Name = "destination-kind"; Old = "a.Kind == RDCUMS_BI_READ && done"; New = "a.Kind == RDCUMS_BI_WRITE && done" },
    @{ Name = "destination-count"; Old = "O->Bounce, done * 512U"; New = "O->Bounce, a.Count * 512U" },
    @{ Name = "destination-fault"; Old = "!O->Mem.Write"; New = "O->Mem.Write" },
    @{ Name = "destination-done"; Old = "done = 0;`r`n            }"; New = "done = a.Count;`r`n            }" },
    @{ Name = "completion-done"; Old = "&O->Mem, done, result"; New = "&O->Mem, 0, result" },
    @{ Name = "completion-result"; Old = "&O->Mem, done, result"; New = "&O->Mem, done, RDCUMS_BI_OK" },
    @{ Name = "last-store"; Old = "S->Last[Drive] = status & 0xFFU;"; New = "S->Last[Drive] = 0;" },
    @{ Name = "return-status"; Old = "return status & 0xFFU;"; New = "return 0;" }
)
foreach ($mu in $Mutants) { $mu.File = "rdcumsbs.c" }
function Invoke-Quiet {
    # Runs a script block with errors of native programs not stopping the run.
    param([scriptblock]$Block)
    $old = $ErrorActionPreference
    $ErrorActionPreference = "Continue"
    try { & $Block } finally { $ErrorActionPreference = $old }
}

function Build-One {
    # The test with the units of the tree, or, where $From holds a copy of
    # one, that copy in its place; the image or "".
    param([string]$Dir, [string]$Tool, [string[]]$Opt, [string]$From = "")
    New-Item -ItemType Directory -Force -Path $Dir | Out-Null
    $exe = Join-Path $Dir "rdcumsbs.exe"
    $log = Join-Path $Dir "rdcumsbs.build.log"
    if (Test-Path -LiteralPath $exe) { Remove-Item -LiteralPath $exe -Force }
    $testCopy = Join-Path $Dir "test.c"
    [IO.File]::WriteAllText($testCopy, [IO.File]::ReadAllText($Test), [Text.Encoding]::ASCII)
    $srcs = @($testCopy)
    foreach ($u in $Units.Keys) {
        if ($From -ne "" -and (Test-Path -LiteralPath (Join-Path $From $u))) { $srcs += (Join-Path $From $u) } else { $srcs += (Join-Path $Units[$u] $u) }
    }
    $incs = @("$Root\tests\host", $Storage)
    if ($Tool -eq "ow") {
        $code = Invoke-Quiet { Invoke-HostTestWcl $exe -zq -w3 -we -bt=nt @Opt @($incs | ForEach-Object { "-i=$_" }) "-fe=$exe" "-fo=$Dir\" @srcs *> $log; $LASTEXITCODE }
    } else {
        $code = Invoke-Quiet { Invoke-HostTestCl $exe /nologo /W4 /WX @Opt @($incs | ForEach-Object { "/I$_" }) "/Fe$exe" "/Fo$Dir\" @srcs *> $log; if ($LASTEXITCODE -ne 0 -and (Test-CompilerFault $log)) { Write-Host ("{0}: compiler fault ({1}), built once more" -f $log, (Get-CompilerFault $log)); Invoke-HostTestCl $exe /nologo /W4 /WX @Opt @($incs | ForEach-Object { "/I$_" }) "/Fe$exe" "/Fo$Dir\" @srcs *> $log }; $LASTEXITCODE }
    }
    if ($code -ne 0 -or -not (Test-Path -LiteralPath $exe) -or
        (Select-String -LiteralPath $log -Pattern "warning|Warning!" -Quiet)) {
        Get-Content -LiteralPath $log | Select-Object -First 15 | ForEach-Object { Write-Host "   $_" }
        return ""
    }
    return $exe
}

function Run-One {
    param([string]$Exe)
    $stdout = $Exe + ".run.log"
    $stderr = $Exe + ".err.log"
    Assert-HostTestManifest $Exe
    $p = Start-AltParProgram -FilePath $Exe -Out $stdout -Err $stderr
    try {
        if (-not $p.WaitForExit(10000)) {
            $p.Kill()
            $p.WaitForExit()
            Complete-AltParProgram $p
            return @{ Code = 1; Text = @("test did not finish") }
        }
        Complete-AltParProgram $p
        return @{ Code = $p.ExitCode; Text = @(Get-Content -LiteralPath $stdout) + @(Get-Content -LiteralPath $stderr) }
    } finally { $p.Dispose() }
}

function Run-Leg {
    param([string]$Name, [string]$Tool, [string[]]$Opt)
    $exe = Build-One (Join-Path $Out $Name) $Tool $Opt
    if ($exe -eq "") { Write-Host "$Name`: BUILD FAILED"; return $false }
    $r = Run-One $exe
    $fails = @($r.Text | Where-Object { $_ -match "^FAIL: " })
    $last = if ($r.Text.Count -gt 0) { $r.Text[$r.Text.Count - 1] } else { "" }
    foreach ($f in $fails) { Write-Host "   $f" }
    Write-Host "$Name`: exit $($r.Code), $last"
    return ($r.Code -eq 0 -and $last -match "^rdcumsbs: \d+ checks, 0 failures$")
}

$bad = $false
$oldEnv = @{}
foreach ($k in @("PATH", "INCLUDE", "LIB", "LIBPATH", "CL", "_CL_", "LINK", "_LINK_", "WCL386", "WCC386", "WLINK")) { $oldEnv[$k] = [Environment]::GetEnvironmentVariable($k) }
try {
    foreach ($k in @("LIBPATH", "CL", "_CL_", "LINK", "_LINK_", "WCL386", "WCC386", "WLINK")) { [Environment]::SetEnvironmentVariable($k, $null) }
    $env:PATH = "$m\VC98\BIN;$m\Common\MSDev98\Bin;$($oldEnv['PATH'])"
    $env:INCLUDE = "$m\VC98\INCLUDE"
    $env:LIB = "$m\VC98\LIB"
    $legs = @(@{ Name = "msvc6-c"; Opt = @("/MD", "/Za", "/Od") }, @{ Name = "msvc6-o2"; Opt = @("/MD", "/Za", "/O2") })
    foreach ($l in $legs) { if (-not (Run-Leg $l.Name "cl" $l.Opt)) { $bad = $true } }

    $baseExe = Join-Path $Out "msvc6-c\rdcumsbs.exe"
    $baseline = @{}
    if (Test-Path -LiteralPath $baseExe) {
        $baseRun = Run-One $baseExe
        foreach ($line in $baseRun.Text) {
            if ($line -match "^FAIL: ") {
                if (-not $baseline.ContainsKey($line)) { $baseline[$line] = 0 }
                $baseline[$line]++
            }
        }
    }
    if (-not $NoMutants -and (Test-Path -LiteralPath $baseExe)) {
        # Each copy's verdict: "caught", else what went wrong (altpar.ps1).
        $verdicts = Invoke-AlteredCopies -Items $Mutants -Jobs $AltJobs -WorkDir (Join-Path $Out "altpar") -Body {
            param($mu)
            $text = [System.IO.File]::ReadAllText((Join-Path $Units[$mu.File] $mu.File))
            $at = $text.IndexOf($mu.Old, [System.StringComparison]::Ordinal)
            if ($at -lt 0) { Write-Host "altered copy $($mu.Name): its fragment is not in $($mu.File)"; return "not applied" }
            if ($text.IndexOf($mu.Old, $at + 1, [System.StringComparison]::Ordinal) -ge 0) { Write-Host "altered copy $($mu.Name): its fragment is in $($mu.File) more than once"; return "not applied" }
            $dir = Join-Path $Out ("mutant-" + $mu.Name)
            New-Item -ItemType Directory -Force -Path $dir | Out-Null
            [System.IO.File]::WriteAllText((Join-Path $dir $mu.File), $text.Substring(0, $at) + $mu.New + $text.Substring($at + $mu.Old.Length), (New-Object System.Text.ASCIIEncoding))
            $exe = Build-One $dir "cl" @("/MD", "/Za", "/Od") $dir
            if ($exe -eq "") { Write-Host "altered copy $($mu.Name): BUILD FAILED"; return "build failed" }
            $r = Run-One $exe
            # A copy must add a failed check beyond the unaltered run.
            # Existing failures never count as catching an altered copy.
            $said = @{}
            $extra = $false
            foreach ($line in $r.Text) {
                if ($line -match "^FAIL: ") {
                    if (-not $said.ContainsKey($line)) { $said[$line] = 0 }
                    $said[$line]++
                    if (-not $baseline.ContainsKey($line) -or $said[$line] -gt $baseline[$line]) { $extra = $true }
                }
            }
            if ($r.Code -ge 0 -and ($r.Code -eq 0 -or -not $extra)) { Write-Host "altered copy $($mu.Name): NOT CAUGHT"; return "not caught" }
            return "caught"
        }
        $caught = @($verdicts | Where-Object { $_ -eq "caught" }).Count
        if ($caught -ne $Mutants.Count) { $bad = $true }
        Write-Host "altered copies: $caught of $($Mutants.Count) caught"
    }

    if (-not $env:WATCOM) {
        Write-Host "ow: NOT RUN (WATCOM)"
    } else {
        $bin = Join-Path $env:WATCOM "binnt64"
        if (-not (Test-Path -LiteralPath (Join-Path $bin "wcl386.exe"))) { $bin = Join-Path $env:WATCOM "binnt" }
        $env:PATH = "$bin;$($env:WATCOM)\binw;$($oldEnv['PATH'])"
        $env:INCLUDE = "$($env:WATCOM)\h;$($env:WATCOM)\h\nt"
        $env:LIB = $null
        if (-not (Run-Leg "ow" "ow" @("-ox"))) { $bad = $true }
    }

    $w = $env:RDCU_WDK71
    if (-not $w -or -not (Test-Path -LiteralPath "$w\bin\x86\amd64\cl.exe")) {
        Write-Host "wdk71-amd64: NOT RUN (RDCU_WDK71, tools\WinDDK71)"
    } else {
        $env:PATH = "$w\bin\x86\amd64;$w\bin\x86;$($oldEnv['PATH'])"
        $env:INCLUDE = "$w\inc\crt;$w\inc\api"
        $env:LIB = "$w\lib\crt\amd64;$w\lib\win7\amd64"
        if (-not (Run-Leg "wdk71-amd64" "cl" @("/MT", "/O2"))) { $bad = $true }
    }
} finally {
    foreach ($k in $oldEnv.Keys) { [Environment]::SetEnvironmentVariable($k, $oldEnv[$k]) }
}

if ($bad) { exit 1 }
exit 0
