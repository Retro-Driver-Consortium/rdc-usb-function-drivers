# test-hcwdm.ps1 - the host test of the HID class stand-in's WDM file, its
# part with no system header (src\basic\standin\hidclass\rdcuhcwm.c; design
# record 0023, section 10): tests\host\rdcuhcwt.c built and run with MSVC 6.0
# (x86: /W4 /WX, once /Za /Od, once /Za /O2 and once as C++), with Open
# Watcom 2's wcl386 and, where RDCU_WDK71 or tools\WinDDK71 holds the WDK 7.1, with its amd64
# compiler; then the altered copies of the part, each of which must fail;
# then tests\host\rdcuhcwl.c compiled with the WDK 7.1's kernel headers for
# x86 and amd64, which holds the layouts, request codes and values the part
# states by value to the kit's, and two altered copies of the header that it
# must refuse.
#
#   powershell -NoProfile -ExecutionPolicy Bypass -File scripts\test-hcwdm.ps1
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
    [int]$AlterJobs = 0
)

$ErrorActionPreference = "Stop"
Set-StrictMode -Version 2.0
$Root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot "..")).Path
. (Join-Path $PSScriptRoot "host-test-manifest.ps1")
# The altered copies run on -AlterJobs workers (altpar.ps1): half the processors, at most 4, when not given; 1 runs them one after another.
. (Join-Path $PSScriptRoot "altpar.ps1")
$AltJobs = Get-AlterJobs $AlterJobs
# Kits: RDCU_MSVC6 and WATCOM win when set; else tools\MSVC600 or tools\msvc6, and tools\watcom.
if (-not $env:RDCU_MSVC6) { foreach ($kitName in @("MSVC600", "msvc6")) { $kitDir = Join-Path $Root "tools\$kitName"; if (Test-Path -LiteralPath (Join-Path $kitDir "VC98\BIN\CL.EXE")) { $env:RDCU_MSVC6 = $kitDir; break } } }
if (-not $env:WATCOM) { $kitDir = Join-Path $Root "tools\watcom"; if (Test-Path -LiteralPath $kitDir) { $env:WATCOM = $kitDir } }
# RDCU_WDK71 wins when set; else tools\WinDDK71 (the amd64 legs run without an environment variable).
if (-not $env:RDCU_WDK71) { $kitDir = Join-Path $Root "tools\WinDDK71"; if (Test-Path -LiteralPath (Join-Path $kitDir "bin\x86\amd64\cl.exe")) { $env:RDCU_WDK71 = $kitDir } }
if ($Out -eq "") { $Out = Join-Path $Root "out\hcwdm-test" }
$Out = Resolve-HostTestOut $Out
$Part = Join-Path $Root "src\basic\standin\hidclass"
$Test = Join-Path $Root "tests\host\rdcuhcwt.c"
$Layout = Join-Path $Root "tests\host\rdcuhcwl.c"
$Inc = @($Part, (Join-Path $Root "src\basic\hid"), (Join-Path $Root "src\include"))

$m = $env:RDCU_MSVC6
if (-not $m) { Write-Host "test-hcwdm.ps1: RDCU_MSVC6 not set"; exit 1 }
if (-not (Test-Path -LiteralPath "$m\VC98\BIN\CL.EXE")) { Write-Host "test-hcwdm.ps1: no MSVC 6.0 at $m"; exit 1 }

# Each altered copy of rdcuhcwm.c: a name, the fragment and its replacement.
$Mutants = @(
    @{ Name = "write-direct"; Old = "if (Req->Op == RDCUHC_RQ_WRITE || Req->Op == RDCUHC_RQ_GET_FEATURE"; New = "if (Req->Op == RDCUHC_RQ_GET_FEATURE" },
    @{ Name = "get-feature-lengths"; Old = "            Form->InLength = 0;`r`n            Form->OutLength = (ULONG)sizeof(RDCUHC_XFER);"; New = "            Form->InLength = (ULONG)sizeof(RDCUHC_XFER);`r`n            Form->OutLength = 0;" },
    @{ Name = "packet-id-lost"; Old = "Packet->reportId = Req->Id;"; New = "Packet->reportId = 0;" },
    @{ Name = "packet-length"; Old = "Packet->reportBufferLen = Req->Len;"; New = "Packet->reportBufferLen = Req->Len + 1;" },
    @{ Name = "read-code"; Old = "        code = RDCUHC_IOCTL_READ;"; New = "        code = RDCUHC_IOCTL_DEVICE_DESC;" },
    @{ Name = "feature-codes-swapped"; Old = "        code = RDCUHC_IOCTL_GET_FEATURE;"; New = "        code = RDCUHC_IOCTL_SET_FEATURE;" },
    @{ Name = "unknown-op-formed"; Old = "    default:`r`n        return 0;`r`n    }`r`n    Form->Code = code;"; New = "    default:`r`n        code = 0;`r`n        break;`r`n    }`r`n    Form->Code = code;" },
    @{ Name = "out-length-zero"; Old = "        Form->OutLength = Req->Len;"; New = "        Form->OutLength = 0;" },
    @{ Name = "surprise-passed"; Old = "    case RDCUHC_MN_STOP:`r`n    case RDCUHC_MN_SURPRISE_REMOVAL:"; New = "    case RDCUHC_MN_STOP:" },
    @{ Name = "stopped-ignored"; Old = "return Stopped ? RDCUHC_PA_PASS : RDCUHC_PA_STOP;"; New = "return Stopped == 99 ? RDCUHC_PA_PASS : RDCUHC_PA_STOP;" },
    @{ Name = "later-replaces"; Old = "        if (NoLater(R->Due, due)) {"; New = "        if (NoLater(R->Due, due) && R->Due == due) {" },
    @{ Name = "armed-set-again"; Old = "    if (R->Armed) {`r`n        if (NoLater"; New = "    if (R->Armed == 2) {`r`n        if (NoLater" },
    @{ Name = "wrap-unsigned"; Old = "return (LONG)(A - B) <= 0;"; New = "return A <= B;" },
    @{ Name = "wake-in-run-lost"; Old = "    if (R->Running) {`r`n        R->Again = 1;`r`n        return RDCUHC_RN_NONE;`r`n    }`r`n    if (R->Queued) {`r`n        return RDCUHC_RN_NONE;`r`n    }`r`n    R->Queued = 1;`r`n    return RDCUHC_RN_QUEUE;`r`n}`r`n`r`nULONG RdcuHcWkFired"; New = "    if (R->Queued) {`r`n        return RDCUHC_RN_NONE;`r`n    }`r`n    R->Queued = 1;`r`n    return RDCUHC_RN_QUEUE;`r`n}`r`n`r`nULONG RdcuHcWkFired" },
    @{ Name = "end-ignores-again"; Old = "    if (R->Again && !R->Flushed) {`r`n        R->Again = 0;`r`n        R->Queued = 1;"; New = "    if (R->Again && R->Flushed) {`r`n        R->Again = 0;`r`n        R->Queued = 1;" },
    @{ Name = "fired-queues-twice"; Old = "    R->Armed = 0;`r`n    if (R->Flushed) {`r`n        return RDCUHC_RN_NONE;`r`n    }`r`n    if (R->Running) {`r`n        R->Again = 1;`r`n        return RDCUHC_RN_NONE;`r`n    }`r`n    if (R->Queued) {`r`n        return RDCUHC_RN_NONE;`r`n    }"; New = "    R->Armed = 0;`r`n    if (R->Flushed) {`r`n        return RDCUHC_RN_NONE;`r`n    }`r`n    if (R->Running) {`r`n        R->Again = 1;`r`n        return RDCUHC_RN_NONE;`r`n    }" },
    @{ Name = "fired-runs-beside"; Old = "    if (R->Running) {`r`n        R->Again = 1;`r`n        return RDCUHC_RN_NONE;`r`n    }`r`n    if (R->Queued) {`r`n        return RDCUHC_RN_NONE;`r`n    }`r`n    R->Queued = 1;`r`n    return RDCUHC_RN_QUEUE;`r`n}`r`n`r`nULONG RdcuHcWkBegin"; New = "    if (R->Queued) {`r`n        return RDCUHC_RN_NONE;`r`n    }`r`n    R->Queued = 1;`r`n    return RDCUHC_RN_QUEUE;`r`n}`r`n`r`nULONG RdcuHcWkBegin" },
    @{ Name = "ask-after-flush"; Old = "ULONG RdcuHcWkAsk(RDCUHC_RUN *R, ULONG Now, ULONG Ms, ULONG *ArmMs)`r`n{`r`n    if (R->Flushed) {"; New = "ULONG RdcuHcWkAsk(RDCUHC_RUN *R, ULONG Now, ULONG Ms, ULONG *ArmMs)`r`n{`r`n    if (R->Flushed == 2) {" },
    @{ Name = "begin-after-flush"; Old = "    R->Queued = 0;`r`n    if (R->Flushed) {"; New = "    R->Queued = 0;`r`n    if (R->Flushed == 2) {" },
    @{ Name = "fired-after-flush"; Old = "    R->Armed = 0;`r`n    if (R->Flushed) {`r`n        return RDCUHC_RN_NONE;`r`n    }`r`n    if (R->Running) {"; New = "    R->Armed = 0;`r`n    if (R->Flushed == 2) {`r`n        return RDCUHC_RN_NONE;`r`n    }`r`n    if (R->Running) {" },
    @{ Name = "timer-keeps-armed"; Old = "ULONG RdcuHcTmBegin(RDCUHC_RUN *R)`r`n{`r`n    R->Armed = 0;"; New = "ULONG RdcuHcTmBegin(RDCUHC_RUN *R)`r`n{" },
    @{ Name = "timer-after-flush"; Old = "ULONG RdcuHcTmAt(RDCUHC_RUN *R, ULONG Now, ULONG Ms, ULONG *ArmMs)`r`n{`r`n    ULONG due = Now + Ms;`r`n`r`n    if (R->Flushed) {"; New = "ULONG RdcuHcTmAt(RDCUHC_RUN *R, ULONG Now, ULONG Ms, ULONG *ArmMs)`r`n{`r`n    ULONG due = Now + Ms;`r`n`r`n    if (R->Flushed == 2) {" },
    @{ Name = "idle-while-running"; Old = "return !R->Armed && !R->Queued && !R->Running;"; New = "return !R->Armed && !R->Queued;" },
    @{ Name = "cancel-keeps-armed"; Old = "void RdcuHcRunCancelled(RDCUHC_RUN *R)`r`n{`r`n    R->Armed = 0;"; New = "void RdcuHcRunCancelled(RDCUHC_RUN *R)`r`n{`r`n    R->Armed = 1;" },
    @{ Name = "number-any-length"; Old = "|| Length != 4 ||"; New = "|| Length < 2 ||" },
    @{ Name = "number-big-endian"; Old = "*Value = (ULONG)Data[0] | ((ULONG)Data[1] << 8) | ((ULONG)Data[2] << 16) | ((ULONG)Data[3] << 24);"; New = "*Value = (ULONG)Data[3] | ((ULONG)Data[2] << 8) | ((ULONG)Data[1] << 16) | ((ULONG)Data[0] << 24);" },
    @{ Name = "number-binary-refused"; Old = "(Type != RDCUHC_REG_DWORD && Type != RDCUHC_REG_BINARY)"; New = "(Type != RDCUHC_REG_DWORD)" },
    @{ Name = "setting-no-max"; Old = "if (Have && Value >= S->Min && Value <= S->Max) {"; New = "if (Have && Value >= S->Min) {" },
    @{ Name = "setting-unread-taken"; Old = "if (Have && Value >= S->Min"; New = "if (Have >= 0 && Value >= S->Min" },
    @{ Name = "minor-unscaled"; Old = "        minor *= 10;"; New = "        minor *= 1;" },
    @{ Name = "terminator-kept"; Old = "    while (n != 0 && Text[n - 1] == 0) {`r`n        n--;`r`n    }"; New = "" },
    @{ Name = "trailing-taken"; Old = "    if (i != n || digits == 0) {"; New = "    if (digits == 0) {" },
    @{ Name = "timer-armed-in-run"; Old = "    if (R->Running) {`r`n        /* not armed while"; New = "    if (R->Running == 2) {`r`n        /* not armed while" },
    @{ Name = "timer-latest-kept"; Old = "if (!R->Again || !NoLater(R->Due, due)) {"; New = "if (R->Again != 2) {" },
    @{ Name = "timer-end-drops"; Old = "    if (R->Again && !R->Flushed) {`r`n        R->Again = 0;`r`n        R->Armed = 1;"; New = "    if (R->Again && R->Flushed) {`r`n        R->Again = 0;`r`n        R->Armed = 1;" },
    @{ Name = "timer-left-unbounded"; Old = "*ArmMs = (LONG)(R->Due - Now) > 0 ? R->Due - Now : 0;"; New = "*ArmMs = R->Due - Now;" },
    @{ Name = "log-end-lost"; Old = "    Buf[n++] = '\n';`r`n"; New = "" },
    @{ Name = "log-end-lost-when-cut"; Old = "    Buf[n++] = '\n';`r`n"; New = "    if (Text[n] == 0) {`r`n        Buf[n++] = '\n';`r`n    }`r`n" },
    @{ Name = "take-keeps-self"; Old = "Prev[m] = Entries[m] != Self ? Entries[m] : 0;"; New = "Prev[m] = Entries[m];" },
    @{ Name = "take-last-left"; Old = "    for (m = 0; m < RDCUHC_MJ_COUNT; m++) {`r`n        Prev[m]"; New = "    for (m = 0; m < RDCUHC_MJ_COUNT - 1; m++) {`r`n        Prev[m]" },
    @{ Name = "take-entry-left"; Old = "        Entries[m] = Self;"; New = "        if (m != RDCUHC_MJ_CLEANUP) {`r`n            Entries[m] = Self;`r`n        }" },
    @{ Name = "route-fdo-internal-passed"; Old = "            /* no collection is given to clients (question 505): nothing above sends here */`r`n            return RDCUHC_RT_REFUSE;"; New = "            return RDCUHC_RT_PREV;" },
    @{ Name = "route-fdo-power-prev"; Old = "            return RDCUHC_RT_FDO_POWER;"; New = "            return RDCUHC_RT_PREV;" },
    @{ Name = "route-status-to-mini"; Old = "    case RDCUHC_DV_STATUS:`r`n        return RDCUHC_RT_STATUS;"; New = "    case RDCUHC_DV_STATUS:`r`n        return Major == RDCUHC_MJ_DEVICE_CONTROL ? RDCUHC_RT_STATUS : RDCUHC_RT_PREV;" },
    @{ Name = "route-own-pnp-prev"; Old = "        case RDCUHC_MJ_INTERNAL_CONTROL:`r`n        case RDCUHC_MJ_PNP:`r`n        case RDCUHC_MJ_POWER:`r`n            return RDCUHC_RT_MINI;"; New = "        case RDCUHC_MJ_INTERNAL_CONTROL:`r`n        case RDCUHC_MJ_POWER:`r`n            return RDCUHC_RT_MINI;" },
    @{ Name = "route-own-cleanup-refused"; Old = "        default:`r`n            return RDCUHC_RT_PREV;`r`n        }`r`n    }`r`n}"; New = "        default:`r`n            return Major == RDCUHC_MJ_CLEANUP ? RDCUHC_RT_REFUSE : RDCUHC_RT_PREV;`r`n        }`r`n    }`r`n}" },
    @{ Name = "status-filled-again"; Old = "    if (K->Set) {`r`n        return 0;`r`n    }"; New = "    if (K->Shown) {`r`n        return 0;`r`n    }" },
    @{ Name = "status-flags-unmasked"; Old = "r->Flags = Flags & (RDCUHC_STF_KEY | RDCUHC_STF_READ);"; New = "r->Flags = Flags;" },
    @{ Name = "status-used-unbounded"; Old = "if (StoredMs >= RDCUHC_POLL_MIN && StoredMs <= RDCUHC_POLL_MAX && StoredMs == AppliedMs) {"; New = "if (StoredMs >= RDCUHC_POLL_MIN && StoredMs <= RDCUHC_POLL_MAX) {" },
    @{ Name = "status-stored-unread"; Old = "    if (r->Flags & RDCUHC_STF_READ) {`r`n        r->StoredMs = StoredMs;"; New = "    r->StoredMs = StoredMs;`r`n    if (r->Flags & RDCUHC_STF_READ) {" },
    @{ Name = "status-path-uncut"; Old = "        if (n > RDCUHC_ST_PATH_CHARS - 1) {"; New = "        if (n > RDCUHC_ST_PATH_CHARS) {" },
    @{ Name = "status-cut-unflagged"; Old = "            r->Flags |= RDCUHC_STF_PATH_CUT;"; New = "" },
    @{ Name = "status-length-cut"; Old = "        r->PathBytes = n * 2;`r`n        if"; New = "        if" },
    @{ Name = "status-shown-on-refusal"; Old = "if (!K->Set || K->Shown || !Taken) {"; New = "if (!K->Set || K->Shown || (!Taken && Making == 99)) {" },
    @{ Name = "status-shown-twice"; Old = "if (!K->Set || K->Shown || !Taken) {"; New = "if (!K->Set || !Taken) {" },
    @{ Name = "status-registered-always"; Old = "    if (Making) {`r`n        K->Rec.Flags |= RDCUHC_STF_REGISTERED;"; New = "    if (Making || Taken) {`r`n        K->Rec.Flags |= RDCUHC_STF_REGISTERED;" },
    @{ Name = "status-answer-unshown"; Old = "if (Code != RDCUHC_IOCTL_STATUS || !K->Shown) {"; New = "if (Code != RDCUHC_IOCTL_STATUS) {" },
    @{ Name = "status-answer-any-code"; Old = "if (Code != RDCUHC_IOCTL_STATUS || !K->Shown) {"; New = "if ((Code != RDCUHC_IOCTL_STATUS && Code == 0) || !K->Shown) {" },
    @{ Name = "status-head-unchecked"; Old = "if (Out == 0 || OutLength < RDCUHC_ST_HEAD) {"; New = "if (Out == 0) {" },
    @{ Name = "status-copy-past-output"; Old = "n = OutLength < K->Rec.Size ? OutLength : K->Rec.Size;"; New = "n = K->Rec.Size;" },
    @{ Name = "status-copy-past-record"; Old = "n = OutLength < K->Rec.Size ? OutLength : K->Rec.Size;"; New = "n = OutLength;" }
)

# Altered copies of rdcuhcwm.h the layout check must refuse.
$LayoutMutants = @(
    @{ Name = "set-feature-code"; Old = "RDCUHC_CTL(100, RDCUHC_M_IN_DIRECT)"; New = "RDCUHC_CTL(100, RDCUHC_M_NEITHER)" },
    @{ Name = "packet-field"; Old = "    UCHAR  *reportBuffer;`r`n    ULONG   reportBufferLen;"; New = "    ULONG   reportBufferLen;`r`n    UCHAR  *reportBuffer;" },
    @{ Name = "small-status"; Old = "((LONG)0xC0000023L)"; New = "((LONG)0xC0000024L)" },
    @{ Name = "cleanup-major"; Old = "#define RDCUHC_MJ_CLEANUP           0x12"; New = "#define RDCUHC_MJ_CLEANUP           0x11" }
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
    # The test with the part, or with the altered copy in $Over in its place; the image, or "".
    param([string]$Dir, [string]$Tool, [string[]]$Opt, [string]$Over = "")
    New-Item -ItemType Directory -Force -Path $Dir | Out-Null
    $exe = Join-Path $Dir "rdcuhcwt.exe"
    $log = Join-Path $Dir "rdcuhcwt.build.log"
    if (Test-Path -LiteralPath $exe) { Remove-Item -LiteralPath $exe -Force }
    $src = Join-Path $Part "rdcuhcwm.c"
    if ($Over -ne "") { $src = Join-Path $Over "rdcuhcwm.c" }
    if ($Tool -eq "cl") {
        $i = @($Inc | ForEach-Object { "/I$_" })
        $code = Invoke-Quiet { Invoke-HostTestCl $exe /nologo /W4 /WX @Opt @i "/Fe$exe" "/Fo$Dir\" $Test $src } $log
        if ($code -ne 0 -and (Test-CompilerFault $log)) {
            Write-Host ("{0}: compiler fault ({1}), built once more" -f $log, (Get-CompilerFault $log))
            $code = Invoke-Quiet { Invoke-HostTestCl $exe /nologo /W4 /WX @Opt @i "/Fe$exe" "/Fo$Dir\" $Test $src } $log
        }
    } else {
        $i = @($Inc | ForEach-Object { "-i=$_" })
        $code = Invoke-Quiet { Invoke-HostTestWcl $exe -zq -w3 -we -bt=nt @Opt @i "-fe=$exe" "-fo=$Dir\" $Test $src } $log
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
    $text = @(Invoke-HostTestImage $Exe 2>&1 | ForEach-Object { "$_" })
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
    # The layout check compiled for one target, with $Over searched first; the exit code and diagnostics.
    param([string]$Dir, [string]$Bin, [string[]]$Def, [string]$Over = "")
    New-Item -ItemType Directory -Force -Path $Dir | Out-Null
    $inc = @("$w\inc\ddk", "$w\inc\api", "$w\inc\crt") + @($Inc)
    if ($Over -ne "") { $inc = @($Over) + $inc }
    $i = @($inc | ForEach-Object { "/I$_" })
    $env:PATH = "$Bin;$w\bin\x86;$($oldEnv['PATH'])"
    $env:INCLUDE = ""
    $env:LIB = ""
    $log = Join-Path $Dir "rdcuhcwl.build.log"
    $code = Invoke-Quiet { & (Join-Path $Bin "cl.exe") /nologo /c /W4 /WX @Def @i "/Fo$Dir\rdcuhcwl.obj" $Layout } $log
    $text = @(Get-Content -LiteralPath $log)
    # The layout assertions use arrays with a negative size on mismatch.
    return @{
        Code = $code
        Warning = [bool]($text -match "warning|Warning!")
        Mismatch = [bool]($text -match 'rdcuhcwl\.c\(\d+\)\s*:\s*error C2118:')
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
        $text = [System.IO.File]::ReadAllText((Join-Path $Part "rdcuhcwm.c"))
        # Each copy's verdict: "caught", else what went wrong (altpar.ps1).
        $verdicts = Invoke-AlteredCopies -Items $Mutants -Jobs $AltJobs -WorkDir (Join-Path $Out "altpar") -Body {
            param($mu)
            $at = $text.IndexOf($mu.Old, [System.StringComparison]::Ordinal)
            if ($at -lt 0) { Write-Host "altered copy $($mu.Name): its fragment is not in rdcuhcwm.c"; return "not applied" }
            if ($text.IndexOf($mu.Old, $at + 1, [System.StringComparison]::Ordinal) -ge 0) { Write-Host "altered copy $($mu.Name): its fragment is in rdcuhcwm.c twice"; return "not applied" }
            $dir = Join-Path $Out ("mutant-" + $mu.Name)
            New-Item -ItemType Directory -Force -Path $dir | Out-Null
            [System.IO.File]::WriteAllText((Join-Path $dir "rdcuhcwm.c"), $text.Substring(0, $at) + $mu.New + $text.Substring($at + $mu.Old.Length), (New-Object System.Text.ASCIIEncoding))
            $exe = Build-Test $dir "cl" @("/MD", "/Za", "/Od") $dir
            if ($exe -eq "") { Write-Host "altered copy $($mu.Name): BUILD FAILED"; return "build failed" }
            $r = Run-Test $exe
            [System.IO.File]::WriteAllLines((Join-Path $dir "rdcuhcwt.out"), [string[]]$r.Text)
            # Caught only by failed checks: exit 1, a FAIL line and the summary with failures. A
            # fault, or a run that stops before its summary, is not a catch.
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
        $head = [System.IO.File]::ReadAllText((Join-Path $Part "rdcuhcwm.h"))
        foreach ($lm in $LayoutMutants) {
            $at = $head.IndexOf($lm.Old, [System.StringComparison]::Ordinal)
            if ($at -lt 0) { Write-Host "altered header $($lm.Name): its fragment is not in rdcuhcwm.h"; $bad = $true; continue }
            $dir = Join-Path $Out ("layout-mutant-" + $lm.Name)
            New-Item -ItemType Directory -Force -Path $dir | Out-Null
            [System.IO.File]::WriteAllText((Join-Path $dir "rdcuhcwm.h"), $head.Substring(0, $at) + $lm.New + $head.Substring($at + $lm.Old.Length), (New-Object System.Text.ASCIIEncoding))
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
