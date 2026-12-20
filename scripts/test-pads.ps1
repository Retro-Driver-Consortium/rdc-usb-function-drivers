# test-pads.ps1 - the host tests of the game pad driver (src\manufacturer\
# gamepad\rdcupad; design record 0018, section 6; roadmap question 336):
#
#   1. tests\host\rdcupdts.c on the driver's portable files, with MSVC 6.0
#      (/W4 /WX, /Od and /O2; usb-wdm-free's test.ps1 builds it /W4 /WX /O2)
#      and with Open Watcom 2 (-wx -we);
#      and tests\host\rdcupdwt.c on its front end, with a small kernel of the
#      test's own (tests\host\padwdm), with MSVC 6.0 (/W3 /WX, /Od and /O2)
#      and Open Watcom 2 (-w3 -we);
#   2. the INF check, scripts\check-padinf.ps1, against the device table;
#   3. the simulator tests\pads\rdcupdem.py against the driver's own parsers,
#      built as a library by WDK 7.1's amd64 compiler (tests\pads\
#      rdcupdsm.py, Python 3), when WDK 7.1 is there (RDCU_WDK71, else
#      tools\WinDDK71); else a line says it was not run;
#   4. the deliberately broken copies: each mutant below is one source file
#      with one fragment replaced, built with MSVC 6.0 /Od /WX and run; each must
#      fail. A fragment that is not in its file once fails the run. And five
#      altered copies of the INFs' text, each of which the INF check must
#      refuse.
#
#   powershell -NoProfile -ExecutionPolicy Bypass -File scripts\test-pads.ps1
#       [-RequireSim] [-NoMutants] [-AlterJobs <n>] [-Rebuild] [-Out <dir>]
#
# -RequireSim fails the run when WDK 7.1 is not there; -NoMutants skips step 4.
# Every test is built at every run. No guest, no USB device. Exit 0 when all
# passed; 1 otherwise.
#
# Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.

[CmdletBinding()]
param(
    [switch]$Rebuild, # This suite always rebuilds.
    [switch]$RequireSim,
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
# RDCU_WDK71 wins when set; else tools\WinDDK71.
if (-not $env:RDCU_WDK71) { $kitDir = Join-Path $Root "tools\WinDDK71"; if (Test-Path -LiteralPath (Join-Path $kitDir "bin\x86\amd64\cl.exe")) { $env:RDCU_WDK71 = $kitDir } }
if ($Out -eq "") { $Out = Join-Path $Root "out\pads-test" }
$Out = Resolve-HostTestOut $Out
New-Item -ItemType Directory -Force -Path $Out | Out-Null
$Pad = Join-Path $Root "src\manufacturer\gamepad\rdcupad"
$Sources = @("rdcupdxu.c", "rdcupdgi.c", "rdcupddt.c", "rdcupdcf.c", "rdcupdrp.c")
$Main = "$Root\tests\host\rdcupdts.c"
$WMain = "$Root\tests\host\rdcupdwt.c"
$WSources = @("rdcupdmd.c", "rdcupdub.c") + $Sources
$WKernel = "$Root\tests\host\padwdm"
$Common = Join-Path $Root "src\common"

# The front end's mutants (record 0018, section 8, C1 to C3).
$WMutants = @(
    @{ Name = "interrupt-input-bytes"; Rule = "the trace adds a packet dump to the length"; File = "rdcupdub.c";
       Old = 'XPT("in-len", x->Urb.Int.TransferBufferLength, 0, 0);';
       New = 'XPT("in-len", x->Urb.Int.TransferBufferLength, 0, 0); XPTB("in", x->Buf, len > 24 ? 24 : len);' },
    @{ Name = "power-not-drained"; Rule = "C1, a power-down sent with transfers in the USB stack"; File = "rdcupdmd.c";
       Old = "return XpUsbPowerDown(dev, irp);"; New = "dev->PoweredDown = TRUE;" },
    @{ Name = "power-no-wait"; Rule = "C1, the wait left out"; File = "rdcupdub.c";
       Old = "KeWaitForSingleObject(&dev->PowerIdle, Executive, KernelMode, FALSE, NULL);"; New = "" },
    @{ Name = "power-not-held"; Rule = "C1, the IRP sent before the last transfer ends"; File = "rdcupdub.c";
       Old = "if (left <= (dev->Bias ? 1 : 0)) {"; New = "if (1) {" },
    @{ Name = "power-count"; Rule = "C1, a transfer taken for the bias while stopping"; File = "rdcupdub.c";
       Old = "(dev->Bias ? 1 : 0)"; New = "1" },
    @{ Name = "lost-cancel"; Rule = "C1, a cancel lost before the transfer is set up"; File = "rdcupdub.c";
       Old = "(x->Busy && (dev->Stopping"; New = "(0 && (dev->Stopping" },
    @{ Name = "start-unwind"; Rule = "C2, the configuration left selected"; File = "rdcupdub.c";
       Old = "        if (dev->ConfigHandle) {"; New = "        if (0) {" },
    @{ Name = "deactivate-polls"; Rule = "C3, polling that goes on"; File = "rdcupdub.c";
       Old = "CancelTransfers(dev, FALSE);"; New = "" },
    @{ Name = "deactivate-reads"; Rule = "C3, queued reads kept"; File = "rdcupdub.c";
       Old = "XpFailReads(dev, STATUS_CANCELLED);"; New = "" },
    @{ Name = "activate"; Rule = "C3, polling not resumed"; File = "rdcupdmd.c";
       Old = "XpUsbActivate(dev, TRUE);"; New = "" },
    @{ Name = "activate-early"; Rule = "C3, activated while the cancels are under way"; File = "rdcupdub.c";
       Old = "(status != STATUS_CANCELLED || x->Cancelled)"; New = "(status != STATUS_CANCELLED)" },
    @{ Name = "cancel-ignored"; Rule = "C3, another's cancel taken for the driver's own"; File = "rdcupdub.c";
       Old = "(status != STATUS_CANCELLED || x->Cancelled)"; New = "(1)" },
    @{ Name = "wdm-version-again"; Rule = "record 0021, Win9x taken from the WDM version again"; File = "rdcupdmd.c";
       Old = "dev->Options.Win9x = RdcuPlatIsVmm() ? 1 : 0;"; New = "dev->Options.Win9x = IoIsWdmVersionAvailable(1, 0x10) ? 0 : 1;" }
)

$m = $env:RDCU_MSVC6
if (-not $m) { Write-Host "test-pads.ps1: RDCU_MSVC6 not set"; exit 1 }
if (-not (Test-Path -LiteralPath "$m\VC98\BIN\CL.EXE")) { Write-Host "test-pads.ps1: no MSVC 6.0 at $m"; exit 1 }
if (-not $env:WATCOM) { Write-Host "test-pads.ps1: WATCOM not set"; exit 1 }
$wbin = Join-Path $env:WATCOM "binnt64"
if (-not (Test-Path -LiteralPath (Join-Path $wbin "wcl386.exe"))) { $wbin = Join-Path $env:WATCOM "binnt" }

# Each mutant: a name, the rule it breaks, its file, the fragment and its replacement.
$Mutants = @(
    @{ Name = "y-sign"; Rule = "a wired pad's Y not turned over"; File = "rdcupdxu.c";
       Old = "pad->LY = Inv(Le16(data + 8));"; New = "pad->LY = Le16(data + 8);" },
    @{ Name = "short-packet"; Rule = "a short packet read past its end"; File = "rdcupdxu.c";
       Old = "if (len < XUSB_MIN || data[0] != 0x00)"; New = "(void)len;`r`n    if (data[0] != 0x00)" },
    @{ Name = "no-pad-data"; Rule = "a receiver's data taken with no pad in the slot"; File = "rdcupdxu.c";
       Old = "    if (!pad->Present)`r`n        return ev;      /* Linux drops data while no input device exists */`r`n"; New = "" },
    @{ Name = "ack-seq"; Rule = "the Guide acknowledgement without the pad's sequence number"; File = "rdcupdgi.c";
       Old = "ack[2] = data[2];"; New = "" },
    @{ Name = "guide-lost"; Rule = "Guide let go by an input report"; File = "rdcupdgi.c";
       Old = "b = (XU16)(pad->Buttons & XP_B_GUIDE);"; New = "b = 0;" },
    @{ Name = "init-pid"; Rule = "another pad's start packet sent"; File = "rdcupdgi.c";
       Old = "if (p->Pid != 0 && p->Pid != pid)`r`n            continue;"; New = "(void)pid;" },
    @{ Name = "family"; Rule = "a pad given another family"; File = "rdcupddt.c";
       Old = "{ 0x2DC8, 0x3106, XP_FAM_X360,"; New = "{ 0x2DC8, 0x3106, XP_FAM_GIP," },
    @{ Name = "composite"; Rule = "a device with a standard-class function taken whole"; File = "rdcupdcf.c";
       Old = "out->AllVendor = 0;"; New = "out->AllVendor = 1;" },
    @{ Name = "alternates"; Rule = "an alternate setting taken for an interface"; File = "rdcupdcf.c";
       Old = "if (d[3] != 0) {"; New = "if (d[3] == 99) {" },
    @{ Name = "subset"; Rule = "the fallback selection listing every interface"; File = "rdcupdcf.c";
       Old = "if (drivenOnly && !driven)`r`n            continue;"; New = "(void)drivenOnly;`r`n        (void)driven;" },
    @{ Name = "axis-range"; Rule = "a 16-bit axis that Windows 98 SE reads as signed"; File = "rdcupdrp.c";
       Old = "Put(&b, 0x26); Put(&b, 0xFF); Put(&b, 0x7F);"; New = "Put(&b, 0x26); Put(&b, 0xFF); Put(&b, 0xFF);" },
    @{ Name = "axis-half"; Rule = "an axis value past its range"; File = "rdcupdrp.c";
       Old = "v >>= 1;"; New = "" },
    @{ Name = "rx-on-9x"; Rule = "Rx and Ry on Windows 98 SE and ME"; File = "rdcupdrp.c";
       Old = "Win9xUsages(usage, n);"; New = "Win9xUsages(usage, 0);" },
    @{ Name = "guide-off"; Rule = "a button counted that the options left out"; File = "rdcupdrp.c";
       Old = "lay->NumButtons = 10 + (opt->GuideButton ? 1 : 0)"; New = "lay->NumButtons = 11" }
)

function Build-Pads {
    # Builds the test in $Dir with $Compiler ("msvc6" with $Opt, or "ow2");
    # $Replaced is a source's name and $With its altered copy. Returns the
    # image's path, or "" on a failure.
    param([string]$Dir, [string]$Compiler, [string]$Opt = "", [string]$Replaced = "", [string]$With = "", [switch]$Front)
    New-Item -ItemType Directory -Force -Path $Dir | Out-Null
    $name = if ($Front) { "rdcupdwt" } else { "rdcupdts" }
    $exe = Join-Path $Dir "$name.exe"
    $log = Join-Path $Dir "$name.build.log"
    if (Test-Path -LiteralPath $exe) { Remove-Item -LiteralPath $exe -Force }
    if ($Front) { $srcs = @($WMain); $incs = @($WKernel, $Pad, $Common); $list = $WSources }
    else { $srcs = @($Main); $incs = @($Pad); $list = $Sources }
    foreach ($s in $list) { if ($s -eq $Replaced) { $srcs += $With } else { $srcs += "$Pad\$s" } }
    if ($Front) {
        # Compile the USB completion with tracing. The front-end test supplies
        # the trace functions, so the test never executes port I/O.
        $usb = if ($Replaced -eq "rdcupdub.c") { $With } else { Join-Path $Pad "rdcupdub.c" }
        $traceSource = Join-Path $Dir "pad-usb-trace.c"
        @('#define XP_TRACE_E9', ('#include "' + $usb.Replace([char]92, [char]47) + '"')) |
            Set-Content -LiteralPath $traceSource -Encoding Ascii
        $srcs = @($srcs | Where-Object { $_ -ne $usb }) + @($traceSource)
    }
    # The platform answer, with the selector the test sets (design record 0021).
    if ($Front) { if ($Replaced -eq "rdcuplat.c") { $srcs += $With } else { $srcs += "$Common\rdcuplat.c" } }
    $old = $ErrorActionPreference
    $ErrorActionPreference = "Continue"
    if ($Compiler -eq "msvc6") {
        $env:PATH = "$m\VC98\BIN;$m\Common\MSDev98\Bin;$($oldEnv['PATH'])"
        $env:INCLUDE = "$m\VC98\INCLUDE"
        $env:LIB = "$m\VC98\LIB"
        [string[]]$warn = if ($Front) { @("/W3", "/DRDCU_PLAT_HOST") } else { @("/W4") }
        Invoke-HostTestCl $exe /nologo /WX @warn $Opt @($incs | ForEach-Object { "/I$_" }) "/Fe$exe" "/Fo$Dir\" @srcs *> $log; if ($LASTEXITCODE -ne 0 -and (Test-CompilerFault $log)) { Write-Host ("{0}: compiler fault ({1}), built once more" -f $log, (Get-CompilerFault $log)); Invoke-HostTestCl $exe /nologo /WX @warn $Opt @($incs | ForEach-Object { "/I$_" }) "/Fe$exe" "/Fo$Dir\" @srcs *> $log }
    } else {
        $env:PATH = "$wbin;$($oldEnv['PATH'])"
        $env:INCLUDE = "$($env:WATCOM)\h;$($env:WATCOM)\h\nt"
        $env:LIB = ""
        $warn = if ($Front) { @("-w3", "-dRDCU_PLAT_HOST") } else { "-wx" }
        Invoke-HostTestWcl $exe -zq $warn -we -bt=nt @($incs | ForEach-Object { "-i=$_" }) "-fe=$exe" "-fo=$Dir\" @srcs *> $log
    }
    $code = $LASTEXITCODE
    $ErrorActionPreference = $old
    if ($code -ne 0 -or -not (Test-Path -LiteralPath $exe) -or
        (Select-String -LiteralPath $log -Pattern "warning|Warning!" -Quiet)) {
        Get-Content -LiteralPath $log | Select-Object -First 15 | ForEach-Object { Write-Host "   $_" }
        return ""
    }
    return $exe
}

function Run-Text([string]$Exe, [string[]]$Arguments = @()) {
    # The output lines of a program; its exit code in $script:rc.
    $old = $ErrorActionPreference
    $ErrorActionPreference = "Continue"
    $text = @(Invoke-HostBuildTool $Exe $Arguments (Join-Path $dir "simulator-build") 2>&1 | ForEach-Object { "$_" })
    $script:rc = $LASTEXITCODE
    $ErrorActionPreference = $old
    return $text
}

function Run-PadImage([string]$Exe) {
    $text = @(Invoke-SuiteTestImage $Exe)
    $script:rc = $LASTEXITCODE
    return $text
}

function Run-PadInf([string]$Check, [string]$Exe) {
    # The checker runs the image once for each family of ids.
    Set-Alias -Name Invoke-HostTestImage -Value Invoke-SuiteTestImage -Scope Local
    $text = @(& $Check -Test $Exe)
    $script:rc = $LASTEXITCODE
    return $text
}

$bad = $false
$testExe = ""
$oldEnv = @{}
foreach ($k in @("PATH", "INCLUDE", "LIB", "LIBPATH", "CL", "_CL_", "LINK", "_LINK_", "RDCUPAD_DLL")) { $oldEnv[$k] = [Environment]::GetEnvironmentVariable($k) }
try {
    foreach ($k in @("LIBPATH", "CL", "_CL_", "LINK", "_LINK_")) { [Environment]::SetEnvironmentVariable($k, $null) }
    foreach ($b in @(@{ C = "msvc6"; O = "/Od" }, @{ C = "msvc6"; O = "/O2" }, @{ C = "ow2"; O = "" })) {
        $label = ("{0} rdcupdts {1}" -f $b.C, $b.O).Trim()
        $exe = Build-Pads (Join-Path $Out ($b.C + $b.O.Trim('/'))) $b.C $b.O
        if ($exe -eq "") { Write-Host "${label}: BUILD FAILED"; $bad = $true; continue }
        if ($b.C -eq "msvc6") { $testExe = $exe }
        $text = @(Run-PadImage $exe)
        $text | ForEach-Object { Write-Host "   $_" }
        Write-Host "${label}: exit $rc"
        if ($rc -ne 0 -or ($text -join "`n") -notmatch "PASS: \d+ checks, 0 failures") { $bad = $true }
    }

    foreach ($b in @(@{ C = "msvc6"; O = "/Od" }, @{ C = "msvc6"; O = "/O2" }, @{ C = "ow2"; O = "" })) {
        $label = ("{0} rdcupdwt {1}" -f $b.C, $b.O).Trim()
        $exe = Build-Pads (Join-Path $Out ("w" + $b.C + $b.O.Trim('/'))) $b.C $b.O -Front
        if ($exe -eq "") { Write-Host "${label}: BUILD FAILED"; $bad = $true; continue }
        $text = @(Run-PadImage $exe)
        $text | ForEach-Object { Write-Host "   $_" }
        Write-Host "${label}: exit $rc"
        if ($rc -ne 0 -or ($text -join "`n") -notmatch "PASS: \d+ checks, 0 failures") { $bad = $true }
    }

    if ($testExe -ne "") {
        $text = @(Run-PadInf "$PSScriptRoot\check-padinf.ps1" $testExe)
        $text | ForEach-Object { Write-Host "   $_" }
        Write-Host "INF check: exit $rc"
        if ($rc -ne 0) { $bad = $true }
    }

    $wdk = $env:RDCU_WDK71
    if (-not $wdk) { $wdk = Join-Path $Root "tools\WinDDK71" }
    $wb = Join-Path $wdk "bin\x86\amd64"
    if (-not (Test-Path -LiteralPath "$wb\cl.exe")) {
        Write-Host "simulator: NOT RUN, no WDK 7.1 (RDCU_WDK71, else tools\WinDDK71)"
        if ($RequireSim) { $bad = $true }
    } else {
        $dir = Join-Path $Out "sim"
        New-Item -ItemType Directory -Force -Path $dir | Out-Null
        Get-ChildItem -LiteralPath $dir -File | Remove-Item -Force
        $env:PATH = "$wb;$($oldEnv['PATH'])"
        $env:INCLUDE = $null
        $env:LIB = $null
        $objs = @()
        $ok = $true
        foreach ($s in $Sources) {
            $o = Join-Path $dir ([System.IO.Path]::GetFileNameWithoutExtension($s) + ".obj")
            $text = @(Run-Text "$wb\cl.exe" @("/nologo", "/c", "/O2", "/W3", "/WX", "/GS-", "/Zl", "/Fo$o", "$Pad\$s"))
            if ($rc -ne 0 -or $text -match "warning|Warning!") {
                $text | ForEach-Object { Write-Host "   $_" }
                $ok = $false
            }
            $objs += $o
        }
        $exports = @("XpX360Parse", "XpX360wParse", "XpGipParse", "XpGipNextInit", "XpParseConfig", "XpX360Led",
                     "XpX360wLed", "XpX360wPresence", "XpLedForPlayer", "XpFindDevice", "XpPadReset") | ForEach-Object { "/EXPORT:$_" }
        $dll = Join-Path $dir "rdcupdco.dll"
        if ($ok) {
            $text = @(Run-Text "$wb\link.exe" (@("/nologo", "/WX", "/DLL", "/NOENTRY", "/NODEFAULTLIB", "/MACHINE:X64", "/OUT:$dll") + $exports + $objs))
            if ($rc -ne 0 -or $text -match "warning|Warning!") {
                $text | ForEach-Object { Write-Host "   $_" }
                $ok = $false
            }
        }
        if (-not $ok) { Write-Host "simulator: BUILD FAILED"; $bad = $true }
        else {
            $env:PATH = $oldEnv["PATH"]
            $env:RDCUPAD_DLL = $dll
            $python = (Get-Command python -CommandType Application -ErrorAction Stop | Select-Object -First 1).Source
            $run = Invoke-BoundedHostProgram $python @("-I", "-B", "$Root\tests\pads\rdcupdsm.py") $TimeoutSec -OutputBase (Join-Path $dir "simulator")
            $text = $run.Text
            $rc = $run.Code
            if ($run.TimedOut -or -not $run.Stopped) {
                $text | Write-Host
                Write-Host "simulator did not finish; output: $($run.Out), $($run.Err); build folder: $dir"
                $bad = $true
            }
            $text | Select-Object -Last 4 | ForEach-Object { Write-Host "   $_" }
            Write-Host "simulator: exit $rc"
            if ($rc -ne 0 -or ($text -join "`n") -notmatch "(?m)^OK") { $bad = $true }
        }
    }

    if (-not $NoMutants -and -not $bad) {
        # Each copy's verdict: "caught", else what went wrong (altpar.ps1).
        $verdicts = Invoke-AlteredCopies -Items ($Mutants + $WMutants) -Jobs $AltJobs -WorkDir (Join-Path $Out "altpar") -Body {
            param($mu)
            $front = $WMutants -contains $mu
            $text = [System.IO.File]::ReadAllText("$Pad\$($mu.File)")
            $at = $text.IndexOf($mu.Old, [System.StringComparison]::Ordinal)
            if ($at -lt 0 -or $text.IndexOf($mu.Old, $at + 1, [System.StringComparison]::Ordinal) -ge 0) {
                Write-Host "mutant $($mu.Name): its fragment is not in $($mu.File) once"
                return "not applied"
            }
            $text = $text.Substring(0, $at) + $mu.New + $text.Substring($at + $mu.Old.Length)
            $dir = Join-Path $Out ("mutant-" + $mu.Name)
            New-Item -ItemType Directory -Force -Path $dir | Out-Null
            $copy = Join-Path $dir $mu.File
            [System.IO.File]::WriteAllText($copy, $text, (New-Object System.Text.ASCIIEncoding))
            $exe = Build-Pads $dir "msvc6" "/Od" $mu.File $copy -Front:$front
            if ($exe -eq "") { Write-Host "mutant $($mu.Name): BUILD FAILED"; return "build failed" }
            $mout = @(Run-PadImage $exe)
            $said = @($mout | Where-Object { $_ -match "^FAIL .*:\d+:" })
            if ($rc -eq 0 -or $said.Count -eq 0) {
                Write-Host "mutant $($mu.Name) ($($mu.Rule)): NOT CAUGHT, exit $rc"
                return "not caught"
            }
            Write-Host ("mutant {0} ({1}): caught, {2}" -f $mu.Name, $mu.Rule, ($said[0] -replace '^FAIL .*\\', 'FAIL '))
            return "caught"
        }
        $caught = @($verdicts | Where-Object { $_ -eq "caught" }).Count
        if ($caught -ne ($Mutants + $WMutants).Count) { $bad = $true }
        Write-Host "mutants: $caught of $($Mutants.Count + $WMutants.Count) caught"
        # The INF check on altered copies: the script beside a tree of its own.
        $infMut = @(
            @{ Name = "inf-id-missing"; File = "rdcupad9.inf"; Old = "%GIP%=RDCUPAD,USB\VID_366C&PID_0005`r`n"; New = "" },
            @{ Name = "inf-receiver-gone-2000"; File = "rdcupad2.inf"; Old = "%X360W%=RDCUPAD,USB\VID_045E&PID_0719`r`n"; New = "" },
            @{ Name = "inf-x360c-id-missing"; File = "rdcupad9.inf"; Old = "%X360%=RDCUPAD,USB\VID_045E&PID_028E`r`n"; New = "" },
            @{ Name = "inf-x360c-no-row"; File = "rdcupad2.inf"; Old = "%X360%=RDCUPAD,USB\VID_0F0D&PID_000A`r`n"; New = "%X360%=RDCUPAD,USB\VID_0F0D&PID_000A`r`n%X360%=RDCUPAD,USB\VID_0F0D&PID_000B`r`n" },
            @{ Name = "inf-360-pad-on-xp"; File = "rdcupadx.inf"; Old = "%GIP%=RDCUPAD,USB\VID_366C&PID_0005`r`n"; New = "%GIP%=RDCUPAD,USB\VID_366C&PID_0005`r`n%GIP%=RDCUPAD,USB\VID_045E&PID_028E`r`n" }
        )
        $caught = 0
        foreach ($mu in $infMut) {
            $tree = Join-Path $Out $mu.Name
            $td = Join-Path $tree "src\manufacturer\gamepad\rdcupad"
            New-Item -ItemType Directory -Force -Path $td, (Join-Path $tree "scripts") | Out-Null
            foreach ($f in @("check-padinf.ps1", "host-test-manifest.ps1", "check_host_manifest.py")) {
                Copy-Item -LiteralPath (Join-Path $PSScriptRoot $f) -Destination (Join-Path $tree "scripts")
            }
            Get-ChildItem -LiteralPath $Pad -Filter "*.inf" | Copy-Item -Destination $td
            $text = [System.IO.File]::ReadAllText("$td\$($mu.File)")
            if (-not $text.Contains($mu.Old)) { Write-Host "mutant $($mu.Name): its line is not in $($mu.File)"; $bad = $true; continue }
            [System.IO.File]::WriteAllText("$td\$($mu.File)", $text.Replace($mu.Old, $mu.New), (New-Object System.Text.ASCIIEncoding))
            $HostSuiteCopy = $mu
            $mout = @(Run-PadInf "$tree\scripts\check-padinf.ps1" $testExe)
            if ($rc -eq 0 -or @($mout | Where-Object { $_ -match "^FAIL " }).Count -eq 0) { Write-Host "mutant $($mu.Name): NOT CAUGHT, exit $rc"; $bad = $true }
            else { $caught++; Write-Host "mutant $($mu.Name): caught, $(@($mout | Where-Object { $_ -match '^FAIL ' })[0])" }
        }
        $HostSuiteCopy = $null
        Write-Host "altered INFs: $caught of $($infMut.Count) caught"
    }
} finally {
    foreach ($k in $oldEnv.Keys) { [Environment]::SetEnvironmentVariable($k, $oldEnv[$k]) }
}
if ($bad) { exit 1 }
exit 0
