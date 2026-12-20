# test-prnmon.ps1 - the host test of the printer port monitor's part with no
# system header (src\class\printer; design record 0040, section 4.2)
# built and run with the project's compilers on the build host (Windows), as
# console programs with each compiler's own C library (a host test is not
# driver code):
#
#   msvc6     MSVC 6.0 (RDCU_MSVC6), x86
#   ow        Open Watcom 2's wcl386 -we (WATCOM), x86
#
#   powershell -NoProfile -ExecutionPolicy Bypass -File scripts\test-prnmon.ps1
#       [-Compiler msvc6,ow] [-Out <dir>] [-Rebuild] [-NoMutants] [-AlterJobs <n>]
#
# The test: tests\host\rdcuprmt.c, the port set, the write limit from the
# spooler's two timeouts and the error a short write reports, linked with
# src\class\printer\rdcuprmp.c and the printer core's pure part
# rdcuprco.c. No seam and no header of the contract: the part has no header
# of any system. Then the mutants: copies of rdcuprmp.c each with one rule
# broken (the retry unit boundaries, the defaults, the error mapping, the
# port set's bits and its count), each built and run, and caught when the
# test fails. The monitor's Windows part, rdcuprmn.c, is not run here: it
# needs the spooler; scripts\build-prnmon.ps1 builds it.
#
# Exit 0 when the test built without a warning and passed, and every mutant
# was caught; 1 otherwise.
#
# Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.

[CmdletBinding()]
param(
    [ValidateSet("msvc6", "ow")]
    [string[]]$Compiler = @("msvc6", "ow"),
    [switch]$Rebuild,
    [string]$Out = "",
    [switch]$NoMutants,
    [int]$AlterJobs = 0,
    [ValidateRange(1, 2000000)][int]$TimeoutSec = 300,
    [ValidateRange(0, 2000000)][int]$MutantTimeoutSec = 0
)

$ErrorActionPreference = "Stop"
Set-StrictMode -Version 2.0
$Root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot "..")).Path
. (Join-Path $PSScriptRoot "host-test-manifest.ps1")
# The altered copies run on -AlterJobs workers (altpar.ps1): half the processors, at most 4, when not given; 1 runs them one after another.
. (Join-Path $PSScriptRoot "altpar.ps1")
$HostSuiteTimes = @{}
$HostSuiteCopy = $null
$AltJobs = Get-AlterJobs $AlterJobs
# Kits: RDCU_MSVC6 and WATCOM win when set; else tools\MSVC600 or tools\msvc6, and tools\watcom.
if (-not $env:RDCU_MSVC6) { foreach ($kitName in @("MSVC600", "msvc6")) { $kitDir = Join-Path $Root "tools\$kitName"; if (Test-Path -LiteralPath (Join-Path $kitDir "VC98\BIN\CL.EXE")) { $env:RDCU_MSVC6 = $kitDir; break } } }
if (-not $env:WATCOM) { $kitDir = Join-Path $Root "tools\watcom"; if (Test-Path -LiteralPath $kitDir) { $env:WATCOM = $kitDir } }
. (Join-Path $PSScriptRoot "testcache.ps1")
. (Join-Path $PSScriptRoot "review.ps1")
$Compiler = Select-ReviewCompiler $Compiler $PSBoundParameters.ContainsKey("Compiler")
if ($Out -eq "") { $Out = Join-Path $Root "out\prnmon-test" }
$Out = Resolve-HostTestOut $Out

$Printer = "$Root\src\class\printer"
$Tests = @{
    "rdcuprgp" = @("$Root\tests\host\rdcuprgp.c")
    "rdcuprgt" = @("$Root\tests\host\rdcuprgt.c", "$Printer\rdcuprgw.c", "$Printer\rdcuprco.c")
    "rdcuprmt" = @("$Root\tests\host\rdcuprmt.c", "$Printer\rdcuprmp.c", "$Printer\rdcuprco.c")
}

$NL = "`r`n"
# Each mutant: the file, a name, the rule it breaks, and its edits
# (fragment, replacement) of that file.
$Mutants = @(
    @{ File = "rdcuprmp"; Name = "retry-3600"; Rule = "3600 read as ms, not seconds";
       Edits = @(, @("    if (v <= RDCUPM_TIMEOUT_MAX_MS / 1000)", "    if (v < RDCUPM_TIMEOUT_MAX_MS / 1000)")) },
    @{ File = "rdcuprmp"; Name = "retry-unit"; Rule = "999999 read as the larger unit";
       Edits = @(, @("    else if (v < 1000000)", "    else if (v < 100000)")) },
    @{ File = "rdcuprmp"; Name = "read-default"; Rule = "the read default not 1000 ms";
       Edits = @(, @("    return ctoReadMs ? ctoReadMs : RDCUPM_READ_DEFAULT_MS;", "    return ctoReadMs ? ctoReadMs : 1001UL;")) },
    @{ File = "rdcuprmp"; Name = "write-default"; Rule = "the write default not 45 s";
       Edits = @(, @("    return RDCUPM_WRITE_DEFAULT_MS;", "    return 45001UL;")) },
    @{ File = "rdcuprmp"; Name = "error-swapped"; Rule = "paper reported as not ready";
       Edits = @(, @("    return coreStatus == RDCUPR_ERR_PAPER ? RDCUPM_ERR_PAPER : RDCUPM_ERR_NOT_READY;",
                     "    return coreStatus == RDCUPR_ERR_PAPER ? RDCUPM_ERR_NOT_READY : RDCUPM_ERR_PAPER;")) },
    @{ File = "rdcuprmp"; Name = "port-bit-one-off"; Rule = "port n in bit n-1 of byte n-1";
       Edits = @(, @("        used[n >> 3] |= (unsigned char)(1u << (n & 7));", "        used[(n - 1) >> 3] |= (unsigned char)(1u << (n & 7));")) },
    @{ File = "rdcuprmp"; Name = "mark-out-of-range"; Rule = "port 0 and 65 marked";
       Edits = @(, @("    return n >= 1 && n <= RDCUPR_PORT_MAX;", "    return n <= RDCUPR_PORT_MAX;")) },
    @{ File = "rdcuprmp"; Name = "count-short"; Rule = "the last port not counted";
       Edits = @(, @("    for (n = 1; n <= RDCUPR_PORT_MAX; n++)$NL        if (RdcuPmUsed(used, n))",
                     "    for (n = 1; n < RDCUPR_PORT_MAX; n++)$NL        if (RdcuPmUsed(used, n))")) }
)

$bad = $false
foreach ($c in $Compiler) {
    $dir = Join-Path $Out $c
    New-Item -ItemType Directory -Force -Path $dir | Out-Null
    $oldPath = $env:PATH
    $oldInc = $env:INCLUDE
    $oldLib = $env:LIB
    try {
        if ($c -eq "msvc6") {
            if (-not $env:RDCU_MSVC6) { Write-Host "$c`: RDCU_MSVC6 not set"; $bad = $true; continue }
            $m = $env:RDCU_MSVC6
            $env:PATH = "$m\VC98\BIN;$m\Common\MSDev98\Bin;$oldPath"
            $env:INCLUDE = "$m\VC98\INCLUDE"
            $env:LIB = "$m\VC98\LIB"
            $kitDirs = @("$m\VC98\BIN", "$m\Common\MSDev98\Bin")
            $mi = @("-I$Printer")
        } else {
            if (-not $env:WATCOM) { Write-Host "$c`: WATCOM not set"; $bad = $true; continue }
            $bin = Join-Path $env:WATCOM "binnt64"
            if (-not (Test-Path -LiteralPath (Join-Path $bin "wcl386.exe"))) { $bin = Join-Path $env:WATCOM "binnt" }
            $env:PATH = "$bin;$oldPath"
            $env:INCLUDE = "$($env:WATCOM)\h;$($env:WATCOM)\h\nt"
            $env:LIB = ""
            $kitDirs = @($bin)
            $mi = @("-i=$Printer")
        }
        foreach ($t in $Tests.Keys) {
            $exe = Join-Path $dir "$t.exe"
            $log = Join-Path $dir "$t.build.log"
            $srcs = $Tests[$t]
            $inc = @($Printer)
            if ($t -eq "rdcuprgt" -or $t -eq "rdcuprgp") { $inc = @("$Root\tests\host\prngw") + $inc }
            $since = [DateTime]::UtcNow
            $built = 0
            try {
                $ErrorActionPreference = "Continue"
                if ($c -eq "msvc6") {
                    $i = @($inc | ForEach-Object { "-I$_" })
                    $stamp = Get-TestStamp "cl.exe" (@($srcs) + $HostTestManifestInputs) $inc "-nologo -W3 /WX $($i -join ' ') -Fe$exe -Fo$dir\" -ToolDirs $kitDirs
                    $reuse = Test-TestReuse $exe $stamp $log -Rebuild:$Rebuild -Hold
                    if (-not $reuse) { Invoke-HostTestCl $exe -nologo -W3 /WX @i "-Fe$exe" "-Fo$dir\" @srcs *> $log; if ($LASTEXITCODE -ne 0 -and (Test-CompilerFault $log)) { Write-Host ("{0}: compiler fault ({1}), built once more" -f $log, (Get-CompilerFault $log)); Invoke-HostTestCl $exe -nologo -W3 /WX @i "-Fe$exe" "-Fo$dir\" @srcs *> $log }; $built = $LASTEXITCODE }
                } else {
                    $i = @($inc | ForEach-Object { "-i=$_" })
                    $stamp = Get-TestStamp "wcl386.exe" (@($srcs) + $HostTestManifestInputs) $inc "-zq -w3 -we -bt=nt $($i -join ' ') -fe=$exe -fo=$dir\" -ToolDirs $kitDirs
                    $reuse = Test-TestReuse $exe $stamp $log -Rebuild:$Rebuild -Hold
                    if (-not $reuse) { Invoke-HostTestWcl $exe -zq -w3 -we -bt=nt @i "-fe=$exe" "-fo=$dir\" @srcs *> $log; $built = $LASTEXITCODE }
                }
                $ErrorActionPreference = "Stop"
                $warn = @(Get-Content -LiteralPath $log | Where-Object { $_ -match "warning|Warning!" })
                if ($warn.Count -ne 0) { $built = 1 }
                if (-not $reuse -or $warn.Count -ne 0) { Set-TestStamp $exe $stamp $since $built $log -Hold }
                if ($built -ne 0 -or (-not $reuse -and -not (Test-TestBuilt $exe $since $built))) {
                    Write-Host "$c $t`: BUILD FAILED"
                    Get-Content -LiteralPath $log | Select-Object -First 15 | ForEach-Object { Write-Host "   $_" }
                    $bad = $true
                    continue
                }
                $outText = Invoke-SuiteTestImage $exe 2>&1
                $rc = $LASTEXITCODE
            } finally {
                $ErrorActionPreference = "Stop"
                Exit-TestLock $exe
            }
            $outText | ForEach-Object { Write-Host "   $_" }
            Write-Host ("{0} {1}: exit {2}, {3} build warnings" -f $c, $t, $rc, $warn.Count)
            if ($rc -ne 0) { $bad = $true }
        }
        if (-not $NoMutants) {
            $core = [System.IO.File]::ReadAllText("$Printer\rdcuprmp.c")
            $numbered = @(for ($k = 0; $k -lt $Mutants.Count; $k++) { @{ N = $k + 1; Mu = $Mutants[$k] } })
            # Each copy's verdict: "caught", else what went wrong; each copy is
            # built in a folder of its own (altpar.ps1).
            $verdicts = Invoke-AlteredCopies -Items $numbered -Jobs $AltJobs -WorkDir (Join-Path $dir "altpar") -Body {
                param($it)
                $mu = $it.Mu
                $name = "mutant-{0:d2}-{1}" -f $it.N, $mu.Name
                $text = $core
                $missing = $false
                foreach ($e in $mu.Edits) {
                    if (-not $text.Contains($e[0])) { Write-Host "$c $name`: its fragment is not in rdcuprmp.c"; $missing = $true }
                    else { $text = $text.Replace($e[0], $e[1]) }
                }
                if ($missing) { return "not applied" }
                $mdir = Join-Path $dir $name
                New-Item -ItemType Directory -Force -Path $mdir | Out-Null
                $src = Join-Path $mdir "$name.c"
                [System.IO.File]::WriteAllText($src, $text)
                $exe = Join-Path $mdir "$name.exe"
                $log = Join-Path $mdir "$name.build.log"
                $srcs = @("$Root\tests\host\rdcuprmt.c", $src, "$Printer\rdcuprco.c")
                $ErrorActionPreference = "Continue"
                if ($c -eq "msvc6") {
                    Invoke-HostTestCl $exe -nologo -W3 /WX @mi "-Fe$exe" "-Fo$mdir\" @srcs *> $log; if ($LASTEXITCODE -ne 0 -and (Test-CompilerFault $log)) { Write-Host ("{0}: compiler fault ({1}), built once more" -f $log, (Get-CompilerFault $log)); Invoke-HostTestCl $exe -nologo -W3 /WX @mi "-Fe$exe" "-Fo$mdir\" @srcs *> $log }
                } else {
                    Invoke-HostTestWcl $exe -zq -w3 -we -bt=nt @mi "-fe=$exe" "-fo=$mdir\" @srcs *> $log
                }
                $built = $LASTEXITCODE
                $ErrorActionPreference = "Stop"
                if ($built -ne 0 -or (Select-String -LiteralPath $log -Pattern "warning|Warning!" -Quiet)) {
                    Write-Host "$c $name`: BUILD FAILED ($($mu.Rule))"
                    Get-Content -LiteralPath $log | Select-Object -First 10 | ForEach-Object { Write-Host "   $_" }
                    return "build failed"
                }
                $null = Invoke-SuiteTestImage $exe 2>&1
                $rc = $LASTEXITCODE
                if ($rc -eq 0) { Write-Host "$c $name`: NOT CAUGHT ($($mu.Rule))"; return "not caught" }
                Write-Host "$c $name`: caught ($($mu.Rule))"
                return "caught"
            }
            if (@($verdicts | Where-Object { $_ -eq "caught" }).Count -ne $Mutants.Count) { $bad = $true }
        }
    } finally {
        $env:PATH = $oldPath
        $env:INCLUDE = $oldInc
        $env:LIB = $oldLib
    }
}
if ($bad) { exit 1 }
exit 0
