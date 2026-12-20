# test-contract.ps1 - the host test of the class-driver contract's lower
# edge (src\include\rdcuclle.h, a draft; design record 0002, section 10)
# on the fake lower edge (tests\host\rdcuclfl.c), built and run with the
# project's compilers on the build host (Windows), as console programs with
# each compiler's own C library (a host test is not driver code):
#
#   msvc6     MSVC 6.0 (RDCU_MSVC6), x86
#   ow        Open Watcom 2's wcl386 -we (WATCOM), x86
#
# Then the three headers of src\include, compile-only (roadmap task 1.2;
# questions 906 to 908): each header compiled as a host file includes it,
# after the kit's ntddk.h on MSVC 6.0 with the Windows 2000 DDK (RDCU_W2KDDK,
# else tools\ntddk) and with the NT 4.0 DDK (RDCU_NT4DDK, else tools\nt4ddk),
# and on WDK 7.1 for amd64 (RDCU_WDK71, else tools\WinDDK71); and with no kit
# header on plain MSVC 6.0 and Open Watcom 2. A copy of rdcuclle.h with a
# planted clash is compiled on every leg and must fail. -NoHeaders skips
# them; a kit not found fails the run.
#
#   powershell -NoProfile -ExecutionPolicy Bypass -File scripts\test-contract.ps1
#       [-Compiler msvc6,ow] [-Out <dir>] [-Rebuild] [-NoMutants] [-AlterJobs <n>]
#       [-HeaderKit msvc6,w2k,nt4,wdk71,ow] [-W2kDdk <dir>] [-Nt4Ddk <dir>] [-Wdk <dir>] [-NoHeaders]
#
# The base types are supplied by src\include\rdcutypes.h.
#
# Then the deliberately broken copies: each mutant below is rdcuclfl.c with
# one rule of draft 0.2 broken, or rdcuclfh.c, rdcuclfb.c or rdcuclfl.c with
# one rule of the host with no thread broken (record 0002, section 12; the first occurrence of each fragment
# replaced), written under -Out, and built with rdcucltl.c, rdcuclnt.c
# or rdcuclth.c, in place of the real file; each must build and the test must fail (exit not 0). A
# fragment that is not found fails the run, so that a mutant never silently
# tests nothing. -NoMutants skips them.
#
# Exit 0 when the tests built with no warning and passed, and every mutant
# was caught, every way asked for; 1 otherwise.
#
# Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.

[CmdletBinding()]
param(
    [ValidateSet("msvc6", "ow")]
    [string[]]$Compiler = @("msvc6", "ow"),
    [switch]$Rebuild,
    [string]$Out = "",
    [switch]$NoMutants,
    [ValidateSet("msvc6", "w2k", "nt4", "wdk71", "ow")]
    [string[]]$HeaderKit = @("msvc6", "w2k", "nt4", "wdk71", "ow"),
    [string]$W2kDdk = "",
    [string]$Nt4Ddk = "",
    [string]$Wdk = "",
    [switch]$NoHeaders,
    [int]$AlterJobs = 0,
    [ValidateRange(1, 2000000)][int]$TimeoutSec = 600,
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
if (-not $env:RDCU_W2KDDK) { $kitDir = Join-Path $Root "tools\ntddk"; if (Test-Path -LiteralPath (Join-Path $kitDir "inc\ddk\ntddk.h")) { $env:RDCU_W2KDDK = $kitDir } }
if (-not $env:RDCU_NT4DDK) { $kitDir = Join-Path $Root "tools\nt4ddk"; if (Test-Path -LiteralPath (Join-Path $kitDir "inc\ntddk.h")) { $env:RDCU_NT4DDK = $kitDir } }
if (-not $env:RDCU_WDK71) { $kitDir = Join-Path $Root "tools\WinDDK71"; if (Test-Path -LiteralPath (Join-Path $kitDir "bin\x86\amd64\cl.exe")) { $env:RDCU_WDK71 = $kitDir } }
if ($W2kDdk -eq "") { $W2kDdk = $env:RDCU_W2KDDK }
if ($Nt4Ddk -eq "") { $Nt4Ddk = $env:RDCU_NT4DDK }
if ($Wdk -eq "") { $Wdk = $env:RDCU_WDK71 }
. (Join-Path $PSScriptRoot "testcache.ps1")
. (Join-Path $PSScriptRoot "review.ps1")
$Compiler = Select-ReviewCompiler $Compiler $PSBoundParameters.ContainsKey("Compiler")
if ($Out -eq "") { $Out = Join-Path $Root "out\contract-test" }
$Out = Resolve-HostTestOut $Out

$Tests = @{
    "rdcucltl" = @("$Root\tests\host\rdcucltl.c", "$Root\tests\host\rdcuclfl.c")
    # The beside edge and the entries (rdcuclsv.h, rdcuclen.h; record 0002,
    # section 11): the fake host's self-test.
    "rdcuclth" = @("$Root\tests\host\rdcuclth.c", "$Root\tests\host\rdcuclfh.c", "$Root\tests\host\rdcuclfw.c")
    # The fake host with no thread and the fake lower edge bound to it
    # (record 0002, section 12).
    # The helpers of src\common (record 0016, section 16): rdcuclut and the
    # transfer waited for, on the two fakes as one host.
    "rdcuclct" = @("$Root\tests\host\rdcuclct.c", "$Root\src\common\rdcuclut.c", "$Root\src\common\rdcuclsx.c",
                   "$Root\tests\host\rdcuclfh.c", "$Root\tests\host\rdcuclfw.c", "$Root\tests\host\rdcuclfb.c",
                   "$Root\tests\host\rdcuclfl.c")
    "rdcuclnt" = @("$Root\tests\host\rdcuclnt.c", "$Root\tests\host\rdcuclfh.c", "$Root\tests\host\rdcuclfw.c",
                   "$Root\tests\host\rdcuclfb.c", "$Root\tests\host\rdcuclfl.c")
}
$Inc = @("$Root\src\include", "$Root\tests\host", "$Root\src\common")

# The headers as a host file includes them (roadmap task 1.2; questions 906
# to 908), with the NT 4.0 DDK free-build x86 flags.
$HdrUnit = Join-Path $Root "tests\compile\rdcuclhdr.c"
$HdrSrc = Join-Path $Root "src\include"
$HdrTypes = Join-Path $Root "src\include"
$NtFlags = @("-nologo", "-c", "-W3", "-WX", "-Gz", "-Zp8", "-Gy", "-Oxs", "-Oy", "-GF", "-Zl", "-GX-",
    "-D_X86_=1", "-Di386=1", "-DSTD_CALL", "-DCONDITION_HANDLING=1", "-DNT_UP=1", "-DNT_INST=0",
    "-DWIN32=100", "-D_NT1X_=100", "-DWINNT=1", "-DDEVL=1", "-DFPO=1", "-DNDEBUG")

# The compiler, folders and flags of one header leg, or $null when its kit is
# not there. Kit is true when the leg includes the kit's ntddk.h first.
function Get-HeaderJob([string]$K) {
    $msvc = $env:RDCU_MSVC6
    switch ($K) {
        "msvc6" {
            if (-not $msvc -or -not (Test-Path -LiteralPath "$msvc\VC98\BIN\CL.EXE")) { return $null }
            return @{ Exe = "$msvc\VC98\BIN\CL.EXE"; Path = "$msvc\VC98\BIN;$msvc\Common\MSDev98\Bin"; Kit = $false
                      Args = @("-nologo", "-c", "-Za", "-W4", "-WX", "-Zl", "-I$HdrSrc", "-I$HdrTypes") }
        }
        "w2k" {
            $d = $W2kDdk
            if (-not $msvc -or -not $d -or -not (Test-Path -LiteralPath "$d\inc\ddk\ntddk.h")) { return $null }
            return @{ Exe = "$msvc\VC98\BIN\CL.EXE"; Path = "$msvc\VC98\BIN;$msvc\Common\MSDev98\Bin"; Kit = $true
                      Args = $NtFlags + @("-D_WIN32_WINNT=0x0500", "-I$HdrSrc", "-I$HdrTypes", "-I$d\inc\ddk", "-I$d\inc", "-I$msvc\VC98\INCLUDE") }
        }
        "nt4" {
            $d = $Nt4Ddk
            if (-not $msvc -or -not $d -or -not (Test-Path -LiteralPath "$d\inc\ntddk.h")) { return $null }
            return @{ Exe = "$msvc\VC98\BIN\CL.EXE"; Path = "$msvc\VC98\BIN;$msvc\Common\MSDev98\Bin"; Kit = $true
                      Args = $NtFlags + @("-D_WIN32_WINNT=0x0400", "-I$HdrSrc", "-I$HdrTypes", "-I$d\inc", "-I$msvc\VC98\INCLUDE") }
        }
        "wdk71" {
            $d = $Wdk
            if (-not $d -or -not (Test-Path -LiteralPath "$d\bin\x86\amd64\cl.exe")) { return $null }
            return @{ Exe = "$d\bin\x86\amd64\cl.exe"; Path = "$d\bin\x86\amd64;$d\bin\x86"; Kit = $true
                      Args = @("-nologo", "-c", "-W3", "-WX", "-Zl", "-GS-", "-D_AMD64_", "-D_WIN64", "-DNDEBUG",
                               "-I$HdrSrc", "-I$HdrTypes", "-I$d\inc\ddk", "-I$d\inc\api", "-I$d\inc\crt") }
        }
        "ow" {
            if (-not $env:WATCOM) { return $null }
            $bin = Join-Path $env:WATCOM "binnt64"
            if (-not (Test-Path -LiteralPath (Join-Path $bin "wcc386.exe"))) { $bin = Join-Path $env:WATCOM "binnt" }
            if (-not (Test-Path -LiteralPath (Join-Path $bin "wcc386.exe"))) { return $null }
            return @{ Exe = Join-Path $bin "wcc386.exe"; Path = $bin; Kit = $false
                      Args = @("-q", "-mf", "-s", "-zl", "-ox", "-wx", "-we", "-za", "-I=$HdrSrc", "-I=$HdrTypes") }
        }
    }
    return $null
}

# One compile of rdcuclhdr.c. -MustPass: the compile must succeed with no
# warning and write its object. The planted compile must fail with an error
# in rdcuclle.h naming ULONG and emit no warnings.
function Invoke-HeaderCompile {
    param([hashtable]$J, [string]$Dir, [string]$Name, [string[]]$Defines, [string]$FirstInc, [switch]$MustPass)
    New-Item -ItemType Directory -Force -Path $Dir | Out-Null
    $obj = Join-Path $Dir "$Name.obj"
    $log = Join-Path $Dir "$Name.log"
    if (Test-Path -LiteralPath $obj) { Remove-Item -LiteralPath $obj -Force }
    $ow = ($J.Exe -like "*wcc386*")
    $argv = @()
    if ($FirstInc -ne "") {
        if ($ow) { $argv += "-I=$FirstInc" } else { $argv += "-I$FirstInc" }
    }
    $argv += $J.Args
    foreach ($d in $Defines) { $argv += "-D$d" }
    if ($ow) { $argv += "-fo=$obj" } else { $argv += "/Fo$obj" }
    $argv += $HdrUnit
    $oldPath = $env:PATH
    $oldInc = $env:INCLUDE
    $oldLib = $env:LIB
    $eap = $ErrorActionPreference
    try {
        $env:PATH = "$($J.Path);$oldPath"
        $env:INCLUDE = ""
        $env:LIB = ""
        $ErrorActionPreference = "Continue"
        Invoke-HostBuildTool $J.Exe $argv $log *> $log
        if ($LASTEXITCODE -ne 0 -and $J.Exe -like "*CL.EXE" -and (Test-CompilerFault $log)) {
            Write-Host ("{0}: compiler fault ({1}), built once more" -f $Name, (Get-CompilerFault $log))
            Invoke-HostBuildTool $J.Exe $argv $log *> $log
        }
        $rc = $LASTEXITCODE
    } finally {
        $ErrorActionPreference = $eap
        $env:PATH = $oldPath
        $env:INCLUDE = $oldInc
        $env:LIB = $oldLib
    }
    $text = @()
    if (Test-Path -LiteralPath $log) { $text = @(Get-Content -LiteralPath $log) }
    $warn = @($text | Where-Object { $_ -match "warning|Warning!|error|Error!" })
    if ($MustPass) {
        if ($rc -ne 0 -or -not (Test-Path -LiteralPath $obj) -or $warn.Count -gt 0) {
            Write-Host ("headers {0}: FAILED" -f $Name)
            $warn | Select-Object -First 15 | ForEach-Object { Write-Host "   $_" }
            return $false
        }
        Write-Host ("headers {0}: ok" -f $Name)
        return $true
    }
    if ($rc -eq 0) {
        Write-Host ("headers {0}: THE PLANTED CLASH WAS NOT CAUGHT" -f $Name)
        return $false
    }
    if ($text -match "warning|Warning!") {
        Write-Host ("headers {0}: the planted compile emitted a warning (see {1})" -f $Name, $log)
        return $false
    }
    $clashError = if ($ow) { "Error! E1034:\s*Symbol\s*'ULONG'\s*already defined" } else { "error C2371:\s*'ULONG' : redefinition" }
    # PowerShell wraps a native error line at the console's width, so a long
    # tree path can put the name on the next line of the log.
    if (($text -join "") -notmatch "\brdcuclle\.h\(\d+\)\s*:\s*$clashError") {
        Write-Host ("headers {0}: it failed, but not at the planted clash (see {1})" -f $Name, $log)
        return $false
    }
    Write-Host ("headers {0}: the planted clash caught, exit {1}" -f $Name, $rc)
    return $true
}

$NL = "`r`n"
# Each mutant: a name, the rule of draft 0.2 it breaks, and its edits
# (fragment, replacement) of rdcuclfl.c. A sizeof reference keeps a
# helper referenced when the edit removes its only call.
$Mutants = @(
    # draft 0.3's bus frame query and isochronous completion (record 0008, section 20)
    @{ Name = "frame-range-unchecked"; Rule = "an explicit start frame out of the range taken";
       Edits = @(, @("        bad = (BOOLEAN)(d >= 1024 || d <= -1024);", "        bad = (BOOLEAN)(d > 1024 || d < -1024);")) },
    @{ Name = "frame-late-unmarked"; Rule = "the packets of frames already passed taken as on time";
       Edits = @(, @("    if (late != 0)$NL        x->Lower[2] = (PVOID)(size_t)late;$NL", "")) },
    @{ Name = "frame-not-placed"; Rule = "the frame a transfer was placed at not given back";
       Edits = @(, @("    if (pipe->Type == 1)$NL        xfer->StartFrame = FAKE_PLACED(xfer);$NL", "")) },
    @{ Name = "frame-packets-whole"; Rule = "each packet's own status not given";
       Edits = @(@("    int hostctx = 0;$NL$NL    if (!FakeLePipeValid(pipe) || pipe->Held || pipe->Type != 1)", "    int hostctx = 0;$NL$NL    (void)pkt_status;$NL    if (!FakeLePipeValid(pipe) || pipe->Held || pipe->Type != 1)"),
                 @("        k->Status = i < FAKE_LATE(x) ? RDCUCL_E_IO : pkt_status != NULL ? pkt_status[i] : RDCUCL_OK;$NL", "        k->Status = i < FAKE_LATE(x) ? RDCUCL_E_IO : RDCUCL_OK;$NL")) },
    @{ Name = "frame-ungated"; Rule = "the frame query answered inside a reset's steps 1 and 2";
       Edits = @(, @("    if (FakeLeGated(FALSE, FALSE))$NL        return RDCUCL_E_BUSY;$NL    if (dev->Gone)$NL        return RDCUCL_E_GONE;$NL    if (FakeLe.FrameStatus", "    if (dev->Gone)$NL        return RDCUCL_E_GONE;$NL    if (FakeLe.FrameStatus")) },
    # the adapter's contract rows (record 0008, section 21)
    @{ Name = "frame-contract-span"; Rule = "a last packet after the bus frame + 900 taken";
       Edits = @(, @("                        d2 > 900 || (d2 == 900 && ((x->PacketCount - 1) * iu) % 8 != 0));", "                        0);")) },
    @{ Name = "frame-contract-span-uframe"; Rule = "a last packet in a later microframe of the span's last frame taken";
       Edits = @(, @(" || (d2 == 900 && ((x->PacketCount - 1) * iu) % 8 != 0));", ");")) },
    @{ Name = "frame-contract-overlap"; Rule = "a start inside the chain still ahead taken";
       Edits = @(, @("            (LONG)(p->LastFrame - bus) >= lead)$NL            bad = TRUE;", "            (LONG)(p->LastFrame - bus) >= lead)$NL            ;")) },
    @{ Name = "frame-contract-subframe"; Rule = "the chain's next position inside a frame taken as its frame's start";
       Edits = @(, @(" || (at == p->NextFrame && p->NextUf != 0)) &&", ") &&")) },
    @{ Name = "frame-contract-all-late"; Rule = "a transfer every packet of which is late run";
       Edits = @(, @("        if (late != 0 && late >= x->PacketCount)$NL            bad = TRUE;$NL", "")) },
    @{ Name = "frame-contract-lead"; Rule = "the packets before the bus frame + 2 taken as on time";
       Edits = @(, @("            if ((LONG)(at + (i * iu) / 8 - bus) < lead)", "            if ((LONG)(at + (i * iu) / 8 - bus) < 0)")) },
    @{ Name = "frame-contract-interval"; Rule = "the packets placed a frame apart whatever the interval";
       Edits = @(, @("    ULONG shift = p->Interval >= 1 && p->Interval <= 16 ? p->Interval - 1 : 0;$NL$NL    return FakeLe.Dev.Speed >= RDCUCL_SPEED_HIGH ? (1UL << shift) : (8UL << shift);",
                    "    (void)p;$NL    return 8UL;")) },
    # RDCUCL_PIPE_CAPS (record 0008, section 6, item 1)
    @{ Name = "caps-transfers-0"; Rule = "an open with Transfers 0 accepted";
       Edits = @(, @("    if (caps == NULL || caps->Transfers == 0 || caps->Transfers > FAKE_PIPE_XFERS_MAX ||", "    if (caps == NULL || caps->Transfers > FAKE_PIPE_XFERS_MAX ||")) },
    @{ Name = "caps-maxlength"; Rule = "an open with MaxLength above RDCUCL_Q_MAX_TRANSFER accepted";
       Edits = @(, @("        caps->MaxLength == 0 || caps->MaxLength > FakeLe.MaxTransfer)", "        caps->MaxLength == 0)")) },
    @{ Name = "caps-maxpackets"; Rule = "MaxPackets not checked against the endpoint's type";
       Edits = @(, @("    if (type == 1 ? caps->MaxPackets == 0 : caps->MaxPackets != 0)", "    if (0)")) },
    @{ Name = "caps-busy"; Rule = "a submit beyond Transfers accepted";
       Edits = @(, @("    if (p->Accepted >= p->Caps.Transfers)", "    if (0)")) },
    @{ Name = "caps-length"; Rule = "a Length above MaxLength accepted";
       Edits = @(, @("    if (xfer->Length > p->Caps.MaxLength)", "    if (0)")) },
    @{ Name = "caps-packets"; Rule = "a PacketCount above MaxPackets accepted";
       Edits = @(, @("    if (xfer->PacketCount > p->Caps.MaxPackets)", "    if (0)")) },
    @{ Name = "caps-count-late"; Rule = "a transfer counted until its Complete returns";
       Edits = @(, @("    pipe->Accepted--;$NL    FakeLeCall(xfer);", "    FakeLeCall(xfer);$NL    pipe->Accepted--;")) },
    # RDCUCL_E_NOBW from the open (item 3)
    @{ Name = "nobw-open-never"; Rule = "an open never answers NOBW";
       Edits = @(, @("    if (FakeLe.NoBwOpen != 0 && FakeLe.NoBwOpen == endpoint[2] &&", "    if (0 && FakeLe.NoBwOpen == endpoint[2] &&")) },
    @{ Name = "nobw-open-selected"; Rule = "NOBW from the open of an alternate the core selected";
       Edits = @(, @("        (type == 1 || type == 3) && !dev->Selected[ifn])", "        (type == 1 || type == 3))")) },
    # RDCUCL_Q_MAX_CONTROL and the control limits (item 4)
    @{ Name = "control-max"; Rule = "a wLength above RDCUCL_Q_MAX_CONTROL sent";
       Edits = @(, @("    if (FakeLe.MaxControl != 0 && want > FakeLe.MaxControl)", "    if (0)")) },
    @{ Name = "control-timeout-0"; Rule = "a control timeout of 0 sent";
       Edits = @(, @("    if (timeout_ms == 0)", "    if (0)")) },
    @{ Name = "query-max-control"; Rule = "RDCUCL_Q_MAX_CONTROL not answered";
       Edits = @(, @("    if (name == RDCUCL_Q_MAX_CONTROL && FakeLe.MaxControl != 0) {$NL        *value = FakeLe.MaxControl;$NL        return RDCUCL_OK;$NL    }$NL", "")) },
    # Kept transfers (item 6)
    @{ Name = "kept-status"; Rule = "a kept transfer completed as cancelled";
       Edits = @(, @("        status = FakeLe.LateKeep ? RDCUCL_E_KEPT_PENDING : RDCUCL_E_KEPT;", "        status = FakeLe.LateKeep ? RDCUCL_E_KEPT_PENDING : RDCUCL_E_CANCELLED;")) },
    @{ Name = "kept-close"; Rule = "a close answers OK with a transfer kept";
       Edits = @(, @("    if (FakeLeClosePipe(pipe))$NL        return RDCUCL_E_KEPT;", "    if (FakeLeClosePipe(pipe))$NL        return RDCUCL_OK;")) },
    @{ Name = "kept-cancel"; Rule = "a pipe cancel answers OK with a transfer kept";
       Edits = @(, @("    kept = FakeLeDrain(pipe, TRUE);", "    kept = (BOOLEAN)(FakeLeDrain(pipe, TRUE) && 0);")) },
    @{ Name = "kept-reset"; Rule = "a pipe reset with a transfer kept clears the halt";
       Edits = @(, @("    if (FakeLeDrain(pipe, TRUE))", "    if (FakeLeDrain(pipe, TRUE) && 0)")) },
    @{ Name = "kept-refuse"; Rule = "a pipe with a kept transfer takes transfers";
       Edits = @(, @("    if (p->Kept)", "    if (0)")) },
    @{ Name = "kept-select"; Rule = "a select with a transfer kept changes the alternate and answers OK";
       Edits = @(, @("    if (kept)$NL        return RDCUCL_E_KEPT;$NL    if (dev->Gone)", "    if (dev->Gone)")) },
    @{ Name = "kept-devreset"; Rule = "a device reset with a transfer kept resets the port";
       Edits = @(, @("    if (FakeLeResetKept) {$NL        result = RDCUCL_E_KEPT;$NL    } else if (dev->Gone) {$NL", "    if (dev->Gone) {$NL")) },
    @{ Name = "kept-streams-close"; Rule = "a stream close answers OK with a transfer kept";
       Edits = @(, @("        if (FakeLeDrain(pipes[i], FALSE))", "        if (FakeLeDrain(pipes[i], FALSE) && 0)")) },
    # The interfaces as a set (item 7)
    @{ Name = "ifset-mask"; Rule = "InterfaceMask not filled";
       Edits = @(, @("    info->InterfaceMask[0] = FakeLe.IfMask;", "    info->InterfaceMask[0] = 0;")) },
    @{ Name = "ifset-first"; Rule = "FirstInterface not the lowest member";
       Edits = @(, @("        info->FirstInterface++;", "        break;")) },
    @{ Name = "ifset-count-range"; Rule = "InterfaceCount counted as a range from the first";
       Edits = @(, @("            info->InterfaceCount++;", "            info->InterfaceCount = FAKE_IFS - info->FirstInterface;")) },
    @{ Name = "ifset-select"; Rule = "a select of an interface outside the set accepted";
       Edits = @(, @("    if (dev != &FakeLe.Dev || !FakeLeMember(interface_number) ||", "    if (dev != &FakeLe.Dev || interface_number >= FAKE_IFS ||")) },
    @{ Name = "ifset-open"; Rule = "an open on an interface outside the set accepted";
       Edits = @(, @("    if (at != off || endpoint[1] != 5 || !FakeLeMember(ifn) || dev->Alt[ifn] != alt)", "    if (at != off || endpoint[1] != 5 || ifn >= FAKE_IFS || dev->Alt[ifn] != alt)")) },
    # The device reset's three steps (item 8)
    @{ Name = "reset-unmarked"; Rule = "the pipes not marked before ResetBegin";
       Edits = @(, @("            FakeLe.Pipes[i].Draining = TRUE;$NL            if (FakeLe.Pipes[i].Kept)", "            if (FakeLe.Pipes[i].Kept)")) },
    @{ Name = "reset-begin-open"; Rule = "step 1 lets every operation through";
       Edits = @(, @("    if (FakeLe.ResetPhase == FAKE_RESET_BEGIN && !in_begin)$NL        return TRUE;$NL", "    (void)in_begin;$NL")) },
    @{ Name = "reset-restore-closed"; Rule = "step 2 refuses the restore's operations";
       Edits = @(@("static BOOLEAN FakeLeGated(BOOLEAN in_begin, BOOLEAN in_restore)$NL{$NL", "static BOOLEAN FakeLeGated(BOOLEAN in_begin, BOOLEAN in_restore)$NL{$NL    (void)in_restore;$NL"),
                 @("    if (FakeLe.ResetPhase == FAKE_RESET_RESTORE && !in_restore)$NL", "    if (FakeLe.ResetPhase == FAKE_RESET_RESTORE)$NL")) },
    @{ Name = "reset-restore-open"; Rule = "step 2 lets cancel, close and pipe reset through";
       Edits = @(@("static BOOLEAN FakeLeGated(BOOLEAN in_begin, BOOLEAN in_restore)$NL{$NL", "static BOOLEAN FakeLeGated(BOOLEAN in_begin, BOOLEAN in_restore)$NL{$NL    (void)in_restore;$NL"),
                 @("        return TRUE;$NL    if (FakeLe.ResetPhase == FAKE_RESET_RESTORE && !in_restore)$NL", "")) },
    @{ Name = "reset-restore-streams"; Rule = "the streams open refused in step 2";
       Edits = @(, @("    if (FakeLeGated(FALSE, TRUE))$NL        return RDCUCL_E_BUSY;$NL    for (i = 0; i < count; i++)", "    if (FakeLeGated(FALSE, FALSE))$NL        return RDCUCL_E_BUSY;$NL    for (i = 0; i < count; i++)")) },
    @{ Name = "reset-restore-submit"; Rule = "transfers admitted in step 2";
       Edits = @(, @("    if (FakeLe.ResetPhase == FAKE_RESET_BEGIN || FakeLe.ResetPhase == FAKE_RESET_RESTORE)", "    if (FakeLe.ResetPhase == FAKE_RESET_BEGIN)")) },
    @{ Name = "reset-nested"; Rule = "a nested reset answered OK";
       Edits = @(, @("    if (FakeLe.ResetPhase != FAKE_RESET_NONE)$NL        return RDCUCL_E_BUSY;", "    if (FakeLe.ResetPhase != FAKE_RESET_NONE)$NL        return RDCUCL_OK;")) },
    @{ Name = "reset-restore-ignored"; Rule = "a failed restore does not fail the reset";
       Edits = @(, @("        if (r != RDCUCL_OK)$NL            result = r;$NL", "")) },
    @{ Name = "reset-restore-after-failure"; Rule = "the restore run after the port reset failed";
       Edits = @(, @("    if (result == RDCUCL_OK && FakeLe.ResetRestore != NULL) {", "    if (FakeLe.ResetRestore != NULL) {")) },
    @{ Name = "reset-end-result"; Rule = "ResetEnd not told the result";
       Edits = @(, @("        FakeLe.ResetEnd(FakeLe.ResetContext, result);", "        FakeLe.ResetEnd(FakeLe.ResetContext, RDCUCL_OK);")) },
    # RdcuClXferCancel, the request form (record 0012, section 4.4)
    @{ Name = "xc-context"; Rule = "a cancel with the lock held carried out";
       Edits = @(, @('    if (!FakeLeAllowed("RdcuClXferCancel", FAKE_CTX_WORK | FAKE_CTX_DEFERRED))', "    if (0)")) },
    @{ Name = "xc-not-deferred"; Rule = "a cancel from a completion refused";
       Edits = @(, @('    if (!FakeLeAllowed("RdcuClXferCancel", FAKE_CTX_WORK | FAKE_CTX_DEFERRED))', '    if (!FakeLeAllowed("RdcuClXferCancel", FAKE_CTX_WORK))')) },
    @{ Name = "xc-inside"; Rule = "the transfer completed inside the cancel";
       Edits = @(, @("    FakeLeTarget(c, xfer, FAKE_GEN(xfer));", "    FakeLeUnqueue(p, xfer, FAKE_GEN(xfer)); FakeLeFinish(xfer, RDCUCL_E_CANCELLED, 0);")) },
    @{ Name = "xc-not-ours"; Rule = "a cancel of a transfer not the layer below's recorded";
       Edits = @(@("    ULONG route, i;$NL$NL", "    ULONG route, i;$NL$NL    (void)FakeLeQueued;$NL"),
                 @("    if (!FakeLeQueued(p, xfer)) {$NL        FakeLe.InCancel = FALSE;$NL        return;$NL    }$NL", "")) },
    @{ Name = "xc-no-gate"; Rule = "a submit after the cancel queued on the route at once";
       Edits = @(@("    struct FakeLeCancel *c;$NL$NL", "    struct FakeLeCancel *c;$NL$NL    (void)FakeLeHold;$NL"),
                 @("    if (c != NULL)$NL        FakeLeHold(c, xfer);$NL    else$NL        FakeLeEnqueue(p, xfer);$NL", "    FakeLeEnqueue(p, xfer);$NL")) },
    @{ Name = "xc-by-storage"; Rule = "the target set by storage, not by submission";
       Edits = @(@("static BOOLEAN FakeLeUnqueue(RDCUCL_PIPE *pipe, RDCUCL_XFER *x, ULONG gen)$NL{$NL    RDCUCL_XFER *prev = NULL, *at;$NL$NL", "static BOOLEAN FakeLeUnqueue(RDCUCL_PIPE *pipe, RDCUCL_XFER *x, ULONG gen)$NL{$NL    RDCUCL_XFER *prev = NULL, *at;$NL$NL    (void)gen;$NL"),
                 @("        if (at == x && FAKE_GEN(at) == gen) {$NL", "        if (at == x) {$NL")) },
    @{ Name = "xc-collateral-stream"; Rule = "a collateral end of another stream's transfer";
       Edits = @(, @("            if (at != xfer && FakeLeRoute(p, at) == route)", "            if (at != xfer)")) },
    @{ Name = "xc-collateral-later"; Rule = "a collateral end of a transfer submitted after the cancel was asked";
       Edits = @(, @("        c->HeldHead = (RDCUCL_XFER *)x->Lower[0];$NL        FakeLeEnqueue(p, x);", "        c->HeldHead = (RDCUCL_XFER *)x->Lower[0];$NL        if (FakeLe.CancelCollateral) FakeLeFinish(x, RDCUCL_E_CANCELLED, 0); else$NL        FakeLeEnqueue(p, x);")) },
    @{ Name = "xc-collateral-ahead-only"; Rule = "the collateral model limited to the transfers queued ahead of the one named";
       Edits = @(, @("        for (at = p->Head; at != NULL; at = (RDCUCL_XFER *)at->Lower[0])$NL            if (at != xfer && FakeLeRoute(p, at) == route)", "        for (at = p->Head; at != NULL && at != xfer; at = (RDCUCL_XFER *)at->Lower[0])$NL            if (at != xfer && FakeLeRoute(p, at) == route)")) },
    @{ Name = "xc-held-cancel"; Rule = "a cancel of a transfer held at the gate ignored";
       Edits = @(@("    ULONG route, i;$NL$NL", "    ULONG route, i;$NL$NL    (void)FakeLeUnhold;$NL"),
                 @("    if (c != NULL && FakeLeUnhold(c, xfer)) {$NL        xfer->Lower[0] = c->Doomed;$NL        c->Doomed = xfer;$NL        FakeLe.InCancel = FALSE;$NL        return;$NL    }$NL", "")) },
    @{ Name = "xc-acked-hold"; Rule = "an acknowledged pipe not held after the cancel";
       Edits = @(, @("    if (p->Acked)$NL        p->Held = TRUE;$NL", "")) },
    @{ Name = "xc-gate-order"; Rule = "the gate's transfers run in reverse order";
       Edits = @(, @("    if (c->HeldTail != NULL)$NL        c->HeldTail->Lower[0] = x;$NL    else$NL        c->HeldHead = x;$NL    c->HeldTail = x;",
                     "    x->Lower[0] = c->HeldHead;$NL    if (c->HeldHead == NULL)$NL        c->HeldTail = x;$NL    c->HeldHead = x;")) },
    @{ Name = "xc-gate-stays"; Rule = "the gate's transfers never run";
       Edits = @(, @("    while ((x = c->HeldHead) != NULL) {$NL        c->HeldHead = (RDCUCL_XFER *)x->Lower[0];$NL        FakeLeEnqueue(p, x);$NL    }$NL", "")) },
    @{ Name = "xc-drain-gate"; Rule = "a drain does not end what a gate holds";
       Edits = @(@("{$NL    RDCUCL_XFER *x;$NL    ULONG i;$NL$NL", "{$NL    RDCUCL_XFER *x;$NL    ULONG i;$NL$NL    (void)FakeLeTakeGated;$NL"),
                 @("            x = FakeLeTakeGated(pipe);$NL", "            x = NULL;$NL")) },
    @{ Name = "xc-drain-record"; Rule = "a drain does not drop the pipe's cancels";
       Edits = @(, @("            memset(&FakeLe.Cancels[i], 0, sizeof(FakeLe.Cancels[i]));", "            i = i;")) },
    # The host with no thread (record 0002, section 12): rdcuclfh.c,
    # rdcuclfb.c and rdcuclfl.c, caught by rdcuclnt.c
    @{ Name = "nt-never-park"; File = "rdcuclfh.c"; Rule = "a wait past the budget served inline";
       Edits = @(, @("(parked || NowMs - Cur->CallStart >= Cur->BudgetMs)) {", "0) {")) },
    @{ Name = "nt-budget-ignored"; File = "rdcuclfh.c"; Rule = "every wait parked, the budget unused";
       Edits = @(, @("(parked || NowMs - Cur->CallStart >= Cur->BudgetMs)) {", "1) {")) },
    @{ Name = "nt-early-inline"; File = "rdcuclfh.c"; Rule = "a wait resumed early served from the new budget";
       Edits = @(, @("            parked = 1;$NL", "            parked = 0;$NL")) },
    @{ Name = "nt-budget-kept"; File = "rdcuclfh.c"; Rule = "the budget measured from the first call";
       Edits = @(, @("    x->CallStart = NowMs;$NL    x->Stretch = 0;", "    if (x->Calls == 1)$NL        x->CallStart = NowMs;$NL    x->Stretch = 0;")) },
    @{ Name = "nt-park-locked"; File = "rdcuclfh.c"; Rule = "a wait with a lock held parked";
       Edits = @(, @("Ctx == CLFH_CTX_WORK && LockDepth == 0 &&", "Ctx == CLFH_CTX_WORK &&")) },
    @{ Name = "nt-park-deferred"; File = "rdcuclfh.c"; Rule = "a wait in deferred context parked";
       Edits = @(, @("Cur != (CLFH_EXEC *)NULL && Ctx == CLFH_CTX_WORK && LockDepth == 0 &&", "Cur != (CLFH_EXEC *)NULL && LockDepth == 0 &&")) },
    @{ Name = "nt-due-from-park"; File = "rdcuclfh.c"; Rule = "the time a wait ends counted from its park";
       Edits = @(, @("start, ms, ev);", "NowMs, ms, ev);")) },
    @{ Name = "nt-cancel-late"; File = "rdcuclfh.c"; Rule = "a parked wait not ended by the detach";
       Edits = @(, @("        if (cancellable && host", "        if (cancellable && !parked && host")) },
    @{ Name = "nt-cancel-drain"; File = "rdcuclfh.c"; Rule = "a drain cut short by the detach";
       Edits = @(, @("        if (cancellable && host", "        if (host")) },
    @{ Name = "nt-sync-kept"; File = "rdcuclfh.c"; Rule = "a synchronization event not consumed by a parked wait";
       Edits = @(, @("            if (e->Kind == RDCUCL_EVENT_SYNCHRONIZATION)$NL                e->Signalled = 0;$NL", "")) },
    @{ Name = "nt-time-first"; File = "rdcuclfh.c"; Rule = "the time looked at before the event";
       Edits = @(, @("e->Signalled) {", "e->Signalled && NowMs - start < ms) {")) },
    @{ Name = "nt-ctx-left"; File = "rdcuclfh.c"; Rule = "the host left in work context by a park";
       Edits = @(, @("    Ctx = CLFH_CTX_NONE;$NL    x->Reset", "    x->Reset")) },
    @{ Name = "nt-ctx-lost"; File = "rdcuclfh.c"; Rule = "the work context not put back by a resume";
       Edits = @(, @("    Ctx = x->Ctx;$NL", "    Ctx = CLFH_CTX_NONE;$NL")) },
    @{ Name = "nt-frames-left"; File = "rdcuclfh.c"; Rule = "the frames of a parked entry left with the host";
       Edits = @(, @("    NestDepth = x->NestBase;$NL    x->Ctx", "    x->NestKept = 0;$NL    x->Ctx")) },
    @{ Name = "nt-frames-lost"; File = "rdcuclfh.c"; Rule = "the frames not put back by a resume";
       Edits = @(, @("    NestDepth += x->NestKept;$NL", "")) },
    @{ Name = "nt-reset-left"; File = "rdcuclfh.c"; Rule = "a parked reset left running on the host";
       Edits = @(, @("    ResetHost = (RDCUCL_HOST *)NULL;$NL    Cur", "    Cur")) },
    @{ Name = "detreset-at-running"; File = "rdcuclfh.c"; Rule = "a detach begun beside a parked reset taken as begun before it";
       Edits = @(, @("        host->CancelledAt = ResetCount;", "        host->CancelledAt = ResetNo;")) },
    @{ Name = "nt-reset-lost"; File = "rdcuclfh.c"; Rule = "a parked reset not put back by a resume";
       Edits = @(, @("    ResetHost = x->Reset;$NL", "")) },
    @{ Name = "nt-cur-left"; File = "rdcuclfh.c"; Rule = "an executor taken as running while parked";
       Edits = @(, @("    Cur = (CLFH_EXEC *)NULL;$NL    ClFwLeave(x->Stack);$NL    /* Resumed", "    ClFwLeave(x->Stack);$NL    /* Resumed")) },
    @{ Name = "nt-call-parked"; File = "rdcuclfh.c"; Rule = "a call with a sequence parked carried out";
       Edits = @(, @("!OutsideEntries() || x->State != CLFH_EXEC_IDLE || x->Stack", "!OutsideEntries() || x->Stack")) },
    @{ Name = "nt-call-inside"; File = "rdcuclfh.c"; Rule = "a call from inside an entry carried out";
       Edits = @(, @("    return Ctx == CLFH_CTX_NONE && Cur == (CLFH_EXEC *)NULL && LockDepth == 0;", "    return LockDepth == 0;")) },
    @{ Name = "nt-call-locked"; File = "rdcuclfh.c"; Rule = "a resume with a lock held carried out";
       Edits = @(, @("Cur == (CLFH_EXEC *)NULL && LockDepth == 0;", "Cur == (CLFH_EXEC *)NULL;")) },
    @{ Name = "nt-resume-idle"; File = "rdcuclfh.c"; Rule = "a resume with nothing parked carried out";
       Edits = @(, @("!OutsideEntries() || x->State != CLFH_EXEC_PARKED) {", "!OutsideEntries()) {")) },
    @{ Name = "nt-call-deferred"; File = "rdcuclfh.c"; Rule = "Deferred entered on the executor";
       Edits = @(, @("entry == CLFH_ENT_DEFERRED ||$NL        IsReset", "IsReset")) },
    @{ Name = "nt-call-reset"; File = "rdcuclfh.c"; Rule = "a reset entry entered on the executor by itself";
       Edits = @(, @("        IsResetEntry(entry) || entry <", "        entry <")) },
    @{ Name = "nt-end-locked"; File = "rdcuclfh.c"; Rule = "an entry that ends with a lock held not recorded";
       Edits = @(, @("        if (LockDepth > 0)$NL            Violate(x->Entry, CLFH_WHY_LOCK_HELD);$NL", "")) },
    @{ Name = "nt-notbefore"; File = "rdcuclfh.c"; Rule = "the not_before of the entry answered for a park";
       Edits = @(, @("        *not_before = x->WaitStart + x->WaitMs;", "        *not_before = x->NotBefore;")) },
    @{ Name = "nt-ready-time"; File = "rdcuclfh.c"; Rule = "a wait whose time has come not ready";
       Edits = @(, @("NowMs - x->WaitStart >= x->WaitMs || x->Host", "x->Host")) },
    @{ Name = "nt-ready-nowrap"; File = "rdcuclfh.c"; Rule = "the parked time compared without the wrap of the clock";
       Edits = @(, @("NowMs - x->WaitStart >= x->WaitMs ||", "NowMs >= x->WaitStart + x->WaitMs ||")) },
    @{ Name = "nt-ready-half"; File = "rdcuclfh.c"; Rule = "the parked time compared by a signed difference";
       Edits = @(, @("NowMs - x->WaitStart >= x->WaitMs ||", "(LONG)(NowMs - x->WaitStart - x->WaitMs) >= 0 ||")) },
    @{ Name = "nt-reinit-depth"; File = "rdcuclfh.c"; Rule = "the dropped entries left entered by a second init";
       Edits = @(, @("                    x->KeptHost[k]->WorkDepth--;", "                    ;")) },
    @{ Name = "nt-reinit-one"; File = "rdcuclfh.c"; Rule = "one dropped entry alone undone by a second init";
       Edits = @(, @("x->State == CLFH_EXEC_PARKED && k < x->NestKept &&", "x->State == CLFH_EXEC_PARKED && k < 1 &&")) },
    @{ Name = "nt-reinit-twice"; File = "rdcuclfh.c"; Rule = "an entry of a host made again undone once more";
       Edits = @(, @("                if (x->KeptHost[k]->Generation == x->KeptGen[k]) {", "                if (1) {")) },
    @{ Name = "nt-reinit-running"; File = "rdcuclfh.c"; Rule = "a second init from inside an executor not recorded";
       Edits = @(, @("        Violate(Cur->Entry, CLFH_WHY_ENTRY);    /*", "        /*")) },
    @{ Name = "nt-gen-positive"; File = "rdcuclfh.c"; Rule = "a dropped entry known by the host and a count above 0";
       Edits = @(, @("x->KeptHost[k]->Generation == x->KeptGen[k])", "x->KeptHost[k]->WorkDepth > 0)")) },
    @{ Name = "nt-gen-same"; File = "rdcuclfh.c"; Rule = "a host made again keeping its generation";
       Edits = @(, @("    host->Generation = LastGen;", "    host->Generation = 1;")) },
    @{ Name = "nt-gen-reset"; File = "rdcuclfh.c"; Rule = "a generation used again after a reset of the fake";
       Edits = @(, @("    Cur = (CLFH_EXEC *)NULL;`r`n    for (i = 0; i < CLFH_DMA_MAX", "    LastGen = 0;`r`n    Cur = (CLFH_EXEC *)NULL;`r`n    for (i = 0; i < CLFH_DMA_MAX")) },
    @{ Name = "nt-gen-leave"; File = "rdcuclfh.c"; Rule = "an older entry left counted in the host made again";
       Edits = @(, @("    if (top < CLFH_NEST_MAX && SavedGen[top] != host->Generation)", "    if (0)")) },
    @{ Name = "nt-gen-kept"; File = "rdcuclfh.c"; Rule = "the generation of an entry not set aside by a park";
       Edits = @(, @("        x->KeptGen[i] = SavedGen[x->NestBase + i];", "        x->KeptGen[i] = x->KeptHost[i]->Generation + 1;")) },
    @{ Name = "nt-gen-resumed"; File = "rdcuclfh.c"; Rule = "a resumed entry given the generation its host has now";
       Edits = @(, @("SavedGen[NestDepth + i] = x->KeptGen[i];", "SavedGen[NestDepth + i] = x->KeptHost[i]->Generation;")) },
    @{ Name = "nt-whose-initiator"; File = "rdcuclfh.c"; Rule = "an operation in a reset entry of a peer waiting for the initiator";
       Edits = @(, @("        host = SavedHost[NestDepth - 1];", "        host = Cur != (CLFH_EXEC *)NULL ? Cur->Host : SavedHost[0];")) },
    @{ Name = "nt-whose-off"; File = "rdcuclfh.c"; Rule = "an operation off every executor waiting for no instance";
       Edits = @(, @("    if (NestDepth > 0 && NestDepth <= CLFH_NEST_MAX)$NL        host", "    if (Cur != (CLFH_EXEC *)NULL)$NL        host")) },
    @{ Name = "nt-gen-zero"; File = "rdcuclfh.c"; Rule = "a generation of 0 given";
       Edits = @(, @("while (LastGen == 0 || GenHeld", "while (GenHeld")) },
    @{ Name = "nt-gen-held"; File = "rdcuclfh.c"; Rule = "a generation an entry holds given again";
       Edits = @(@("                  ULONG count)$NL{$NL", "                  ULONG count)$NL{$NL    (void)GenHeld;$NL"),
                 @("    while (LastGen == 0 || GenHeld(LastGen));$NL", "    while (LastGen == 0 );$NL")) },
    @{ Name = "nt-gen-held-running"; File = "rdcuclfh.c"; Rule = "a generation an entry running holds given again";
       Edits = @(, @("if (SavedGen[i] == g)", "if (0)")) },
    @{ Name = "nt-gen-held-parked"; File = "rdcuclfh.c"; Rule = "a generation a parked entry holds given again";
       Edits = @(, @("if (Execs[i]->KeptGen[k] == g)", "if (0)")) },
    @{ Name = "nt-gen-held-first"; File = "rdcuclfh.c"; Rule = "a generation of a parked entry but the first given again";
       Edits = @(, @("k < Execs[i]->NestKept && k < CLFH_EXEC_NEST; k++)$NL                if (Execs", "k < 1; k++)$NL                if (Execs")) },
    @{ Name = "op-select-gone"; File = "rdcuclfl.c"; Rule = "an alternate selected on a device that left in the wait";
       Edits = @(, @("    if (dev->Gone)$NL        return RDCUCL_E_GONE;       /* in the drain", "    if (0)$NL        return RDCUCL_E_GONE;       /* in the drain")) },
    @{ Name = "op-open-gone"; File = "rdcuclfl.c"; Rule = "a pipe opened on a device that left in the wait";
       Edits = @(, @("    if (dev->Gone)$NL        return RDCUCL_E_GONE;       /* in the wait: no pipe", "    if (0)$NL        return RDCUCL_E_GONE;       /* in the wait: no pipe")) },
    @{ Name = "op-open-gone-before"; File = "rdcuclfl.c"; Rule = "a pipe open of a device that is gone waiting";
       Edits = @(, @("    if (dev->Gone)$NL        return RDCUCL_E_GONE;$NL    type", "    type")) },
    @{ Name = "op-reset-gone"; File = "rdcuclfl.c"; Rule = "a halt cleared on a device that left in the wait";
       Edits = @(, @("    if (pipe->Dev->Gone)$NL", "    if (0)$NL")) },
    @{ Name = "op-devreset-gone"; File = "rdcuclfl.c"; Rule = "the port reset of a device that left in the wait";
       Edits = @(, @("    } else if (dev->Gone) {$NL        result = RDCUCL_E_GONE;     /* drained, the port not reset */$NL", "")) },
    @{ Name = "op-streams-gone"; File = "rdcuclfl.c"; Rule = "streams opened on a device that left in the wait";
       Edits = @(, @("    if (FakeLe.Dev.Gone)$NL        return RDCUCL_E_GONE;       /* in", "    if (0)$NL        return RDCUCL_E_GONE;       /* in")) },
    @{ Name = "op-streams-gone-before"; File = "rdcuclfl.c"; Rule = "a streams open of a device that is gone waiting";
       Edits = @(, @("    if (FakeLe.Dev.Gone)$NL        return RDCUCL_E_GONE;$NL    if (FakeLeOp", "    if (FakeLeOp")) },
    @{ Name = "nt-ready-wake"; File = "rdcuclfh.c"; Rule = "a wake not a reason to resume";
       Edits = @(, @(" || x->Host->Wakes != x->WakesSeen)", ")")) },
    @{ Name = "nt-wake-lost"; File = "rdcuclfh.c"; Rule = "a wake made before the park forgotten at it";
       Edits = @(, @("    x->Parks++;$NL", "    x->Parks++;$NL    x->WakesSeen = x->Host->Wakes;$NL")) },
    @{ Name = "nt-ready-cancel"; File = "rdcuclfh.c"; Rule = "the detach not a reason to resume";
       Edits = @(, @("x->WaitHost->Cancelled)$NL        return 1;", "x->WaitHost->Cancelled)$NL        return 0;")) },
    @{ Name = "nt-ready-event"; File = "rdcuclfh.c"; Rule = "the event not a reason to resume";
       Edits = @(, @("Signalled != 0;$NL}", "Signalled > 1;$NL}")) },
    @{ Name = "nt-service-nowait"; File = "rdcuclfh.c"; Rule = "a service that may wait never waiting";
       Edits = @(, @("    if (Cur != (CLFH_EXEC *)NULL)$NL        (void)ServeWait(host, Cur->ServiceWaitMs, (RDCUCL_EVENT *)NULL, 0);$NL", "(void)host;$NL")) },
    @{ Name = "nt-dmafree-nowait"; File = "rdcuclfh.c"; Rule = "RdcuClDmaFree never waiting";
       Edits = @(, @("    CheckHost(CLFH_SVC_DMA_FREE, host);$NL    ServiceWait(host);$NL", "    CheckHost(CLFH_SVC_DMA_FREE, host);$NL")) },
    @{ Name = "nt-stretch"; File = "rdcuclfh.c"; Rule = "the stretch not begun again at a call";
       Edits = @(, @("    x->Stretch = 0;$NL", "")) },
    @{ Name = "nt-callms"; File = "rdcuclfh.c"; Rule = "the last call taken as the longest";
       Edits = @(, @("    if (NowMs - x->CallStart > x->CallMsMax)$NL", "")) },
    @{ Name = "nt-reset-parked"; File = "rdcuclfh.c"; Rule = "a reset of the fake keeping what is parked";
       Edits = @(, @("            Execs[i]->State = CLFH_EXEC_IDLE;$NL", "")) },
    @{ Name = "nt-jump-budget"; File = "rdcuclfh.c"; Rule = "a jump past the budget's end";
       Edits = @(, @("        if (used < Cur->BudgetMs && Cur->BudgetMs - used < left)$NL            left = Cur->BudgetMs - used;$NL", "")) },
    @{ Name = "nt-jump-over"; File = "rdcuclfh.c"; Rule = "a jump one millisecond too far";
       Edits = @(, @("    NowMs += left;$NL", "    NowMs += left + 1;$NL")) },
    @{ Name = "nt-jump-hook"; File = "rdcuclfh.c"; Rule = "a jump over a wait that has a hook to run";
       Edits = @(, @("ClFhStepOnly || (host != (RDCUCL_HOST *)NULL && host->WaitHook != (CLFH_WAIT_HOOK)0)", "ClFhStepOnly")) },
    @{ Name = "fb-lock"; File = "rdcuclfb.c"; Rule = "the lock of the fake host not read";
       Edits = @(, @("(BOOLEAN)(ClFhLocksHeld() > 0)", "FALSE")) },
    @{ Name = "fb-none"; File = "rdcuclfb.c"; Rule = "outside every entry taken as work";
       Edits = @(, @("    default:                return 0;", "    default:                return FAKE_CTX_WORK;")) },
    @{ Name = "fb-deferred"; File = "rdcuclfb.c"; Rule = "a deferred call taken as work";
       Edits = @(, @("return FAKE_CTX_DEFERRED;", "return FAKE_CTX_WORK;")) },
    @{ Name = "fb-complete"; File = "rdcuclfb.c"; Rule = "a completion run in the context of its caller";
       Edits = @(, @("    ClFhSetContext(CLFH_CTX_DEFERRED);$NL", "")) },
    @{ Name = "fb-restore"; File = "rdcuclfb.c"; Rule = "the context of the caller not restored";
       Edits = @(, @("    ClFhSetContext(saved);$NL", "    (void)saved;$NL")) },
    @{ Name = "fb-uncounted"; File = "rdcuclfb.c"; Rule = "an operation not counted in the stretch";
       Edits = @(, @("    ClFhCountCall();$NL", "")) },
    @{ Name = "op-control"; File = "rdcuclfl.c"; Rule = "a cut control transfer answered";
       Edits = @(, @("    if (FakeLeWait(n, TRUE))$NL        return RDCUCL_E_CANCELLED;", "    FakeLeWait(n, TRUE);")) },
    @{ Name = "op-control-gone"; File = "rdcuclfl.c"; Rule = "a device that left in the wait not seen";
       Edits = @(, @("    if (dev->Gone)$NL        return RDCUCL_E_GONE;       /*", "    if (0)$NL        return RDCUCL_E_GONE;       /*")) },
    @{ Name = "op-select"; File = "rdcuclfl.c"; Rule = "RdcuClIfSelect never waiting";
       Edits = @(, @("    FakeLeOpWait(FALSE);$NL    for (i = 0; i < FAKE_PIPES; i++)$NL        if (FakeLe.Pipes[i].InUse && FakeLe", "    for (i = 0; i < FAKE_PIPES; i++)$NL        if (FakeLe.Pipes[i].InUse && FakeLe")) },
    @{ Name = "op-open"; File = "rdcuclfl.c"; Rule = "a cut open opening its pipe";
       Edits = @(, @("    if (FakeLeOpWait(TRUE))$NL        return RDCUCL_E_CANCELLED;$NL    if (dev", "    FakeLeOpWait(TRUE);$NL    if (dev")) },
    @{ Name = "op-close-unmarked"; File = "rdcuclfl.c"; Rule = "a close parked with its pipe not marked";
       Edits = @(, @("    pipe->Draining = TRUE;$NL    FakeLeOpWait(FALSE);$NL    FakeLe.PipeCloseCount++;$NL    if (FakeLeClosePipe", "    FakeLeOpWait(FALSE);$NL    FakeLe.PipeCloseCount++;$NL    if (FakeLeClosePipe")) },
    @{ Name = "op-cancel-unmarked"; File = "rdcuclfl.c"; Rule = "a pipe cancel parked with its pipe not marked";
       Edits = @(, @("    pipe->Draining = TRUE;$NL    FakeLeOpWait(FALSE);$NL    kept", "    FakeLeOpWait(FALSE);$NL    kept")) },
    @{ Name = "op-reset-unmarked"; File = "rdcuclfl.c"; Rule = "a pipe reset parked with its pipe not marked";
       Edits = @(, @("    pipe->Draining = TRUE;$NL    FakeLeOpWait(FALSE);$NL    if (!FakeLePipeValid(pipe))", "    FakeLeOpWait(FALSE);$NL    if (!FakeLePipeValid(pipe))")) },
    @{ Name = "op-cycle"; File = "rdcuclfl.c"; Rule = "a cycle never waiting";
       Edits = @(, @("        FakeLeOpWait(FALSE);$NL        for (i = 0;", "        for (i = 0;")) },
    @{ Name = "op-devreset"; File = "rdcuclfl.c"; Rule = "a port reset never waiting";
       Edits = @(, @("    FakeLeOpWait(FALSE);$NL    for (i = 0; i < FAKE_PIPES; i++)$NL        if (FakeLe.Pipes[i].InUse)$NL            FakeLeClosePipe", "    for (i = 0; i < FAKE_PIPES; i++)$NL        if (FakeLe.Pipes[i].InUse)$NL            FakeLeClosePipe")) },
    @{ Name = "op-streams-open"; File = "rdcuclfl.c"; Rule = "a cut streams open opening its streams";
       Edits = @(, @("    if (FakeLeOpWait(TRUE))$NL        return RDCUCL_E_CANCELLED;$NL    if (FakeLe.Dev", "    FakeLeOpWait(TRUE);$NL    if (FakeLe.Dev")) },
    @{ Name = "op-streams-pending"; File = "rdcuclfl.c"; Rule = "streams opened over a transfer submitted in the wait";
       Edits = @(, @("    for (i = 0; i < count; i++)$NL        if (pipes[i]->Accepted != 0)$NL            return RDCUCL_E_PARAM;$NL", "")) },
    @{ Name = "op-streams-close"; File = "rdcuclfl.c"; Rule = "a streams close never waiting";
       Edits = @(, @("        pipes[i]->Draining = TRUE;$NL    FakeLeOpWait(FALSE);$NL", "        pipes[i]->Draining = TRUE;$NL")) },
    # Draft 0.3 (record 0016, section 6, step 1)
    @{ Name = "iv-dropped"; Rule = "a stated interval dropped";
       Edits = @(, @("p->Interval = caps->Interval != 0 && !FakeLe.NoInterval ? caps->Interval : endpoint[6];", "p->Interval = endpoint[6];")) },
    @{ Name = "iv-type"; Rule = "an interval of another type of endpoint accepted";
       Edits = @(, @("        if (type != 3)$NL            return RDCUCL_E_PARAM;$NL", "")) },
    @{ Name = "iv-type-iso"; Rule = "an interval of an isochronous endpoint accepted";
       Edits = @(, @("        if (type != 3)$NL", "        if (type != 3 && type != 1)$NL")) },
    @{ Name = "iv-range"; Rule = "an interval above the largest of the speed accepted";
       Edits = @(, @("        if (caps->Interval > (dev->Speed >= RDCUCL_SPEED_HIGH ? 16UL : 255UL))$NL", "        if (0)$NL")) },
    @{ Name = "iv-range-low"; Rule = "a low-speed interval held to the exponent";
       Edits = @(, @("(dev->Speed >= RDCUCL_SPEED_HIGH ? 16UL : 255UL)", "16UL")) },
    @{ Name = "iv-range-high"; Rule = "a high-speed interval not held to the exponent";
       Edits = @(, @("(dev->Speed >= RDCUCL_SPEED_HIGH ? 16UL : 255UL)", "(dev->Speed > RDCUCL_SPEED_HIGH ? 16UL : 255UL)")) },
    @{ Name = "iv-nobw"; Rule = "no bandwidth for an interval not answered";
       Edits = @(, @("caps->Interval < FakeLe.NoBwInterval)", "0)")) },
    @{ Name = "iv-no-route"; Rule = "a layer with no route refusing an interval";
       Edits = @(, @("if (caps->Interval != 0 && !FakeLe.NoInterval && caps", "if (caps->Interval != 0 && caps")) },
    @{ Name = "query-waits"; File = "rdcuclfl.c"; Test = "rdcuclnt"; Rule = "the stream query counted as a wait";
       Edits = @(, @("    *streams = FakeLeStreamsFor(pipes, count);$NL", "    FakeLeOpWait(FALSE);$NL    *streams = FakeLeStreamsFor(pipes, count);$NL")) },
    @{ Name = "query-gated"; File = "rdcuclfl.c"; Test = "rdcuclnt"; Rule = "the stream query stopped by the gate of a reset";
       Edits = @(, @("    *streams = FakeLeStreamsFor(pipes, count);$NL", "    if (FakeLeGated(FALSE, TRUE))$NL        return RDCUCL_E_BUSY;$NL    *streams = FakeLeStreamsFor(pipes, count);$NL")) },
    @{ Name = "detach-deferred"; File = "rdcuclfh.c"; Test = "rdcuclth"; Rule = "a Deferred entered once the detach has begun not recorded";
       Edits = @(, @("        else if (host->Cancelled)$NL            Violate(entry, CLFH_WHY_ENTRY);         /* never once the detach has begun */$NL", "")) },
    @{ Name = "detach-deferred-inside"; File = "rdcuclfh.c"; Test = "rdcuclth"; Rule = "a Deferred recorded inside Detach alone";
       Edits = @(, @("        else if (host->Cancelled)$NL", "        else if (host->WorkDepth > 0 && host->Cancelled)$NL")) },
    @{ Name = "detach-running"; File = "rdcuclfh.c"; Test = "rdcuclth"; Rule = "Detach entered with a Deferred running not recorded";
       Edits = @(, @("    else if (entry == CLFH_ENT_DETACH && host->DeferredDepth > 0)$NL        Violate(entry, CLFH_WHY_ENTRY);             /* a Deferred running has returned first */$NL", "")) },
    @{ Name = "detach-unbegun"; File = "rdcuclfh.c"; Test = "rdcuclth"; Rule = "entering Detach not its begin";
       Edits = @(, @("    if (entry == CLFH_ENT_DETACH) {$NL        ClFhDetachBegin(host);$NL", "    if (entry == CLFH_ENT_DETACH) {$NL")) },
    # a detach beside a reset (record 0002, section 11; question 1030)
    @{ Name = "detreset-detach-inside"; File = "rdcuclfh.c"; Test = "rdcuclth"; Rule = "a Detach inside a reset's call not recorded";
       Edits = @(, @("(ResetHost != (RDCUCL_HOST *)NULL || host->InReset || ResetParked())", "(host->InReset || ResetParked())")) },
    @{ Name = "detreset-detach-party"; File = "rdcuclfh.c"; Test = "rdcuclth"; Rule = "a Detach of an instance inside a reset not ended not recorded";
       Edits = @(, @("(ResetHost != (RDCUCL_HOST *)NULL || host->InReset || ResetParked())", "(ResetHost != (RDCUCL_HOST *)NULL || ResetParked())")) },
    @{ Name = "detreset-entry-detached"; File = "rdcuclfh.c"; Test = "rdcuclth"; Rule = "a reset entry once Detach was entered not recorded";
       Edits = @(, @("        else if (host->Detached)$NL            Violate(entry, CLFH_WHY_ENTRY);         /* none once its Detach was entered */$NL", "")) },
    @{ Name = "detreset-begin-begun"; File = "rdcuclfh.c"; Test = "rdcuclth"; Rule = "a ResetBegin once the detach has begun not recorded";
       Edits = @(, @(("        else if (entry == CLFH_ENT_RESET_BEGIN && host->Cancelled && ResetNo > host->CancelledAt)",
                 "            Violate(entry, CLFH_WHY_ENTRY);         /* no reset begun for it once its detach has;",
                 "                                                       one under way when it began, on this stack or",
                 "                                                       parked, runs to its end */",
                 "    } else if (host->WorkDepth > 0)",
                 "" -join $NL), "            } else if (host->WorkDepth > 0)$NL")) },
    @{ Name = "detreset-begin-any"; File = "rdcuclfh.c"; Test = "rdcuclth"; Rule = "every reset entry once the detach has begun recorded";
       Edits = @(, @("entry == CLFH_ENT_RESET_BEGIN && host->Cancelled && ResetNo > host->CancelledAt)", "host->Cancelled)")) },
    @{ Name = "detreset-begin-current"; File = "rdcuclfh.c"; Test = "rdcuclth"; Rule = "a ResetBegin of the reset under way when the detach began recorded";
       Edits = @(, @("entry == CLFH_ENT_RESET_BEGIN && host->Cancelled && ResetNo > host->CancelledAt)", "entry == CLFH_ENT_RESET_BEGIN && host->Cancelled)")) },
    @{ Name = "detreset-begun-in-none"; File = "rdcuclfh.c"; Test = "rdcuclth"; Rule = "the resets under way when a detach began not kept";
       Edits = @(, @("        host->CancelledAt = ResetCount;", "        host->CancelledAt = 0;")) },
    @{ Name = "detreset-number-same"; File = "rdcuclfh.c"; Test = "rdcuclth"; Rule = "every reset given the same number";
       Edits = @(, @("    ResetNo = ++ResetCount;$NL    return 1;", "    ResetNo = 1;$NL    return 1;")) },
    @{ Name = "detreset-inreset-kept"; File = "rdcuclfh.c"; Test = "rdcuclth"; Rule = "an instance taken as inside the reset after its End";
       Edits = @(, @("    if (entry == CLFH_ENT_RESET_END)$NL        host->InReset = FALSE;$NL", "")) },
    @{ Name = "detreset-inreset-unset"; File = "rdcuclfh.c"; Test = "rdcuclth"; Rule = "an instance not taken as inside the reset at its Begin";
       Edits = @(, @("    if (entry == CLFH_ENT_RESET_BEGIN)$NL        host->InReset = TRUE;$NL", "")) },
    @{ Name = "detreset-detached-unset"; File = "rdcuclfh.c"; Test = "rdcuclth"; Rule = "Detach not marked entered";
       Edits = @(, @("        host->Detached = TRUE;$NL", "")) },
    @{ Name = "detach-timer-kept"; File = "rdcuclfh.c"; Test = "rdcuclth"; Rule = "a timer asked before the begin kept";
       Edits = @(, @("    host->TimerPending = FALSE;$NL}", "}")) },
    @{ Name = "detach-timer-asked"; File = "rdcuclfh.c"; Test = "rdcuclth"; Rule = "a timer asked after the begin taken";
       Edits = @(, @("    if (host->Cancelled || host->AttachFailed)$NL        return;", "    if (host->AttachFailed)$NL        return;")) },
    @{ Name = "attach-deferred"; File = "rdcuclfh.c"; Test = "rdcuclth"; Rule = "a Deferred inside Attach not recorded";
       Edits = @(, @("else if (host->Attaching || host->AttachFailed)", "else if (host->AttachFailed)")) },
    @{ Name = "attach-failed"; File = "rdcuclfh.c"; Test = "rdcuclth"; Rule = "a Deferred after a failed Attach not recorded";
       Edits = @(, @("else if (host->Attaching || host->AttachFailed)", "else if (host->Attaching)")) },
    @{ Name = "attach-ended"; File = "rdcuclfh.c"; Test = "rdcuclth"; Rule = "Attach taken as running after its return";
       Edits = @(, @("    if (entry == CLFH_ENT_ATTACH)$NL        host->Attaching = FALSE;$NL", "")) },
    @{ Name = "attach-timer"; File = "rdcuclfh.c"; Test = "rdcuclth"; Rule = "the run asked by a failed Attach kept";
       Edits = @(, @("    host->AttachFailed = TRUE;$NL    host->TimerPending = FALSE;$NL", "    host->AttachFailed = TRUE;$NL")) },
    @{ Name = "attach-timer-after"; File = "rdcuclfh.c"; Test = "rdcuclth"; Rule = "a run asked after a failed Attach taken";
       Edits = @(, @("if (host->Cancelled || host->AttachFailed)$NL        return", "if (host->Cancelled)$NL        return")) },
    @{ Name = "attach-again"; File = "rdcuclfh.c"; Test = "rdcuclth"; Rule = "a failure kept over another Attach";
       Edits = @(, @("        host->AttachFailed = FALSE;$NL", "")) },
    @{ Name = "attach-parked"; File = "rdcuclfh.c"; Test = "rdcuclnt"; Rule = "a parked Attach taken as ended";
       Edits = @(, @("    x->State = CLFH_EXEC_PARKED;$NL", "    x->State = CLFH_EXEC_PARKED;$NL    x->Host->Attaching = FALSE;$NL")) },
    @{ Name = "attach-dropped"; File = "rdcuclfh.c"; Test = "rdcuclnt"; Rule = "a dropped Attach taken as running";
       Edits = @(, @("                        x->KeptHost[k]->Attaching = FALSE;$NL", "                        ;$NL")) },
    @{ Name = "detach-waits"; File = "rdcuclfh.c"; Test = "rdcuclth"; Rule = "the waits not cancelled by the begin";
       Edits = @(, @("    host->Cancelled = TRUE;$NL    host->TimerPending", "    host->TimerPending")) },
    # src\common (record 0016, section 16), caught by rdcuclct.c
    @{ Name = "ut-next-short"; File = "rdcuclut.c"; Dir = "src\common"; Test = "rdcuclct"; Rule = "a descriptor of a length below 2 walked";
       Edits = @(, @("    if (length < 2 || left < length + 2) {", "    if (left < length + 2) {")) },
    @{ Name = "ut-next-past"; File = "rdcuclut.c"; Dir = "src\common"; Test = "rdcuclct"; Rule = "a next descriptor whose length runs past the end taken";
       Edits = @(, @("    if (cur[0] < 2 || cur[0] > left) {", "    if (cur[0] < 2) {")) },
    @{ Name = "ut-find-iface"; File = "rdcuclut.c"; Dir = "src\common"; Test = "rdcuclct"; Rule = "a find that walks past the interface";
       Edits = @(, @("        if (d[1] == UT_DT_INTERFACE) {$NL            return NULL;", "        if (0) {$NL            return NULL;")) },
    @{ Name = "ut-compare-signed"; File = "rdcuclut.c"; Dir = "src\common"; Test = "rdcuclct"; Rule = "bytes compared as signed";
       Edits = @(, @("            return (int)x[i] - (int)y[i];", "            return (int)(signed char)x[i] - (int)(signed char)y[i];")) },
    @{ Name = "ut-copy-short"; File = "rdcuclut.c"; Dir = "src\common"; Test = "rdcuclct"; Rule = "the last byte not copied";
       Edits = @(, @("    RdcuMemCopy(to, from, length);", "    RdcuMemCopy(to, from, length - (length != 0));")) },
    @{ Name = "ut-get32"; File = "rdcuclut.c"; Dir = "src\common"; Test = "rdcuclct"; Rule = "the high half read big-endian";
       Edits = @(, @("((ULONG)RdcuClUtGet16(b + 2) << 16)", "((ULONG)RdcuClUtGetBe16(b + 2) << 16)")) },
    @{ Name = "ut-putbe"; File = "rdcuclut.c"; Dir = "src\common"; Test = "rdcuclct"; Rule = "big-endian written little";
       Edits = @(, @("    b[0] = (UCHAR)(value >> 8);$NL    b[1] = (UCHAR)(value & 0xFF);", "    b[1] = (UCHAR)(value >> 8);$NL    b[0] = (UCHAR)(value & 0xFF);")) },
    @{ Name = "ut-neg"; File = "rdcuclut.c"; Dir = "src\common"; Test = "rdcuclct"; Rule = "a negative number without its sign";
       Edits = @(, @("                sign = '-';$NL", "")) },
    @{ Name = "ut-zero-sign"; File = "rdcuclut.c"; Dir = "src\common"; Test = "rdcuclct"; Rule = "the zeros before the sign";
       Edits = @(, @("    if (sign != 0 && zero) {$NL        UtPut(o, sign);$NL    }$NL", "")) },
    @{ Name = "ut-width"; File = "rdcuclut.c"; Dir = "src\common"; Test = "rdcuclct"; Rule = "the width ignored";
       Edits = @(@("    int fill = width - len - (sign != 0 ? 1 : 0);$NL", "    int fill = 0;$NL"),
                 @("$NL    if (sign != 0 && zero) {$NL", "$NL    (void)width;$NL    if (sign != 0 && zero) {$NL")) },
    @{ Name = "ut-room"; File = "rdcuclut.c"; Dir = "src\common"; Test = "rdcuclct"; Rule = "the end written past the room";
       Edits = @(, @("    o.Room = size - 1;", "    o.Room = size;")) },
    @{ Name = "ut-null"; File = "rdcuclut.c"; Dir = "src\common"; Test = "rdcuclct"; Rule = "a NULL string read";
       Edits = @(, @("                s = `"(null)`";", "                s = s;")) },
    @{ Name = "ut-cut"; File = "rdcuclut.c"; Dir = "src\common"; Test = "rdcuclct"; Rule = "a format cut short read past its end";
       Edits = @(, @("        if (*fmt == 0) {$NL            break;          /* a format cut short */$NL        }$NL", "")) },
    @{ Name = "ut-hex-case"; File = "rdcuclut.c"; Dir = "src\common"; Test = "rdcuclct"; Rule = "X in lower case";
       Edits = @(@("    static const char upper[] = `"0123456789ABCDEF`";$NL", ""),
                 @("            p = UtDigits(t, v, c == 'd' || c == 'u' ? 10 : 16, c == 'X' ? upper : lower);$NL", "            p = UtDigits(t, v, c == 'd' || c == 'u' ? 10 : 16, lower);$NL")) },
    @{ Name = "ut-level"; File = "rdcuclut.c"; Dir = "src\common"; Test = "rdcuclct"; Rule = "a line above the level logged";
       Edits = @(, @("    if (level > RdcuClUtLevel) {$NL        return;$NL    }$NL", "$NL    (void)level;$NL")) },
    @{ Name = "ut-line-end"; File = "rdcuclut.c"; Dir = "src\common"; Test = "rdcuclct"; Rule = "the line end left in";
       Edits = @(, @("    if (n > 0 && line[n - 1] == '\n') {$NL        line[n - 1] = 0;$NL    }$NL", "")) },
    @{ Name = "sx-split"; File = "rdcuclsx.c"; Dir = "src\common"; Test = "rdcuclct"; Rule = "a transfer not split at MaxLength";
       Edits = @(, @("        if (part > ctx->MaxLength) {$NL            part = ctx->MaxLength;$NL        }$NL", "")) },
    @{ Name = "sx-zlp-each"; File = "rdcuclsx.c"; Dir = "src\common"; Test = "rdcuclct"; Rule = "the zero-length packet asked of every part";
       Edits = @(, @("done + part < length ? flags & ~RDCUCL_XF_ZERO_PACKET : flags", "flags")) },
    @{ Name = "sx-short-on"; File = "rdcuclsx.c"; Dir = "src\common"; Test = "rdcuclct"; Rule = "a part after a short one";
       Edits = @(, @(" || ctx->X.Actual < part) {", ") {")) },
    @{ Name = "sx-no-cancel"; File = "rdcuclsx.c"; Dir = "src\common"; Test = "rdcuclct"; Rule = "a part left in flight at its time";
       Edits = @(, @("        (void)RdcuClPipeCancel(pipe);$NL", "        RdcuClStall(SX_STALL_US);$NL        ctx->Done = TRUE;$NL")) },
    @{ Name = "sx-timeout-cancelled"; File = "rdcuclsx.c"; Dir = "src\common"; Test = "rdcuclct"; Rule = "a time-out answered cancelled";
       Edits = @(, @("w == RDCUCL_WAIT_TIMED_OUT) {$NL        return RDCUCL_E_TIMEOUT;", "w == 99) {$NL        return RDCUCL_E_TIMEOUT;")) },
    @{ Name = "sx-timeout-over"; File = "rdcuclsx.c"; Dir = "src\common"; Test = "rdcuclct"; Rule = "the time-out over the transfer's own success";
       Edits = @(, @("    if (s == RDCUCL_E_CANCELLED && w == RDCUCL_WAIT_TIMED_OUT) {", "    if (w == RDCUCL_WAIT_TIMED_OUT) {")) },
    @{ Name = "sx-gone-cancel"; File = "rdcuclsx.c"; Dir = "src\common"; Test = "rdcuclct"; Rule = "the detach set by a transfer cancelled";
       Edits = @(, @("    if (w == RDCUCL_WAIT_CANCELLED) {", "    if (w == RDCUCL_WAIT_CANCELLED || x->Status == RDCUCL_E_CANCELLED) {")) },
    @{ Name = "sx-detach-on"; File = "rdcuclsx.c"; Dir = "src\common"; Test = "rdcuclct"; Rule = "a part sent after the detach began";
       Edits = @(, @("        if (ctx->Detached && done < length) {$NL            s = RDCUCL_E_CANCELLED;     /* this part ended by itself; no other */$NL            break;$NL        }$NL", "")) },
    @{ Name = "sx-detach-later"; File = "rdcuclsx.c"; Dir = "src\common"; Test = "rdcuclct"; Rule = "a later call sent after the detach";
       Edits = @(, @("    if (ctx->Detached) {$NL        return RDCUCL_E_CANCELLED;$NL    }$NL", "")) },
    @{ Name = "sx-kept-later"; File = "rdcuclsx.c"; Dir = "src\common"; Test = "rdcuclct"; Rule = "a later call sent after a kept transfer";
       Edits = @(, @("    if (ctx->Kept) {$NL        return RDCUCL_E_KEPT;$NL    }$NL", "")) },
    @{ Name = "sx-kept-unmarked"; File = "rdcuclsx.c"; Dir = "src\common"; Test = "rdcuclct"; Rule = "a kept transfer not marked";
       Edits = @(, @("            ctx->Kept = TRUE;$NL", "")) },
    @{ Name = "sx-detach-over"; File = "rdcuclsx.c"; Dir = "src\common"; Test = "rdcuclct"; Rule = "a transfer ended by itself as the detach began answered cancelled (question 471)";
       Edits = @(, @("        done += ctx->X.Actual;$NL", "        done += ctx->X.Actual;$NL        if (ctx->Detached) {$NL            s = RDCUCL_E_CANCELLED;$NL            break;$NL        }$NL")) },
    @{ Name = "sx-detach-last"; File = "rdcuclsx.c"; Dir = "src\common"; Test = "rdcuclct"; Rule = "a last part ended by itself as the detach began answered cancelled (question 471)";
       Edits = @(, @("        if (ctx->Detached && done < length) {", "        if (ctx->Detached) {")) },
    @{ Name = "sx-set-unlocked"; File = "rdcuclsx.c"; Dir = "src\common"; Test = "rdcuclct"; Rule = "the event and Done written outside the lock (question 470)";
       Edits = @(, @("    RdcuClEventSet(host, &ctx->Ev);$NL    ctx->Done = TRUE;$NL    RdcuClUnlock(host, t);$NL", "    RdcuClUnlock(host, t);$NL    RdcuClEventSet(host, &ctx->Ev);$NL    ctx->Done = TRUE;$NL")) },
    @{ Name = "sx-done-unlocked"; File = "rdcuclsx.c"; Dir = "src\common"; Test = "rdcuclct"; Rule = "Done read outside the lock (question 470)";
       Edits = @(, @("    t = RdcuClLock(ctx->Host);$NL    done = ctx->Done;$NL    RdcuClUnlock(ctx->Host, t);$NL", "    t = (RDCUCL_TOKEN)0;$NL    (void)t;$NL    done = ctx->Done;$NL")) },
    @{ Name = "sx-gate-stall"; File = "rdcuclsx.c"; Dir = "src\common"; Test = "rdcuclct"; Rule = "a part the reset drains waited for by stalls (question 470)";
       Edits = @(, @("            if (RdcuClEventWait(ctx->Host, &ctx->Ev, SX_WAIT_MS) == RDCUCL_WAIT_CANCELLED) {", "            if (1) {")) },
    @{ Name = "sx-flags"; File = "rdcuclsx.c"; Dir = "src\common"; Test = "rdcuclct"; Rule = "a flag of another kind taken";
       Edits = @(, @("(flags & ~(RDCUCL_XF_SHORT_OK | RDCUCL_XF_ZERO_PACKET)) != 0 ||", "0 ||")) },
    @{ Name = "sx-maxlength"; File = "rdcuclsx.c"; Dir = "src\common"; Test = "rdcuclct"; Rule = "a MaxLength not of whole 1,024 taken";
       Edits = @(, @("ctx->MaxLength % SX_PACKET_MAX != 0 ||", "0 ||")) }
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
if (-not $NoHeaders) {
    $hdrOk = 0
    $hdrN = 0
    $plantOk = 0
    $plantN = 0
    foreach ($k in $HeaderKit) {
        $J = Get-HeaderJob $k
        if ($null -eq $J) {
            Write-Host "headers $k`: NOT FOUND (its kit; see docs\build-and-test.md)"
            $bad = $true
            continue
        }
        $kdir = Join-Path $Out "headers\$k"
        foreach ($p in @(@("le", "RDCUCL_HDR_LE"), @("sv", "RDCUCL_HDR_SV"), @("en", "RDCUCL_HDR_EN"))) {
            $defs = @($p[1])
            if ($J.Kit) { $defs += "RDCUCL_HDR_KIT" }
            $hdrN++
            if (Invoke-HeaderCompile -J $J -Dir $kdir -Name "$k-$($p[0])" -Defines $defs -FirstInc "" -MustPass) { $hdrOk++ } else { $bad = $true }
        }
        # A copy of the three headers with one clash planted in rdcuclle.h.
        # All three are copied so that a quoted include finds the copies, not
        # the originals beside the real headers; the clash names a base type
        # the kit's ntdef.h or rdcutypes.h defines, whichever was read.
        $planted = Join-Path $kdir "planted"
        New-Item -ItemType Directory -Force -Path $planted | Out-Null
        foreach ($h in @("rdcuclle.h", "rdcuclsv.h", "rdcuclen.h")) {
            Copy-Item -LiteralPath (Join-Path $HdrSrc $h) -Destination (Join-Path $planted $h) -Force
        }
        $le = Join-Path $planted "rdcuclle.h"
        $text = [System.IO.File]::ReadAllText($le)
        $frag = '#include "rdcutypes.h"'
        $at = $text.IndexOf($frag, [System.StringComparison]::Ordinal)
        if ($at -lt 0) {
            Write-Host "headers $k`: planted: its fragment is not in rdcuclle.h"
            $bad = $true
        } else {
            $text = $text.Substring(0, $at + $frag.Length) + "`r`n`r`ntypedef short ULONG;        /* the planted clash (question 907) */" + $text.Substring($at + $frag.Length)
            [System.IO.File]::WriteAllText($le, $text, (New-Object System.Text.ASCIIEncoding))
            $defs = @("RDCUCL_HDR_EN")
            if ($J.Kit) { $defs += "RDCUCL_HDR_KIT" }
            $plantN++
            if (Invoke-HeaderCompile -J $J -Dir (Join-Path $kdir "planted-out") -Name "$k-planted" -Defines $defs -FirstInc $planted) { $plantOk++ } else { $bad = $true }
        }
    }
    Write-Host ("headers: {0} of {1} compiled, {2} of {3} planted clashes caught" -f $hdrOk, $hdrN, $plantOk, $plantN)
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
            # the file altered and the test it is built with
            $mfile = "rdcuclfl.c"
            $mtest = "rdcucltl"
            if ($mu.ContainsKey("File")) { $mfile = $mu.File; $mtest = "rdcuclnt" }
            if ($mu.ContainsKey("Test")) { $mtest = $mu.Test }
            $mfrom = "tests\host"
            if ($mu.ContainsKey("Dir")) { $mfrom = $mu.Dir }
            $text = [System.IO.File]::ReadAllText((Join-Path $Root "$mfrom\$mfile"))
            $applies = $true
            foreach ($e in $mu.Edits) {
                $at = $text.IndexOf($e[0], [System.StringComparison]::Ordinal)
                if ($at -lt 0) { $applies = $false; break }
                $text = $text.Substring(0, $at) + $e[1] + $text.Substring($at + $e[0].Length)
            }
            if (-not $applies) {
                Write-Host ("{0} mutant {1}: its fragment is not in {2}" -f $c, $mu.Name, $mfile)
                return "not applied"
            }
            $mdir = Join-Path $dir ("mutant-" + $mu.Name)
            New-Item -ItemType Directory -Force -Path $mdir | Out-Null
            [System.IO.File]::WriteAllText((Join-Path $mdir $mfile), $text, (New-Object System.Text.ASCIIEncoding))
            $mexe = Build-Test $c $mdir $mtest @($Tests[$mtest] | ForEach-Object {
                if ((Split-Path -Leaf $_) -eq $mfile) { Join-Path $mdir $mfile } else { $_ } })
            if ($mexe -eq "") {
                Write-Host ("{0} mutant {1}: BUILD FAILED" -f $c, $mu.Name)
                return "build failed"
            }
            # a broken copy may fault, and its runtime's report on standard
            # error must not stop this script
            $ErrorActionPreference = "Continue"
            try { $mout = @(Invoke-SuiteTestImage $mexe 2>&1 | ForEach-Object { "$_" }); $mrc = $LASTEXITCODE } finally { Exit-TestLock $mexe }
            $ErrorActionPreference = "Stop"
            $summary = ($mout | Where-Object { $_ -match "^$($mtest):" } | Select-Object -Last 1)
            if ($mrc -eq 0) {
                Write-Host ("{0} mutant {1} ({2}): NOT CAUGHT" -f $c, $mu.Name, $mu.Rule)
                return "not caught"
            }
            if ($HostSuiteTimedOut) {
                Write-Host ("{0} mutant {1}: TIMED OUT, NOT CAUGHT" -f $c, $mu.Name)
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
