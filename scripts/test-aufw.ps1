# test-aufw.ps1 - the host test of the audio core's PortCls front end's
# glue (src\class\audio\rdcuauwg.c; design record 0043, section 12.10;
# roadmap task 7.10, step 3): tests\host\rdcuaufw.c, which includes the
# small kernel and fake bus of tests\host\rdcuclwx.c, with the glue, the
# pure part, the audio core's class table, stream engine and the arrived
# modules they call, and the URB adapter and WDM host of src\adapt, built
# as scripts\test-urbad.ps1 builds the MIDI glue's test (rdcumdwt.c): the
# test's kernel headers (tests\host\urbwdm) before any kit's, /W3 /WX, legs
# w-msvc6-c (/Za /Od), w-msvc6-o2 (/Za /O2) and w-ow (Open Watcom 2, -we); then
# the altered copies of rdcuauwg.c, each of which the glue's own cases must
# catch. Also run the PortCls registration sequence on fake ports.
#
#   powershell -NoProfile -ExecutionPolicy Bypass -File scripts\test-aufw.ps1
#       [-NoMutants] [-Rebuild] [-Out <dir>]
#
# The base types are in src/include/rdcutypes.h. Exit 0 when each leg built
# with no warning, passed, and every altered copy was caught; 1 otherwise.
# Without WATCOM the w-ow leg is skipped and the run says so.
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
if ($Out -eq "") { $Out = Join-Path $Root "out\aufw-test" }
$Out = Resolve-HostTestOut $Out
$Adapt = Join-Path $Root "src\adapt"
$Common = Join-Path $Root "src\common"
$Inc = Join-Path $Root "src\include"
$Audio = Join-Path $Root "src\class\audio"
$Midi = Join-Path $Root "src\class\midi"
$H = Join-Path $Root "tests\host"
$WatchRefs = Join-Path $H "rdcuauwk.h"
$KFake = Join-Path $H "urbwdm"
$Test = Join-Path $H "rdcuaufw.c"
$Units = @("$Audio\rdcuaufn.c", "$Midi\rdcumdwg.c", "$Midi\rdcumden.c", "$Midi\rdcumdpk.c", "$Midi\rdcumdds.c", "$Midi\rdcumdum.c", "$Adapt\rdcuclaw.c", "$Adapt\rdcuclwh.c", "$Adapt\rdcuclau.c", "$Adapt\rdcuclwm.c",
           "$Audio\rdcuauwg.c", "$Audio\rdcuaufe.c", "$Audio\rdcuaucl.c", "$Audio\rdcuaues.c", "$Audio\rdcuaupl.c",
           "$Audio\rdcuaura.c", "$Audio\rdcuaufb.c", "$Audio\rdcuaupc.c", "$Audio\rdcuaucv.c", "$Audio\rdcuauck.c",
           "$Audio\rdcuaudv.c", "$Audio\rdcuaudd.c", "$Audio\rdcuaud1.c", "$Audio\rdcuaum1.c", "$Audio\rdcuaufm.c", "$Audio\rdcuaud3.c", "$Audio\rdcuaulv.c", "$Audio\rdcuaucp.c", "$Audio\rdcuauca.c",
           "$Audio\rdcuauvo.c", "$Audio\rdcuauct.c")

$m = $env:RDCU_MSVC6
if (-not $m) { Write-Host "test-aufw.ps1: RDCU_MSVC6 not set"; exit 1 }
if (-not (Test-Path -LiteralPath "$m\VC98\BIN\CL.EXE")) { Write-Host "test-aufw.ps1: no MSVC 6.0 at $m"; exit 1 }

$NL = "`r`n"
# Each altered copy of rdcuauwg.c: a name, the fragment and its replacement.
$Mutants = @(
    @{ Name = "early-idle-wait"; Old = 'RdcuClAwWaitSignal(&w->Idle);';
       New = '(void)KeWaitForSingleObject(&w->Idle, Executive, KernelMode, FALSE, NULL);';
       Expected = "early audio idle wait: the gate drains before shutdown" },
    @{ Name = "early-ring-wait"; Old = 'RdcuClAwWaitSignal(&d->Quiet);';
       New = '(void)KeWaitForSingleObject(&d->Quiet, Executive, KernelMode, FALSE, NULL);';
       Expected = "early audio gate wait: ring release waits for the callback" },
    @{ Name = "resume-not-posted"; Old = "s = on ? RdcuClWhPostResume(w->Host, RDCUCL_RESUME_SAME) :";
       New = "s = on ? RDCUCL_OK :"; Expected = "audio power: posted Resume precedes RUN" },
    @{ Name = "shared-resume-not-posted"; Old = "s = on ? RdcuClWhPostResume(w->Host, RDCUCL_RESUME_SAME) :";
       New = "s = on ? (w->MidiCount ? RDCUCL_OK : RdcuClWhPostResume(w->Host, RDCUCL_RESUME_SAME)) :";
       Expected = "function: posted outer Resume precedes shared MIDI RUN" },
    @{ Name = "suspend-not-posted"; Old = "                RdcuClWhPostSuspend(w->Host);";
       New = "                RDCUCL_OK;"; Expected = "audio power: posted Suspend runs before posted Resume" },
    @{ Name = "power-state-updated-with-no-memory"; Old = "        if (s == RDCUCL_OK) {";
       New = "        if (s == RDCUCL_OK || s == RDCUCL_E_NOMEM) {"; Expected = "audio power: failed Suspend post preserves state" },
    @{ Name = "halt-not-posted"; Old = "                s = RdcuClWhPost(w->Host, WgStopFn, &b, sizeof(b));";
       New = "                s = RDCUCL_OK;"; Expected = "reentrant halt: posted stop prevents another refill after the turn" },
    @{ Name = "halt-forgets-stream-with-no-memory"; Old = "            if (s == RDCUCL_OK || s == RDCUCL_E_CANCELLED) {";
       New = "            if (s == RDCUCL_OK || s == RDCUCL_E_CANCELLED || s == RDCUCL_E_NOMEM) {";
       Expected = "reentrant halt: no memory marks the old stream ended" },
    @{ Name = "halt-keeps-stream-running-after-no-memory";
       Old = "                    d->Ended = TRUE;$NL                    KeReleaseSpinLock(&d->Lock, irql);";
       New = "                    KeReleaseSpinLock(&d->Lock, irql);";
       Expected = "RUN after a failed halt post: stops the old stream and starts the other format" },
    @{ Name = "mixer-busy-answers-not-ready";
       Old = "STATUS_INVALID_DEVICE_REQUEST : st == RDCUCL_E_BUSY ?$NL           STATUS_DEVICE_BUSY : STATUS_DEVICE_NOT_READY;";
       New = "STATUS_INVALID_DEVICE_REQUEST : STATUS_DEVICE_NOT_READY;";
       Expected = "mixer glue: a reentrant call answers busy" },
    @{ Name = "reentrant-restart-forgets-stream"; Old = "        if (s == RDCUCL_E_BUSY) {$NL            WgLeave(w);";
       New = "        if (s == RDCUCL_E_PARAM) {$NL            WgLeave(w);";
       Expected = "reentrant restart: a refused stop preserves the ended stream" },
    @{ Name = "run-publishes-before-turn"; Old = "    a.Wire = wire;";
       New = "    a.Wire = wire;$NL    d->Wire = wire;$NL    KeAcquireSpinLock(&d->Lock, &irql);$NL    d->Ended = FALSE;$NL    d->Why = RDCUCL_OK;$NL    KeReleaseSpinLock(&d->Lock, irql);";
       Expected = "reentrant halt: busy RUN leaves the old callback state" },
    @{ Name = "run-keeps-refused-format"; Old = "        if (a->Result != RDCUCL_OK) {";
       New = "        if (a->Result == RDCUCL_OK) {";
       Expected = "RUN refused by the core: old callback state restored" },
    @{ Name = "stall-at-start"; Old = "    s = RdcuClWhStart(host, lower, NULL, RDCUCL_WH_IF_MATCH);"; New = "    if (vmm) RdcuClWhUseStallWaits(host);$NL    s = RdcuClWhStart(host, lower, NULL, RDCUCL_WH_IF_MATCH);" },
    @{ Name = "mixer-no-call"; Old = "    c->Status = audio != NULL ? RdcuAuClMixer(audio, c->Capture, c->Control, c->Channel, c->Set, &c->Value, &c->Range) : RDCUCL_E_NOT_SUPPLIED;";
       New = "    c->Status = RDCUCL_E_REFUSED;" },
    @{ Name = "mixer-no-prepare"; Old = "    w->MixerStatus = RdcuAuClMixerPrepare(audio, terminal, channels, &w->Mixer);";
       New = "    w->MixerStatus = RDCUCL_OK;" },
    @{ Name = "no-midi-stop"; Old = "            RdcuMdWgStop(&w->Midi[i]);"; New = "            ;" },
    @{ Name = "midi-uses-portcls-removal"; Old = "    return (BOOLEAN)(w->MidiCount != 0);"; New = "    return FALSE;" },
    @{ Name = "no-midi-only"; Old = "(w->MidiCount == 0 && w->Dir[0].Formats.Count == 0 && w->Dir[1].Formats.Count == 0)"; New = "(w->Dir[0].Formats.Count == 0 && w->Dir[1].Formats.Count == 0)" },
    @{ Name = "notify-locked"; Old = "    notify = RdcuAuFeProgress(&r->Ring, &d->Wire, bytes, errors);$NL    KeReleaseSpinLock(&r->Lock, irql);$NL    if (notify && r->Notify != NULL) {$NL        r->Notify(r->NotifyContext);$NL    }";
       New = "    notify = RdcuAuFeProgress(&r->Ring, &d->Wire, bytes, errors);$NL    if (notify && r->Notify != NULL) {$NL        r->Notify(r->NotifyContext);$NL    }$NL    KeReleaseSpinLock(&r->Lock, irql);" },
    @{ Name = "take-no-wait"; Old = "    wait = (BOOLEAN)(ring == NULL && d->Calls != 0);"; New = "    wait = FALSE;" },
    @{ Name = "take-no-count"; Old = "    if (r != NULL) {$NL        d->Calls++;$NL    }"; New = "    if (r != NULL) {$NL        ;$NL    }" },
    @{ Name = "take-kept"; Old = "    d->Ring = ring;$NL    wait ="; New = "    if (ring != NULL)$NL        d->Ring = ring;$NL    wait =" },
    @{ Name = "halt-no-stop"; Old = "            s = RdcuClWhCall(w->Host, WgStopFn, &b);"; New = "            s = RDCUCL_OK;" },
    @{ Name = "run-twice"; Old = "    if (running && !ended) {$NL        WgLeave(w);"; New = "    if (0) {$NL        WgLeave(w);" },
    @{ Name = "no-bound"; Old = "    a.Start.RingBytes = RdcuAuFeRingBound(&r->Ring, &wire);"; New = "    a.Start.RingBytes = 0;" },
    @{ Name = "learn-no-rates"; Old = "        RdcuAuFeLearn(w->Info.Desc, k, w->Info.HighSpeed, rates, count, &w->Dir[k].Formats);"; New = "        count = 0;$NL        RdcuAuFeLearn(w->Info.Desc, k, w->Info.HighSpeed, rates, count, &w->Dir[k].Formats);" },
    @{ Name = "end-cleared-at-run"; Old = "        d->Stream = stream;"; New = "        d->Stream = stream;$NL        d->Ended = FALSE;$NL        d->Why = RDCUCL_OK;" },
    @{ Name = "ended-not-marked"; Old = "    d->Why = why;$NL    d->Ended = TRUE;"; New = "    d->Why = why;" },
    @{ Name = "data-give-early"; Old = "#endif$NL    KeReleaseSpinLock(&r->Lock, irql);$NL    if (notify && r->Notify != NULL) {$NL        r->Notify(r->NotifyContext);$NL    }$NL    WgGive(d);";
       New = "#endif$NL    KeReleaseSpinLock(&r->Lock, irql);$NL    WgGive(d);$NL    if (notify && r->Notify != NULL) {$NL        r->Notify(r->NotifyContext);$NL    }" }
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
    $exe = Join-Path $Dir "rdcuaufw.exe"
    $log = Join-Path $Dir "rdcuaufw.build.log"
    if (Test-Path -LiteralPath $exe) { Remove-Item -LiteralPath $exe -Force }
    $srcs = @($Test)
    foreach ($u in $Units) {
        $leaf = Split-Path -Leaf $u
        if ($From -ne "" -and (Test-Path -LiteralPath (Join-Path $From $leaf))) { $srcs += (Join-Path $From $leaf) } else { $srcs += $u }
    }
    # the test's kernel before any kit's
    $incs = @($KFake, $Adapt, $Common, $Inc, $Midi, $Audio, $H)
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
    $text = @(Invoke-Quiet { Invoke-SuiteTestImage $Exe 2>&1 | ForEach-Object { "$_" } })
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
    return ($r.Code -eq 0 -and $last -match "^rdcuaufw: \d+ checks, 0 failures$")
}

$bad = $false
$oldEnv = @{}
foreach ($k in @("PATH", "INCLUDE", "LIB", "LIBPATH", "CL", "_CL_", "LINK", "_LINK_", "WCL386", "WCC386", "WLINK")) { $oldEnv[$k] = [Environment]::GetEnvironmentVariable($k) }
try {
    foreach ($k in @("LIBPATH", "CL", "_CL_", "LINK", "_LINK_", "WCL386", "WCC386", "WLINK")) { [Environment]::SetEnvironmentVariable($k, $null) }
    $env:PATH = "$m\VC98\BIN;$m\Common\MSDev98\Bin;$($oldEnv['PATH'])"
    $env:INCLUDE = "$m\VC98\INCLUDE"
    $env:LIB = "$m\VC98\LIB"
    $publishDir = Join-Path $Out "portcls-publication"
    New-Item -ItemType Directory -Force -Path $publishDir | Out-Null
    $publishExe = Join-Path $publishDir "rdcuaups.exe"
    $publishLog = Join-Path $publishDir "rdcuaups.build.log"
    $publishCode = Invoke-Quiet {
        Invoke-HostTestCl $publishExe /nologo /MD /W3 /WX "/I$Audio" "/Fe$publishExe" "/Fo$publishDir\" "$H\rdcuaups.cpp" *> $publishLog
        $LASTEXITCODE
    }
    if ($publishCode -ne 0 -or -not (Test-Path -LiteralPath $publishExe) -or
        (Select-String -LiteralPath $publishLog -Pattern "warning|Warning!" -Quiet)) {
        Get-Content -LiteralPath $publishLog | Select-Object -First 15 | Write-Host
        $bad = $true
    } else {
        Invoke-SuiteTestImage $publishExe
        if ($LASTEXITCODE -ne 0) { $bad = $true }
    }
    $wlegs = @(@{ Name = "w-msvc6-c"; Opt = @("/MD", "/Za", "/Od") }, @{ Name = "w-msvc6-o2"; Opt = @("/MD", "/Za", "/O2") })
    foreach ($l in $wlegs) { if (-not (Run-WLeg $l.Name "cl" $l.Opt)) { $bad = $true } }
    if (-not $NoMutants -and -not $bad) {
        $caught = 0
        $wtext = [System.IO.File]::ReadAllText((Join-Path $Audio "rdcuauwg.c"))
        foreach ($mu in $Mutants) {
            $HostSuiteCopy = $mu
            $at = $wtext.IndexOf($mu.Old, [System.StringComparison]::Ordinal)
            if ($at -lt 0) { Write-Host "altered copy $($mu.Name): its fragment is not in rdcuauwg.c"; $bad = $true; continue }
            if ($wtext.IndexOf($mu.Old, $at + 1, [System.StringComparison]::Ordinal) -ge 0) { Write-Host "altered copy $($mu.Name): its fragment is in rdcuauwg.c more than once"; $bad = $true; continue }
            $dir = Join-Path $Out ("wmutant-" + $mu.Name)
            New-Item -ItemType Directory -Force -Path $dir | Out-Null
            [System.IO.File]::WriteAllText((Join-Path $dir "rdcuauwg.c"), $wtext.Substring(0, $at) + $mu.New + $wtext.Substring($at + $mu.Old.Length), (New-Object System.Text.ASCIIEncoding))
            $exe = Build-W $dir "cl" @("/MD", "/Za", "/Od") $dir
            if ($exe -eq "") { Write-Host "altered copy $($mu.Name): BUILD FAILED"; $bad = $true; continue }
            $r = Run-One $exe
            # caught by the glue's own cases: a failed check or a fatal stop
            # after the line it prints when the cases of rdcuclwx.c are over
            $at2 = [Array]::IndexOf(@($r.Text), "-- the audio front end's glue --")
            $mine = if ($at2 -ge 0) { @($r.Text[($at2 + 1)..($r.Text.Count - 1)]) } else { @() }
            if ($mu.ContainsKey("Expected")) {
                $failed = $mine | Where-Object { $_ -clike "FAIL line *: $($mu.Expected)" } | Select-Object -First 1
                if ($r.Code -ne 0 -and $failed) {
                    Write-Host "altered copy $($mu.Name): exit $($r.Code), $failed"
                    $caught++
                    continue
                }
            } elseif ($at2 -ge 0 -and $r.Code -ne 0 -and @($mine | Where-Object { $_ -match "^(FAIL|FATAL)" }).Count -gt 0) {
                $caught++
                continue
            }
            Write-Host "altered copy $($mu.Name): NOT CAUGHT BY THE GLUE'S CASES"
            $bad = $true
        }
        $HostSuiteCopy = $null
        Write-Host "audio front end glue's altered copies: $caught of $($Mutants.Count) caught"
    }
    if (-not $env:WATCOM) {
        Write-Host "w-ow: NOT RUN (WATCOM)"
    } else {
        $bin = Join-Path $env:WATCOM "binnt64"
        if (-not (Test-Path -LiteralPath (Join-Path $bin "wcl386.exe"))) { $bin = Join-Path $env:WATCOM "binnt" }
        $env:PATH = "$bin;$($env:WATCOM)\binw;$($oldEnv['PATH'])"
        $env:INCLUDE = "$($env:WATCOM)\h;$($env:WATCOM)\h\nt"
        $env:LIB = $null
        if (-not (Run-WLeg "w-ow" "ow" @("-ox"))) { $bad = $true }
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
