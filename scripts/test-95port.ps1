# test-95port.ps1 - the host test of the keyboard and pointer upper side
# of the HID class stand-in on Windows 95, its part with no system header
# (src\basic\standin\hidclass\rdcuhc9p.c over rdcuhcnk.c; design record
# 0035, section 3, step 1): tests\host\rdcuhc9t.c built and run with MSVC
# 6.0 (x86: /W4 /WX, once /Za /Od, once /Za /O2 and once as C++), with
# Open Watcom 2's wcl386 and, where RDCU_WDK71 or tools\WinDDK71 holds the WDK 7.1, with its
# amd64 compiler; the VMOUSE hook entries on MSVC 6.0 x86; then the
# altered copies of the part, each of which must
# fail by failed checks.
#
#   powershell -NoProfile -ExecutionPolicy Bypass -File scripts\test-95port.ps1
#       [-NoMutants] [-AlterJobs <n>] [-Rebuild] [-Out <dir>]
#
# This repository supplies rdcutypes.h. Every test is built at every
# run. Exit 0 when each leg built with no warning and passed and every
# altered copy was caught; 1 otherwise. A leg whose kit is not found
# (WATCOM, and RDCU_WDK71 or tools\WinDDK71) is not run and the run says so.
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
if ($Out -eq "") { $Out = Join-Path $Root "out\95port-test" }
$Out = Resolve-HostTestOut $Out
$Part = Join-Path $Root "src\basic\standin\hidclass"
$Test = Join-Path $Root "tests\host\rdcuhc9t.c"
$Inc = @($Part, (Join-Path $Root "src\basic\hid"), (Join-Path $Root "src\include"))

$m = $env:RDCU_MSVC6
if (-not $m) { Write-Host "test-95port.ps1: RDCU_MSVC6 not set"; exit 1 }
if (-not (Test-Path -LiteralPath "$m\VC98\BIN\CL.EXE")) { Write-Host "test-95port.ps1: no MSVC 6.0 at $m"; exit 1 }

# Each altered copy: the file, a name, the fragment and its replacement.
$Mutants = @(
    @{ File = "rdcuhc9p.c"; Name = "absolute-blocks-relative"; Old = '    absNew = In->AbsNew;'; New = ('    if (In->AbsNew && DeferAbsolute) { v->Unlock(v->Ctx, lk); return 1; }' + [Environment]::NewLine + '    absNew = In->AbsNew;') },
    @{ File = "rdcuhc9p.c"; Name = "absolute-first-position-lost"; Old = "DeferAbsolute && !In->AbsDeferred"; New = "DeferAbsolute" },
    @{ File = "rdcuhc9p.c"; Name = "absolute-duplicate-resume"; Old = "In->AbsNew && !In->MousePending;"; New = "In->AbsNew;" },
    @{ File = "rdcuhc9v.c"; Name = "absolute-refusal-wedges-lookup"; Old = "if (!V9RequestMouse(In)) {"; New = "if (V9RequestMouse(In)) {" },
    @{ File = "rdcuhc9v.c"; Name = "absolute-no-fallback-motion"; Old = "} else if (V9TabletKnown) {"; New = "} else if (!V9TabletKnown) {" },
    @{ File = "rdcuhc9v.c"; Name = "absolute-windows-button-stuck"; Old = "V9TabletKnown = 0;"; New = "V9TabletKnown = 0; return;" },
    @{ File = "rdcuhc9v.c"; Name = "absolute-user-during-critical-section"; Old = "mov ecx, V9_EVENT_FLAGS"; New = "mov ecx, 49h" },
    @{ File = "rdcuhc9v.c"; Name = "absolute-appy-direction-flag"; Old = "        cld`r`n        push dword ptr [esp+4]"; New = "        nop`r`n        push dword ptr [esp+4]" },
    @{ File = "rdcuhc9v.c"; Name = "absolute-client-state-shifted"; Old = "        int 20h                 ; Restore_Client_State"; New = ('        add esi, 4' + [Environment]::NewLine + '        int 20h                 ; Restore_Client_State') },
    @{ File = "rdcuhc9v.c"; Name = "absolute-move-bit-lost"; Old = "[ebp+1Ch], 8001h"; New = "[ebp+1Ch], 1" },
    @{ File = "rdcuhc9v.c"; Name = "absolute-dos-focus"; Old = "V9MouseOwner() != Rdcu95VSysVm(Ctx)"; New = "V9MouseOwner() == Rdcu95VSysVm(Ctx)" },
    @{ File = "rdcuhc9v.c"; Name = "middle-count-without-hook"; Old = " && MapChain != 0;"; New = " || MapChain != 0;" },
    @{ File = "rdcuhc9v.c"; Name = "middle-count-on-release"; Old = "(Buttons & RDCU95_VMD_MIDDLE) != 0 && MapChain"; New = "(Buttons & RDCU95_VMD_MIDDLE) == 0 && MapChain" },
    @{ File = "rdcuhc9v.c"; Name = "middle-foreign-call"; Old = "cmp eax, dword ptr [V9MiddleReturn]"; New = "cmp eax, eax" },
    @{ File = "rdcuhc9v.c"; Name = "middle-wrong-chain-cell"; Old = "prefix[1] != (ULONG)Chain"; New = "prefix[1] == (ULONG)Chain" },
    @{ File = "rdcuhc9v.c"; Name = "middle-port-lost"; Old = "(Data & ~0xFF00UL) | 0x0300"; New = "(Data & ~0xFFFFUL) | 0x0300" },
    @{ File = "rdcuhc9p.c"; Name = "no-reserve"; Old = "return KeyUsed(In) + Bytes + In->Owed + Owed <= RDCU95_KEYQ - 1;"; New = "return KeyUsed(In) + Bytes + Owed <= RDCU95_KEYQ - 1;" },
    @{ File = "rdcuhc9p.c"; Name = "pause-owes"; Old = "    if (Usage == 0x48) {"; New = "    if (Usage == 0x4848) {" },
    @{ File = "rdcuhc9p.c"; Name = "mod-count-ignored"; Old = "            if (*c != 0) {"; New = "            if (*c == 0xFF) {" },
    @{ File = "rdcuhc9p.c"; Name = "mod-break-first"; Old = "if (*c != 0 && --(*c) == 0) {"; New = "if (*c != 0 && (*c)-- != 0) {" },
    @{ File = "rdcuhc9p.c"; Name = "break-unmade-given"; Old = "    } else if (down) {"; New = "    } else {" },
    @{ File = "rdcuhc9p.c"; Name = "repeat-owes"; Old = "ULONG owe = down ? 0 : Owe(u);"; New = "ULONG owe = Owe(u);" },
    @{ File = "rdcuhc9p.c"; Name = "leave-makes"; Old = "                e.Flags = UKEY_BREAK;"; New = "                e.Flags = UKEY_MAKE;" },
    @{ File = "rdcuhc9p.c"; Name = "leave-no-mods"; Old = "        for (u = 0; u < 256; u++) {"; New = "        for (u = 0; u < 0xE0; u++) {" },
    @{ File = "rdcuhc9p.h"; Name = "chunk-half"; Old = "#define RDCU95_KEY_CHUNK    64 "; New = "#define RDCU95_KEY_CHUNK    32" },
    @{ File = "rdcuhc9p.c"; Name = "left-dropped"; Old = "In->KeyTail = (In->KeyTail + n - left) % RDCU95_KEYQ;"; New = "In->KeyTail = (In->KeyTail + n) % RDCU95_KEYQ;" },
    @{ File = "rdcuhc9p.c"; Name = "forced-locked"; Old = "    v->Unlock(v->Ctx, lk);`r`n    left = v->ForceKeys(v->Ctx, buf, n);"; New = "    left = v->ForceKeys(v->Ctx, buf, n);`r`n    v->Unlock(v->Ctx, lk);" },
    @{ File = "rdcuhc9p.c"; Name = "gate-init"; Old = "    if (v->InitState(v->Ctx) < RDCU95_SYSSTATE_PREINITCOMPLETE) {"; New = "    if (v->InitState(v->Ctx) < 1) {" },
    @{ File = "rdcuhc9p.c"; Name = "gate-creating"; Old = "(RDCU95_VMSTAT_CREATING | RDCU95_VMSTAT_NOT_EXECUTEABLE)) == 0;"; New = "RDCU95_VMSTAT_NOT_EXECUTEABLE) == 0;" },
    @{ File = "rdcuhc9p.c"; Name = "leds-focus-early"; Old = "    if (v->InitState(v->Ctx) >= RDCU95_SYSSTATE_PREINITCOMPLETE) {"; New = "    if (v->InitState(v->Ctx) != 0xFFFFFFFFUL) {" },
    @{ File = "rdcuhc9p.c"; Name = "leds-creating"; Old = "(RDCU95_VMSTAT_CREATING | RDCU95_VMSTAT_NOT_EXECUTEABLE)) != 0) {"; New = "RDCU95_VMSTAT_NOT_EXECUTEABLE) != 0) {" },
    @{ File = "rdcuhc9p.c"; Name = "leds-every-turn"; Old = "if (!In->LedsKnown || leds != In->LedsGiven) {"; New = "if (In->LedsKnown != 2) {" },
    @{ File = "rdcuhc9p.c"; Name = "leds-caps-num"; Old = "((b & RDCU95_BIOS_CAPS) != 0 ? ULED_CAPS : 0)"; New = "((b & RDCU95_BIOS_CAPS) != 0 ? ULED_NUM : 0)" },
    @{ File = "rdcuhc9p.c"; Name = "prtsc-shift"; Old = "Out[n++] = (UCHAR)(brk ? 0xB7 : 0x2A);"; New = "Out[n++] = (UCHAR)(brk ? 0xAA : 0x2A);" },
    @{ File = "rdcuhc9p.c"; Name = "e1-as-e0"; Old = "            Out[n++] = 0xE1;"; New = "            Out[n++] = 0xE0;" },
    @{ File = "rdcuhc9p.c"; Name = "break-bit"; Old = "Out[n++] = (UCHAR)(code | (brk ? 0x80 : 0));"; New = "Out[n++] = (UCHAR)(code);" },
    @{ File = "rdcuhc9p.c"; Name = "buttons-one-holder"; Old = "        if (In->BtnCount[i] != 0) {"; New = "        if (In->BtnCount[i] == 1) {" },
    @{ File = "rdcuhc9p.c"; Name = "btnq-oldest"; Old = "In->BtnQ[RDCU95_BTNQ - 1] = g;"; New = "In->BtnQ[0] = g;" },
    @{ File = "rdcuhc9p.c"; Name = "sum-unheld"; Old = "        return RDCU95_MOTION_MAX;"; New = "        return 0;" },
    @{ File = "rdcuhc9p.c"; Name = "abs-first-buttons"; Old = "given = (UCHAR)(n == 0 ? In->Given : In->BtnQ[0]);"; New = "given = (UCHAR)(n == 0 ? In->Given : In->BtnQ[n - 1]);" },
    @{ File = "rdcuhc9p.c"; Name = "abs-no-buttons"; Old = "n == 0 ? given : q[0]"; New = "n == 0 ? 0 : q[0]" },
    @{ File = "rdcuhc9p.c"; Name = "motion-dropped"; Old = "v->PostRel(v->Ctx, dx, dy, q[i]);"; New = "v->PostRel(v->Ctx, 0, 0, q[i]);" },
    @{ File = "rdcuhc9p.c"; Name = "event-twice"; Old = "    if (any && !In->MousePending) {"; New = "    if (any) {" },
    @{ File = "rdcuhc9p.c"; Name = "told-always"; Old = "if (first && v->MouseType(v->Ctx) == RDCU95_VMD_TYPE_UNDEFINED) {"; New = "if (first) {" },
    @{ File = "rdcuhc9p.c"; Name = "told-buttons"; Old = "Buttons >= 3 ? 3 : 2"; New = "Buttons >= 2 ? 3 : 2" },
    @{ File = "rdcuhc9p.c"; Name = "choose-vmm3"; Old = "if ((VmmVersion & 0xFFFF) < 0x0400) {"; New = "if ((VmmVersion & 0xFFFF) < 0x0300) {" },
    @{ File = "rdcuhc9p.c"; Name = "choose-no-vmd"; Old = "(VmdAnswers ? RDCU95_ON_POINTER : 0)"; New = "(VmdAnswers >= 0 ? RDCU95_ON_POINTER : 0)" }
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
    $exe = Join-Path $Dir "rdcuhc9t.exe"
    $log = Join-Path $Dir "rdcuhc9t.build.log"
    if (Test-Path -LiteralPath $exe) { Remove-Item -LiteralPath $exe -Force }
    $inc = @($Inc)
    $srcP = Join-Path $Part "rdcuhc9p.c"
    $srcK = Join-Path $Part "rdcuhcnk.c"
    if ($Over -ne "") {
        $inc = @($Over) + $inc
        if (Test-Path -LiteralPath (Join-Path $Over "rdcuhc9p.c")) { $srcP = Join-Path $Over "rdcuhc9p.c" }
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

function Build-HookTest {
    param([string]$Dir, [string]$Over = "")
    New-Item -ItemType Directory -Force -Path $Dir | Out-Null
    $exe = Join-Path $Dir "rdcuhc9x.exe"
    $test = Join-Path $Root "tests\host\rdcuhc9x.c"
    $includes = @($Inc | ForEach-Object { "/I$_" })
    if ($Over -ne "") { $includes = @("/I$Over") + $includes }
    $log = Join-Path $Dir "rdcuhc9x.build.log"
    $code = Invoke-Quiet {
        Invoke-HostTestCl $exe /nologo /W4 /WX /MD /O2 @includes "/Fo$Dir\" "/Fe$exe" $test /link /INCREMENTAL:NO
    } $log
    if ($code -ne 0 -or -not (Test-Path -LiteralPath $exe) -or
        (Select-String -LiteralPath $log -Pattern "warning|Warning!" -Quiet)) {
        Get-Content -LiteralPath $log | Select-Object -First 15 | Write-Host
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
    if (-not (Show-Leg "msvc6-hooks" (Build-HookTest (Join-Path $Out "msvc6-hooks")))) { $bad = $true }
    if (-not $NoMutants -and -not $bad) {
        # Each copy's verdict: "caught", else what went wrong (altpar.ps1).
        $verdicts = Invoke-AlteredCopies -Items $Mutants -Jobs $AltJobs -WorkDir (Join-Path $Out "altpar") -Body {
            param($mu)
            $text = [System.IO.File]::ReadAllText((Join-Path $Part $mu.File))
            $at = $text.IndexOf($mu.Old, [System.StringComparison]::Ordinal)
            if ($at -lt 0) { Write-Host "altered copy $($mu.Name): its fragment is not in $($mu.File)"; return "not applied" }
            $dir = Join-Path $Out ("mutant-" + $mu.Name)
            New-Item -ItemType Directory -Force -Path $dir | Out-Null
            Get-ChildItem -LiteralPath $dir -Filter "rdcuhc*" | Remove-Item -Force
            # The whole part copied beside the altered file, so that a file
            # that includes another by its quoted name finds the copy.
            foreach ($f in @("rdcuhc9p.c", "rdcuhc9p.h", "rdcuhcnk.c", "rdcuhcnp.h", "rdcuhcnq.h")) { Copy-Item -LiteralPath (Join-Path $Part $f) -Destination $dir }
            [System.IO.File]::WriteAllText((Join-Path $dir $mu.File), $text.Substring(0, $at) + $mu.New + $text.Substring($at + $mu.Old.Length), (New-Object System.Text.ASCIIEncoding))
            if ($mu.File -eq "rdcuhc9v.c") {
                $exe = Build-HookTest $dir $dir
            } else {
                $exe = Build-Test $dir "cl" @("/MD", "/Za", "/Od") $dir
            }
            if ($exe -eq "") { Write-Host "altered copy $($mu.Name): BUILD FAILED"; return "build failed" }
            $r = Run-Test $exe
            [System.IO.File]::WriteAllLines(([System.IO.Path]::ChangeExtension($exe, ".out")), [string[]]$r.Text)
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
    } else {
        $env:PATH = "$w\bin\x86\amd64;$w\bin\x86;$($oldEnv['PATH'])"
        $env:INCLUDE = "$w\inc\crt;$w\inc\api"
        $env:LIB = "$w\lib\crt\amd64;$w\lib\win7\amd64"
        if (-not (Show-Leg "wdk71-amd64" (Build-Test (Join-Path $Out "wdk71-amd64") "cl" @("/MT", "/O2")))) { $bad = $true }
    }
} finally {
    foreach ($k in $oldEnv.Keys) { [Environment]::SetEnvironmentVariable($k, $oldEnv[$k]) }
}
if ($bad) { exit 1 }
exit 0
