# test-videopc.ps1 - the host test of the video controls map
# (src\class\video\rdcuvdpc.c; design record 0044, section 6; roadmap task
# 8.2) built and run with the project's compilers on the build host (Windows),
# as a console program with each compiler's own C library (a host test is not
# driver code):
#
#   msvc6     MSVC 6.0 (RDCU_MSVC6), x86
#   ow        Open Watcom 2's wcl386 -we (WATCOM), x86
#
#   powershell -NoProfile -ExecutionPolicy Bypass -File scripts\test-videopc.ps1
#       [-Compiler msvc6,ow] [-Out <dir>] [-Rebuild]
#       [-NoMutants] [-AlterJobs <n>]
#
# The test, tests\host\rdcuvdtp.c, holds the map to its rules on a fake core
# (RdcuVdControl, on the instance a map is given, answers the cameras the test
# scripts): the ten properties and
# their selectors, only those the camera names, each range, step and default
# from the core's reads, white balance component's red and blue; a control
# whose read fails left out; the automatic controls and the capabilities from
# GET_INFO; a get and a set through the core in each mode (record 0044,
# section 18); two cameras' maps separate. Then the
# mutants: copies of the map each with one rule broken, each built and run,
# and caught when the test fails. The base types are in src/include/rdcutypes.h. Exit 0 when the test
# built without a warning and passed, and every mutant was caught; 1
# otherwise.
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
if ($Out -eq "") { $Out = Join-Path $Root "out\video-pc-test" }
$Out = Resolve-HostTestOut $Out

$Video = "$Root\src\class\video"
$Tests = @{
    "rdcuvdtp" = @("$Root\tests\host\rdcuvdtp.c", "$Video\rdcuvdpc.c")
}
$Inc = @("$Video", "$Root\src\include", "$Root\src\common", "$Root\src\include", "$Root\tests\host")

# Each mutant: a name, the rule it breaks, and its edit (fragment,
# replacement) of rdcuvdpc.c.
$NL = "`r`n"
$Mutants = @(
    @{ Name = "brightness-selector"; Rule = "brightness read by contrast's selector";
       Edits = @(, @("    { UVDPC_PROP_BRIGHTNESS,   WINUSB_VCTL_BRIGHTNESS, 0 },", "    { UVDPC_PROP_BRIGHTNESS,   WINUSB_VCTL_CONTRAST, 0 },")) },
    @{ Name = "gain-property"; Rule = "gain under a property number of its own (0x0B)";
       Edits = @(, @("    { UVDPC_PROP_GAIN,         WINUSB_VCTL_GAIN,       0 },", "    { 0x0B,                    WINUSB_VCTL_GAIN,       0 },")) },
    @{ Name = "wb-selector"; Rule = "white balance read by gamma's selector";
       Edits = @(, @("    { UVDPC_PROP_WHITEBALANCE, WINUSB_VCTL_WB_TEMP,    WINUSB_VCTL_WB_TEMP_AUTO },", "    { UVDPC_PROP_WHITEBALANCE, WINUSB_VCTL_GAMMA,      WINUSB_VCTL_WB_TEMP_AUTO },")) },
    @{ Name = "powerline-left-out"; Rule = "power line frequency not offered, as before section 18";
       Edits = @(, @("    { UVDPC_PROP_POWERLINE,    WINUSB_VCTL_POWERLINE,  0 }", "    { UVDPC_PROP_POWERLINE,    0x1F,                   0 }")) },
    @{ Name = "component-property"; Rule = "white balance component under white balance's number";
       Edits = @(, @("    { UVDPC_PROP_WBCOMPONENT,  WINUSB_VCTL_WB_COMP,    WINUSB_VCTL_WB_COMP_AUTO },", "    { UVDPC_PROP_WHITEBALANCE, WINUSB_VCTL_WB_COMP,    WINUSB_VCTL_WB_COMP_AUTO },")) },
    @{ Name = "hue-auto-wrong"; Rule = "hue's automatic control taken as white balance temperature's";
       Edits = @(, @("    { UVDPC_PROP_HUE,          WINUSB_VCTL_HUE,        WINUSB_VCTL_HUE_AUTO },", "    { UVDPC_PROP_HUE,          WINUSB_VCTL_HUE,        WINUSB_VCTL_WB_TEMP_AUTO },")) },
    @{ Name = "filter-ignored"; Rule = "every control read, whether the camera names it or not";
       Edits = @(, @("        if (Selector >= 32 || !(Controls & (1UL << Selector)))", "        if (0)")) },
    @{ Name = "filter-off-by-one"; Rule = "the camera's bitmap asked for the bit before the selector's";
       Edits = @(, @("        if (Selector >= 32 || !(Controls & (1UL << Selector)))", "        if (Selector >= 32 || !(Controls & (1UL << (Selector - 1))))")) },
    @{ Name = "read-failure-kept"; Rule = "a control whose read failed kept, with what the refused read left";
       Edits = @(, @("            continue;                   /* the camera answered no range for it */", "            ;")) },
    @{ Name = "auto-filter-ignored"; Rule = "an automatic control read though the camera does not name it";
       Edits = @(, @("        if (Auto == 0 || Auto >= 32 || !(Controls & (1UL << Auto)))", "        if (Auto == 0 || Auto >= 32)")) },
    @{ Name = "auto-failure-kept"; Rule = "an automatic control whose read failed taken as the item's";
       Edits = @(, @("            continue;                   /* offered manual alone */", "            ;")) },
    @{ Name = "info-not-read-unsettable"; Rule = "a control whose GET_INFO was not read taken as one that cannot be set";
       Edits = @(, @("    return !(Info & WINUSB_VCTL_INFO_READ) || (Info & WINUSB_VCTL_INFO_SET) != 0;", "    return (Info & WINUSB_VCTL_INFO_SET) != 0;")) },
    @{ Name = "info-d1-ignored"; Rule = "GET_INFO's D1 not read: a control the camera cannot set offered for setting";
       Edits = @(, @("    return !(Info & WINUSB_VCTL_INFO_READ) || (Info & WINUSB_VCTL_INFO_SET) != 0;$NL", "    (void)Info;$NL    return 1;$NL")) },
    @{ Name = "auto-caps-unchecked"; Rule = "AUTO offered whether or not its automatic control may be set";
       Edits = @(, @("        if (Settable(C.Info))", "        if (1)")) },
    @{ Name = "step-from-max"; Rule = "the step taken from GET_MAX";
       Edits = @(, @("            Item->Step = (ULONG)C.Res;", "            Item->Step = (ULONG)C.Max;")) },
    @{ Name = "default-from-value"; Rule = "the default taken from GET_CUR";
       Edits = @(, @("            Item->Default = C.Def;", "            Item->Default = C.Value;")) },
    @{ Name = "min-from-max"; Rule = "the range's minimum taken from GET_MAX";
       Edits = @(, @("            Item->Min = C.Min;", "            Item->Min = C.Max;")) },
    @{ Name = "max-from-min"; Rule = "the range's maximum taken from GET_MIN";
       Edits = @(, @("            Item->Max = C.Max;", "            Item->Max = C.Min;")) },
    @{ Name = "component-red-blue-swapped"; Rule = "white balance component's red taken from blue's half";
       Edits = @(, @("static LONG RedOf(LONG V)  { return (LONG)(((ULONG)V >> 16) & 0xFFFFUL); }", "static LONG RedOf(LONG V)  { return (LONG)((ULONG)V & 0xFFFFUL); }")) },
    @{ Name = "component-one-value"; Rule = "white balance component read as one value";
       Edits = @(, @(("        if (Selector == WINUSB_VCTL_WB_COMP) {",
                 "            Item->Values = 2;",
                 "            Item->Step = (ULONG)RedOf(C.Res);",
                 "            Item->Min = RedOf(C.Min);",
                 "            Item->Max = RedOf(C.Max);",
                 "            Item->Default = RedOf(C.Def);",
                 "            Item->Step2 = (ULONG)BlueOf(C.Res);",
                 "            Item->Min2 = BlueOf(C.Min);",
                 "            Item->Max2 = BlueOf(C.Max);",
                 "            Item->Default2 = BlueOf(C.Def);",
                 "        } else {",
                 "            Item->Values = 1;",
                 "            Item->Step = (ULONG)C.Res;",
                 "            Item->Min = C.Min;",
                 "            Item->Max = C.Max;",
                 "            Item->Default = C.Def;",
                 "            Item->Step2 = 0;",
                 "            Item->Min2 = 0;",
                 "            Item->Max2 = 0;",
                 "            Item->Default2 = 0;",
                 "        }",
                 "" -join $NL), ("        Item->Values = 1;",
                 "        Item->Step = (ULONG)C.Res;",
                 "        Item->Min = C.Min;",
                 "        Item->Max = C.Max;",
                 "        Item->Default = C.Def;",
                 "        Item->Step2 = 0;",
                 "        Item->Min2 = 0;",
                 "        Item->Max2 = 0;",
                 "        Item->Default2 = 0;",
                 "" -join $NL))) },
    @{ Name = "property-from-selector"; Rule = "the item's property number taken from the selector";
       Edits = @(, @("        Item->Property = Entries[i].Property;", "        Item->Property = Entries[i].Selector;")) },
    @{ Name = "selector-from-property"; Rule = "the item's selector taken from the property number";
       Edits = @(, @("        Item->Selector = Selector;", "        Item->Selector = Entries[i].Property;")) },
    @{ Name = "init-wrong-instance"; Rule = "the read at the start made on no instance";
       Edits = @(, @("        if (RdcuVdControl(Inst, &C) != RDCUCL_OK)", "        if (RdcuVdControl(NULL, &C) != RDCUCL_OK)")) },
    @{ Name = "count-not-reset"; Rule = "a map reused keeping its old count";
       Edits = @(, @("    Map->Count = 0;", "    ;")) },
    @{ Name = "find-always-first"; Rule = "the first item answered for every property";
       Edits = @(@("{$NL    ULONG i;$NL", "{$NL    ULONG i;$NL    (void)Property;$NL"),
                 @("        if (Map->Item[i].Property == Property)$NL", "        if (i == 0)$NL")) },
    @{ Name = "set-as-get"; Rule = "a set made as a read";
       Edits = @(, @("    C.Set = (ULONG)Set;", "    (void)Set;$NL    C.Set = 0;")) },
    @{ Name = "get-as-set"; Rule = "a get made as a set of 0";
       Edits = @(, @("    r = CallCore(Inst, Item->Selector, 0, 0, &Value);", "    r = CallCore(Inst, Item->Selector, 1, 0, &Value);")) },
    @{ Name = "get-answer-default"; Rule = "the get answering the default, not the current value";
       Edits = @(, @("        Out->Value = Value;", "        Out->Value = Item->Default;")) },
    @{ Name = "get-flags-always-manual"; Rule = "the flags answering manual while the automatic control is on";
       Edits = @(, @("    Out->Flags = On != 0 ? UVDPC_FLAGS_AUTO : UVDPC_FLAGS_MANUAL;", "    Out->Flags = UVDPC_FLAGS_MANUAL;")) },
    @{ Name = "get-auto-not-read"; Rule = "the automatic control not read by a get";
       Edits = @(, @("    if (Item->Auto != 0) {$NL        r = CallCore(Inst, Item->Auto, 0, 0, &On);$NL        if (r != RDCUCL_OK)$NL            return r;$NL    }$NL", "")) },
    @{ Name = "get-caps-none"; Rule = "no capability answered";
       Edits = @(, @("    Out->Capabilities = Item->Capabilities;", "    Out->Capabilities = 0;")) },
    @{ Name = "failed-get-answered"; Rule = "a refused get answered as done";
       Edits = @(, @("        return r;", "        Value = 0;")) },
    @{ Name = "set-auto-to-manual"; Rule = "an automatic set sent to the manual control";
       Edits = @(, @("        return CallCore(Inst, Item->Auto, 1, 1, NULL);", "        return CallCore(Inst, Item->Selector, 1, 1, NULL);")) },
    @{ Name = "set-auto-caps-unchecked"; Rule = "an automatic set taken where the item has no automatic mode";
       Edits = @(, @("        if (!(Item->Capabilities & UVDPC_FLAGS_AUTO) || Item->Auto == 0)", "        if (Item->Auto == 0)")) },
    @{ Name = "set-flags-ignored"; Rule = "both flags or an unknown flag taken as manual";
       Edits = @(, @("    if (Flags != 0 && Flags != UVDPC_FLAGS_MANUAL)", "    if (0)")) },
    @{ Name = "set-manual-caps-unchecked"; Rule = "a manual set sent to a control the camera says it cannot set";
       Edits = @(, @("    if (!(Item->Capabilities & UVDPC_FLAGS_MANUAL))", "    if (0)")) },
    @{ Name = "set-component-range-unchecked"; Rule = "a component outside 0 to 65535 sent";
       Edits = @(, @("        if (Value < 0 || Value > 0xFFFFL || Value2 < 0 || Value2 > 0xFFFFL)", "        if (0)")) },
    @{ Name = "set-component-swapped"; Rule = "white balance component sent with red low and blue high";
       Edits = @(, @("        Value = (LONG)(((ULONG)Value << 16) | (ULONG)Value2);", "        Value = (LONG)(((ULONG)Value2 << 16) | (ULONG)Value);")) },
    @{ Name = "set-absent-first"; Rule = "a property the camera has not set on the first item";
       Edits = @(, @("    if (Item == NULL) return RDCUCL_E_PARAM;     /* not one of the map's */", "    if (Item == NULL) Item = &Map->Item[0];")) },
    @{ Name = "set-value-dropped"; Rule = "the set sending 0, not the value asked";
       Edits = @(, @("    return CallCore(Inst, Item->Selector, 1, Value, NULL);", "    return CallCore(Inst, Item->Selector, 1, 0, NULL);")) },
    @{ Name = "call-core-no-instance"; Rule = "a get or set made on no instance";
       Edits = @(@("    WINUSB_VID_CONTROL C;$NL    RDCUCL_STATUS r;$NL$NL", "    WINUSB_VID_CONTROL C;$NL    RDCUCL_STATUS r;$NL$NL    (void)Inst;$NL"),
                 @("    r = RdcuVdControl(Inst, &C);$NL", "    r = RdcuVdControl(NULL, &C);$NL")) },
    @{ Name = "call-core-first-selector"; Rule = "a get or set sent to the table's first selector";
       Edits = @(, @("    C.Selector = Selector;`r`n    C.Set = (ULONG)Set;", "    (void)Selector;`r`n    C.Selector = Entries[0].Selector;`r`n    C.Set = (ULONG)Set;")) }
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
$CoreText = [System.IO.File]::ReadAllText((Join-Path $Video "rdcuvdpc.c"))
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
            $text = $CoreText
            $applies = $true
            foreach ($e in $mu.Edits) {
                $at = $text.IndexOf($e[0], [System.StringComparison]::Ordinal)
                if ($at -lt 0) { $applies = $false; break }
                $text = $text.Substring(0, $at) + $e[1] + $text.Substring($at + $e[0].Length)
            }
            if (-not $applies) {
                Write-Host ("{0} mutant {1}: its fragment is not in rdcuvdpc.c" -f $c, $mu.Name)
                return "not applied"
            }
            $mdir = Join-Path $dir ("mutant-" + $mu.Name)
            New-Item -ItemType Directory -Force -Path $mdir | Out-Null
            $mfile = Join-Path $mdir "rdcuvdpc.c"
            [System.IO.File]::WriteAllText($mfile, $text, (New-Object System.Text.ASCIIEncoding))
            $msrc = @($Tests["rdcuvdtp"] | ForEach-Object { if ($_ -eq "$Video\rdcuvdpc.c") { $mfile } else { $_ } })
            $mexe = Build-Test $c $mdir "rdcuvdtp" $msrc
            if ($mexe -eq "") {
                Write-Host ("{0} mutant {1}: BUILD FAILED" -f $c, $mu.Name)
                return "build failed"
            }
            # a broken copy may fault, and its runtime's report on standard
            # error must not stop this script
            $ErrorActionPreference = "Continue"
            try { $mout = @(Invoke-SuiteTestImage $mexe 2>&1 | ForEach-Object { "$_" }); $mrc = $LASTEXITCODE } finally { Exit-TestLock $mexe }
            $ErrorActionPreference = "Stop"
            $summary = ($mout | Where-Object { $_ -match "^(rdcuvdtp:|FAIL)" } | Select-Object -Last 1)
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
