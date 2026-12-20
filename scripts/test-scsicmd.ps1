# test-scsicmd.ps1 - the host test of the SCSI command helpers (design
# record 0025; roadmap task 2.2): src\common\rdcuscmd.c by
# tests\host\rdcuscmt.c. Built with MSVC 6.0 (x86: /W4 /WX, twice as C with
# /Za and once as C++), with Open Watcom 2's wcl386 and, where RDCU_WDK71 or tools\WinDDK71
# holds the WDK 7.1, with its amd64 compiler; run on the build host; then
# the altered copies, each of which must fail.
#
#   powershell -NoProfile -ExecutionPolicy Bypass -File scripts\test-scsicmd.ps1
#       [-NoMutants] [-AlterJobs <n>] [-Rebuild] [-Out <dir>]
#
# Every test is built at every run. Exit 0 when each test built with no
# warning and passed and every altered copy was caught; 1 otherwise. Without
# WATCOM or the WDK 7.1 (RDCU_WDK71, else tools\WinDDK71) that leg is not run and the run says so.
#
# Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.

[CmdletBinding()]
param(
    [switch]$Rebuild, # This suite always rebuilds.
    [switch]$NoMutants,
    [string]$Out = "",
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
# RDCU_WDK71 wins when set; else tools\WinDDK71 (the amd64 legs run without an environment variable).
if (-not $env:RDCU_WDK71) { $kitDir = Join-Path $Root "tools\WinDDK71"; if (Test-Path -LiteralPath (Join-Path $kitDir "bin\x86\amd64\cl.exe")) { $env:RDCU_WDK71 = $kitDir } }
if ($Out -eq "") { $Out = Join-Path $Root "out\scsicmd-test" }
$Out = Resolve-HostTestOut $Out
$Common = Join-Path $Root "src\common"
$Test = Join-Path $Root "tests\host\rdcuscmt.c"
$Units = @{ "rdcuscmd.c" = (Join-Path $Common "rdcuscmd.c") }

$m = $env:RDCU_MSVC6
if (-not $m) { Write-Host "test-scsicmd.ps1: RDCU_MSVC6 not set"; exit 1 }
if (-not (Test-Path -LiteralPath "$m\VC98\BIN\CL.EXE")) { Write-Host "test-scsicmd.ps1: no MSVC 6.0 at $m"; exit 1 }

# Each altered copy: the file, a name, the fragment and its replacement.
$Mutants = @(
    @{ File = "rdcuscmd.c"; Name = "rs-length"; Old = "M32(length) > 0xFFUL) {`r`n        return 0;`r`n    }`r`n    Zero(cdb, 6);`r`n    cdb[0] = (unsigned char)RDCU_SCMD_OP_REQUEST_SENSE;"; New = "M32(length) > 0x1FFUL) {`r`n        return 0;`r`n    }`r`n    Zero(cdb, 6);`r`n    cdb[0] = (unsigned char)RDCU_SCMD_OP_REQUEST_SENSE;" },
    @{ File = "rdcuscmd.c"; Name = "rs-desc"; Old = "(descriptor != 0 ? 0x01 : 0x00)"; New = "(descriptor != 0 ? 0x00 : 0x00)" },
    @{ File = "rdcuscmd.c"; Name = "inq-evpd-page"; Old = "(evpd == 0 && page != 0) || "; New = "" },
    @{ File = "rdcuscmd.c"; Name = "inq-length-byte"; Old = "PutBe16(cdb + 3, M32(length));"; New = "cdb[4] = (unsigned char)M32(length);" },
    @{ File = "rdcuscmd.c"; Name = "inq-length-wide"; Old = "M32(length) > 0xFFFFUL) {`r`n        return 0;`r`n    }`r`n    Zero(cdb, 6);`r`n    cdb[0] = (unsigned char)RDCU_SCMD_OP_INQUIRY;"; New = "M32(length) > 0x1FFFFUL) {`r`n        return 0;`r`n    }`r`n    Zero(cdb, 6);`r`n    cdb[0] = (unsigned char)RDCU_SCMD_OP_INQUIRY;" },
    @{ File = "rdcuscmd.c"; Name = "mode-dbd-bit"; Old = "(dbd != 0 ? 0x08 : 0x00)"; New = "(dbd != 0 ? 0x10 : 0x00)" },
    @{ File = "rdcuscmd.c"; Name = "mode-control-shift"; Old = "(control << 6) | page"; New = "(control << 5) | page" },
    @{ File = "rdcuscmd.c"; Name = "mode-page-wide"; Old = "page > 0x3FU ||"; New = "page > 0x7FU ||" },
    @{ File = "rdcuscmd.c"; Name = "mode-subpage"; Old = "cdb[3] = (unsigned char)subpage;"; New = "cdb[3] = 0;" },
    @{ File = "rdcuscmd.c"; Name = "mode6-length"; Old = "M32(length) > 0xFFUL || !ModeFields"; New = "M32(length) > 0x1FFUL || !ModeFields" },
    @{ File = "rdcuscmd.c"; Name = "mode6-in-place"; Old = "    Zero(c, 6);`r`n    if (M32(length) > 0xFFUL"; New = "    Zero(cdb, 6);`r`n    Zero(c, 6);`r`n    if (M32(length) > 0xFFUL" },
    @{ File = "rdcuscmd.c"; Name = "mode10-length"; Old = "M32(length) > 0xFFFFUL || !ModeFields"; New = "M32(length) > 0x1FFFFUL || !ModeFields" },
    @{ File = "rdcuscmd.c"; Name = "mode10-length-at"; Old = "PutBe16(c + 7, M32(length));"; New = "PutBe16(c + 6, M32(length));" },
    @{ File = "rdcuscmd.c"; Name = "ssu-loej"; Old = "(loadEject != 0 ? 0x02 : 0x00)"; New = "(loadEject != 0 ? 0x01 : 0x00)" },
    @{ File = "rdcuscmd.c"; Name = "ssu-immed"; Old = "cdb[1] = (unsigned char)(immediate != 0 ? 0x01 : 0x00);`r`n    cdb[4]"; New = "cdb[1] = (unsigned char)(immediate != 0 ? 0x00 : 0x00);`r`n    cdb[4]" },
    @{ File = "rdcuscmd.c"; Name = "pa-range"; Old = "if (prevent > 1U) {"; New = "if (prevent > 3U) {" },
    @{ File = "rdcuscmd.c"; Name = "rc16-action"; Old = "cdb[1] = 0x10;"; New = "cdb[1] = 0x00;" },
    @{ File = "rdcuscmd.c"; Name = "rc16-length-at"; Old = "PutBe32(cdb + 10, M32(length));"; New = "PutBe32(cdb + 9, M32(length));" },
    @{ File = "rdcuscmd.c"; Name = "rw10-high"; Old = "if (M32(lbaHigh) != 0 || M32(count) > 0xFFFFUL) {"; New = "if (M32(count) > 0xFFFFUL) {" },
    @{ File = "rdcuscmd.c"; Name = "rw10-count"; Old = "if (M32(lbaHigh) != 0 || M32(count) > 0xFFFFUL) {"; New = "if (M32(lbaHigh) != 0) {" },
    @{ File = "rdcuscmd.c"; Name = "rw10-count-at"; Old = "PutBe16(cdb + 7, M32(count));`r`n        return 10;"; New = "PutBe16(cdb + 6, M32(count));`r`n        return 10;" },
    @{ File = "rdcuscmd.c"; Name = "rw12-high"; Old = "        if (M32(lbaHigh) != 0) {`r`n            return 0;`r`n        }`r`n        Zero(cdb, 12);"; New = "        Zero(cdb, 12);" },
    @{ File = "rdcuscmd.c"; Name = "rw12-count"; Old = "PutBe32(cdb + 6, M32(count));`r`n        return 12;"; New = "PutBe16(cdb + 8, M32(count));`r`n        return 12;" },
    @{ File = "rdcuscmd.c"; Name = "rw16-high"; Old = "PutBe32(cdb + 2, M32(lbaHigh));"; New = "PutBe32(cdb + 2, 0);" },
    @{ File = "rdcuscmd.c"; Name = "rw-write-op"; Old = "(write ? RDCU_SCMD_OP_WRITE16 : RDCU_SCMD_OP_READ16)"; New = "RDCU_SCMD_OP_READ16" },
    @{ File = "rdcuscmd.c"; Name = "rw-dir"; Old = "if (dir != RDCU_SCMD_READ && dir != RDCU_SCMD_WRITE) {"; New = "if (dir > 9U) {" },
    @{ File = "rdcuscmd.c"; Name = "rw-size-default"; Old = "    default:`r`n        return 0;`r`n    }`r`n}"; New = "    default:`r`n        Zero(cdb, 10);`r`n        return 10;`r`n    }`r`n}" },
    @{ File = "rdcuscmd.c"; Name = "sync-immed"; Old = "(immediate != 0 ? 0x02 : 0x00)"; New = "(immediate != 0 ? 0x01 : 0x00)" },
    @{ File = "rdcuscmd.c"; Name = "sync-count"; Old = "    if (M32(count) > 0xFFFFUL) {`r`n        return 0;`r`n    }`r`n    Zero(cdb, 10);`r`n    cdb[0] = (unsigned char)RDCU_SCMD_OP_SYNC_CACHE10;"; New = "    Zero(cdb, 10);`r`n    cdb[0] = (unsigned char)RDCU_SCMD_OP_SYNC_CACHE10;" },
    @{ File = "rdcuscmd.c"; Name = "be16"; Old = "p[0] = (unsigned char)((v >> 8) & 0xFFUL);"; New = "p[0] = (unsigned char)((v >> 16) & 0xFFUL);" },
    @{ File = "rdcuscmd.c"; Name = "be32-put"; Old = "p[1] = (unsigned char)((v >> 16) & 0xFFUL);"; New = "p[1] = (unsigned char)((v >> 8) & 0xFFUL);" },
    @{ File = "rdcuscmd.c"; Name = "be32-get"; Old = "((unsigned long)p[1] << 16)"; New = "((unsigned long)p[1] << 8)" },
    @{ File = "rdcuscmd.c"; Name = "sense-desc-codes"; Old = "if (code == 0x72 || code == 0x73) {"; New = "if (code == 0x72) {" },
    @{ File = "rdcuscmd.c"; Name = "sense-desc-key"; Old = "out->Key = (unsigned int)(s[1] & 0x0F);"; New = "out->Key = (unsigned int)(s[2] & 0x0F);" },
    @{ File = "rdcuscmd.c"; Name = "sense-desc-short"; Old = "        if (n < 2) {"; New = "        if (n < 1) {" },
    @{ File = "rdcuscmd.c"; Name = "sense-desc-deferred"; Old = "out->Deferred = (code == 0x73);"; New = "out->Deferred = 0;" },
    @{ File = "rdcuscmd.c"; Name = "sense-desc-ascq"; Old = "        if (n > 3) {"; New = "        if (n > 2 + 0) {" },
    @{ File = "rdcuscmd.c"; Name = "sense-fixed-short"; Old = "    if (n < 3) {"; New = "    if (n < 2) {" },
    @{ File = "rdcuscmd.c"; Name = "sense-no-bound"; Old = "n = 8UL + (unsigned long)s[7];"; New = "n = n + 0UL;" },
    @{ File = "rdcuscmd.c"; Name = "sense-asc-edge"; Old = "    if (n > 12) {"; New = "    if (n > 11) {" },
    @{ File = "rdcuscmd.c"; Name = "sense-ascq-edge"; Old = "    if (n > 13) {"; New = "    if (n >= 13) {" },
    @{ File = "rdcuscmd.c"; Name = "sense-other"; Old = "(code == 0x70 || code == 0x71) ? RDCU_SCMD_SENSE_FIXED : RDCU_SCMD_SENSE_OTHER"; New = "RDCU_SCMD_SENSE_FIXED" },
    @{ File = "rdcuscmd.c"; Name = "sense-fixed-deferred"; Old = "out->Deferred = (code == 0x71);"; New = "out->Deferred = (code == 0x70);" },
    @{ File = "rdcuscmd.c"; Name = "sense-key-mask"; Old = "out->Key = (unsigned int)(s[2] & 0x0F);"; New = "out->Key = (unsigned int)s[2];" },
    @{ File = "rdcuscmd.c"; Name = "inq-short"; Old = "M32(received) < 5) {"; New = "M32(received) < 4) {" },
    @{ File = "rdcuscmd.c"; Name = "inq-rmb"; Old = "(d[1] >> 7) & 0x01"; New = "(d[1] >> 6) & 0x01" },
    @{ File = "rdcuscmd.c"; Name = "inq-length"; Old = "5UL + (unsigned long)d[4]"; New = "4UL + (unsigned long)d[4]" },
    @{ File = "rdcuscmd.c"; Name = "cap10-short"; Old = "M32(received) < 8) {"; New = "M32(received) < 7) {" },
    @{ File = "rdcuscmd.c"; Name = "cap10-need16"; Old = "(*lastLba == 0xFFFFFFFFUL) ? RDCU_SCMD_CAP_NEED16"; New = "(*lastLba == 0xFFFFFFFEUL) ? RDCU_SCMD_CAP_NEED16" },
    @{ File = "rdcuscmd.c"; Name = "cap16-short"; Old = "M32(received) < 12) {"; New = "M32(received) < 8) {" },
    @{ File = "rdcuscmd.c"; Name = "cap16-block"; Old = "*blockLength = Be32(d + 8);"; New = "*blockLength = Be32(d + 4);" },
    @{ File = "rdcuscmd.c"; Name = "mode-wp"; Old = "(out->Specific >> 7) & 0x01"; New = "(out->Specific >> 6) & 0x01" },
    @{ File = "rdcuscmd.c"; Name = "mode10-total"; Old = "total = 2UL + Be16(d);"; New = "total = Be16(d);" },
    @{ File = "rdcuscmd.c"; Name = "mode6-total"; Old = "total = 1UL + (unsigned long)d[0];"; New = "total = (unsigned long)d[0];" },
    @{ File = "rdcuscmd.c"; Name = "mode10-bd16"; Old = "out->BlockDescLength = Be16(d + 6);"; New = "out->BlockDescLength = d[7];" },
    @{ File = "rdcuscmd.c"; Name = "mode-end-received"; Old = "out->End = (n < total) ? n : total;"; New = "out->End = total;" },
    @{ File = "rdcuscmd.c"; Name = "mode-end-total"; Old = "out->End = (n < total) ? n : total;"; New = "out->End = (n < total) ? n : n;" },
    @{ File = "rdcuscmd.c"; Name = "mode-pages-clip"; Old = "    if (out->Pages > out->End) {`r`n        out->Pages = out->End;`r`n    }`r`n"; New = "" },
    @{ File = "rdcuscmd.c"; Name = "page-spf"; Old = "if ((d[at] & 0x40) != 0) {"; New = "if ((d[at] & 0x80) != 0) {" },
    @{ File = "rdcuscmd.c"; Name = "page-sub-length"; Old = "length = head + Be16(d + at + 2);"; New = "length = head + (unsigned long)d[at + 3];" },
    @{ File = "rdcuscmd.c"; Name = "page-whole"; Old = "(length <= m->End - at) ? at : RDCU_SCMD_NO_PAGE"; New = "at" },
    @{ File = "rdcuscmd.c"; Name = "page-code-mask"; Old = "code = (unsigned int)(d[at] & 0x3F);"; New = "code = (unsigned int)(d[at] & 0x7F);" },
    @{ File = "rdcuscmd.c"; Name = "page-sub-ignored"; Old = "if (code == page && sub == subpage) {"; New = "if (code == page && (sub == subpage || sub != subpage)) {" }
)

function Invoke-Quiet {
    # Runs a script block with errors of native programs not stopping the run.
    param([scriptblock]$Block)
    $old = $ErrorActionPreference
    $ErrorActionPreference = "Continue"
    try { & $Block } finally { $ErrorActionPreference = $old }
}

function Build-One {
    # The test with the two units, or a copy of one in its place; the image or "".
    param([string]$Dir, [string]$Tool, [string[]]$Opt, [hashtable]$With = @{})
    New-Item -ItemType Directory -Force -Path $Dir | Out-Null
    $exe = Join-Path $Dir "rdcuscmt.exe"
    $log = Join-Path $Dir "rdcuscmt.build.log"
    if (Test-Path -LiteralPath $exe) { Remove-Item -LiteralPath $exe -Force }
    $srcs = @($Test)
    foreach ($k in @("rdcuscmd.c")) { if ($With.ContainsKey($k)) { $srcs += $With[$k] } else { $srcs += $Units[$k] } }
    if ($Tool -eq "ow") {
        $code = Invoke-Quiet { Invoke-HostTestWcl $exe -zq -w3 -we -bt=nt @Opt "-i=$Common" "-fe=$exe" "-fo=$Dir\" @srcs *> $log; $LASTEXITCODE }
    } else {
        $code = Invoke-Quiet { Invoke-HostTestCl $exe /nologo /W4 /WX @Opt "/I$Common" "/Fe$exe" "/Fo$Dir\" @srcs *> $log; if ($LASTEXITCODE -ne 0 -and (Test-CompilerFault $log)) { Write-Host ("{0}: compiler fault ({1}), built once more" -f $log, (Get-CompilerFault $log)); Invoke-HostTestCl $exe /nologo /W4 /WX @Opt "/I$Common" "/Fe$exe" "/Fo$Dir\" @srcs *> $log }; $LASTEXITCODE }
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
    $text = @(Invoke-Quiet { Invoke-SuiteTestImage $Exe 2>&1 | ForEach-Object { "$_" } })
    return @{ Code = $LASTEXITCODE; Text = $text }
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
    return ($r.Code -eq 0 -and $last -match ", 0 failures$")
}

$bad = $false
$oldEnv = @{}
foreach ($k in @("PATH", "INCLUDE", "LIB", "LIBPATH", "CL", "_CL_", "LINK", "_LINK_", "WCL386", "WCC386", "WLINK")) { $oldEnv[$k] = [Environment]::GetEnvironmentVariable($k) }
try {
    foreach ($k in @("LIBPATH", "CL", "_CL_", "LINK", "_LINK_", "WCL386", "WCC386", "WLINK")) { [Environment]::SetEnvironmentVariable($k, $null) }
    $env:PATH = "$m\VC98\BIN;$m\Common\MSDev98\Bin;$($oldEnv['PATH'])"
    $env:INCLUDE = "$m\VC98\INCLUDE"
    $env:LIB = "$m\VC98\LIB"
    $legs = @(@{ Name = "msvc6-c"; Opt = @("/MD", "/Za", "/Od") }, @{ Name = "msvc6-o2"; Opt = @("/MD", "/Za", "/O2") }, @{ Name = "msvc6-cpp"; Opt = @("/MD", "/TP", "/O2") })
    foreach ($l in $legs) { if (-not (Run-Leg $l.Name "cl" $l.Opt)) { $bad = $true } }

    if (-not $NoMutants -and -not $bad) {
        # Each copy's verdict: "caught", else what went wrong (altpar.ps1).
        $verdicts = Invoke-AlteredCopies -Items $Mutants -Jobs $AltJobs -WorkDir (Join-Path $Out "altpar") -Body {
            param($mu)
            $text = [System.IO.File]::ReadAllText($Units[$mu.File])
            $at = $text.IndexOf($mu.Old, [System.StringComparison]::Ordinal)
            if ($at -lt 0) { Write-Host "altered copy $($mu.Name): its fragment is not in $($mu.File)"; return "not applied" }
            $dir = Join-Path $Out ("mutant-" + $mu.Name)
            New-Item -ItemType Directory -Force -Path $dir | Out-Null
            $copy = Join-Path $dir $mu.File
            [System.IO.File]::WriteAllText($copy, $text.Substring(0, $at) + $mu.New + $text.Substring($at + $mu.Old.Length), (New-Object System.Text.ASCIIEncoding))
            $exe = Build-One $dir "cl" @("/MD", "/Za", "/Od") @{ $mu.File = $copy }
            if ($exe -eq "") { Write-Host "altered copy $($mu.Name): BUILD FAILED"; return "build failed" }
            $r = Run-One $exe
            # Caught by a failed check, or by a fault (an exit code below 0).
            $said = @($r.Text | Where-Object { $_ -match "^FAIL: " })
            if ($r.Code -ge 0 -and ($r.Code -eq 0 -or $said.Count -eq 0)) { Write-Host "altered copy $($mu.Name): NOT CAUGHT"; return "not caught" }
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
