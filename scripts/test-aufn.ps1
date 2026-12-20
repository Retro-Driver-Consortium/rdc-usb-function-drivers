# test-aufn.ps1 - record 0050, section 15: the function table on the
# fake lower edge bound to the fake host. Child wrappers forward to the
# real cores and inject individual restore failures. Four compiler legs,
# with Open Watcom at -we. Altered copies of the table must fail the suite.
# Run through the build runner as test-aucore.ps1 is run.
#
#   powershell -NoProfile -ExecutionPolicy Bypass -File scripts\test-aufn.ps1
#       [-NoMutants] [-Rebuild] [-Out <dir>]
#
# Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.

[CmdletBinding()]
param(
    [switch]$NoMutants,
    [switch]$Rebuild, # This suite always rebuilds.
    [string]$Out = "",
    [ValidateRange(1, 2000000)][int]$TimeoutSec = 300,
    [ValidateRange(0, 2000000)][int]$MutantTimeoutSec = 0
)

$ErrorActionPreference = "Stop"
Set-StrictMode -Version 2.0
. (Join-Path $PSScriptRoot "altpar.ps1")
$HostSuiteTimes = @{}
$HostSuiteCopy = $null
$Root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot "..")).Path
. (Join-Path $PSScriptRoot "host-test-manifest.ps1")
# RDCU_WDK71 wins when set; else tools\WinDDK71.
if (-not $env:RDCU_WDK71) { $kitDir = Join-Path $Root "tools\WinDDK71"; if (Test-Path -LiteralPath (Join-Path $kitDir "bin\x86\amd64\cl.exe")) { $env:RDCU_WDK71 = $kitDir } }
# Kits: RDCU_MSVC6 and WATCOM win when set; else tools\MSVC600 or tools\msvc6, and tools\watcom.
if (-not $env:RDCU_MSVC6) { foreach ($kitName in @("MSVC600", "msvc6")) { $kitDir = Join-Path $Root "tools\$kitName"; if (Test-Path -LiteralPath (Join-Path $kitDir "VC98\BIN\CL.EXE")) { $env:RDCU_MSVC6 = $kitDir; break } } }
if (-not $env:WATCOM) { $kitDir = Join-Path $Root "tools\watcom"; if (Test-Path -LiteralPath $kitDir) { $env:WATCOM = $kitDir } }
if ($Out -eq "") { $Out = Join-Path $Root "out\aufn-test" }
$Out = Resolve-HostTestOut $Out
$Inc = Join-Path $Root "src\include"
$Audio = Join-Path $Root "src\class\audio"
$Midi = Join-Path $Root "src\class\midi"
$H = Join-Path $Root "tests\host"
$WatchRefs = Join-Path $H "rdcuauwk.h"
$Test = Join-Path $H "rdcuauft.c"
$XpX4 = Join-Path $H "captured\sbx4-xpconf.hex"
$WholeX4 = Join-Path $H "captured\sbx4-config0.hex"
$Units = @("$H\rdcuclfl.c", "$H\rdcuclfb.c", "$H\rdcuclfh.c", "$H\rdcuclfw.c",
           "$Midi\rdcumden.c", "$Midi\rdcumdpk.c", "$Midi\rdcumdds.c", "$Midi\rdcumdum.c",
           "$Audio\rdcuaucl.c", "$Audio\rdcuaues.c", "$Audio\rdcuaupl.c", "$Audio\rdcuaura.c",
           "$Audio\rdcuaufb.c", "$Audio\rdcuaupc.c", "$Audio\rdcuaucv.c", "$Audio\rdcuauck.c",
           "$Audio\rdcuaudv.c", "$Audio\rdcuaudd.c", "$Audio\rdcuaud1.c", "$Audio\rdcuaum1.c", "$Audio\rdcuaufm.c", "$Audio\rdcuaud3.c", "$Audio\rdcuaulv.c", "$Audio\rdcuaucp.c", "$Audio\rdcuauca.c", "$Audio\rdcuauvo.c", "$Audio\rdcuauct.c")

$m = $env:RDCU_MSVC6
if (-not $m) { Write-Host "test-aufn.ps1: RDCU_MSVC6 not set"; exit 1 }
if (-not (Test-Path -LiteralPath "$m\VC98\BIN\CL.EXE")) { Write-Host "test-aufn.ps1: no MSVC 6.0 at $m"; exit 1 }

$NL = "`r`n"
# Each altered copy of rdcuaufn.c: a name, the fragment and its replacement.
$Mutants = @(
    @{ Name = "uac2-require-iad"; Old = "if (protocol == 0x20)"; New = "if (protocol == 0x20 && count != 0)" },
    @{ Name = "uac3-require-iad"; Old = "protocol == 0x30 && count == 0"; New = "protocol == 0x30 && count != 0" },
    @{ Name = "bound-too-small"; Old = "midi > RDCUAU_FN_MIDI_MAX"; New = "midi >= RDCUAU_FN_MIDI_MAX" },
    @{ Name = "midi-setting-zero"; Old = "k, RDCUAU_FN_SET_MIDI_BASE, &s->Inst"; New = "k, 0, &s->Inst" },
    @{ Name = "parked-lost"; Old = "                result = r;"; New = "                result = RDCUCL_WORK_PASS_DONE;" },
    @{ Name = "no-midi"; Old = "if (!member[k] || kind[k] != 3)"; New = "if (1)" },
    @{ Name = "audio-for-midi-only"; Old = "    if (audio) {"; New = "    if (1) {" },
    @{ Name = "restore-short-circuit"; Old = "            any = RDCUCL_OK;"; New = "            any = RDCUCL_OK; else break;" },
    @{ Name = "restore-any-fails"; Old = "    return any;"; New = "    return RDCUCL_E_FAILED;" },
    @{ Name = "end-one-result"; Old = "s->Restored == RDCUCL_OK ? result : s->Restored"; New = "result" },
    @{ Name = "end-no-device-failure"; Old = "s->Restored == RDCUCL_OK ? result : s->Restored"; New = "s->Restored" },
    @{ Name = "no-deferred"; Old = "            f->Side[k].Class->Deferred(f->Side[k].Inst);"; New = "            ;" },
    @{ Name = "no-work"; Old = "r = f->Side[k].Class->Work(f->Side[k].Inst, &when);"; New = "r = RDCUCL_WORK_IDLE;" }
)

function Invoke-Quiet {
    param([scriptblock]$Block)
    $old = $ErrorActionPreference
    $ErrorActionPreference = "Continue"
    try { & $Block } finally { $ErrorActionPreference = $old }
}

function Build-W {
    # The glue's test, the glue from $From where it holds a copy; the image or "".
    param([string]$Dir, [string]$Tool, [string[]]$Opt, [string]$From = "")
    New-Item -ItemType Directory -Force -Path $Dir | Out-Null
    $exe = Join-Path $Dir "rdcuauft.exe"
    $log = Join-Path $Dir "rdcuauft.build.log"
    if (Test-Path -LiteralPath $exe) { Remove-Item -LiteralPath $exe -Force }
    $srcs = @($Test)
    foreach ($u in $Units) {
        $leaf = Split-Path -Leaf $u
        if ($From -ne "" -and (Test-Path -LiteralPath (Join-Path $From $leaf))) { $srcs += (Join-Path $From $leaf) } else { $srcs += $u }
    }
    # The same fake host and audio units as test-aucore.ps1, plus MIDI.
    $incs = @($Audio, $Inc, $H, $Midi)
    if ($From -ne "") { $incs = @($From) + $incs }
    if ($Tool -eq "ow") {
        $code = Invoke-Quiet { Invoke-HostTestWcl $exe -zq -w3 -we -bt=nt "-fi=$WatchRefs" @Opt @($incs | ForEach-Object { "-i=$_" }) "-fe=$exe" "-fo=$Dir\" @srcs *> $log; $LASTEXITCODE }
    } else {
        $code = Invoke-Quiet { Invoke-HostTestCl $exe /nologo /W3 /WX @Opt @($incs | ForEach-Object { "/I$_" }) "/Fe$exe" "/Fo$Dir\" @srcs *> $log; if ($LASTEXITCODE -ne 0 -and (Test-CompilerFault $log)) { Write-Host ("{0}: compiler fault ({1}), built once more" -f $log, (Get-CompilerFault $log)); Invoke-HostTestCl $exe /nologo /W3 /WX @Opt @($incs | ForEach-Object { "/I$_" }) "/Fe$exe" "/Fo$Dir\" @srcs *> $log }; $LASTEXITCODE }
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
    $text = @(Invoke-Quiet { Invoke-SuiteTestImage $Exe $XpX4 $WholeX4 2>&1 | ForEach-Object { "$_" } })
    return @{ Code = $LASTEXITCODE; Text = $text }
}

function Run-WLeg {
    param([string]$Name, [string]$Tool, [string[]]$Opt)
    $exe = Build-W (Join-Path $Out $Name) $Tool $Opt
    if ($exe -eq "") { Write-Host "$Name`: BUILD FAILED"; return $false }
    $r = Run-One $exe
    $fails = @($r.Text | Where-Object { $_ -match "^(FAIL|FATAL)" })
    $last = if ($r.Text.Count -gt 0) { $r.Text[$r.Text.Count - 1] } else { "" }
    foreach ($f in $fails) { Write-Host "   $f" }
    Write-Host "$Name`: exit $($r.Code), $last"
    return ($r.Code -eq 0 -and $last -match "^rdcuauft: \d+ checks, 0 failures$")
}

$bad = $false
$oldEnv = @{}
foreach ($k in @("PATH", "INCLUDE", "LIB", "LIBPATH", "CL", "_CL_", "LINK", "_LINK_", "WCL386", "WCC386", "WLINK")) { $oldEnv[$k] = [Environment]::GetEnvironmentVariable($k) }
try {
    foreach ($k in @("LIBPATH", "CL", "_CL_", "LINK", "_LINK_", "WCL386", "WCC386", "WLINK")) { [Environment]::SetEnvironmentVariable($k, $null) }
    $env:PATH = "$m\VC98\BIN;$m\Common\MSDev98\Bin;$($oldEnv['PATH'])"
    $env:INCLUDE = "$m\VC98\INCLUDE"
    $env:LIB = "$m\VC98\LIB"
    $wlegs = @(@{ Name = "w-msvc6-c"; Opt = @("/MD", "/Od") }, @{ Name = "w-msvc6-o2"; Opt = @("/MD", "/O2") })
    foreach ($l in $wlegs) { if (-not (Run-WLeg $l.Name "cl" $l.Opt)) { $bad = $true } }
    if (-not $NoMutants -and -not $bad) {
        $caught = 0
        $wtext = [System.IO.File]::ReadAllText((Join-Path $Audio "rdcuaufn.c"))
        foreach ($mu in $Mutants) {
            $HostSuiteCopy = $mu
            $at = $wtext.IndexOf($mu.Old, [System.StringComparison]::Ordinal)
            if ($at -lt 0) { Write-Host "altered copy $($mu.Name): its fragment is not in rdcuaufn.c"; $bad = $true; continue }

            $dir = Join-Path $Out ("wmutant-" + $mu.Name)
            New-Item -ItemType Directory -Force -Path $dir | Out-Null
            [System.IO.File]::WriteAllText((Join-Path $dir "rdcuaufn.c"), $wtext.Replace($mu.Old, $mu.New), (New-Object System.Text.ASCIIEncoding))
            $exe = Build-W $dir "cl" @("/MD", "/Od") $dir
            if ($exe -eq "") { Write-Host "altered copy $($mu.Name): BUILD FAILED"; $bad = $true; continue }
            $r = Run-One $exe
            if ($r.Code -ne 0 -and @($r.Text | Where-Object { $_ -match "^FAIL" }).Count -gt 0) { $caught++ }
            else { Write-Host "altered copy $($mu.Name): NOT CAUGHT BY THE FUNCTION CASES"; $bad = $true }

        }
        $HostSuiteCopy = $null
        Write-Host "audio function table's altered copies: $caught of $($Mutants.Count) caught"
    }
    if (-not $env:WATCOM) {
        Write-Host "w-ow: NOT RUN (WATCOM)"
    } else {
        $bin = Join-Path $env:WATCOM "binnt64"
        if (-not (Test-Path -LiteralPath (Join-Path $bin "wcl386.exe"))) { $bin = Join-Path $env:WATCOM "binnt" }
        $env:PATH = "$bin;$($env:WATCOM)\binw;$($oldEnv['PATH'])"
        $env:INCLUDE = "$($env:WATCOM)\h;$($env:WATCOM)\h\nt"
        $env:LIB = $null
        if (-not (Run-WLeg "w-ow" "ow" @())) { $bad = $true }
    }
    $w = $env:RDCU_WDK71
    if (-not $w) { throw "RDCU_WDK71 not set: amd64 leg required" }
    $env:PATH = "$w\bin\x86\amd64;$w\bin\x86;$($oldEnv['PATH'])"
    $env:INCLUDE = "$w\inc\crt;$w\inc\api;$w\inc\ddk"
    $env:LIB = "$w\lib\crt\amd64;$w\lib\win7\amd64"
    if (-not (Run-WLeg "w-wdk71-amd64" "cl" @("/MT", "/O2"))) { $bad = $true }
} finally {
    foreach ($k in $oldEnv.Keys) { [Environment]::SetEnvironmentVariable($k, $oldEnv[$k]) }
}
if ($bad) { exit 1 }
exit 0
