# test-ntport.ps1 - the host test of the keyboard and pointer port devices
# of Windows NT 3.1 to 4.0 inside the HID class stand-in, their part with
# no system header (src\basic\standin\hidclass; design record 0032,
# section 6): tests\host\rdcuhcnt.c built and run with MSVC 6.0 (x86: /W4
# /WX, once /Za /Od, once /Za /O2 and once as C++), with Open Watcom 2's
# wcl386 and, where RDCU_WDK71 or tools\WinDDK71 holds the WDK 7.1, with its amd64 compiler;
# then the altered copies of the part, each of which must fail; then
# tests\host\rdcuhcnl.c compiled with the WDK 7.1's kernel headers for x86
# and amd64, which holds the layouts, request codes and status values the
# part states by value to the kit's, and two altered copies of the header
# that it must refuse.
#
#   powershell -NoProfile -ExecutionPolicy Bypass -File scripts\test-ntport.ps1
#       [-NoMutants] [-AlterJobs <n>] [-Rebuild] [-Out <dir>]
#
# This repository supplies rdcutypes.h. Every test is built at every
# run. Exit 0 when each leg built with no warning and passed, every altered
# copy was caught and the layout check held; 1 otherwise. A leg whose kit
# is not found (WATCOM, and RDCU_WDK71 or tools\WinDDK71) is not run and the run says so.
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
if ($Out -eq "") { $Out = Join-Path $Root "out\ntport-test" }
$Out = Resolve-HostTestOut $Out
$Part = Join-Path $Root "src\basic\standin\hidclass"
$Test = Join-Path $Root "tests\host\rdcuhcnt.c"
$Layout = Join-Path $Root "tests\host\rdcuhcnl.c"
$Inc = @($Part, (Join-Path $Root "src\basic\hid"), (Join-Path $Root "src\include"))

$m = $env:RDCU_MSVC6
if (-not $m) { Write-Host "test-ntport.ps1: RDCU_MSVC6 not set"; exit 1 }
if (-not (Test-Path -LiteralPath "$m\VC98\BIN\CL.EXE")) { Write-Host "test-ntport.ps1: no MSVC 6.0 at $m"; exit 1 }

# Each altered copy: the file, a name, the fragment and its replacement.
$Mutants = @(
    @{ File = "rdcuhcnp.c"; Name = "queue-unconnected"; Old = "if (P->Service != 0 && P->ClassDevice != 0 && P->Enabled > 0) {`r`n        RdcuHcInqPut"; New = "if (P->Service != 0 || P->Enabled >= 0) {`r`n        RdcuHcInqPut" },
    @{ File = "rdcuhcnp.c"; Name = "offer-disabled"; Old = "cls != 0 && P->Enabled > 0) {`r`n            n = RdcuHcInqOffer"; New = "cls != 0) {`r`n            n = RdcuHcInqOffer" },
    @{ File = "rdcuhcnp.c"; Name = "taken-all"; Old = "RdcuHcInqTaken(&P->Q, consumed)"; New = "RdcuHcInqTaken(&P->Q, n)" },
    @{ File = "rdcuhcnp.c"; Name = "one-offer"; Old = "    } while (more);"; New = "    } while (more && n == 0);" },
    @{ File = "rdcuhcnp.c"; Name = "not-raised"; Old = "    raised = h->Raise(h->Context);"; New = "    raised = 5;" },
    @{ File = "rdcuhcnp.c"; Name = "service-locked"; Old = "        h->Unlock(h->Context, lk);`r`n        if (n == 0) {"; New = "        if (n == 0) {`r`n            h->Unlock(h->Context, lk);" },
    @{ File = "rdcuhcnp.c"; Name = "chunk-half"; Old = "RdcuHcInqOffer(&P->Q, &out, RDCUNT_CHUNK)"; New = "RdcuHcInqOffer(&P->Q, &out, RDCUNT_CHUNK / 2)" },
    @{ File = "rdcuhcnp.c"; Name = "wheel-on-nt3"; Old = "if (In->OsVersion >= 0x400) {"; New = "if (In->OsVersion >= 0x300) {" },
    @{ File = "rdcuhcnp.c"; Name = "x-buttons-given"; Old = "USHORT allowed = RDCUNT_MOUSE_BUTTONS_1_3;"; New = "USHORT allowed = 0x03FF;" },
    @{ File = "rdcuhcnp.c"; Name = "wheel-data-unscaled"; Old = "(SHORT)(E->Wheel * RDCUNT_WHEEL_DELTA)"; New = "(SHORT)(E->Wheel)" },
    @{ File = "rdcuhcnp.c"; Name = "absolute-dropped"; Old = "E->Y != 0 || E->Absolute)"; New = "E->Y != 0)" },
    @{ File = "rdcuhcnp.c"; Name = "absolute-flag"; Old = "E->Absolute ? RDCUNT_MOUSE_MOVE_ABSOLUTE : RDCUNT_MOUSE_MOVE_RELATIVE"; New = "RDCUNT_MOUSE_MOVE_RELATIVE" },
    @{ File = "rdcuhcnp.c"; Name = "mouse-keep-motion"; Old = "->ButtonFlags != 0;"; New = "->ButtonFlags != 0xFFFF;" },
    @{ File = "rdcuhcnp.c"; Name = "kbd-keep-make"; Old = "->Flags & RDCUNT_KEY_BREAK) != 0;"; New = "->Flags & RDCUNT_KEY_BREAK) == 0;" },
    @{ File = "rdcuhcnp.c"; Name = "connect-twice"; Old = "    if (P->Service != 0) {`r`n        st = RDCUNT_STATUS_SHARING_VIOLATION;"; New = "    if (P->Service != 0 && P->Enabled < 0) {`r`n        st = RDCUNT_STATUS_SHARING_VIOLATION;" },
    @{ File = "rdcuhcnp.c"; Name = "connect-short"; Old = "InLength < sizeof(RDCUNT_CONNECT)"; New = "InLength < 1" },
    @{ File = "rdcuhcnp.c"; Name = "disable-below-zero"; Old = "} else if (P->Enabled > 0) {"; New = "} else {" },
    @{ File = "rdcuhcnp.c"; Name = "disconnect-taken"; Old = "    case RDCUNT_IOCTL_KBD_DISCONNECT:`r`n        return RDCUNT_STATUS_NOT_IMPLEMENTED;"; New = "    case RDCUNT_IOCTL_KBD_DISCONNECT:`r`n        In->Kbd.Service = 0;`r`n        return RDCUNT_STATUS_SUCCESS;" },
    @{ File = "rdcuhcnp.c"; Name = "typematic-order"; Old = "h->SetTypematic(h->Context, t.Delay, t.Rate);"; New = "h->SetTypematic(h->Context, t.Rate, t.Delay);" },
    @{ File = "rdcuhcnp.c"; Name = "typematic-unkept"; Old = "        In->Typematic = t;"; New = "" },
    @{ File = "rdcuhcnp.c"; Name = "leds-not-sent"; Old = "            h->SetLeds(h->Context, leds);"; New = "" },
    @{ File = "rdcuhcnp.c"; Name = "apply-reentered"; Old = "    if (In->Applying) {`r`n        h->Unlock(h->Context, lk);`r`n        return;`r`n    }"; New = "" },
    @{ File = "rdcuhcnp.c"; Name = "apply-stale"; Old = "        Apply(In, RDCUNT_APPLY_LEDS);"; New = "        h->SetLeds(h->Context, t.LedFlags);" },
    @{ File = "rdcuhcnp.c"; Name = "apply-once"; Old = "        lk = h->Lock(h->Context);`r`n    }`r`n}"; New = "        lk = h->Lock(h->Context);`r`n        In->Pending = 0;`r`n    }`r`n}" },
    @{ File = "rdcuhcnp.c"; Name = "queue-length-records"; Old = "a->InputDataQueueLength = sizeof(In->KbdRecords);"; New = "a->InputDataQueueLength = RDCUNT_KBD_QUEUE;" },
    @{ File = "rdcuhcnp.c"; Name = "set-short-taken"; Old = "if (InLength < sizeof(RDCUNT_INDICATORS)) {"; New = "if (InLength < 1) {" },
    @{ File = "rdcuhcnp.c"; Name = "attr-buttons"; Old = "a->NumberOfButtons = 3; "; New = "a->NumberOfButtons = 5; " },
    @{ File = "rdcuhcnp.c"; Name = "attr-wheel-nt3"; Old = "(In->Wheel && In->OsVersion >= 0x400)"; New = "(In->Wheel)" },
    @{ File = "rdcuhcnp.c"; Name = "attr-short"; Old = "if (OutLength < sizeof(RDCUNT_KBD_ATTR)) {"; New = "if (OutLength < 2) {" },
    @{ File = "rdcuhcnp.c"; Name = "translation-short"; Old = "if (OutLength < RDCUNT_TRANSLATION_BYTES) {"; New = "if (OutLength < 12) {" },
    @{ File = "rdcuhcnp.c"; Name = "caps-num"; Old = "t[2] = RDCUNT_CAPS_LOCK_ON;"; New = "t[2] = RDCUNT_NUM_LOCK_ON;" },
    @{ File = "rdcuhcnp.c"; Name = "port-swapped"; Old = "if (Port == RDCUNT_PORT_KEYBOARD) {`r`n        return KbdRequest"; New = "if (Port != RDCUNT_PORT_KEYBOARD) {`r`n        return KbdRequest" },
    @{ File = "rdcuhcnp.c"; Name = "typematic-start"; Old = "In->Typematic.Delay = 500;"; New = "In->Typematic.Delay = 250;" },
    @{ File = "rdcuhcnk.c"; Name = "e0-lost"; Old = "((Code & 0x100) ? RDCUNT_KEY_E0 : 0)"; New = "0" },
    @{ File = "rdcuhcnk.c"; Name = "break-as-make"; Old = "(E->Flags & UKEY_BREAK) ? RDCUNT_KEY_BREAK : RDCUNT_KEY_MAKE"; New = "RDCUNT_KEY_MAKE" },
    @{ File = "rdcuhcnk.c"; Name = "mods-shared"; Old = "S->ModsDown = (UCHAR)(S->ModsDown & ~bit);"; New = "S->ModsDown = (UCHAR)(S->ModsDown | bit);" },
    @{ File = "rdcuhcnk.c"; Name = "pause-ctrl-left-only"; Old = "if (S->ModsDown & 0x11) {"; New = "if (S->ModsDown & 0x01) {" },
    @{ File = "rdcuhcnk.c"; Name = "pause-break-given"; Old = "        if (flags & RDCUNT_KEY_BREAK) {`r`n            return 0;`r`n        }`r`n        if (S->ModsDown"; New = "        if (S->ModsDown" },
    @{ File = "rdcuhcnk.c"; Name = "pause-e1"; Old = "PutKey(Out, n, 0x1D, RDCUNT_KEY_MAKE | RDCUNT_KEY_E1);"; New = "PutKey(Out, n, 0x1D, RDCUNT_KEY_MAKE);" },
    @{ File = "rdcuhcnk.c"; Name = "sysrq-right-alt"; Old = "(S->ModsDown & 0x44)"; New = "(S->ModsDown & 0x04)" },
    @{ File = "rdcuhcnk.c"; Name = "table-end"; Old = "if (u < 0x74) {"; New = "if (u < 0x73) {" },
    @{ File = "rdcuhcnk.c"; Name = "usage-byte"; Old = "    if (usage > 0xFF) {`r`n        return 0;`r`n    }"; New = "" },
    @{ File = "rdcuhcnk.c"; Name = "intl1"; Old = "case 0x87: return 0x73;"; New = "case 0x87: return 0x7D;" },
    @{ File = "rdcuhcnq.h"; Name = "inflight-dropped"; Old = "if (!Q->Keep(Record) || Q->InFlight == Q->Count) {"; New = "if (!Q->Keep(Record)) {" },
    @{ File = "rdcuhcnq.h"; Name = "keep-ignored"; Old = "            if (!Q->Keep(RdcuHcInqAt(Q, i))) {"; New = "            if (i >= Q->InFlight) {" },
    @{ File = "rdcuhcnq.h"; Name = "offer-twice"; Old = "    if (Q->InFlight != 0) {`r`n        return 0;"; New = "    if (Q->InFlight == 0xFFFF) {`r`n        return 0;" },
    @{ File = "rdcuhcnq.h"; Name = "taken-unbounded"; Old = "    if (Taken > Q->InFlight) {`r`n        Taken = Q->InFlight;`r`n    }"; New = "" },
    @{ File = "rdcuhcnq.h"; Name = "no-count-dropped"; Old = "        RdcuHcInqRemoveAt(Q, i);`r`n        Q->Dropped++;"; New = "        RdcuHcInqRemoveAt(Q, i);" }
)

# Altered copies of rdcuhcnp.h the layout check must refuse.
$LayoutMutants = @(
    @{ Name = "connect-code"; Old = "RDCUNT_CTL(RDCUNT_DEVICE_KEYBOARD, 0x0080, RDCUNT_METHOD_NEITHER)"; New = "RDCUNT_CTL(RDCUNT_DEVICE_KEYBOARD, 0x0080, RDCUNT_METHOD_BUFFERED)" },
    @{ Name = "record-field"; Old = "    USHORT ButtonFlags;`r`n    USHORT ButtonData;"; New = "    USHORT ButtonData;`r`n    USHORT ButtonFlags;" }
)

function Invoke-Quiet {
    # Runs a command block; its exit code.
    param([scriptblock]$Block, [string]$Log)
    $old = $ErrorActionPreference
    $ErrorActionPreference = "Continue"
    & $Block *> $Log
    $code = $LASTEXITCODE
    $ErrorActionPreference = $old
    return $code
}

function Build-Test {
    # The test with the part, or with the altered copies in $Over in their
    # place (a folder searched first for the headers); the image, or "".
    param([string]$Dir, [string]$Tool, [string[]]$Opt, [string]$Over = "")
    New-Item -ItemType Directory -Force -Path $Dir | Out-Null
    $exe = Join-Path $Dir "rdcuhcnt.exe"
    $log = Join-Path $Dir "rdcuhcnt.build.log"
    if (Test-Path -LiteralPath $exe) { Remove-Item -LiteralPath $exe -Force }
    $inc = @($Inc)
    $srcP = Join-Path $Part "rdcuhcnp.c"
    $srcK = Join-Path $Part "rdcuhcnk.c"
    if ($Over -ne "") {
        $inc = @($Over) + $inc
        if (Test-Path -LiteralPath (Join-Path $Over "rdcuhcnp.c")) { $srcP = Join-Path $Over "rdcuhcnp.c" }
        if (Test-Path -LiteralPath (Join-Path $Over "rdcuhcnk.c")) { $srcK = Join-Path $Over "rdcuhcnk.c" }
    }
    if ($Tool -eq "cl") {
        $i = @($inc | ForEach-Object { "/I$_" })
        $code = Invoke-Quiet { Invoke-HostTestCl $exe /nologo /W4 /WX @Opt @i "/Fe$exe" "/Fo$Dir\" $Test $srcP $srcK } $log
        if ($code -ne 0 -and (Test-CompilerFault $log)) {
            Write-Host ("{0}: compiler fault ({1}), built once more" -f $log, (Get-CompilerFault $log))
            $code = Invoke-Quiet { Invoke-HostTestCl $exe /nologo /W4 /WX @Opt @i "/Fe$exe" "/Fo$Dir\" $Test $srcP $srcK } $log
        }
    } else {
        $i = @($inc | ForEach-Object { "-i=$_" })
        $code = Invoke-Quiet { Invoke-HostTestWcl $exe -zq -w3 -we -bt=nt @Opt @i "-fe=$exe" "-fo=$Dir\" $Test $srcP $srcK } $log
    }
    if ($code -ne 0 -or -not (Test-Path -LiteralPath $exe) -or
        (Select-String -LiteralPath $log -Pattern "warning|Warning!" -Quiet)) {
        Get-Content -LiteralPath $log | Select-Object -First 15 | ForEach-Object { Write-Host "   $_" }
        return ""
    }
    return $exe
}

function Run-Test {
    param([string]$Exe)
    $e = $ErrorActionPreference
    $ErrorActionPreference = "Continue"
    $text = @(Invoke-SuiteTestImage $Exe 2>&1 | ForEach-Object { "$_" })
    $code = $LASTEXITCODE
    $ErrorActionPreference = $e
    return @{ Code = $code; Text = $text }
}

function Show-Leg {
    # One leg's result: its last line, and whether it passed.
    param([string]$Name, [string]$Exe)
    if ($Exe -eq "") { Write-Host "$Name`: BUILD FAILED"; return $false }
    $r = Run-Test $Exe
    $last = if ($r.Text.Count -gt 0) { $r.Text[$r.Text.Count - 1] } else { "" }
    foreach ($t in $r.Text) { if ($t -match "^FAIL: ") { Write-Host "   $t" } }
    Write-Host "$Name`: exit $($r.Code), $last"
    return ($r.Code -eq 0 -and $last -match ", 0 failures$")
}

function Build-Layout {
    # The layout check compiled for one target, with $Over searched first;
    # the compiler's exit code.
    param([string]$Dir, [string]$Bin, [string[]]$Def, [string]$Over = "")
    New-Item -ItemType Directory -Force -Path $Dir | Out-Null
    $inc = @("$w\inc\ddk", "$w\inc\api", "$w\inc\crt") + @($Inc)
    if ($Over -ne "") { $inc = @($Over) + $inc }
    $i = @($inc | ForEach-Object { "/I$_" })
    $env:PATH = "$Bin;$w\bin\x86;$($oldEnv['PATH'])"
    $env:INCLUDE = ""
    $env:LIB = ""
    $log = Join-Path $Dir "rdcuhcnl.build.log"
    $code = Invoke-Quiet { Invoke-HostBuildTool (Join-Path $Bin "cl.exe") (@("/nologo", "/c", "/W4", "/WX") + $Def + $i + @("/Fo$Dir\rdcuhcnl.obj", $Layout)) $log } $log
    $text = @(Get-Content -LiteralPath $log)
    # The layout assertions use arrays with a negative size on mismatch.
    return @{
        Code = $code
        Warning = [bool]($text -match "warning|Warning!")
        Mismatch = [bool]($text -match 'rdcuhcnl\.c\(\d+\)\s*:\s*error C2118:')
        Log = $log
    }
}

$bad = $false
$oldEnv = @{}
foreach ($k in @("PATH", "INCLUDE", "LIB", "LIBPATH", "CL", "_CL_", "LINK", "_LINK_", "WCL386")) { $oldEnv[$k] = [Environment]::GetEnvironmentVariable($k) }
try {
    foreach ($k in @("LIBPATH", "CL", "_CL_", "LINK", "_LINK_", "WCL386")) { [Environment]::SetEnvironmentVariable($k, $null) }
    $env:PATH = "$m\VC98\BIN;$m\Common\MSDev98\Bin;$($oldEnv['PATH'])"
    $env:INCLUDE = "$m\VC98\INCLUDE"
    $env:LIB = "$m\VC98\LIB"
    $legs = @(@{ Name = "msvc6-c"; Opt = @("/MD", "/Za", "/Od") }, @{ Name = "msvc6-o2"; Opt = @("/MD", "/Za", "/O2") }, @{ Name = "msvc6-cpp"; Opt = @("/MD", "/TP", "/O2") })
    foreach ($l in $legs) {
        if (-not (Show-Leg $l.Name (Build-Test (Join-Path $Out $l.Name) "cl" $l.Opt))) { $bad = $true }
    }
    if (-not $NoMutants -and -not $bad) {
        # Each copy's verdict: "caught", else what went wrong (altpar.ps1).
        $verdicts = Invoke-AlteredCopies -Items $Mutants -Jobs $AltJobs -WorkDir (Join-Path $Out "altpar") -Body {
            param($mu)
            $text = [System.IO.File]::ReadAllText((Join-Path $Part $mu.File))
            $at = $text.IndexOf($mu.Old, [System.StringComparison]::Ordinal)
            if ($at -lt 0) { Write-Host "altered copy $($mu.Name): its fragment is not in $($mu.File)"; return "not applied" }
            $dir = Join-Path $Out ("mutant-" + $mu.Name)
            New-Item -ItemType Directory -Force -Path $dir | Out-Null
            Get-ChildItem -LiteralPath $dir -Filter "rdcuhcn*" | Remove-Item -Force
            # The whole part copied beside the altered file, so that a file
            # that includes another by its quoted name finds the copy.
            foreach ($f in @("rdcuhcnp.c", "rdcuhcnk.c", "rdcuhcnp.h", "rdcuhcnq.h")) { Copy-Item -LiteralPath (Join-Path $Part $f) -Destination $dir }
            [System.IO.File]::WriteAllText((Join-Path $dir $mu.File), $text.Substring(0, $at) + $mu.New + $text.Substring($at + $mu.Old.Length), (New-Object System.Text.ASCIIEncoding))
            $exe = Build-Test $dir "cl" @("/MD", "/Za", "/Od") $dir
            if ($exe -eq "") { Write-Host "altered copy $($mu.Name): BUILD FAILED"; return "build failed" }
            $r = Run-Test $exe
            [System.IO.File]::WriteAllLines((Join-Path $dir "rdcuhcnt.out"), [string[]]$r.Text)
            # Caught only by failed checks: exit 1, a FAIL line and the
            # summary with failures. A fault, or a run that stops before its
            # summary, is not a catch.
            $said = @($r.Text | Where-Object { $_ -match "^FAIL: " })
            $sum = @($r.Text | Where-Object { $_ -match "^\d+ checks, [1-9]\d* failures$" })
            if ($r.Code -eq 1 -and $said.Count -gt 0 -and $sum.Count -eq 1) { return "caught" }
            Write-Host "altered copy $($mu.Name): NOT CAUGHT (exit $($r.Code))"
            return "not caught"
        }
        $caught = @($verdicts | Where-Object { $_ -eq "caught" }).Count
        if ($caught -ne $Mutants.Count) { $bad = $true }
        Write-Host "altered copies: $caught of $($Mutants.Count) caught"
    }

    if (-not $env:WATCOM -or -not (Test-Path -LiteralPath $env:WATCOM)) {
        Write-Host "ow: NOT RUN (WATCOM)"
    } else {
        $bin = Join-Path $env:WATCOM "binnt64"
        if (-not (Test-Path -LiteralPath (Join-Path $bin "wcl386.exe"))) { $bin = Join-Path $env:WATCOM "binnt" }
        $env:PATH = "$bin;$($oldEnv['PATH'])"
        $env:INCLUDE = "$($env:WATCOM)\h;$($env:WATCOM)\h\nt"
        if (-not (Show-Leg "ow" (Build-Test (Join-Path $Out "ow") "wcl" @()))) { $bad = $true }
    }

    $w = $env:RDCU_WDK71
    if (-not $w -or -not (Test-Path -LiteralPath "$w\bin\x86\amd64\cl.exe")) {
        Write-Host "wdk71-amd64: NOT RUN (RDCU_WDK71, tools\WinDDK71)"
        Write-Host "layout: NOT RUN (RDCU_WDK71, tools\WinDDK71)"
    } else {
        $env:PATH = "$w\bin\x86\amd64;$w\bin\x86;$($oldEnv['PATH'])"
        $env:INCLUDE = "$w\inc\crt;$w\inc\api"
        $env:LIB = "$w\lib\crt\amd64;$w\lib\win7\amd64"
        if (-not (Show-Leg "wdk71-amd64" (Build-Test (Join-Path $Out "wdk71-amd64") "cl" @("/MT", "/O2")))) { $bad = $true }

        $targets = @(@{ Name = "x86"; Bin = "$w\bin\x86\x86"; Def = @("/D_X86_=1", "/Di386=1") },
                     @{ Name = "amd64"; Bin = "$w\bin\x86\amd64"; Def = @("/D_AMD64_=1", "/D_WIN64=1") })
        foreach ($t in $targets) {
            $result = Build-Layout (Join-Path $Out ("layout-" + $t.Name)) $t.Bin $t.Def
            Write-Host "layout-$($t.Name): compile exit $($result.Code)"
            if ($result.Code -ne 0 -or $result.Warning) {
                Get-Content -LiteralPath $result.Log | ForEach-Object { Write-Host "   $_" }
                $bad = $true
            }
        }
        $refused = 0
        $head = [System.IO.File]::ReadAllText((Join-Path $Part "rdcuhcnp.h"))
        foreach ($lm in $LayoutMutants) {
            $at = $head.IndexOf($lm.Old, [System.StringComparison]::Ordinal)
            if ($at -lt 0) { Write-Host "altered header $($lm.Name): its fragment is not in rdcuhcnp.h"; $bad = $true; continue }
            $dir = Join-Path $Out ("layout-mutant-" + $lm.Name)
            New-Item -ItemType Directory -Force -Path $dir | Out-Null
            [System.IO.File]::WriteAllText((Join-Path $dir "rdcuhcnp.h"), $head.Substring(0, $at) + $lm.New + $head.Substring($at + $lm.Old.Length), (New-Object System.Text.ASCIIEncoding))
            $result = Build-Layout $dir $targets[0].Bin $targets[0].Def $dir
            if ($result.Code -eq 0 -or $result.Warning -or -not $result.Mismatch) {
                Write-Host "altered header $($lm.Name): layout mismatch not proved (see $($result.Log))"
                $bad = $true
            } else { $refused++ }
        }
        Write-Host "altered headers: $refused of $($LayoutMutants.Count) refused by the layout check"
    }
} finally {
    foreach ($k in $oldEnv.Keys) { [Environment]::SetEnvironmentVariable($k, $oldEnv[$k]) }
}
if ($bad) { exit 1 }
exit 0
