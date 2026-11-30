# test-aucore.ps1 - the host test of the audio core's class table
# (src\class\audio\rdcuaucl.c; design record 0043, section 11; roadmap task
# 7.10, its second step), built and run with the project's compilers on the
# build host (Windows), as console programs with each compiler's own C
# library (a host test is not driver code):
#
#   msvc6     MSVC 6.0 (RDCU_MSVC6), x86
#   ow        Open Watcom 2's wcl386 (WATCOM), x86
#
#   powershell -NoProfile -ExecutionPolicy Bypass -File scripts\test-aucore.ps1
#       [-Compiler msvc6,ow] [-Out <dir>] [-Rebuild]
#       [-NoMutants]
#
# The test: tests\host\rdcuautt.c, the class table with the stream engine
# under it on the fake lower edge (tests\host\rdcuclfl.c, its class requests
# answered by the test's device model) bound to the fake host
# (tests\host\rdcuclfh.c by rdcuclfb.c, with its stacks rdcuclfw.c). Then the
# mutants: copies of rdcuaucl.c, and one of rdcuaues.c for the call the
# table added to the engine, each with one rule broken, each built and run
# with rdcuautt.c, and caught when a test fails. The base types are in src/include/rdcutypes.h. Exit 0
# when the test built without a warning and passed, and every mutant was
# caught; 1 otherwise.
#
# Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.

[CmdletBinding()]
param(
    [ValidateSet("msvc6", "ow")]
    [string[]]$Compiler = @("msvc6", "ow"),
    [switch]$Rebuild,
    [string]$Out = "",
    [switch]$NoMutants,
    [int]$AlterJobs = 0
)

$ErrorActionPreference = "Stop"
Set-StrictMode -Version 2.0
$Root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot "..")).Path
# The altered copies run on -AlterJobs workers (altpar.ps1): half the processors, at most 4, when not given; 1 runs them one after another.
. (Join-Path $PSScriptRoot "altpar.ps1")
$AltJobs = Get-AlterJobs $AlterJobs
# Kits: RDCU_MSVC6 and WATCOM win when set; else tools\MSVC600 or tools\msvc6, and tools\watcom.
if (-not $env:RDCU_MSVC6) { foreach ($kitName in @("MSVC600", "msvc6")) { $kitDir = Join-Path $Root "tools\$kitName"; if (Test-Path -LiteralPath (Join-Path $kitDir "VC98\BIN\CL.EXE")) { $env:RDCU_MSVC6 = $kitDir; break } } }
if (-not $env:WATCOM) { $kitDir = Join-Path $Root "tools\watcom"; if (Test-Path -LiteralPath $kitDir) { $env:WATCOM = $kitDir } }
. (Join-Path $PSScriptRoot "testcache.ps1")
if ($Out -eq "") { $Out = Join-Path $Root "out\aucore-test" }
# A full path: the altered copies run in working folders of their own (altpar.ps1).
$Out = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Out)

$Audio = "$Root\src\class\audio"
$H = "$Root\tests\host"
$WatchRefs = Join-Path $H "rdcuauwk.h"
$Core = @("$Audio\rdcuaucl.c", "$Audio\rdcuaues.c", "$Audio\rdcuaupl.c", "$Audio\rdcuaura.c",
          "$Audio\rdcuaufb.c", "$Audio\rdcuaupc.c", "$Audio\rdcuaucv.c", "$Audio\rdcuauck.c",
          "$Audio\rdcuaudv.c", "$Audio\rdcuaudd.c", "$Audio\rdcuaud1.c", "$Audio\rdcuaum1.c",
          "$Audio\rdcuaufm.c", "$Audio\rdcuaud3.c", "$Audio\rdcuaulv.c", "$Audio\rdcuaucp.c", "$Audio\rdcuauca.c", "$Audio\rdcuauvo.c", "$Audio\rdcuauct.c")
$Tests = [ordered]@{
    "rdcuautt" = @("$H\rdcuautt.c", "$H\rdcuclfl.c", "$H\rdcuclfb.c", "$H\rdcuclfh.c", "$H\rdcuclfw.c") + $Core
}
$Inc = @("$Audio", "$Root\src\include", "$H")

$NL = "`r`n"
# Each mutant: a name, the rule it breaks, the file it alters (rdcuaucl.c
# unless File says rdcuaues.c), and its edits (fragment, replacement).
$Mutants = @(
    @{ Name = "v1-version-not-passed"; Rule = "Audio 1.0 version not passed to engine";
       Edits = @(, @("    cfg.Version = inst->Info.Version;", "    cfg.Version = 0;")) },
    @{ Name = "v1-d7-not-passed"; Rule = "MPO control not passed to engine";
       Edits = @(, @("    cfg.EpControls = alt->EpControls;", "    cfg.EpControls = 0;")) },
    @{ Name = "v1-tag-not-passed"; Rule = "MPO IN wire tag not passed to engine";
       Edits = @(, @("    cfg.FormatTag = alt->FormatTag;", "    cfg.FormatTag = 0;")) },
    @{ Name = "v1-synch-not-passed"; Rule = "adaptive source synch endpoint not passed";
       Edits = @(, @("(cfg.Version == 1 && RdcuUacPlanSync(alt) == 2)))", "(0)))")) },
    @{ Name = "mixer-capture-unasked"; Rule = "partial capture SET rewrites unasked hardware channels";
       Edits = @(, @("l->Range, l->Have & l->OwnedVolume, l->Level,", "l->Range, l->Have, l->Level,")) },
    @{ Name = "mixer-channel-zero"; Rule = "Feature Unit channel lost from wValue";
       Edits = @(, @("    setup[2] = channel;", "    setup[2] = 0;")) },
    @{ Name = "mixer-uac1-selector"; Rule = "1.0 selector sent with 2.0's control selector";
       Edits = @(, @("        if (is_selector) sel = 0;", "        if (is_selector) sel = 1;")) },
    @{ Name = "mixer-reset-known"; Rule = "levels not invalidated by an ended reset";
       Edits = @(, @("    AuMixerInvalidate(inst);$NL    inst->AltSeq = ended;", "    inst->AltSeq = ended;")) },
    @{ Name = "mixer-cap-master"; Rule = "a capture master changes only one cached channel";
       Edits = @(, @("        if (volume && l->Map.VolumeMode == UAC_VOL_MASTER) {", "        if (0) {")) },
    @{ Name = "mixer-no-source-restore"; Rule = "owned selector not restored";
       Edits = @(, @("    m->RestoreSource = m->OwnedSource;", "    m->RestoreSource = 0;")) },
    @{ Name = "mixer-software-gain"; Rule = "software gains not passed upward";
       Edits = @(, @("gain[n] = inst->Mixer != NULL ? (unsigned long)inst->Mixer->Render.Gain[n] : UAC_VOL_UNITY;", "gain[n] = UAC_VOL_UNITY;")) },
    @{ Name = "ring-not-passed"; Rule = "the host's ring not given to the engine";
       Edits = @(, @("    cfg.RingBytes = start->RingBytes;", "    cfg.RingBytes = 0;")) },
    @{ Name = "ring-checked-late"; Rule = "a ring under three transfers found only after the clock and the alternate";
       Edits = @(, @("    st = RdcuAuEsCheck(&cfg);$NL    if (st != RDCUCL_OK)$NL        return st;", "    st = RDCUCL_OK;")) },
    @{ Name = "clock-not-set"; Rule = "a 2.0 start sets no clock";
       Edits = @(, @("    if (inst->Info.Version != 1 && !inst->Desc->Listed) {", "    if (0) {")) },
    @{ Name = "clock-not-released"; Rule = "a stop keeps the clock's claim";
       Edits = @(, @("    if (slot->Claimed) {$NL        RdcuUacClockRelease(&inst->Clocks, &slot->Path, (unsigned int)slot->Rate);$NL        slot->Claimed = FALSE;$NL    }$NL    AuHold(inst, slot);$NL    return st;", "    AuHold(inst, slot);$NL    return st;")) },
    @{ Name = "release-never"; Rule = "the alternate never put back to 0";
       Edits = @(, @("            st = RdcuAuEsRelease(slot->Es, &wait);", "            st = RDCUCL_OK;")) },
    @{ Name = "release-while-suspended"; Rule = "a release sent to a suspended device";
       Edits = @(, @("        if (!slot->Running && !inst->Suspended && slot->Es != NULL &&", "        if (!slot->Running && slot->Es != NULL &&")) },
    @{ Name = "suspend-no-stop"; Rule = "a suspend leaves the streams running";
       Edits = @(, @("        if (AuStopSlot(inst, slot, FALSE) == RDCUCL_E_KEPT)", "        if (0)")) },
    @{ Name = "suspend-quiet-kept"; Rule = "QUIET answered while a kept transfer is held";
       Edits = @(, @("    if (inst->Held != 0)$NL        quiet = FALSE;", "    if (0)$NL        quiet = FALSE;")) },
    @{ Name = "suspend-not-told"; Rule = "a stream the suspend ended not told";
       Edits = @(, @("        AuTell(slot, told, RDCUCL_E_CANCELLED);$NL    }$NL    if (inst->Held", "    }$NL    if (inst->Held")) },
    @{ Name = "start-while-suspended"; Rule = "a start taken between Suspend and Resume";
       Edits = @(, @("    if (inst->Suspended)$NL        return RDCUCL_E_REFUSED;$NL    if (RdcuUacPlanPick", "    if (RdcuUacPlanPick")) },
    @{ Name = "resume-lost-kept"; Rule = "the alternates kept after a resume from a re-initialization";
       Edits = @(, @("    if (hint != RDCUCL_RESUME_SAME)", "    if (0)")) },
    @{ Name = "resume-same-forgets"; Rule = "the alternates forgotten after a resume SAME";
       Edits = @(, @("    if (hint != RDCUCL_RESUME_SAME)", "    if (1)")) },
    @{ Name = "reset-closes-stale"; Rule = "a stream's pipes closed again after a reset closed them";
       Edits = @(, @("        if (gone)$NL            RdcuAuEsForget(slot->Es);", "        if (0)$NL            RdcuAuEsForget(slot->Es);")) },
    @{ Name = "reset-no-wait"; Rule = "a reset does not wait for a section running";
       Edits = @(, @("        busy = inst->Section;", "        busy = FALSE;")) },
    @{ Name = "section-beside-reset"; Rule = "a section begun while a reset runs";
       Edits = @(, @("        resetting = inst->Resetting;", "        resetting = FALSE;")) },
    @{ Name = "reset-not-halted"; Rule = "a running stream not marked halted by a reset";
       Edits = @(, @("                inst->Slot[i].Halted = inst->Slot[i].Running;", "                inst->Slot[i].Halted = FALSE;")) },
    @{ Name = "reset-end-not-counted"; Rule = "a reset's end never taken";
       Edits = @(, @("    inst->Ended++;", "    ;")) },
    @{ Name = "detach-under-reset"; Rule = "a detach beside a reset closes and frees";
       Edits = @(, @("    if (reset)$NL        return;$NL    AuAfterReset(inst);", "    AuAfterReset(inst);")) },
    @{ Name = "reset-alt-kept"; Rule = "the alternates kept across a reset";
       Edits = @(, @("        RdcuUacPaceAltInit(&slot->Alt);$NL    }$NL    AuMixerInvalidate(inst);$NL    inst->AltSeq = ended;", "    }$NL    AuMixerInvalidate(inst);$NL    inst->AltSeq = ended;")) },
    @{ Name = "reset-not-told"; Rule = "a stream a reset ended not told";
       Edits = @(, @("            AuTell(slot, told, RDCUCL_E_CANCELLED);$NL        }$NL        RdcuUacPaceAltInit", "        }$NL        RdcuUacPaceAltInit")) },
    @{ Name = "uac1-no-preselect"; Rule = "a 1.0 endpoint's rate set before its alternate";
       Edits = @(, @("        st = AuPreSelect(inst, slot, alt->Interface, alt->Alternate);", "        st = RDCUCL_OK;")) },
    @{ Name = "uac1-no-rate"; Rule = "a 1.0 endpoint's rate never set";
       Edits = @(, @("            rc = RdcuUacEndpointRate(AuRequest, inst, alt, (unsigned int)start->Rate, &actual);", "            rc = UAC_OK;")) },
    @{ Name = "request-recipient"; Rule = "an endpoint's request sent to the interface";
       Edits = @(, @("0x20 | (inst->CtlEndpoint ? 0x02 : 0x01));", "0x20 | 0x01);")) },
    @{ Name = "request-index"; Rule = "an entity's request with the interface and entity swapped";
       Edits = @(, @("        setup[4] = (UCHAR)inst->Info.Control;$NL        setup[5] = entity;", "        setup[4] = entity;$NL        setup[5] = (UCHAR)inst->Info.Control;")) },
    @{ Name = "gone-not-kept"; Rule = "a start taken after the device left";
       Edits = @(, @("        st = RdcuAuEsStop(slot->Es);$NL        if (st == RDCUCL_E_GONE)$NL            inst->Gone = TRUE;", "        st = RdcuAuEsStop(slot->Es);")) },
    @{ Name = "busy-not-refused"; Rule = "a start of a running stream taken";
       Edits = @(, @("        if (slot->Es->State != RDCUAU_ES_S_ENDED)$NL            return RDCUCL_E_BUSY;", "        if (0)$NL            return RDCUCL_E_BUSY;")) },
    @{ Name = "queue-ignored"; Rule = "RdcUsbAudioQueueMs not given to the engine";
       Edits = @(, @("    cfg.QueueMs = inst->QueueMs;", "    cfg.QueueMs = UAC_QUEUE_NONE;")) },
    @{ Name = "grow-ignored"; Rule = "RdcUsbAudioQueueGrow not given to the engine";
       Edits = @(, @("    cfg.Grow = inst->Grow;", "    cfg.Grow = 0;")) },
    @{ Name = "loss-ignored"; Rule = "RdcUsbAudioFeedbackLoss not given to the engine";
       Edits = @(, @("    cfg.LossPolicy = inst->Loss;", "    cfg.LossPolicy = UAC_LOSS_END;")) },
    @{ Name = "release-ms-ignored"; Rule = "RdcUsbAudioAltReleaseMs not given to the pacing";
       Edits = @(, @("    pace.ReleaseMs = raw;", "    pace.ReleaseMs = UAC_PACE_NONE;")) },
    @{ Name = "hold-ms-ignored"; Rule = "RdcUsbAudioAltHoldMs not given to the pacing";
       Edits = @(, @("    pace.HoldMs = raw;", "    pace.HoldMs = UAC_PACE_NONE;")) },
    @{ Name = "ended-not-stopped"; Rule = "a stream that ended by itself left open by Work";
       Edits = @(, @("                (void)AuStopSlot(inst, slot, FALSE);$NL            } else if (r < next) {", "                ;$NL            } else if (r < next) {")) },
    @{ Name = "failed-start-alt-held"; Rule = "a 1.0 alternate a failed start selected never put back";
       Edits = @(, @("            slot->Es->Alt = &slot->Alt;", "            ;")) },
    @{ Name = "detach-leaves-running"; Rule = "a detach leaves streams running";
       Edits = @(, @("            (void)AuStopSlot(inst, &inst->Slot[i], FALSE);", "            ;")) },
    @{ Name = "uac3-taken"; Rule = "a 3.0 function opened while RdcUsbAudioUac3 is 0";
       Edits = @(, @("        if (!uac3)$NL            return RDCUCL_E_NOT_SUPPLIED;", "        if (0)$NL            return RDCUCL_E_NOT_SUPPLIED;")) },
    @{ Name = "uac3-storage-freed"; Rule = "the translated descriptor storage freed at attach";
       Edits = @(, @("        inst->Uac3 = w3;", "        RdcuClMemFree(w3);")) },
    @{ Name = "uac3-power-not-set"; Rule = "a 3.0 start sets no power domain";
       Edits = @(, @("        (void)RdcuUac3Power(inst->Uac3, AuRequest, inst);", "        ;")) },
    @{ Name = "not-given-taken"; Rule = "an interface the host did not give started";
       Edits = @(, @("n >= inst->Slots || !inst->Slot[n].Given)", "n >= inst->Slots)")) },
    @{ Name = "feedback-dropped"; Rule = "an asynchronous OUT started with no feedback endpoint";
       Edits = @(, @("    if (alt->FeedbackEndpoint != 0 && (!start->Capture ||$NL        (cfg.Version == 1 && RdcuUacPlanSync(alt) == 2))) {", "    if (0) {")) },
    @{ Name = "engine-forget-keeps"; Rule = "the engine's forget keeps the pipes' handles"; File = "rdcuaues.c";
       Edits = @(, @("    es->DataPipe = NULL;$NL    es->FbPipe = NULL;$NL}", "    ;$NL}")) }
)

function Build-Test {
    # Builds test $Name from $Srcs. Returns the exe path, or "" when the
    # build failed; $script:Warn gets the warnings. The image's lock, taken
    # by the reuse check, is kept for the caller, which lets it go
    # (Exit-TestLock) once the test program has run; it is let go here on a
    # failed build and on anything that throws.
    param([string]$C, [string]$Dir, [string]$Name, [string[]]$Srcs)
    New-Item -ItemType Directory -Force -Path $Dir | Out-Null
    $exe = Join-Path $Dir "$Name.exe"
    $log = Join-Path $Dir "$Name.build.log"
    $srcs = $Srcs
    $inc = $Inc
    $old = $ErrorActionPreference
    $since = [DateTime]::UtcNow
    $built = 0
    $ok = $false
    try {
        $ErrorActionPreference = "Continue"
        if ($C -eq "msvc6") {
            $i = @($inc | ForEach-Object { "-I$_" })
            $stamp = Get-TestStamp "cl.exe" $srcs $inc "-nologo -W3 $($i -join ' ') -Fe$exe -Fo$Dir\" -ToolDirs $kitDirs
            $reuse = Test-TestReuse $exe $stamp $log -Rebuild:$Rebuild -Hold
            if (-not $reuse) { & cl.exe -nologo -W3 @i "-Fe$exe" "-Fo$Dir\" @srcs *> $log; if ($LASTEXITCODE -ne 0 -and (Test-CompilerFault $log)) { Write-Host ("{0}: compiler fault ({1}), built once more" -f $log, (Get-CompilerFault $log)); & cl.exe -nologo -W3 @i "-Fe$exe" "-Fo$Dir\" @srcs *> $log }; $built = $LASTEXITCODE }
        } else {
            $i = @($inc | ForEach-Object { "-i=$_" })
            $stamp = Get-TestStamp "wcl386.exe" $srcs $inc "-zq -w3 -bt=nt $($i -join ' ') -fe=$exe -fo=$Dir\" -ToolDirs $kitDirs -ForcedInclude $WatchRefs
            $reuse = Test-TestReuse $exe $stamp $log -Rebuild:$Rebuild -Hold
            if (-not $reuse) { & wcl386.exe -zq -w3 -bt=nt "-fi=$WatchRefs" @i "-fe=$exe" "-fo=$Dir\" @srcs *> $log; $built = $LASTEXITCODE }
        }
        $ErrorActionPreference = $old
        $script:Warn = @(Get-Content -LiteralPath $log | Where-Object { $_ -match "warning|Warning!" })
        if (-not $reuse) { Set-TestStamp $exe $stamp $since $built $log -Hold }
        if (-not $reuse -and -not (Test-TestBuilt $exe $since $built)) {
            Get-Content -LiteralPath $log | Select-Object -First 15 | ForEach-Object { Write-Host "   $_" }
            return ""
        }
        $ok = $true
        return $exe
    } finally {
        $ErrorActionPreference = $old
        if (-not $ok) { Exit-TestLock $exe }
    }
}

$bad = $false
$Sources = @{
    "rdcuaucl.c" = [System.IO.File]::ReadAllText((Join-Path $Audio "rdcuaucl.c"))
    "rdcuaues.c" = [System.IO.File]::ReadAllText((Join-Path $Audio "rdcuaues.c"))
}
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
        } else {
            if (-not $env:WATCOM) { Write-Host "$c`: WATCOM not set"; $bad = $true; continue }
            $bin = Join-Path $env:WATCOM "binnt64"
            if (-not (Test-Path -LiteralPath (Join-Path $bin "wcl386.exe"))) { $bin = Join-Path $env:WATCOM "binnt" }
            $env:PATH = "$bin;$oldPath"
            $env:INCLUDE = "$($env:WATCOM)\h;$($env:WATCOM)\h\nt"
            $env:LIB = ""
            $kitDirs = @($bin)
        }
        foreach ($t in $Tests.Keys) {
            $exe = Build-Test $c $dir $t $Tests[$t]
            if ($exe -eq "") {
                Write-Host "$c $t`: BUILD FAILED"
                $bad = $true
                continue
            }
            try { $outText = & $exe 2>&1; $rc = $LASTEXITCODE } finally { Exit-TestLock $exe }
            $outText | ForEach-Object { Write-Host "   $_" }
            Write-Host ("{0} {1}: exit {2}, {3} build warnings" -f $c, $t, $rc, $script:Warn.Count)
            $script:Warn | ForEach-Object { Write-Host "   $_" }
            if ($rc -ne 0 -or $script:Warn.Count -ne 0) { $bad = $true }
        }
        if ($NoMutants) { continue }
        # Each copy's verdict: "caught", else what went wrong (altpar.ps1).
        $verdicts = Invoke-AlteredCopies -Items $Mutants -Jobs $AltJobs -WorkDir (Join-Path $dir "altpar") -Body {
            param($mu)
            $file = "rdcuaucl.c"
            if ($mu.ContainsKey("File")) { $file = $mu.File }
            $text = $Sources[$file]
            $applies = $true
            foreach ($e in $mu.Edits) {
                $at = $text.IndexOf($e[0], [System.StringComparison]::Ordinal)
                if ($at -lt 0) { $applies = $false; break }
                $text = $text.Substring(0, $at) + $e[1] + $text.Substring($at + $e[0].Length)
            }
            if (-not $applies) {
                Write-Host ("{0} mutant {1}: its fragment is not in {2}" -f $c, $mu.Name, $file)
                return "not applied"
            }
            $mdir = Join-Path $dir ("mutant-" + $mu.Name)
            New-Item -ItemType Directory -Force -Path $mdir | Out-Null
            $mfile = Join-Path $mdir $file
            [System.IO.File]::WriteAllText($mfile, $text, (New-Object System.Text.ASCIIEncoding))
            $msrc = @($Tests["rdcuautt"] | ForEach-Object { if ($_ -eq "$Audio\$file") { $mfile } else { $_ } })
            $mexe = Build-Test $c $mdir "rdcuautt" $msrc
            if ($mexe -eq "") {
                Write-Host ("{0} mutant {1}: BUILD FAILED" -f $c, $mu.Name)
                return "build failed"
            }
            # a broken copy may fault, and its runtime's report on standard
            # error must not stop this script
            $ErrorActionPreference = "Continue"
            try { $mout = @(& $mexe 2>&1 | ForEach-Object { "$_" }); $mrc = $LASTEXITCODE } finally { Exit-TestLock $mexe }
            $ErrorActionPreference = "Stop"
            $summary = ($mout | Where-Object { $_ -match "^(rdcuautt:|FAIL)" } | Select-Object -Last 1)
            if ($mrc -eq 0) {
                Write-Host ("{0} mutant {1} ({2}): NOT CAUGHT" -f $c, $mu.Name, $mu.Rule)
                return "not caught"
            }
            Write-Host ("{0} mutant {1}: caught, exit {2}, {3}" -f $c, $mu.Name, $mrc, $summary)
            return "caught"
        }
        $caught = @($verdicts | Where-Object { $_ -eq "caught" }).Count
        if ($caught -ne $Mutants.Count) { $bad = $true }
        Write-Host ("{0} mutants: {1} of {2} caught" -f $c, $caught, $Mutants.Count)
    } finally {
        $env:PATH = $oldPath
        $env:INCLUDE = $oldInc
        $env:LIB = $oldLib
    }
}
if ($bad) { exit 1 }
exit 0
