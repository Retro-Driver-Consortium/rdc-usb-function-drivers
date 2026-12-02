# test-aufe.ps1 - the host test of the audio core's PortCls front end's
# pure part (src\class\audio\rdcuaufe.c; design record 0043, section 12.10;
# roadmap task 7.10, step 3), built and run with the project's compilers on
# the build host (Windows), as console programs with each compiler's own C
# library (a host test is not driver code):
#
#   msvc6     MSVC 6.0 (RDCU_MSVC6), x86
#   ow        Open Watcom 2's wcl386 -we (WATCOM), x86
#
#   powershell -NoProfile -ExecutionPolicy Bypass -File scripts\test-aufe.ps1
#       [-Compiler msvc6,ow] [-Out <dir>] [-Rebuild]
#       [-NoMutants]
#
# The test: tests\host\rdcuautf.c, the pure part over the arrived modules it
# calls and functions of the test's own parsed by the core's parsers. Then
# the mutants: copies of rdcuaufe.c each with one rule broken, each built
# and run with rdcuautf.c, and caught when a test fails. No contract header is needed by the pure part. Exit 0 when the test built
# without a warning and passed, and every mutant was caught; 1 otherwise.
#
# Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.

[CmdletBinding()]
param(
    [ValidateSet("msvc6", "ow")]
    [string[]]$Compiler = @("msvc6", "ow"),
    [switch]$Rebuild,
    [string]$Out = "",
    [switch]$NoMutants
)

$ErrorActionPreference = "Stop"
Set-StrictMode -Version 2.0
. (Join-Path $PSScriptRoot "altpar.ps1")
$Root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot "..")).Path
. (Join-Path $PSScriptRoot "host-test-manifest.ps1")
# Kits: RDCU_MSVC6 and WATCOM win when set; else tools\MSVC600 or tools\msvc6, and tools\watcom.
if (-not $env:RDCU_MSVC6) { foreach ($kitName in @("MSVC600", "msvc6")) { $kitDir = Join-Path $Root "tools\$kitName"; if (Test-Path -LiteralPath (Join-Path $kitDir "VC98\BIN\CL.EXE")) { $env:RDCU_MSVC6 = $kitDir; break } } }
if (-not $env:WATCOM) { $kitDir = Join-Path $Root "tools\watcom"; if (Test-Path -LiteralPath $kitDir) { $env:WATCOM = $kitDir } }
. (Join-Path $PSScriptRoot "testcache.ps1")
if ($Out -eq "") { $Out = Join-Path $Root "out\aufe-test" }

$Audio = "$Root\src\class\audio"
$H = "$Root\tests\host"
$WatchRefs = Join-Path $H "rdcuauwk.h"
$Pure = @("$Audio\rdcuaufe.c", "$Audio\rdcuaupl.c", "$Audio\rdcuaucv.c", "$Audio\rdcuauvo.c", "$Audio\rdcuauct.c",
          "$Audio\rdcuaudv.c", "$Audio\rdcuaudd.c", "$Audio\rdcuaud1.c", "$Audio\rdcuaum1.c", "$Audio\rdcuaufm.c")
$Tests = [ordered]@{
    "rdcuautf" = @("$H\rdcuautf.c") + $Pure
}
$Inc = @("$Audio", "$Root\src\include", "$H")

$NL = "`r`n"
# Each mutant: a name, the rule it breaks, and its edits (fragment,
# replacement) of rdcuaufe.c.
$Mutants = @(
    @{ Name = "mixer-no-source-pins"; Rule = "selector source pins absent";
       Edits = @(, @("    out->Sources = sources >= 2 ? sources : 1;", "    out->Sources = 1;")) },
    @{ Name = "mixer-no-render-mute"; Rule = "render MUTE node absent";
       Edits = @(, @("last = FeMixerNode(out, RDCUAU_FE_MUTE, 0);", "last = FeMixerNode(out, RDCUAU_FE_SUM, 0);")) },
    @{ Name = "mixer-gain-skipped"; Rule = "gain not applied before wire conversion";
       Edits = @(, @(("        if (gain != 0) RdcuUacVolScale(bytes, n, (unsigned int)wire->WireSubslot,",
                 "                                      (unsigned int)wire->Channels, gain, UAC_VOL_CHANNELS);",
                 "" -join $NL), "")) },
    @{ Name = "rank-ascending"; Rule = "playback's ranges not 48 kHz and 44.1 kHz first";
       Edits = @(@("static unsigned long FeRank(unsigned long capture, unsigned long rate)$NL{$NL", "static unsigned long FeRank(unsigned long capture, unsigned long rate)$NL{$NL    (void)rate;$NL"),
                 @("    return rate == 48000UL ? 0UL : rate == 44100UL ? 1UL : 2UL;$NL", "    return 0UL;$NL")) },
    @{ Name = "rank-capture-48"; Rule = "capture's ranges ranked as playback's";
       Edits = @(, @("    if (capture)$NL        return 0;$NL", "    (void)capture;$NL")) },
    @{ Name = "pick-pin-format"; Rule = "a converted format picked by its pin format, not the wire's";
       Edits = @(, @("f->Channels, f->WireSubslot,$NL                                UAC_PLAN_BITS(f->FormatTag, f->WireBits),", "f->Channels, f->Subslot,$NL                                f->Bits,")) },
    @{ Name = "offer-skipped"; Rule = "a converted format offered at a rate the native one carries";
       Edits = @(, @("    dir->Count = RdcuUacPlanOffer(dir->Format, dir->RateCount, &dir->Rate[0][0],$NL                                  (unsigned int)RDCUAU_FE_RATES, (unsigned int)dir->Count);", "    ;")) },
    @{ Name = "lookup-mask-ignored"; Rule = "a stream's positions not held to the device's";
       Edits = @(, @("            if (pcm->Mask != RDCUAU_FE_NO_MASK && pcm->Mask != 0 && device != 0 && pcm->Mask != device)", "            if (0)")) },
    @{ Name = "lookup-capture-bits"; Rule = "capture taken with no room for the device's bits";
       Edits = @(, @("(dir->Capture && x->Bits > pcm->Bits)", "0")) },
    @{ Name = "start-pin-subslot"; Rule = "a start asking the pin's subslot, not the wire's";
       Edits = @(, @("    start->Subslot = f->WireSubslot;", "    start->Subslot = f->Subslot;")) },
    @{ Name = "extensible-24"; Rule = "a 24-bit container answered as a plain WAVEFORMATEX";
       Edits = @(, @("out->Channels > 2 || out->Container != 16 ||", "out->Channels > 2 ||")) },
    @{ Name = "admit-channels"; Rule = "a client range of fewer channels admitted";
       Edits = @(, @("    if (maxChannels != 0xFFFFFFFFUL && maxChannels < o->Channels)$NL        return 0;$NL", "    (void)maxChannels;$NL")) },
    @{ Name = "parse-blockalign"; Rule = "a block align that does not fit taken";
       Edits = @(, @("        w->BlockAlign != w->Channels * (container / 8) ||", "")) },
    @{ Name = "parse-mask-count"; Rule = "more positions than channels taken";
       Edits = @(, @("        if (ones > w->Channels)", "        if (0)")) },
    @{ Name = "fill-not-cleared"; Rule = "a byte taken from the ring not cleared";
       Edits = @(, @("        FeZero(buffer + r->Filled, part);", "        ;")) },
    @{ Name = "position-completed"; Rule = "playback's completions reported as its position";
       Edits = @(, @("    return capture ? r->Completed : r->Filled;$NL", "    (void)capture;$NL    return r->Completed;$NL")) },
    @{ Name = "room-no-floor"; Rule = "a ring under 16 KB";
       Edits = @(, @("    if (want < RDCUAU_FE_RING_MIN)$NL        want = RDCUAU_FE_RING_MIN;$NL", "")) },
    @{ Name = "notify-every"; Rule = "every completion notifies";
       Edits = @(, @("        notify = n >= r->NotifyBytes;", "        notify = 1;")) },
    @{ Name = "write-no-notify"; Rule = "capture's writes never notify";
       Edits = @(, @("            r->Pending %= r->NotifyBytes;$NL            notify = 1;", "            r->Pending %= r->NotifyBytes;")) },
    @{ Name = "setused-unaligned"; Rule = "a buffer size of part frames taken";
       Edits = @(, @("    r->Used = r->BlockAlign != 0 ? size - size % r->BlockAlign : 0;", "    r->Used = size;")) },
    @{ Name = "bound-ring-bytes"; Rule = "the engine's bound given in the ring's bytes, not the wire's";
       Edits = @(, @("    return frames * wire->WireFrame;", "    return r->Used;")) },
    @{ Name = "conv-skipped"; Rule = "a converted format filled as PCM";
       Edits = @(, @("void RdcuAuFeFillGain(RDCUAU_FE_RING *r, unsigned char *buffer, const RDCUAU_FE_WIRE *wire,$NL                      unsigned char *bytes, unsigned long n, const unsigned long *gain)$NL{$NL    unsigned char ring[2 * FE_CONV_SAMPLES];$NL    unsigned long frames, step, m;$NL$NL    if (wire->Tag == UAC_TAG_PCM ||", "void RdcuAuFeFillGain(RDCUAU_FE_RING *r, unsigned char *buffer, const RDCUAU_FE_WIRE *wire,$NL                      unsigned char *bytes, unsigned long n, const unsigned long *gain)$NL{$NL    unsigned char ring[2 * FE_CONV_SAMPLES];$NL    unsigned long frames, step, m;$NL$NL    if (1 ||")) },
    @{ Name = "progress-wire"; Rule = "a converted transfer's wire bytes counted as the ring's";
       Edits = @(, @("        n = n / wire->WireFrame * wire->RingFrame;", "        ;")) },
    @{ Name = "time-no-rest"; Rule = "the part second dropped from the time";
       Edits = @(, @("    FeMul(rest, 10000000UL, &ph, &pl);", "    ph = 0;$NL    pl = 0;")) },
    @{ Name = "categories-render"; Rule = "RENDER claimed by a capture-only device";
       Edits = @(, @("    return RDCUAU_FE_CAT_AUDIO | (render ? RDCUAU_FE_CAT_RENDER : 0UL) |$NL", "    (void)render;$NL    return RDCUAU_FE_CAT_AUDIO | RDCUAU_FE_CAT_RENDER |$NL")) },
    @{ Name = "links-pin-to-pin"; Rule = "two filter pins joined with no node between taken";
       Edits = @(, @("        if (l->FromNode == FN && l->ToNode == FN)$NL            return RDCUAU_FE_TOPO_PIN_TO_PIN;", "        if (0)$NL            return RDCUAU_FE_TOPO_PIN_TO_PIN;")) },
    @{ Name = "hold-quiet"; Rule = "the remove hold not waiting out a quiet time";
       Edits = @(@("                       unsigned long heldMs)$NL{$NL", "                       unsigned long heldMs)$NL{$NL    (void)quietMs;$NL"),
                 @("    return streams != 0 || busy != 0 || quietMs < RDCUAU_FE_REMOVE_QUIET_MS;$NL", "    return streams != 0 || busy != 0;$NL")) },
    @{ Name = "take-power"; Rule = "the remove hold taken for a device powered down";
       Edits = @(, @("    return d0 != 0 && (streams != 0 || opens != 0 || busy != 0);$NL", "    (void)d0;$NL    return (streams != 0 || opens != 0 || busy != 0);$NL")) },
    @{ Name = "wake-surprised"; Rule = "D0 asked after a surprise removal";
       Edits = @(, @("    return old != 0 && surprised == 0 && down != 0;$NL", "    (void)surprised;$NL    return old != 0 && down != 0;$NL")) }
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
            $stamp = Get-TestStamp "cl.exe" (@($srcs) + $HostTestManifestInputs) $inc "-nologo -W3 /WX $($i -join ' ') -Fe$exe -Fo$Dir\" -ToolDirs $kitDirs
            $reuse = Test-TestReuse $exe $stamp $log -Rebuild:$Rebuild -Hold
            if (-not $reuse) { Invoke-HostTestCl $exe -nologo -W3 /WX @i "-Fe$exe" "-Fo$Dir\" @srcs *> $log; if ($LASTEXITCODE -ne 0 -and (Test-CompilerFault $log)) { Write-Host ("{0}: compiler fault ({1}), built once more" -f $log, (Get-CompilerFault $log)); Invoke-HostTestCl $exe -nologo -W3 /WX @i "-Fe$exe" "-Fo$Dir\" @srcs *> $log }; $built = $LASTEXITCODE }
        } else {
            $i = @($inc | ForEach-Object { "-i=$_" })
            $stamp = Get-TestStamp "wcl386.exe" (@($srcs) + $HostTestManifestInputs) $inc "-zq -w3 -we -bt=nt $($i -join ' ') -fe=$exe -fo=$Dir\" -ToolDirs $kitDirs -ForcedInclude $WatchRefs
            $reuse = Test-TestReuse $exe $stamp $log -Rebuild:$Rebuild -Hold
            if (-not $reuse) { Invoke-HostTestWcl $exe -zq -w3 -we -bt=nt "-fi=$WatchRefs" @i "-fe=$exe" "-fo=$Dir\" @srcs *> $log; $built = $LASTEXITCODE }
        }
        $ErrorActionPreference = $old
        $script:Warn = @(Get-Content -LiteralPath $log | Where-Object { $_ -match "warning|Warning!" })
        if ($script:Warn.Count -ne 0) { $built = 1 }
        if (-not $reuse -or $script:Warn.Count -ne 0) { Set-TestStamp $exe $stamp $since $built $log -Hold }
        if ($built -ne 0 -or (-not $reuse -and -not (Test-TestBuilt $exe $since $built))) {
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
$Source = [System.IO.File]::ReadAllText((Join-Path $Audio "rdcuaufe.c"))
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
            try { $outText = Invoke-HostTestImage $exe 2>&1; $rc = $LASTEXITCODE } finally { Exit-TestLock $exe }
            $outText | ForEach-Object { Write-Host "   $_" }
            Write-Host ("{0} {1}: exit {2}, {3} build warnings" -f $c, $t, $rc, $script:Warn.Count)
            $script:Warn | ForEach-Object { Write-Host "   $_" }
            if ($rc -ne 0 -or $script:Warn.Count -ne 0) { $bad = $true }
        }
        if ($NoMutants) { continue }
        $caught = 0
        foreach ($mu in $Mutants) {
            $text = $Source
            $applies = $true
            foreach ($e in $mu.Edits) {
                $at = $text.IndexOf($e[0], [System.StringComparison]::Ordinal)
                if ($at -lt 0) { $applies = $false; break }
                $text = $text.Substring(0, $at) + $e[1] + $text.Substring($at + $e[0].Length)
            }
            if (-not $applies) {
                Write-Host ("{0} mutant {1}: its fragment is not in rdcuaufe.c" -f $c, $mu.Name)
                $bad = $true
                continue
            }
            $mdir = Join-Path $dir ("mutant-" + $mu.Name)
            New-Item -ItemType Directory -Force -Path $mdir | Out-Null
            $mfile = Join-Path $mdir "rdcuaufe.c"
            [System.IO.File]::WriteAllText($mfile, $text, (New-Object System.Text.ASCIIEncoding))
            $msrc = @($Tests["rdcuautf"] | ForEach-Object { if ($_ -eq "$Audio\rdcuaufe.c") { $mfile } else { $_ } })
            $mexe = Build-Test $c $mdir "rdcuautf" $msrc
            if ($mexe -eq "") {
                Write-Host ("{0} mutant {1}: BUILD FAILED" -f $c, $mu.Name)
                $bad = $true
                continue
            }
            # a broken copy may fault, and its runtime's report on standard
            # error must not stop this script
            $ErrorActionPreference = "Continue"
            try { $mout = @(Invoke-HostTestImage $mexe 2>&1 | ForEach-Object { "$_" }); $mrc = $LASTEXITCODE } finally { Exit-TestLock $mexe }
            $ErrorActionPreference = "Stop"
            $summary = ($mout | Where-Object { $_ -match "^(rdcuautf:|FAIL)" } | Select-Object -Last 1)
            if ($mrc -eq 0) {
                Write-Host ("{0} mutant {1} ({2}): NOT CAUGHT" -f $c, $mu.Name, $mu.Rule)
                $bad = $true
            } else {
                $caught++
                Write-Host ("{0} mutant {1}: caught, exit {2}, {3}" -f $c, $mu.Name, $mrc, $summary)
            }
        }
        Write-Host ("{0} mutants: {1} of {2} caught" -f $c, $caught, $Mutants.Count)
    } finally {
        $env:PATH = $oldPath
        $env:INCLUDE = $oldInc
        $env:LIB = $oldLib
    }
}
if ($bad) { exit 1 }
exit 0
