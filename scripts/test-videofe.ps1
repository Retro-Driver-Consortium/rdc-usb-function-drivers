# test-videofe.ps1 - the host test of the webcam stream minidriver's front
# end parts with no system header (design record 0044, section 10; roadmap
# task 8.2), built and run with the project's compilers on the build host
# (Windows), as a console program with each compiler's own C library (a host
# test is not driver code):
#
#   msvc6     MSVC 6.0 (RDCU_MSVC6), x86
#   ow        Open Watcom 2's wcl386 -we (WATCOM), x86
#
#   powershell -NoProfile -ExecutionPolicy Bypass -File scripts\test-videofe.ps1
#       [-Compiler msvc6,ow] [-Out <dir>] [-Rebuild]
#       [-NoMutants] [-AlterJobs <n>]
#
# The test, tests\host\rdcuvdtf.c, holds the formats and the conversions to
# RGB24 of src\class\video\rdcuvdfm.c (the formats' part; the controls'
# part is added by a later change): the table built from cameras of the
# test's own, RGB24 before the frame it is made from and once for each size,
# an entry of its own for every YUY2, UYVY, NV12, I420 and Y800 frame and an
# MJPG entry for every MJPEG frame, no other format, the refused frames, the
# staging bound, the 128 bound, the match, and the five conversions against
# known frames. Then the mutants: copies of rdcuvdfm.c each with one rule
# broken, each built and run, and caught when the test fails.
# The base types are in src/include/rdcutypes.h. Exit 0 when the test built without a warning and passed,
# and every mutant was caught; 1 otherwise.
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
if ($Out -eq "") { $Out = Join-Path $Root "out\videofe-test" }
$Out = Resolve-HostTestOut $Out

$Video = "$Root\src\class\video"
$Tests = @{
    "rdcuvdtf" = @("$Root\tests\host\rdcuvdtf.c", "$Video\rdcuvdfm.c")
}
$Inc = @("$Video", "$Root\src\include", "$Root\tests\host")

# Each mutant: a name, the rule it breaks, and its edits (fragment,
# replacement) of rdcuvdfm.c.
$NL = "`r`n"
$Mutants = @(
    @{ Name = "odd-width"; Rule = "a YUY2, UYVY, NV12 or I420 frame of an odd width not offered";
       Edits = @(, @("if (Raw[k].EvenWidth && (fr->Width & 1)) return 0;", ";")) },
    @{ Name = "yuy2-size"; Rule = "a YUY2 frame's largest size equal to width times height times 2";
       Edits = @(, @("return fr->MaxFrameSize == bytes && bytes <= maxStage;", "return bytes <= maxStage;")) },
    @{ Name = "stage-bound"; Rule = "a frame past the staging buffer's bound left out";
       Edits = @(@("    ULONG bytes;$NL", "    ULONG bytes;$NL    (void)maxStage;$NL"),
                 @("    return fr->MaxFrameSize == bytes && bytes <= maxStage;$NL", "    return fr->MaxFrameSize == bytes;$NL")) },
    @{ Name = "overflow"; Rule = "the products' overflow checked";
       Edits = @(, @("if (a != 0 && b > 0xFFFFFFFFUL / a) return 1;", ";")) },
    @{ Name = "convert-room"; Rule = "the conversion's read room checked";
       Edits = @(@("       is refused before the source or the read is touched */$NL", "       is refused before the source or the read is touched */$NL    (void)dstBytes;$NL"),
                 @("    if (MulOverflow(stride, height, &dstNeed) || dstBytes < dstNeed) return 0;$NL", "    if (MulOverflow(stride, height, &dstNeed)) return 0;$NL")) },
    @{ Name = "convert-source"; Rule = "the conversion's source bytes checked";
       Edits = @(@("    ULONG stride, srcNeed, dstNeed, x, y;$NL", "    ULONG stride, dstNeed, x, y;$NL"),
                 @("       is refused before the source or the read is touched */$NL", "       is refused before the source or the read is touched */$NL    (void)srcBytes;$NL"),
                 @("    if (Yuy2Bytes(width, height, &srcNeed) || srcBytes < srcNeed) return 0;$NL", "")) },
    @{ Name = "stride-overflow"; Rule = "a width whose RGB24 row overflows refused";
       Edits = @(, @("if (width > (0xFFFFFFFFUL - 3u) / 3u) return 0;", "if (0) return 0;")) },
    @{ Name = "other-format"; Rule = "an H.264 format not offered";
       Edits = @(, @("} else if (F->FourCC == WINUSB_FCC_MJPG) {", "} else if (F->FourCC == WINUSB_FCC_MJPG || F->FourCC == WINUSB_FOURCC('H', '2', '6', '4')) {")) },
    @{ Name = "even-height"; Rule = "an NV12 or I420 frame of an odd height not offered";
       Edits = @(, @("if (Raw[k].EvenHeight && (fr->Height & 1)) return 0;", ";")) },
    @{ Name = "nv12-size"; Rule = "an NV12 frame's largest size its width times height times 3 / 2";
       Edits = @(, @("{ WINUSB_FCC_NV12, 12, 1, 1, 1 }", "{ WINUSB_FCC_NV12, 16, 1, 1, 1 }")) },
    @{ Name = "chroma-overflow"; Rule = "a 12-bit frame's chroma added with its overflow checked";
       Edits = @(, @("if (pixels > 0xFFFFFFFFUL - half) return 1;", ";")) },
    @{ Name = "rgb-once"; Rule = "one RGB24 entry for each size";
       Edits = @(@("ULONG RdcuVdFmBuild(const WINUSB_CAMERA *cam, ULONG maxStage, RDCUVDFM *table)$NL{$NL    ULONG fmt, frame;$NL", "ULONG RdcuVdFmBuild(const WINUSB_CAMERA *cam, ULONG maxStage, RDCUVDFM *table)$NL{$NL    ULONG fmt, frame;$NL    (void)RgbTaken;$NL"),
                 @("                if (!RgbTaken(table, fr->Width, fr->Height) &&$NL", "                if ($NL")) },
    @{ Name = "grey-colour"; Rule = "Y800 makes no RGB24 entry of a size a colour format has";
       Edits = @(@("ULONG RdcuVdFmBuild(const WINUSB_CAMERA *cam, ULONG maxStage, RDCUVDFM *table)$NL{$NL    ULONG fmt, frame;$NL", "ULONG RdcuVdFmBuild(const WINUSB_CAMERA *cam, ULONG maxStage, RDCUVDFM *table)$NL{$NL    ULONG fmt, frame;$NL    (void)ColourHas;$NL"),
                 @("                    (Raw[k].Colour || !ColourHas(cam, fr->Width, fr->Height, maxStage)) &&$NL", "                    1 &&$NL")) },
    @{ Name = "colour-usable"; Rule = "only a colour frame offered keeps Y800 from a size";
       Edits = @(@("static int ColourHas(const WINUSB_CAMERA *cam, ULONG width, ULONG height, ULONG maxStage)$NL{$NL    ULONG fmt, frame;$NL", "static int ColourHas(const WINUSB_CAMERA *cam, ULONG width, ULONG height, ULONG maxStage)$NL{$NL    ULONG fmt, frame;$NL    (void)maxStage;$NL"),
                 @("            if (fr->Width == width && fr->Height == height && RawUsable(k, fr, maxStage)) return 1;$NL", "            if (fr->Width == width && fr->Height == height ) return 1;$NL")) },
    @{ Name = "uyvy-order"; Rule = "UYVY's chroma taken as U, Y, V, Y";
       Edits = @(, @("int u = s[0] - 128, v = s[2] - 128;", "int u = s[2] - 128, v = s[0] - 128;")) },
    @{ Name = "nv12-rows"; Rule = "NV12's row of chroma pairs shared by two rows";
       Edits = @(, @("uv + (y / 2u) * width;", "uv + y * width;")) },
    @{ Name = "i420-vplane"; Rule = "I420's V plane after its U plane";
       Edits = @(, @("pv = pu + half * (height / 2u);", "pv = pu;")) },
    @{ Name = "i420-rows"; Rule = "I420's chroma rows shared by two rows";
       Edits = @(, @("*cu = pu + (y / 2u) * half, *cv = pv + (y / 2u) * half;", "*cu = pu + y * half, *cv = pv + y * half;")) },
    @{ Name = "grey-chroma"; Rule = "Y800 drawn with no chroma";
       Edits = @(, @("Pixel(d + x * 3u, s[x], 0, 0);", "Pixel(d + x * 3u, s[x], 0, 1);")) },
    @{ Name = "conv-height"; Rule = "a conversion of an odd NV12 or I420 height refused";
       Edits = @(, @("if (Raw[k].EvenHeight && (height & 1)) return 1;", ";")) },
    @{ Name = "conv-source"; Rule = "the other conversions' source bytes checked";
       Edits = @(@("    /* as the YUY2 conversion: a row that would wrap is refused first */$NL", "    /* as the YUY2 conversion: a row that would wrap is refused first */$NL    (void)srcBytes;$NL"),
                 @("    if (RawBytes(k, width, height, &srcNeed) || srcBytes < srcNeed) return 1;$NL", "    if (RawBytes(k, width, height, &srcNeed)) return 1;$NL")) },
    @{ Name = "conv-room"; Rule = "the other conversions' read room checked";
       Edits = @(@("    /* as the YUY2 conversion: a row that would wrap is refused first */$NL", "    /* as the YUY2 conversion: a row that would wrap is refused first */$NL    (void)dstBytes;$NL"),
                 @("    if (MulOverflow(*stride, height, dstNeed) || dstBytes < *dstNeed) return 1;$NL", "    if (MulOverflow(*stride, height, dstNeed)) return 1;$NL")) },
    @{ Name = "conv-stride"; Rule = "the other conversions refuse a width whose RGB24 row overflows";
       Edits = @(, @("if (width > (0xFFFFFFFFUL - 3u) / 3u) return 1;", "if (0) return 1;")) },
    @{ Name = "conv-pad"; Rule = "the other conversions write the row padding";
       Edits = @(, @("    ULONG x;$NL    for (x = width * 3u; x < stride; x++) d[x] = 0;$NL", "    (void)d;$NL    (void)width;$NL    (void)stride;$NL    ;$NL")) },
    @{ Name = "dispatch"; Rule = "the conversion chosen by the source's code";
       Edits = @(, @("if (fourcc == WINUSB_FCC_GREY) return RdcuVdFmGreyToRgb24", "if (fourcc == WINUSB_FCC_GREY) return RdcuVdFmYuy2ToRgb24")) },
    @{ Name = "m420-not-offered"; Rule = "M420 not offered (record 0044, section 22)";
       Edits = @(, @("    { WINUSB_FCC_M420, 12, 1, 1, 1 },", "    { WINUSB_FCC_GREY, 12, 1, 1, 1 },")) },
    @{ Name = "m420-chroma-row"; Rule = "M420's chroma row read at the Y row's offset";
       Edits = @(, @("        const UCHAR *c = src + (y / 2u) * 3u * width + 2u * width;", "        const UCHAR *c = src + (y / 2u) * 3u * width + width;")) },
    @{ Name = "m420-not-dispatched"; Rule = "M420 not converted by its code";
       Edits = @(, @("    if (fourcc == WINUSB_FCC_M420) return RdcuVdFmM420ToRgb24(src, srcBytes, dst, dstBytes, width, height);", "    if (0) return RdcuVdFmM420ToRgb24(src, srcBytes, dst, dstBytes, width, height);")) }
)

function Build-Test {
    # Builds test $Name from $Srcs. Returns the exe path, or "" when the
    # build failed; $script:Warn gets the warnings. The image's lock, taken
    # by the reuse check, is kept for the caller, which lets it go
    # (Exit-TestLock) once the test program has run, so the image built or
    # checked is the one run; it is let go here on a failed build and on
    # anything that throws.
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
            $stamp = Get-TestStamp "wcl386.exe" (@($srcs) + $HostTestManifestInputs) $inc "-zq -w3 -we -bt=nt $($i -join ' ') -fe=$exe -fo=$Dir\" -ToolDirs $kitDirs
            $reuse = Test-TestReuse $exe $stamp $log -Rebuild:$Rebuild -Hold
            if (-not $reuse) { Invoke-HostTestWcl $exe -zq -w3 -we -bt=nt @i "-fe=$exe" "-fo=$Dir\" @srcs *> $log; $built = $LASTEXITCODE }
        }
        $ErrorActionPreference = $old
        $script:Warn = @(Get-Content -LiteralPath $log | Where-Object { $_ -match "warning|Warning!" })
        # The stamp, written only when this build made the image. An image
        # this build did not make (a failed build that could not replace an
        # older one) is a failed build.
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
$FmText = [System.IO.File]::ReadAllText((Join-Path $Video "rdcuvdfm.c"))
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
            try { $outText = Invoke-SuiteTestImage $exe 2>&1; $rc = $LASTEXITCODE } finally { Exit-TestLock $exe }
            $outText | ForEach-Object { Write-Host "   $_" }
            Write-Host ("{0} {1}: exit {2}, {3} build warnings" -f $c, $t, $rc, $script:Warn.Count)
            $script:Warn | ForEach-Object { Write-Host "   $_" }
            if ($rc -ne 0 -or $script:Warn.Count -ne 0) { $bad = $true }
        }
        if ($NoMutants) { continue }
        # Each copy's verdict: "caught", else what went wrong (altpar.ps1).
        $verdicts = Invoke-AlteredCopies -Items $Mutants -Jobs $AltJobs -WorkDir (Join-Path $dir "altpar") -Body {
            param($mu)
            $text = $FmText
            $applies = $true
            foreach ($e in $mu.Edits) {
                $at = $text.IndexOf($e[0], [System.StringComparison]::Ordinal)
                if ($at -lt 0) { $applies = $false; break }
                $text = $text.Substring(0, $at) + $e[1] + $text.Substring($at + $e[0].Length)
            }
            if (-not $applies) {
                Write-Host ("{0} mutant {1}: its fragment is not in rdcuvdfm.c" -f $c, $mu.Name)
                return "not applied"
            }
            $mdir = Join-Path $dir ("mutant-" + $mu.Name)
            New-Item -ItemType Directory -Force -Path $mdir | Out-Null
            $mfile = Join-Path $mdir "rdcuvdfm.c"
            [System.IO.File]::WriteAllText($mfile, $text, (New-Object System.Text.ASCIIEncoding))
            $msrc = @($Tests["rdcuvdtf"] | ForEach-Object { if ($_ -eq "$Video\rdcuvdfm.c") { $mfile } else { $_ } })
            $mexe = Build-Test $c $mdir "rdcuvdtf" $msrc
            if ($mexe -eq "") {
                Write-Host ("{0} mutant {1}: BUILD FAILED" -f $c, $mu.Name)
                return "build failed"
            }
            # a broken copy may fault, and its runtime's report on standard
            # error must not stop this script
            $ErrorActionPreference = "Continue"
            try { $mout = @(Invoke-SuiteTestImage $mexe 2>&1 | ForEach-Object { "$_" }); $mrc = $LASTEXITCODE } finally { Exit-TestLock $mexe }
            $ErrorActionPreference = "Stop"
            $summary = ($mout | Where-Object { $_ -match "^(rdcuvdtf:|FAIL)" } | Select-Object -Last 1)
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
