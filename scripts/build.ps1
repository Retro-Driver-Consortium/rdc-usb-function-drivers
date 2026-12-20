# build.ps1 - the build's entry point (roadmap tasks 0.4 and 2.3): the
# checks and the host tests, in this order, stopping at the first failure:
#
#   0. one setup check: every prerequisite of the enabled steps
#   1. the self-tests of the checks (a planted fault is caught); the cases of
#      the reuse of test programs (scripts\test-testcache.ps1), the manifest
#      check of test programs (scripts\test-hostmanifest.ps1) and the time
#      limit of test programs (scripts\test-hostrun.ps1) run after the
#      import check
#   2. the text check               scripts\check-text.ps1
#   3. the import check             scripts\check-imports.ps1 (trivially true
#                                   until WDM binaries exist)
#      the lists check              scripts\check-lists.ps1: the sentences of ticked
#                                   tasks in docs\roadmap.md, docs\roadmap-release-2.md
#                                   and AGENTS.md name the tasks the roadmap files tick,
#                                   and every task number is in one of them once; its
#                                   status lint only warns; the default check also
#                                   checks build-input pin provenance
#      the kit fallback check       scripts\check-kits.ps1: every script that reads
#                                   RDCU_MSVC6, WATCOM or RDCU_WDK71 has its tools\ fallback
#      the serial INF check         scripts\check-serinf.py and its self-test
#      the CDC serial INF check     scripts\check-cdcinf.py --self-test: no CDC
#                                   serial line reaches RNDIS, ECM or NCM
#      the DriverVer check          scripts\check-driverver.ps1: every tracked INF
#                                   writes its date as @DRIVERVER_DATE@; after the
#                                   images are collected, the staged INFs carry one
#                                   date and none the token (RDCU_DRIVERVER_DATE)
#      the suites check             scripts\check-suites.py: every
#                                   PowerShell host suite in scripts or tests/host
#                                   and Python host suite in tests/host
#                                   is a step of this build or
#                                   named with its reason, and every test script
#                                   this build runs is there; its self-test
#   4. the host suites              scripts\test-hid.ps1,
#                                   test-uas.ps1, test-contract.ps1,
#                                   test-urbad.ps1,
#                                   test-cdrom.ps1, test-midi.ps1, test-video.ps1,
#                                   test-videofl.ps1, test-videosm.ps1, test-videofe.ps1,
#                                   test-videopc.ps1, test-viewer.ps1, test-uac1.ps1,
#                                   test-audio.ps1, test-aues.ps1, test-aucore.ps1,
#                                   test-aufe.ps1, test-aufw.ps1,
#                                   test-serial.ps1, test-plat.ps1, test-cardrd.ps1,
#                                   test-scsicmd.ps1, test-msfe.ps1, test-ntport.ps1,
#                                   test-mswd.ps1, test-hcwdm.ps1, test-msnt.ps1, test-msis.ps1, test-msbv.ps1,
#                                   test-msbr.ps1, test-msbm.ps1, test-msbi.ps1, test-msbs.ps1,
#                                   test-hidmini.ps1, test-uasfe.ps1, test-msxp.ps1, test-srnt.ps1, test-pads.ps1,
#                                   test-printer.ps1, test-prnmon.ps1, test-rtsx.ps1,
#                                   test-95port.ps1, test-tnet.ps1,
#                                   tests\host\test_vxd_version.py and
#                                   tests\host\test-vxd-link.ps1;
#                                   every compiled test built again
#                                   (RDCU_REBUILD=1 for every step)
#   5. the arrival checks           own-lineage snapshot evidence, UAS, uac1, serial,
#                                   audio core, MIDI, video core, usb-wdm-free's
#                                   uvc98 base and its request policy, game pads,
#                                   printers, the Realtek card readers (python)
#      (these checks run before the arrival checks, in this order: the
#      settings check scripts\check-settings.py, its self-test and
#      scripts\test-check-settings.py's synthetic trees and altered copies;
#      the keyboard logging check scripts\check-keylog.py and its self-test;
#      then the still image INF scripts\check-ptpinf.py, its altered copies
#      with it; then the MIDI and audio INFs scripts\check-midinf.py, its altered
#      copies with it; and the UAS INF scripts\check-uasinf.py, its altered
#      copies with it; the RNDIS INF scripts\check-rndisinf.py, its altered
#      copies with it; the catalogs the INFs name, scripts\check-infcat.py,
#      its altered copies with it; then the storage INFs scripts\check-msinf.py, its
#      altered copies with it)
#   6. the driver images (on unless -NoImages): scripts\build-hidclass.ps1,
#                                   build-hidmini.ps1, build-srfe.ps1, build-msfe.ps1,
#                                   build-pads.ps1, build-viewer.ps1 (rdcucam.exe)
#                                   and build-uasfe.ps1 (rdcuas.sys and
#                                   src\basic\uas\rdcuas.inf), with the x86 INFs of
#                                   Windows 98 and ME beside rdcumsc.sys and rdcuas.sys
#                                   (rdcumsc.inf, rdcumsio.inf, rdcuasio.inf), each into out\images-work\<name>,
#                                   then tests\guests\winwdm\build-rdcusrss.cmd when the
#                                   file is in this tree, and build-rdcuhit.cmd likewise;
#                                   the storage and UAS image versions are checked, then
#                                   the images (.sys, .inf, .pdr, .vxd, .com and .exe)
#                                   are collected into out\images\<arch>
#                                   with out\images\manifest.txt (arch, name, size,
#                                   SHA-256 and set of each)
#
#   powershell -NoProfile -ExecutionPolicy Bypass -File scripts\build.ps1
#       [-WdmFreeDir <usb-wdm-free clone>] [-WinWdmDir <rdc-winwdm checkout>]
#       [-NoImages] [-SelfTest] [-ListSuites] [-AlterJobs N] [-Jobs N]
#       [-StepTimes <file>] [-ShowPlan] [-StepsFile <file>]
#       [-Review] [-ReviewBase <rev>] [-ReviewFiles <paths>] [-ReviewCompiler <msvc|ow>]
#
# -Review runs quick host checks with a rotating compiler family and altered
# copies for touched suites. -ReviewBase selects the comparison revision,
# -ReviewFiles supplies the changed paths directly, and -ReviewCompiler
# forces a family for this run. Review mode is never the gate.
#
# The base types are in src/include/rdcutypes.h (record 0051).
# -WdmFreeDir: the clone of usb-wdm-free that uac1's host test and
# the uac1, serial, game pads', printers' and uvc98's arrival checks read; else RDCU_WDMFREE, else ..\usb-wdm-free. The host suites take the MSVC 6.0 kit from RDCU_MSVC6, else tools\MSVC600
# or tools\msvc6, and Open Watcom 2 from WATCOM, else tools\watcom, as
# docs\build-and-test.md says.
# -WinWdmDir: the rdc-winwdm checkout that build-msfe.ps1 reads; else RDCU_WINWDM,
# else ..\rdc-winwdm. -NoImages leaves out step 6. The image builders find the
# compilers and kits as the host suites do (the tools\ fallback; no environment
# variable is needed).
# Python 3 must be on PATH for the arrival checks.
# -AlterJobs N: the host suites run their altered copies on N workers each
# (scripts\altpar.ps1); 1 runs them one after another, as before; when not
# given each suite takes half the processors, at least 1 and at most 4. The
# output and the exit codes are those of a run one copy after another, but
# for lines that depend on the time (docs\build-and-test.md).
#
# -Jobs N: the steps that do not depend on one another run as processes of
# their own, at most N at once (scripts\stepsched.ps1; docs\build-and-test.md,
# "Steps on several processes"); 6 when not given. Each step's output is written
# to the log whole, in the order of the steps, under the same step headers, and
# the exit code, the failing step and the last line are those of a run one step
# after another, which -Jobs 1 is, exactly. -StepTimes <file> writes each step's
# seconds and exit code to a file (parallel runs only). -ShowPlan runs nothing
# and prints, per step, its number, kind (S serial, P parallel), prerequisites,
# start weight and name. -RunStep and -StepLog are the build's own: a parallel
# run starts the build again with them to run one step. The scheduler captures
# its standard output and error together as UTF-8. -StepsFile <file> replaces the table of steps
# with the one the file returns (rows with Name, Run and Kind, S or P): the
# fixture of scripts\test-stepsched.ps1, not for a build.
#
# -SelfTest proves that the build stops: a step that fails ends the run and
# no later step runs, and a non-ASCII byte planted in a scratch tree stops
# a build before its second step.
#
# -ListSuites runs nothing: the build goes through its steps as it does, but
# Invoke-Native, the one place a program is started, starts none and prints
# "suite: <script>" instead for a script of scripts\ or tests\host\ it would start as
# -NoProfile -ExecutionPolicy Bypass -File <path>, or as python -B <path>
# for Python host tests (skipped steps and help calls print nothing), which
# scripts\check-suites.py reads, with and without -NoImages. A suite given
# -Compiler also prints "compiler: <script> <leg>" for the coverage check.
# The listing is refused with -SelfTest (exit 2).
#
# Exit 0 when every step passed; 1 at the first that did not.
#
# Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.

[CmdletBinding()]
param(
    [string]$WdmFreeDir = "",
    [string]$WinWdmDir = "",
    [string]$TextRoot = "",
    [switch]$NoImages,
    [switch]$SelfTest,
    [switch]$ListSuites,
    [int]$AlterJobs = 0,
    [int]$Jobs = 6,
    [int]$RunStep = 0,
    [string]$StepLog = "",
    [string]$StepsFile = "",
    [string]$StepTimes = "",
    [switch]$ShowPlan,
    [switch]$Review,
    [string]$ReviewBase = "",
    [string[]]$ReviewFiles = @(),
    [string]$ReviewCompiler
)

$reviewWorker = $false
if ($RunStep -gt 0 -and $env:RDCU_REVIEW -eq "1" -and $env:RDCU_REVIEW_WORKER -and $StepLog) {
    $logDir = Split-Path -Parent $StepLog
    if ($logDir) {
        $marker = Join-Path $logDir "review-worker"
        try {
            $reviewWorker = $env:RDCU_REVIEW_WORKER -ceq [IO.File]::ReadAllText($marker)
        } catch { $reviewWorker = $false }
    }
}
if (-not $Review -and -not $reviewWorker -and (Test-Path Env:\RDCU_REVIEW)) {
    Write-Host "build.ps1: RDCU_REVIEW is set; the gate does not run in review mode (unset it)"
    exit 2
}
if ($RunStep -lt 0) {
    Write-Host "build.ps1: -RunStep must be nonnegative"
    exit 2
}
if ($Review -and ($SelfTest -or $ListSuites -or $PSBoundParameters.ContainsKey("StepsFile") -or $RunStep -ne 0)) {
    Write-Host "build.ps1: -Review does not go with -SelfTest, -ListSuites, -StepsFile or a nonzero -RunStep"
    exit 2
}

if ($PSBoundParameters.ContainsKey("ReviewCompiler") -and $ReviewCompiler -notin @("msvc", "ow")) {
    Write-Host "build.ps1: -ReviewCompiler must be msvc or ow"
    exit 2
}

if ($RunStep -gt 0) {
    [Console]::OutputEncoding = New-Object System.Text.UTF8Encoding($false)
    $env:PYTHONIOENCODING = "utf-8"
    $env:PYTHONUTF8 = "1"
}

$ErrorActionPreference = "Stop"
Set-StrictMode -Version 2.0
if ($ListSuites -and $SelfTest) {
    Write-Host "build.ps1: -ListSuites and -SelfTest do not go together"
    exit 2
}
if ($Jobs -lt 1) {
    Write-Host "build.ps1: -Jobs must be at least 1"
    exit 2
}
$Root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot "..")).Path
$PS = (Get-Process -Id $PID).Path
$reviewModes = @{}
if ($Review) {
    . (Join-Path $PSScriptRoot "review.ps1")
    $reviewFamily = Select-ReviewRotation (Join-Path $Root "out/review-rotation.txt") $ReviewCompiler
    Write-Host "REVIEW MODE: one compiler ($reviewFamily), altered copies for the touched classes only; this run is NOT the gate"
    if (-not $PSBoundParameters.ContainsKey("ReviewFiles")) {
        $ReviewFiles = @(Get-ReviewChangedFiles $Root $ReviewBase)
    }
}
# Kits: RDCU_MSVC6 and WATCOM win when set; else tools\MSVC600 or tools\msvc6, and tools\watcom.
if (-not $env:RDCU_MSVC6) { foreach ($kitName in @("MSVC600", "msvc6")) { $kitDir = Join-Path $Root "tools\$kitName"; if (Test-Path -LiteralPath (Join-Path $kitDir "VC98\BIN\CL.EXE")) { $env:RDCU_MSVC6 = $kitDir; break } } }
if (-not $env:WATCOM) { $kitDir = Join-Path $Root "tools\watcom"; if (Test-Path -LiteralPath $kitDir) { $env:WATCOM = $kitDir } }
# RDCU_WDK71 wins when set; else tools\WinDDK71 (the amd64 legs run without an environment variable).
if (-not $env:RDCU_WDK71) { $kitDir = Join-Path $Root "tools\WinDDK71"; if (Test-Path -LiteralPath (Join-Path $kitDir "bin\x86\amd64\cl.exe")) { $env:RDCU_WDK71 = $kitDir } }
. (Join-Path $PSScriptRoot "driverver.ps1")
. (Join-Path $PSScriptRoot "suitelegs.ps1")

function Invoke-Steps {
    # Runs each step (a Name and a Run script block returning the exit code)
    # in order and stops at the first that does not return 0. Returns the
    # number of the failing step, or 0.
    param([object[]]$Steps)
    $n = 0
    foreach ($s in $Steps) {
        $n++
        Write-Host ""
        Write-Host ("=== step {0} of {1}: {2}" -f $n, $Steps.Count, $s.Name)
        $code = & $s.Run
        if ($code -ne 0) {
            Write-Host ("=== step {0} FAILED: {1} (exit {2}); the build stops here" -f $n, $s.Name, $code)
            return $n
        }
    }
    return 0
}

function Invoke-Native {
    # A program in a process of its own; its exit code is the result. Under
    # Windows PowerShell 5.1 a redirected standard error becomes an error
    # record, so errors are not made terminating here.
    param([string]$Exe, [string[]]$Arguments)
    if ($ListSuites) {
        # -ListSuites: the one place the build starts a program. Nothing is
        # started. A script of scripts or tests/host that PowerShell would run as
        # -NoProfile -ExecutionPolicy Bypass -File <path>, or a host test
        # run as python -B <path>, is listed with one "suite: <name>" line.
        $listed = $Arguments.Count -ge 5 -and $Exe -eq $PS -and $Arguments[0] -eq "-NoProfile" -and
            $Arguments[1] -eq "-ExecutionPolicy" -and $Arguments[2] -eq "Bypass" -and $Arguments[3] -eq "-File"
        $pythonSuite = $Exe -eq "python" -and $Arguments.Count -ge 2 -and
            $Arguments[0] -eq "-B" -and (Split-Path -Leaf $Arguments[1]) -match '^test[-_].+\.py$'
        # A help request shows the script's help and runs nothing.
        foreach ($a in $Arguments) {
            if ($a -in @("-?", "/?")) { $listed = $false }
            if ($a -in @("-h", "--help")) { $pythonSuite = $false }
        }
        if ($listed -or $pythonSuite) {
            $path = if ($pythonSuite) { $Arguments[1] } else { $Arguments[4] }
            $full = [System.IO.Path]::GetFullPath($path)
            $here = [System.IO.Path]::GetFullPath($PSScriptRoot).TrimEnd("\", "/")
            $directory = [System.IO.Path]::GetDirectoryName($full)
            $name = [System.IO.Path]::GetFileName($full)
            if ($listed -and $directory -eq $here) {
                Write-Host "suite: $name"
                for ($i = 5; $i -lt $Arguments.Count - 1; $i++) {
                    if ($Arguments[$i] -eq "-Compiler") {
                        Write-Host "compiler: $name $($Arguments[$i + 1])"
                    }
                }
            } elseif ($directory -eq (Join-Path (Split-Path -Parent $here) "tests\host")) {
                Write-Host "suite: tests/host/$name"
            }
        }
        return 0
    }
    # These checks exercise the ordinary build entry points in child processes.
    $reviewCheck = $env:RDCU_REVIEW -eq "1" -and $Arguments.Count -ge 2 -and
        (($Exe -eq "python" -and $Arguments[0] -eq "-B" -and
          [IO.Path]::GetFileName($Arguments[1]) -eq "check-suites.py") -or
         ($Exe -eq $PS -and $Arguments.Count -ge 5 -and $Arguments[3] -eq "-File" -and
          [IO.Path]::GetFileName($Arguments[4]) -eq "test-stepsched.ps1"))
    if ($reviewCheck) {
        $savedReview = $env:RDCU_REVIEW
        $savedCompiler = $env:RDCU_REVIEW_COMPILER
        $env:RDCU_REVIEW = $null
        $env:RDCU_REVIEW_COMPILER = $null
    }
    $old = $ErrorActionPreference
    $ErrorActionPreference = "Continue"
    try {
        # PowerShell decodes native pipes with the console encoding. In a
        # worker this is UTF-8. A tool can choose a different page for its
        # redirected output, so an OEM or ANSI override here would be a guess.
        & $Exe @Arguments 2>&1 | ForEach-Object { Write-Host "$_" }
        return $LASTEXITCODE
    } finally {
        $ErrorActionPreference = $old
        if ($reviewCheck) {
            $env:RDCU_REVIEW = $savedReview
            $env:RDCU_REVIEW_COMPILER = $savedCompiler
        }
    }
}

function Get-WholePath {
    # A path against where the caller is (PowerShell's own location, which is not always the process's): the forms
    # that name a drive or a root without both (a drive and no root, a root and no drive) are completed from it.
    param([string]$Path)
    if ($Path -eq "") { return $Path }
    $here = (Get-Location -PSProvider FileSystem).ProviderPath
    if ($Path -match '^([A-Za-z]):(?![\\/])(.*)$') {
        $driveLoc = Get-Location -PSDrive $Matches[1] -ErrorAction SilentlyContinue
        $rest = $Matches[2]
        if ($null -ne $driveLoc) { $baseDir = $driveLoc.ProviderPath } else { $baseDir = [System.IO.Path]::GetFullPath($Path.Substring(0, 2) + [string][char]92) }
        if ($rest -eq "") { return $baseDir }
        return [System.IO.Path]::GetFullPath([System.IO.Path]::Combine($baseDir, $rest))
    }
    if ($Path -match '^[/\\]' -and $Path -notmatch '^[/\\][/\\]') { return [System.IO.Path]::Combine([System.IO.Path]::GetPathRoot($here), $Path.TrimStart([char]92, [char]47)) }
    if ([System.IO.Path]::IsPathRooted($Path)) { return $Path }
    return [System.IO.Path]::GetFullPath((Join-Path $here $Path))
}

function Invoke-RigProgram {
    param([string]$Script, [string]$Vc, [string]$Out, [string]$Nasm = "")
    $paths = @{ RDCU_RIG_SCRIPT = $Script; RDCU_RIG_VC = $Vc; RDCU_RIG_OUT = $Out; RDCU_RIG_NASM = $Nasm }
    $saved = @{}
    foreach ($name in $paths.Keys) { $saved[$name] = [Environment]::GetEnvironmentVariable($name) }
    try {
        foreach ($name in $paths.Keys) { [Environment]::SetEnvironmentVariable($name, $paths[$name]) }
        # cmd expands the script variable once, and delayed expansion is off.
        return (Invoke-Native "cmd.exe" @("/d", "/v:off", "/s", "/c", '""%RDCU_RIG_SCRIPT%""'))
    } finally {
        foreach ($name in $saved.Keys) { [Environment]::SetEnvironmentVariable($name, $saved[$name]) }
    }
}

function Script-Step {
    param([string]$Script, [string[]]$Arguments = @())
    $path = Join-Path $PSScriptRoot $Script
    # -AlterJobs, given, is handed to each suite that takes it.
    if ($AlterJobs -gt 0 -and (Select-String -LiteralPath $path -Pattern '^\s*\[int\]\$AlterJobs = 0$' -Quiet)) {
        $Arguments = @($Arguments) + @("-AlterJobs", "$AlterJobs")
    }
    $mode = ""
    if ($Review -and $Script -match '(^|[\\/])test-.+\.ps1$' -and
        (Select-String -LiteralPath $path -Pattern '^[^#]*\[switch\]\s*\$NoMutants\b' -Quiet)) {
        if (-not $reviewModes.ContainsKey($Script)) {
            $reviewModes[$Script] = if (Get-ReviewTouched $path $Root $ReviewFiles) { "with altered copies" } else { "-NoMutants" }
        }
        $mode = $reviewModes[$Script]
    }
    if ($mode -eq "-NoMutants" -or
        ($reviewWorker -and ($env:RDCU_REVIEW_SKIP_MUTANTS -split ';') -contains $Script)) {
        $Arguments += "-NoMutants"
    }
    $native = ${function:Invoke-Native}
    $exe = $PS
    $run = { & $native $exe (@("-NoProfile", "-ExecutionPolicy", "Bypass", "-File", $path) + $Arguments) }.GetNewClosure()
    if ($mode) { $run | Add-Member -NotePropertyName ReviewMode -NotePropertyValue $mode }
    return $run
}

function Suite-Steps {
    param([string]$Script, [string[]]$Arguments = @())
    $legs = $SuiteLegs[$Script]
    if ($Review -or $reviewWorker) {
        $family = if ($Review) { $reviewFamily } else { $env:RDCU_REVIEW_COMPILER }
        if ($legs -like "$family*") {
            $legs = @($legs | Where-Object { $_ -like "$family*" -or $_ -notmatch '^(msvc|ow)' })
        }
    }
    $shared = $SuiteLegInfo[$Script]["SkipShared"]
    for ($i = 0; $i -lt $legs.Count; $i++) {
        $leg = $legs[$i]
        $legArgs = $Arguments + @("-Compiler", $leg)
        if ($i -gt 0 -and $shared) { $legArgs += $shared }
        @{
            Name = Get-SuiteLegName $Script $leg
            Run = (Script-Step $Script $legArgs)
        }
    }
}

function Python-Step {
    param([string]$Script, [string[]]$Arguments)
    $path = Join-Path $PSScriptRoot $Script
    $native = ${function:Invoke-Native}
    return { & $native "python" (@("-B", $path) + $Arguments) }.GetNewClosure()
}


function Get-MissingFiles {
    param([string]$Base, [string[]]$Files, [string]$NamedBy)
    foreach ($file in $Files) {
        if (-not $Base -or -not (Test-Path -LiteralPath (Join-Path $Base $file) -PathType Leaf)) {
            "${NamedBy}: missing $file"
        }
    }
}

function Get-SetupMissing {
    # Keep these requirements beside their consumers named in the messages.
    $missing = @()
    foreach ($program in @("python", "git")) {
        if (-not (Get-Command $program -ErrorAction SilentlyContinue)) { $missing += "$program on PATH" }
    }
    $missing += @(Get-MissingFiles $env:RDCU_MSVC6 @("VC98\BIN\CL.EXE", "VC98\BIN\LINK.EXE", "VC98\BIN\DUMPBIN.EXE", "VC98\BIN\CVTRES.EXE",
        "Common\MSDev98\Bin\RC.EXE",
        "VC98\BIN\C1.DLL", "VC98\BIN\C1XX.DLL", "VC98\BIN\C2.DLL",
        "VC98\INCLUDE\stdio.h", "VC98\LIB\libc.lib", "VC98\LIB\libcmt.lib", "VC98\LIB\msvcrt.lib", "Common\MSDev98\Bin\MSPDB60.DLL") "host suites: RDCU_MSVC6, tools\MSVC600 or tools\msvc6")
    $watcom = $env:WATCOM
    $bin = if ($watcom) { Join-Path $watcom "binnt64" } else { "" }
    if (-not $bin -or -not (Test-Path -LiteralPath (Join-Path $bin "wcl386.exe"))) {
        $bin = if ($watcom) { Join-Path $watcom "binnt" } else { "" }
    }
    $missing += @(Get-MissingFiles $bin @("wcl386.exe", "wcc386.exe", "wlink.exe", "wrc.exe") "host suites: WATCOM or tools\watcom")
    $w2k = if ($env:RDCU_W2KDDK) { $env:RDCU_W2KDDK } else { Join-Path $Root "tools\ntddk" }
    $nt4 = if ($env:RDCU_NT4DDK) { $env:RDCU_NT4DDK } else { Join-Path $Root "tools\nt4ddk" }
    $missing += @(Get-MissingFiles $w2k @("inc\ddk\ntddk.h") "test-contract.ps1: RDCU_W2KDDK or tools\ntddk")
    $missing += @(Get-MissingFiles $nt4 @("inc\ntddk.h") "test-contract.ps1: RDCU_NT4DDK or tools\nt4ddk")
    $missing += @(Get-MissingFiles $env:RDCU_WDK71 @("bin\x86\amd64\cl.exe", "bin\x86\amd64\link.exe", "bin\x86\x86\cl.exe",
        "bin\x86\rc.exe", "bin\x86\amd64\cvtres.exe", "inc\ddk\ntddk.h",
        "inc\api\windef.h", "inc\crt\stddef.h") "test-contract.ps1: RDCU_WDK71 or tools\WinDDK71")
    # The snapshot in arrival/candidate_history.py and a blob used by check-serinf.py.
    $candidateCommit = "39f5a0cf1a979ec1a4601d70a5a31a2d3022bd1e"
    $repos = @(
        @{ Path = $Root; Commit = $candidateCommit; Name = "candidate history (use a checkout with the retained Git objects)"
           Refs = @("${candidateCommit}^{tree}", "${candidateCommit}:candidate/usb-wdm-free/usbcom/boardids.txt")
           GitOptions = @("--no-lazy-fetch") }
        @{ Path = $WdmFreeDir; Commit = "8f8ad83c33aa0f3f916b4b37bfa3caf1bdbee30b"; Name = "-WdmFreeDir, RDCU_WDMFREE or ..\usb-wdm-free"
           Refs = @(); GitOptions = @() }
    )
    # Arrival checks read git blobs, not the checkout's working files. Read
    # their plans so a newly used file is part of setup too.
    $plans = @(Get-ChildItem -LiteralPath $PSScriptRoot -Filter *.json -Recurse -File | ForEach-Object {
        Get-Content -LiteralPath $_.FullName -Raw | ConvertFrom-Json
    })
    foreach ($repo in $repos) {
        if (-not (Test-Path -LiteralPath $repo.Path -PathType Container)) {
            $missing += "$($repo.Name): missing checkout"
            continue
        }
        if (-not (Get-Command git -ErrorAction SilentlyContinue)) { continue }
        $refs = @($repo.Commit + "^{commit}") + $repo.Refs
        foreach ($plan in $plans) {
            if ($plan.PSObject.Properties["source_commit"] -and $plan.source_commit -eq $repo.Commit) {
                if ($plan.PSObject.Properties["sources"]) {
                    foreach ($file in $plan.sources) { $refs += "$($repo.Commit):$file" }
                }
                if ($plan.PSObject.Properties["files"]) {
                    $prefix = if ($plan.PSObject.Properties["source_prefix"]) { $plan.source_prefix } else { "" }
                    foreach ($file in $plan.files) {
                        if ($file.PSObject.Properties["source"]) { $refs += "$($repo.Commit):$prefix$($file.source)" }
                    }
                }
            }
        }
        $old = $ErrorActionPreference
        try {
            $ErrorActionPreference = "Continue"
            foreach ($ref in @($refs | Sort-Object -Unique)) {
                $gitOptions = $repo.GitOptions
                & git @gitOptions -C $repo.Path cat-file -e $ref 2>$null
                if ($LASTEXITCODE -ne 0) { $missing += "$($repo.Name): missing git object $ref" }
            }
        } finally { $ErrorActionPreference = $old }
    }
    $missing += @(Get-MissingFiles $WdmFreeDir @("src\audio\uac1\testdata\brio100.bin",
        "src\audio\uac1\testdata\logi0a64.bin", "src\audio\uac1\testdata\play2.bin") "test-uac1.ps1: -WdmFreeDir or RDCU_WDMFREE")
    if (-not $NoImages) {
        $ddk98 = if ($env:RDCU_DDK98) { $env:RDCU_DDK98 } else { Join-Path $Root "tools\win98ddk-extracted" }
        $missing += @(Get-MissingFiles $env:RDCU_MSVC6 @("VC98\LIB\kernel32.lib", "VC98\LIB\user32.lib") "images and rig programs: RDCU_MSVC6, tools\MSVC600 or tools\msvc6")
        $missing += @(Get-MissingFiles $w2k @("inc\wdm.h", "inc\usbdi.h", "inc\hidclass.h",
            "libfre\i386\wdm.lib", "libfre\i386\ntoskrnl.lib", "libfre\i386\hidclass.lib") "image builders: RDCU_W2KDDK or tools\ntddk")
        $missing += @(Get-MissingFiles $ddk98 @("all\LIBS_DDK\LIB_I386_FREE_WDM.LIB", "all\LIBS_DDK\LIB_I386_FREE_HAL.LIB",
            "all\LIBS_DDK\LIB_I386_FREE_NTOSKRNL.LIB", "all\LIBS_DDK\LIB_I386_FREE_HIDCLASS.LIB",
            "incs\INC_WIN98_BASEDEF.H", "incs\INC_WIN98_VMM.H", "incs\INC_WIN98_VCOMM.H") "image builders: extracted Windows 98 DDK, RDCU_DDK98 or tools\win98ddk-extracted")
        $missing += @(Get-MissingFiles $env:RDCU_WDK71 @("bin\x86\rc.exe", "inc\ddk\wdm.h",
            "inc\ddk\usbbusif.h", "inc\api\usbdi.h", "lib\wnet\amd64\ntoskrnl.lib", "lib\wnet\amd64\hal.lib",
            "lib\wnet\amd64\hidclass.lib") "image builders: RDCU_WDK71 or tools\WinDDK71")
        $missing += @(Get-MissingFiles $WinWdmDir @("docs\testing\wdm-10-surface\coverage.csv", "src\kernel\vxd_sched.c") "build-msfe.ps1: -WinWdmDir, RDCU_WINWDM or ..\rdc-winwdm")
        if (Test-Path -LiteralPath (Join-Path $Root "tests\guests\winwdm\build-rdcuhit.cmd")) {
            $nasm = if ($env:RDCU_NASM) { $env:RDCU_NASM } else { Join-Path $Root "tools\nasm" }
            $missing += @(Get-MissingFiles $nasm @("nasm.exe") "build-rdcuhit.cmd: RDCU_NASM or tools\nasm")
        }
    }
    return $missing
}

# A name must be assigned explicitly: an arriving image must not silently
# inherit its builder's set (the rig tools and manufacturer INFs differ).
$ImageSets = @{}
foreach ($name in @("hidclass.sys", "rdcuhdu.sys", "rdcumsc.sys", "rdcumsc.inf", "rdcumsio.pdr", "rdcumsio.inf",
    "rdcuas.sys", "rdcuas.inf", "rdcuasio.pdr", "rdcuasio.inf")) { $ImageSets[$name] = "basic" }
foreach ($name in @("rdcuser.sys", "rdcuser9.inf", "rdcuser2.inf", "rdcusrpd.vxd",
    "rdcuaud.sys", "rdcuaud.inf", "rdcumidi.sys", "rdcumidi.inf", "rdcuvdu.sys", "rdcuvdu.inf", "rdcucam.exe", "rdcuprn.sys", "rdcuprn.inf", "rdcuprmn.dll",
    "rdcuflp9.inf", "rdcuflpm.inf", "rdcuflpn.inf", "rdcuprnm.inf", "rdcuptpm.inf", "rdcucdc.inf", "rdcurnds.inf")) { $ImageSets[$name] = "class" }
foreach ($name in @("rdcupad.sys", "rdcupad9.inf", "rdcupad2.inf", "rdcupadx.inf", "rdcucdcm.inf", "rdcumidm.inf", "rdcurtsm.inf")) { $ImageSets[$name] = "manufacturer" }
foreach ($name in @("rdcusrss.exe", "rdcuhit.exe", "rdcuh16.com", "rdcuuac1.sys", "uac1wdm.inf", "rdcutnet.sys", "rdcutnet.inf")) { $ImageSets[$name] = "test" }

function Get-ImageSet([string]$Name) {
    $key = $Name.ToLowerInvariant()
    if (-not $ImageSets.ContainsKey($key)) { throw "images: $Name has no set row" }
    return $ImageSets[$key]
}

# Check both serial installation files against the files staged with them.
function Test-SerialCopyFiles([string]$Dir) {
    foreach ($name in @("rdcuser9.inf", "rdcuser2.inf")) {
        $inf = Join-Path $Dir $name
        if (-not (Test-Path -LiteralPath $inf -PathType Leaf)) { continue }
        $sections = @{}
        $copies = @()
        $section = ""
        foreach ($source in Get-Content -LiteralPath $inf) {
            $line = ($source -split ";", 2)[0].Trim()
            if (!$line) { continue }
            if ($line -match '^\[([^\]]+)\]$') {
                $section = $Matches[1]
                $sections[$section] = @()
            } elseif ($section) {
                $sections[$section] += $line
                if ($line -match '^CopyFiles\s*=\s*(.+)$') { $copies += $Matches[1] -split "," }
            }
        }
        foreach ($copy in $copies) {
            $list = $copy.Trim()
            if ($list.StartsWith("@")) {
                $files = @($list.Substring(1))
            } elseif ($sections.ContainsKey($list)) {
                $files = $sections[$list]
            } else {
                Write-Host "images: $name names missing CopyFiles section $list"
                return $false
            }
            foreach ($entry in $files) {
                $fields = $entry -split ","
                $file = $fields[0].Trim().Trim('"')
                if ($fields.Count -gt 1 -and $fields[1].Trim()) { $file = $fields[1].Trim().Trim('"') }
                if (-not (Test-Path -LiteralPath (Join-Path $Dir $file) -PathType Leaf)) {
                    Write-Host "images: $name needs $file in its package"
                    return $false
                }
            }
        }
    }
    return $true
}

function Collect-Images {
    # Copies the driver and installation files of each builder's work folder
    # (<work>\<name>\<arch>\) into out\images\<arch>\ and writes
    # out\images\manifest.txt. Returns 0, or 1 when a name would be written twice
    # or no image was found.
    param([string]$Work = (Join-Path $Root "out\images-work"), [string]$Dest = (Join-Path $Root "out\images"))
    if ($ListSuites) { return 0 }
    if (Test-Path -LiteralPath $dest) { Remove-Item -LiteralPath $dest -Recurse -Force }
    New-Item -ItemType Directory -Force -Path $dest | Out-Null
    $rows = New-Object System.Collections.Generic.List[string]
    foreach ($arch in @("x86", "amd64")) {
        $seen = @{}
        foreach ($f in @(Get-ChildItem -LiteralPath $work -Recurse -File | Where-Object { $_.Directory.Name -eq $arch -and @(".sys", ".inf", ".exe", ".pdr", ".vxd", ".com") -contains $_.Extension.ToLowerInvariant() } | Sort-Object FullName)) {
            try { $set = Get-ImageSet $f.Name } catch { Write-Host $_.Exception.Message; return 1 }
            $key = $f.Name.ToLowerInvariant()
            if ($seen.ContainsKey($key)) { Write-Host "images: $($f.Name) is built twice for $arch ($($seen[$key]) and $($f.FullName))"; return 1 }
            $seen[$key] = $f.FullName
            $to = Join-Path $dest $arch
            New-Item -ItemType Directory -Force -Path $to | Out-Null
            Copy-Item -LiteralPath $f.FullName -Destination (Join-Path $to $f.Name)
            $rows.Add(("{0} {1} {2} {3} {4}" -f $arch, $f.Name, $f.Length, (Get-FileHash -Algorithm SHA256 -LiteralPath $f.FullName).Hash.ToLowerInvariant(), $set))
        }
        if (-not (Test-SerialCopyFiles (Join-Path $dest $arch))) { return 1 }
    }
    if (Test-Path -LiteralPath (Join-Path $work "SOURCE.txt")) { Copy-Item -LiteralPath (Join-Path $work "SOURCE.txt") -Destination (Join-Path $dest "SOURCE.txt") }
    if ($rows.Count -eq 0) { Write-Host "images: no image was built"; return 1 }
    $sorted = @($rows | Sort-Object)
    $text = "# arch name bytes sha256 set`r`n" + ($sorted -join "`r`n") + "`r`n"
    [System.IO.File]::WriteAllText((Join-Path $dest "manifest.txt"), $text, (New-Object System.Text.ASCIIEncoding))
    foreach ($r in $sorted) { Write-Host "  $r" }
    return 0
}

if ($SelfTest) {
    $failures = 0
    # A: a failing step stops the run; the step after it does not run.
    $script:ran = New-Object System.Collections.Generic.List[string]
    $steps = @(
        @{ Name = "passes"; Run = { $script:ran.Add("one"); return 0 } },
        @{ Name = "planted failure"; Run = { $script:ran.Add("two"); return 1 } },
        @{ Name = "must not run"; Run = { $script:ran.Add("three"); return 0 } }
    )
    $got = Invoke-Steps $steps
    if ($got -ne 2 -or ($script:ran -join ",") -ne "one,two") {
        Write-Host "self-test FAILED: the run did not stop at the planted failure (step $got, ran $($script:ran -join ','))"
        $failures++
    }
    # B: all steps passing returns 0.
    $got = Invoke-Steps @(@{ Name = "a"; Run = { return 0 } }, @{ Name = "b"; Run = { return 0 } })
    if ($got -ne 0) { Write-Host "self-test FAILED: passing steps reported a failure"; $failures++ }
    # C: a real text check over a scratch tree with a planted non-ASCII byte stops
    # at the text check, before any host suite.
    $base = Join-Path ([System.IO.Path]::GetTempPath()) ("rdcu-build-" + [guid]::NewGuid().ToString("N"))
    try {
        New-Item -ItemType Directory -Force -Path $base | Out-Null
        [System.IO.File]::WriteAllBytes((Join-Path $base "planted.c"), [byte[]](0x69, 0x6E, 0x74, 0x20, 0xE9, 0x3B, 0x0D, 0x0A))
        $script:sentinel = $false
        $textStep = Script-Step "check-text.ps1" @("-Root", $base)
        $out = @(Invoke-Steps @(@{ Name = "text check"; Run = $textStep },
            @{ Name = "must not run"; Run = { $script:sentinel = $true; return 0 } }) 6>&1)
        $code = $out[-1]
        $text = $out -join "`n"
        if ($code -ne 1 -or $text -notmatch "not ASCII" -or $script:sentinel) {
            Write-Host "self-test FAILED: a planted non-ASCII byte did not stop the text check"
            $failures++
        }
        # D: the same tree with the byte removed passes the text check alone.
        [System.IO.File]::WriteAllBytes((Join-Path $base "planted.c"), [byte[]](0x69, 0x6E, 0x74, 0x3B, 0x0D, 0x0A))
        $code = Invoke-Native $PS @("-NoProfile", "-ExecutionPolicy", "Bypass", "-File", (Join-Path $PSScriptRoot "check-text.ps1"), "-Root", $base)
        if ($code -ne 0) { Write-Host "self-test FAILED: a clean scratch tree did not pass the text check"; $failures++ }
        # The real collector writes five columns and rejects unknown names.
        $imageWork = Join-Path $base "images-work"
        $imageDest = Join-Path $base "images"
        New-Item -ItemType Directory -Force -Path (Join-Path $imageWork "uasfe\x86") | Out-Null
        [System.IO.File]::WriteAllText((Join-Path $imageWork "uasfe\x86\rdcuas.sys"), "image")
        New-Item -ItemType Directory -Force -Path (Join-Path $imageWork "viewer\x86") | Out-Null
        [System.IO.File]::WriteAllText((Join-Path $imageWork "viewer\x86\rdcucam.exe"), "viewer")
        New-Item -ItemType Directory -Force -Path (Join-Path $imageWork "srfe\x86") | Out-Null
        Copy-Item -LiteralPath (Join-Path $Root "src\class\serial\rdcuser9.inf") -Destination (Join-Path $imageWork "srfe\x86")
        [System.IO.File]::WriteAllText((Join-Path $imageWork "srfe\x86\rdcuser.sys"), "driver")
        [System.IO.File]::WriteAllText((Join-Path $imageWork "srfe\x86\rdcusrpd.vxd"), "stub")
        $collected = Collect-Images $imageWork $imageDest
        $manifest = @(Get-Content -LiteralPath (Join-Path $imageDest "manifest.txt"))
        if ($collected -ne 0 -or $manifest[0] -cne "# arch name bytes sha256 set" -or
            $manifest[1] -notmatch '^x86 rdcuas[.]sys 5 [0-9a-f]{64} basic$' -or
            $manifest[2] -notmatch '^x86 rdcucam[.]exe 6 [0-9a-f]{64} class$' -or
            -not (Test-Path -LiteralPath (Join-Path $imageDest "x86\rdcucam.exe"))) { $failures++ }
        if (-not ($manifest -match '^x86 rdcusrpd[.]vxd 4 [0-9a-f]{64} class$') -or
            -not (Test-Path -LiteralPath (Join-Path $imageDest "x86\rdcusrpd.vxd"))) {
            Write-Host "self-test FAILED: serial stub absent from images or manifest"
            $failures++
        }
        [System.IO.File]::WriteAllText((Join-Path $imageWork "uasfe\x86\unknown.sys"), "image")
        $said = @(Collect-Images $imageWork $imageDest 6>&1)
        if ($said[-1] -ne 1 -or ($said -join "`n") -notmatch "unknown.sys has no set row") { $failures++ }
        Remove-Item -LiteralPath (Join-Path $imageWork "uasfe\x86\unknown.sys")
        Remove-Item -LiteralPath (Join-Path $imageWork "srfe\x86\rdcusrpd.vxd")
        $said = @(Collect-Images $imageWork $imageDest 6>&1)
        if ($said[-1] -ne 1 -or ($said -join "`n") -notmatch "rdcuser9.inf needs rdcusrpd.vxd") {
            Write-Host "self-test FAILED: a missing serial CopyFiles source was accepted"
            $failures++
        }
    } finally {
        Remove-Item -LiteralPath $base -Recurse -Force -ErrorAction SilentlyContinue
    }
    # E: a missing prerequisite is named with its configuration source.
    $miss = @(Get-MissingFiles $base @("missing-kit.exe") "planted kit: RDCU_TEST_KIT")
    if ($miss.Count -ne 1 -or $miss[0] -notmatch "RDCU_TEST_KIT.*missing-kit.exe") { $failures++ }
    # F: storage and UAS are basic, the reader INF is manufacturer, and the rig is test.
    if ((Get-ImageSet "RDCUMSC.SYS") -ne "basic" -or (Get-ImageSet "rdcuas.sys") -ne "basic" -or
        (Get-ImageSet "rdcuas.inf") -ne "basic" -or (Get-ImageSet "rdcuasio.pdr") -ne "basic" -or
        (Get-ImageSet "rdcuasio.inf") -ne "basic" -or
        (Get-ImageSet "rdcurtsm.inf") -ne "manufacturer" -or (Get-ImageSet "rdcuh16.com") -ne "test") { $failures++ }
    # G: an unknown image must name itself and fail.
    $caught = $false
    try { Get-ImageSet "unknown.sys" | Out-Null } catch { $caught = $_.Exception.Message -match "unknown.sys.*no set row" }
    if (-not $caught) { $failures++ }
    Write-Host "build self-test: 11 cases, $failures failures"
    if ($failures -gt 0) { exit 1 }
    exit 0
}

if ($WdmFreeDir -eq "") { $WdmFreeDir = $env:RDCU_WDMFREE }
if (-not $WdmFreeDir) { $WdmFreeDir = Join-Path $Root "..\usb-wdm-free" }
if ($WinWdmDir -eq "") { $WinWdmDir = $env:RDCU_WINWDM }
if (-not $WinWdmDir) { $WinWdmDir = Join-Path $Root "..\rdc-winwdm" }
# Resolve the caller's paths before setup, environment exports and step creation.
$WdmFreeDir = Get-WholePath $WdmFreeDir
$WinWdmDir = Get-WholePath $WinWdmDir
$TextRoot = Get-WholePath $TextRoot
# The child processes read these. The build is the final check: every host
# test is built again, never reused (scripts\testcache.ps1;
# docs\build-and-test.md, "Reuse of test programs").
$env:RDCU_WDMFREE = $WdmFreeDir
$env:RDCU_WINWDM = $WinWdmDir
$env:RDCU_REBUILD = "1"


$textArgs = @()
if ($TextRoot -ne "") { $textArgs = @("-Root", $TextRoot) }

$steps = @(
    @{ Name = "setup check for the whole build"; Run = {
        if ($ListSuites) { return 0 }
        $missing = @(Get-SetupMissing)
        if ($missing.Count -gt 0) {
            Write-Host "setup: the enabled steps need what is missing here:"
            foreach ($item in $missing) { Write-Host "  - $item" }
            return 1
        }
        if (-not $NoImages) {
            $imageWork = Join-Path $Root "out\images-work"
            if (Test-Path -LiteralPath $imageWork) { Remove-Item -LiteralPath $imageWork -Recurse -Force }
        }
        return 0 } },
    @{ Name = "self-tests of the checks"; Run = {
        foreach ($s in @("check-text.ps1", "check-imports.ps1", "check-lists.ps1", "check-provenance.ps1", "check-kits.ps1", "check-driverver.ps1")) {
            $c = Invoke-Native $PS @("-NoProfile", "-ExecutionPolicy", "Bypass", "-File", (Join-Path $PSScriptRoot $s), "-SelfTest")
            if ($c -ne 0) { return $c }
        }
        return 0 } },
    @{ Name = "text check"; Run = (Script-Step "check-text.ps1" $textArgs) },
    @{ Name = "import check"; Run = (Script-Step "check-imports.ps1") },
    @{ Name = "reuse of test programs"; Run = (Script-Step "test-testcache.ps1") },
    @{ Name = "time limit of test programs"; Run = (Script-Step "test-hostrun.ps1") },
    @{ Name = "manifest check of test programs"; Run = (Script-Step "test-hostmanifest.ps1") },
    @{ Name = "review mode"; Run = (Script-Step "test-review.ps1") },
    @{ Name = "self-test of the step scheduler"; Run = (Script-Step "test-stepsched.ps1" @("-Workers", "$Jobs")) },
    @{ Name = "lists check"; Run = (Script-Step "check-lists.ps1") },
    @{ Name = "DriverVer check: the tracked INFs hold the token"; Run = (Script-Step "check-driverver.ps1" @("-Root", $Root, "-Source")) },
    @{ Name = "release version check"; Run = (Python-Step "release_version.py" @()) },
    @{ Name = "release version check, its self-test"; Run = (Python-Step "release_version.py" @("--self-test")) },
    @{ Name = "packaged image version check, its self-test"; Run = (Python-Step "check-image-version.py" @("--self-test")) },
    @{ Name = "kit fallback check"; Run = (Script-Step "check-kits.ps1") },
    @{ Name = "serial INF check"; Run = (Python-Step "check-serinf.py" @()) },
    @{ Name = "serial INF check, its self-test"; Run = (Python-Step "check-serinf.py" @("--selftest")) },
    @{ Name = "CDC serial INF check, its self-test"; Run = (Python-Step "check-cdcinf.py" @("--self-test")) },
    @{ Name = "suites check"; Run = (Python-Step "check-suites.py" @()) },
    @{ Name = "suites check, its self-test"; Run = (Python-Step "check-suites.py" @("--self-test")) },
    @{ Name = "lists lint (strict)"; Run = (Script-Step "check-lists.ps1" @("-Lint", "-Strict")) },
    @{ Name = "host suite: HID"; Run = (Script-Step "test-hid.ps1" @()) },
    (Suite-Steps "test-uas.ps1" @()),
    (Suite-Steps "test-contract.ps1" @()),
    (Suite-Steps "test-urbad.ps1" @()),
    @{ Name = "host suite: CD and DVD"; Run = (Script-Step "test-cdrom.ps1" @()) },
    (Suite-Steps "test-midi.ps1" @()),
    (Suite-Steps "test-video.ps1" @()),
    @{ Name = "host suite: port driver version converter"; Run = (Python-Step "..\tests\host\test_vxd_version.py" @()) },
    @{ Name = "host suite: worker join platforms"; Run = (Python-Step "..\tests\host\test-join-platform.py" @()) },
    @{ Name = "host suite: VxD link checks"; Run = (Script-Step "..\tests\host\test-vxd-link.ps1" @()) },
    @{ Name = "host suite: camera viewer rig"; Run = (Python-Step "..\tests\guests\video\run_view.py" @("selftest")) },
    @{ Name = "host suite: camera viewer snapshots, JPEG handling and rendering, and BMP saves"; Run = (Script-Step "test-viewer.ps1") },
    (Suite-Steps "test-videofl.ps1"),
    (Suite-Steps "test-videosm.ps1" @()),
    (Suite-Steps "test-videofe.ps1" @()),
    (Suite-Steps "test-videopc.ps1" @()),
    @{ Name = "host suite: uac1 (test set)"; Run = (Script-Step "test-uac1.ps1" @("-WdmFreeDir", $WdmFreeDir)) },
    @{ Name = "host suite: audio"; Run = (Script-Step "test-audio.ps1" @("-WdmFreeDir", $WdmFreeDir)) },
    (Suite-Steps "test-aues.ps1" @()),
    (Suite-Steps "test-aucore.ps1" @()),
    @{ Name = "host suite: the audio function table"; Run = (Script-Step "test-aufn.ps1" @()) },
    (Suite-Steps "test-aufe.ps1" @()),
    @{ Name = "host suite: the audio front end's glue"; Run = (Script-Step "test-aufw.ps1" @()) },
    (Suite-Steps "test-serial.ps1" @()),
    @{ Name = "host suite: the platform answer"; Run = (Script-Step "test-plat.ps1") },
    @{ Name = "host suite: the card readers' first step"; Run = (Script-Step "test-cardrd.ps1") },
    @{ Name = "host suite: the Realtek USB card readers"; Run = (Script-Step "test-rtsx.ps1" @()) },
    @{ Name = "host suite: the SCSI command helpers"; Run = (Script-Step "test-scsicmd.ps1") },
    (Suite-Steps "test-msfe.ps1"),
    @{ Name = "host suite: the NT keyboard and pointer ports"; Run = (Script-Step "test-ntport.ps1" @()) },
    @{ Name = "host suite: the Windows 95 keyboard and pointer ports"; Run = (Script-Step "test-95port.ps1" @()) },
    (Suite-Steps "test-mswd.ps1" @()),
    @{ Name = "host suite: the HID class stand-in's WDM file"; Run = (Script-Step "test-hcwdm.ps1" @()) },
    (Suite-Steps "test-msnt.ps1" @()),
    (Suite-Steps "test-msis.ps1" @()),
    @{ Name = "host suite: the boot disk VxD's pure part (probe)"; Run = (Script-Step "test-msbv.ps1") },
    @{ Name = "host suite: the storage boot route and receipt"; Run = (Script-Step "test-msbr.ps1") },
    @{ Name = "host suite: the boot disk VxD's match of BIOS disks to units"; Run = (Script-Step "test-msbm.ps1" @()) },
    @{ Name = "host suite: the boot disk VxD's INT 13h answers"; Run = (Script-Step "test-msbi.ps1" @()) },
    @{ Name = "host suite: the boot disk VxD serving one INT 13h call"; Run = (Script-Step "test-msbs.ps1" @()) },
    @{ Name = "host suite: the HID minidriver"; Run = (Script-Step "test-hidmini.ps1" @()) },
    (Suite-Steps "test-uasfe.ps1" @()),
    (Suite-Steps "test-msxp.ps1" @()),
    @{ Name = "host suite: game pads"; Run = (Script-Step "test-pads.ps1") },
    (Suite-Steps "test-srnt.ps1" @()),
    (Suite-Steps "test-printer.ps1" @()),
    (Suite-Steps "test-prnmon.ps1"),
    @{ Name = "host suite: the CDC-ECM test miniport"; Run = (Script-Step "test-tnet.ps1" @()) },
    @{ Name = "check: the settings are documented"; Run = (Python-Step "check-settings.py" @()) },
    @{ Name = "check: the settings check, its self-test"; Run = (Python-Step "check-settings.py" @("--self-test")) },
    @{ Name = "check: the settings check, its synthetic trees and altered copies"; Run = (Python-Step "test-check-settings.py" @()) },
    @{ Name = "check: keyboard input stays out of logs"; Run = (Python-Step "check-keylog.py" @()) },
    @{ Name = "check: the keyboard logging check, its self-test"; Run = (Python-Step "check-keylog.py" @("--self-test")) },
    @{ Name = "check: the Windows ME PTP camera INF"; Run = (Python-Step "check-ptpinf.py" @("--self-test")) },
    @{ Name = "check: the MIDI and audio INFs"; Run = (Python-Step "check-midinf.py" @("--self-test")) },
    @{ Name = "check: the UAS INF"; Run = (Python-Step "check-uasinf.py" @("--self-test")) },
    @{ Name = "check: the RNDIS INF"; Run = (Python-Step "check-rndisinf.py" @("--self-test")) },
    @{ Name = "check: the INFs' catalogs"; Run = (Python-Step "check-infcat.py" @("--self-test")) },
    @{ Name = "check: the storage INFs, front end and readers"; Run = (Python-Step "check-msinf.py" @("--self-test")) },
    @{ Name = "arrival check: snapshot evidence"; Run = (Python-Step "arrival\snapshot.py" @()) },
    @{ Name = "arrival check: UAS"; Run = (Python-Step "arrival-uas\uas_arrival.py" @("check")) },
    @{ Name = "arrival check: uac1 (test set)"; Run = (Python-Step "arrival-test-uac1\uac1_arrival.py" @("check", "--source-repo", $WdmFreeDir)) },
    @{ Name = "arrival check: MIDI"; Run = (Python-Step "arrival-midi\midi_arrival.py" @("check", "--source-repo", $WdmFreeDir)) },
    @{ Name = "arrival check: video core"; Run = (Python-Step "arrival-video\video_arrival.py" @("check")) },
    @{ Name = "arrival check: usb-wdm-free's uvc98 base"; Run = (Python-Step "arrival-uvc98\uvc98_arrival.py" @("check", "--source-repo", $WdmFreeDir)) },
    @{ Name = "arrival check: uvc98's request policy"; Run = (Python-Step "arrival-uvc98\uvc98_flow.py" @("check")) },
    @{ Name = "arrival check: audio core"; Run = (Python-Step "arrival-audio\audio_arrival.py" @("check", "--source-repo", $WdmFreeDir)) },
    @{ Name = "arrival check: serial"; Run = (Python-Step "arrival-serial\serial_arrival.py" (@("check") + @("--source-repo", $WdmFreeDir))) },
    @{ Name = "arrival check: game pads"; Run = (Python-Step "arrival-pads\pads_arrival.py" @("check", "--source-repo", $WdmFreeDir)) },
    @{ Name = "arrival check: printers"; Run = (Python-Step "arrival-prn\prn_arrival.py" @("check", "--source-repo", $WdmFreeDir)) },
    @{ Name = "arrival check: the Realtek card readers"; Run = (Python-Step "arrival-rtsx\rtsx_arrival.py" @("check")) }
)

if (-not $NoImages) {
    $work = Join-Path $Root "out\images-work"
    $steps += @(
        @{ Name = "driver image: hidclass.sys"; Run = (Script-Step "build-hidclass.ps1" @("-Out", (Join-Path $work "hidclass"))) },
        @{ Name = "driver image: rdcuhdu.sys"; Run = (Script-Step "build-hidmini.ps1" @("-Out", (Join-Path $work "hidmini"))) },
        @{ Name = "driver image: rdcuser.sys"; Run = (Script-Step "build-srfe.ps1" @("-Out", (Join-Path $work "srfe"))) },
        @{ Name = "driver image: rdcumsc.sys, rdcumsio.pdr and their INFs"; Run = {
            $msfe = Join-Path $work "msfe"
            $code = & (Script-Step "build-msfe.ps1" @("-WinWdm", $WinWdmDir, "-Out", $msfe))
            if ($code -ne 0) { return $code }
            if ($ListSuites) { return 0 }
            # the INFs of Windows 98 and ME beside the x86 image and its port
            # driver file (record 0034, section 2.12)
            foreach ($inf in @("rdcumsc.inf", "rdcumsio.inf")) {
                Copy-InfStamped (Join-Path $Root "src\basic\storage\$inf") (Join-Path $msfe "x86\$inf")
            }
            return 0 }.GetNewClosure() },
        @{ Name = "driver image: rdcupad.sys"; Run = (Script-Step "build-pads.ps1" @("-Out", (Join-Path $work "pads"))) },
        @{ Name = "viewer image: rdcucam.exe"; Run = (Script-Step "build-viewer.ps1" @("-Out", (Join-Path $work "viewer"))) },
        @{ Name = "driver image: rdcuas.sys and rdcuas.inf"; Run = {
            $uas = Join-Path $work "uasfe"
            $code = & (Script-Step "build-uasfe.ps1" @("-Out", $uas))
            if ($code -ne 0) { return $code }
            if ($ListSuites) { return 0 }
            foreach ($arch in @("x86", "amd64")) {
                Copy-InfStamped (Join-Path $Root "src\basic\uas\rdcuas.inf") (Join-Path $uas "$arch\rdcuas.inf")
            }
            Copy-InfStamped (Join-Path $Root "src\basic\uas\rdcuasio.inf") (Join-Path $uas "x86\rdcuasio.inf")
            return 0 }.GetNewClosure() }
    )
    $srss = Join-Path $Root "tests\guests\winwdm\build-rdcusrss.cmd"
    if (Test-Path -LiteralPath $srss) {
        $steps += @{ Name = "rig program: rdcusrss.exe"; Run = {
            return (Invoke-RigProgram $srss $env:RDCU_MSVC6 (Join-Path $work "rdcusrss\x86")) }.GetNewClosure() }
    } elseif ($RunStep -le 0) {
        Write-Host "note: tests\guests\winwdm\build-rdcusrss.cmd is not in this tree (it arrives with class batch 14); rdcusrss.exe is not built"
    }
    $hit = Join-Path $Root "tests\guests\winwdm\build-rdcuhit.cmd"
    if (Test-Path -LiteralPath $hit) {
        $steps += @{ Name = "rig programs: rdcuhit.exe and rdcuh16.com"; Run = {
            $nasm = if ($env:RDCU_NASM) { $env:RDCU_NASM } else { Join-Path $Root "tools\nasm" }
            $o = Join-Path $work "rdcuhit\x86"
            $code = Invoke-RigProgram $hit $env:RDCU_MSVC6 $o $nasm
            if ($code -ne 0 -or $ListSuites) { return $code }
            $text = "rdcuhit.exe and rdcuh16.com: tests/guests/winwdm/build-rdcuhit.cmd; rdcusrss.exe: build-rdcusrss.cmd.`r`n"
            [System.IO.File]::WriteAllText((Join-Path $work "SOURCE.txt"), $text, (New-Object System.Text.ASCIIEncoding))
            return 0 }.GetNewClosure() }
    } elseif ($RunStep -le 0) {
        Write-Host "note: tests\guests\winwdm\build-rdcuhit.cmd is not in this tree (it arrives with the HID and serial input cases); rdcuhit.exe and rdcuh16.com are not built"
    }
    $steps += @(
        @{ Name = "image version check: storage front end and port driver"; Run = (Python-Step "check-image-version.py" @((Join-Path $work "msfe"))) },
        @{ Name = "image version check: UAS front end and port driver"; Run = (Python-Step "check-image-version.py" @((Join-Path $work "uasfe"))) }
    )
    $steps += @{ Name = "collect the images and write the manifest"; Run = { Collect-Images } }
    $steps += @{ Name = "DriverVer check: the staged INFs carry the build date and release version"; Run = { & (Script-Step "check-driverver.ps1" @("-Root", $Root, "-Date", $env:RDCU_DRIVERVER_DATE)) } }
}

# Suite-Steps returns consecutive rows in the slot of the original suite.
$steps = @(foreach ($entry in $steps) { $entry })

if ($ShowPlan -or ($RunStep -le 0 -and $Jobs -gt 1 -and -not $ListSuites)) {
    . (Join-Path $PSScriptRoot "stepsched.ps1")
}
if ($StepsFile -ne "") {
    $StepsFile = Get-WholePath $StepsFile
    $steps = @(& $StepsFile)
}

if ($Review) {
    $reviewSkipped = @($reviewModes.Keys | Where-Object { $reviewModes[$_] -eq "-NoMutants" } | Sort-Object)
    $reviewTouched = @($reviewModes.Keys | Where-Object { $reviewModes[$_] -eq "with altered copies" } | Sort-Object)
    Write-Host "Touched suites (with altered copies): $($reviewTouched -join ', ')"
    Write-Host "Suites skipping altered copies: $($reviewSkipped -join ', ')"
}

if ($ShowPlan) {
    $planKinds = @($steps | ForEach-Object { if ($StepsFile -ne "") { $_.Kind } else { Get-StepKind $_.Name } })
    $planDeps = Get-StepDeps $planKinds
    for ($i = 0; $i -lt $steps.Count; $i++) {
        $name = $steps[$i].Name
        if ($Review -and $name -like "host suite:*") {
            $mode = $steps[$i].Run.PSObject.Properties["ReviewMode"]
            $description = if ($null -ne $mode) { $mode.Value } else { "altered-copy behaviour unchanged" }
            $name += " ($reviewFamily, $description)"
        }
        Write-Host ("{0} {1} [{2}] {3} {4}" -f ($i + 1), $planKinds[$i], (@($planDeps[$i]) -join ","), (Get-StepWeight $steps[$i].Name), $name)
    }
    if ($Review) { Write-Host "REVIEW MODE: not the gate" }
    exit 0
}

if ($RunStep -gt 0) {
    # Render PowerShell records onto the same console stream as direct writes.
    # An error the step does not catch is written beside the capture
    # (<log>.err) for the build to end on, as a run one step after another does.
    if ($RunStep -gt $steps.Count) { Write-Host "build.ps1: -RunStep $RunStep is past the last step ($($steps.Count))"; exit 2 }
    if ($StepLog -eq "") { Write-Host "build.ps1: -RunStep needs -StepLog"; exit 2 }
    if (-not $env:RDCU_DRIVERVER_DATE) { $env:RDCU_DRIVERVER_DATE = Get-DriverVerDate }
    $script:stepCode = 0
    $stepError = $null
    try {
        # Whatever stream a record came on, it is rendered as the console would show it, one line feed to a line.
        & $steps[$RunStep - 1].Run *>&1 | ForEach-Object {
            if ($_ -is [int]) { $script:stepCode = $_ }
            else {
                $text = if ($_ -is [System.Management.Automation.InformationRecord]) { "$($_.MessageData)" }
                    elseif ($_ -is [System.Management.Automation.WarningRecord]) { "WARNING: $($_.Message)" }
                    elseif ($_ -is [System.Management.Automation.VerboseRecord]) { "VERBOSE: $($_.Message)" }
                    elseif ($_ -is [System.Management.Automation.DebugRecord]) { "DEBUG: $($_.Message)" }
                    elseif ($_ -is [string]) { $_ }
                    else { ($_ | Out-String).TrimEnd([char]13, [char]10) }
                [Console]::Out.WriteLine($text)
            }
        }
    } catch {
        $stepError = ($_ | Out-String).TrimEnd()
    }
    if ($null -ne $stepError) {
        [System.IO.File]::WriteAllText($StepLog + ".err", $stepError, [Console]::OutputEncoding)
        exit 1
    }
    exit [int]$script:stepCode
}

$savedTmp = $env:TMP
$savedTemp = $env:TEMP
$savedGitLocks = $env:GIT_OPTIONAL_LOCKS
$savedDriverVerDate = $env:RDCU_DRIVERVER_DATE
$savedReview = $env:RDCU_REVIEW
$savedReviewCompiler = $env:RDCU_REVIEW_COMPILER
$savedObjCache = $env:RDCU_OBJ_CACHE
$reviewMarker = $null
$runCache = $cacheLease = $null
try {
    if ($Review) {
        $env:RDCU_REVIEW = "1"
        $env:RDCU_REVIEW_COMPILER = $reviewFamily
        $env:GIT_OPTIONAL_LOCKS = "0"
    }
    if (-not $ListSuites) {
        # Scheduler fixtures have private output, like their private scratch.
        $cacheRoot = if ($StepsFile -ne "") { Split-Path -Parent $StepsFile } else { $Root }
        $outPath = Join-Path $cacheRoot "out"
        $cacheParent = Join-Path $outPath "obj-cache"
        foreach ($path in @($outPath, $cacheParent)) {
            $item = Get-Item -LiteralPath $path -Force -ErrorAction SilentlyContinue
            if ($item -and ($item.Attributes -band [IO.FileAttributes]::ReparsePoint)) {
                throw "Cannot use an object cache through a reparse point: $path"
            }
        }
        [void][IO.Directory]::CreateDirectory($cacheParent)
        $expired = [DateTime]::UtcNow.AddDays(-1)
        foreach ($dir in Get-ChildItem -LiteralPath $cacheParent -Directory -Force) {
            if ($dir.Name -notmatch '^[0-9a-f]{32}$' -or $dir.LastWriteTimeUtc -ge $expired -or
                ($dir.Attributes -band [IO.FileAttributes]::ReparsePoint)) { continue }
            $leasePath = Join-Path $dir.FullName "active.lock"
            $leaseItem = Get-Item -LiteralPath $leasePath -Force -ErrorAction SilentlyContinue
            if ($leaseItem -and ($leaseItem.Attributes -band [IO.FileAttributes]::ReparsePoint)) { continue }
            try {
                # An unusually long build can still own an expired folder.
                $lease = [IO.File]::Open($leasePath, [IO.FileMode]::OpenOrCreate,
                    [IO.FileAccess]::ReadWrite, [IO.FileShare]::None)
                $lease.Dispose()
                [IO.Directory]::Delete($dir.FullName, $true)
            } catch [IO.IOException], [UnauthorizedAccessException] { }
        }
        $runCache = Join-Path $cacheParent ([guid]::NewGuid().ToString("N"))
        [void][IO.Directory]::CreateDirectory($runCache)
        $cacheLease = [IO.File]::Open((Join-Path $runCache "active.lock"), [IO.FileMode]::CreateNew,
            [IO.FileAccess]::ReadWrite, [IO.FileShare]::None)
        $env:RDCU_OBJ_CACHE = $runCache
    }
    if (-not $ListSuites) {
        $tmpRoot = if ($StepsFile -ne "") {
            Join-Path (Split-Path -Parent $StepsFile) "build-tmp"
        } else {
            Join-Path $Root "out\build-tmp"
        }
        $tmp = Join-Path $tmpRoot ([guid]::NewGuid().ToString("N"))
        New-Item -ItemType Directory -Path $tmp | Out-Null
        $env:TMP = $tmp
        $env:TEMP = $tmp
        # Keep the date identical in the child builders, even across midnight.
        $env:RDCU_DRIVERVER_DATE = Get-DriverVerDate
    }
    if ($Jobs -gt 1 -and -not $ListSuites) {
        # Steps in processes of their own (scripts\stepsched.ps1). Each runs this
        # script again with -RunStep and a TMP of its own. Git only reads here.
        $env:GIT_OPTIONAL_LOCKS = "0"
        $schedulerDir = Join-Path $tmp "sched"
        if ($Review) {
            [void][IO.Directory]::CreateDirectory($schedulerDir)
            $reviewToken = [guid]::NewGuid().ToString("N")
            $reviewMarker = Join-Path $schedulerDir "review-worker"
            [IO.File]::WriteAllText($reviewMarker, $reviewToken)
        }
        $self = $PSCommandPath
        if ($StepTimes -ne "") { $StepTimes = Get-WholePath $StepTimes }
        $command = {
            param([int]$n, [string]$log)
            $a = @("-NoProfile", "-ExecutionPolicy", "Bypass", "-File", $self, "-RunStep", "$n",
                "-StepLog", $log, "-WdmFreeDir", $WdmFreeDir, "-WinWdmDir", $WinWdmDir, "-Jobs", "$Jobs")
            if ($StepsFile -ne "") { $a += @("-StepsFile", $StepsFile) }
            if ($TextRoot -ne "") { $a += @("-TextRoot", $TextRoot) }
            if ($NoImages) { $a += "-NoImages" }
            if ($AlterJobs -gt 0) { $a += @("-AlterJobs", "$AlterJobs") }
            # The step's own TMP and TEMP, in its environment from its first instruction.
            $stepTmp = Join-Path $tmp "s$n"
            New-Item -ItemType Directory -Force -Path $stepTmp | Out-Null
            $stepEnv = @{ TMP = $stepTmp; TEMP = $stepTmp; RDCU_OBJ_CACHE = $runCache }
            if ($Review) {
                $stepEnv.RDCU_REVIEW_WORKER = $reviewToken
                $stepEnv.RDCU_REVIEW_SKIP_MUTANTS = $reviewSkipped -join ';'
            }
            return @{ Exe = $PS; Args = $a; Env = $stepEnv }
        }.GetNewClosure()
        $names = @($steps | ForEach-Object { $_.Name })
        $kinds = @($steps | ForEach-Object { if ($StepsFile -ne "") { $_.Kind } else { Get-StepKind $_.Name } })
        $weights = [int[]]@($names | ForEach-Object { Get-StepWeight $_ })
        $inline = New-Object System.Collections.Generic.List[object]
        for ($k = 0; $k -lt $steps.Count; $k++) { $inline.Add($(if ($kinds[$k] -eq "S") { $steps[$k].Run } else { $null })) }
        $failed = Invoke-StepsParallel -Names $names -Deps (Get-StepDeps $kinds) -Jobs $Jobs -Command $command `
            -Inline $inline.ToArray() -Priority $weights -WorkDir $schedulerDir -TimesFile $StepTimes
    } else {
        $failed = Invoke-Steps $steps
    }
} finally {
    $env:GIT_OPTIONAL_LOCKS = $savedGitLocks
    $env:RDCU_OBJ_CACHE = $savedObjCache
    $env:TMP = $savedTmp
    $env:TEMP = $savedTemp
    $env:RDCU_DRIVERVER_DATE = $savedDriverVerDate
    if ($null -ne $cacheLease) { $cacheLease.Dispose() }
    if ($runCache -and [IO.Directory]::Exists($runCache)) {
        [IO.Directory]::Delete($runCache, $true)
    }
    if ($Review) {
        $env:RDCU_REVIEW = $savedReview
        $env:RDCU_REVIEW_COMPILER = $savedReviewCompiler
        if ($reviewMarker -and [IO.File]::Exists($reviewMarker)) { [IO.File]::Delete($reviewMarker) }
    }
}
if ($ListSuites) { exit 0 }
Write-Host ""
if ($Review) { Write-Host "REVIEW MODE: not the gate" }
if ($failed -ne 0) {
    Write-Host "BUILD FAILED at step $failed of $($steps.Count)"
    exit 1
}
if ($Review) { Write-Host "REVIEW OK: $($steps.Count) steps" }
else { Write-Host "BUILD OK: $($steps.Count) steps" }
exit 0
