# test-testcache.ps1 - the cases of testcache.ps1 (beside this script), on files
# of their own and a stand-in toolchain: a test program whose inputs
# are unchanged is reused; a changed header it includes (its own, or a system
# header found through INCLUDE, that of this process or that of the compiler's
# own environment), a changed library in LIB or under lib386, a changed file
# beside the compiler or in a toolchain folder, a changed command line, the
# force switch and RDCU_REBUILD=1 each make it build again; an #include of a
# macro is never reused; a stamp is written only after a build that made the
# image. Also: a header reached through an included file of any name, or found
# in an enclosing file's folder, is stamped; a preprocessor line not read with
# confidence, a response file, a forced include only named in compiler
# options, or FORCE gives no stamp. A forced include that the caller names
# directly is stamped with its dependencies;
# toolchain bytes replaced with their length and time kept are seen; an image
# or log not the one the stamp was written for is not reused; the stamp is
# written whole; the image's lock keeps out another runner until the stamp.
# With WATCOM set, also exercise object reuse with real compilations.
#
#   powershell -NoProfile -ExecutionPolicy Bypass -File <folder>\test-testcache.ps1
#       [-WorkDir <dir>]
#
# RDCU_REBUILD, INCLUDE, LIB, WATCOM and the variables that steer the compiler
# are cleared by the cases themselves, whatever the caller's environment holds,
# and put back at the end. Exit 0 when every case behaved as expected; 1
# otherwise.

param([string]$WorkDir = "")

$ErrorActionPreference = "Stop"
Set-StrictMode -Version 2.0
. (Join-Path $PSScriptRoot "testcache.ps1")
. (Join-Path $PSScriptRoot "altpar.ps1")
if ($WorkDir -eq "") { $WorkDir = [System.IO.Path]::GetTempPath() }
$cd = Join-Path $WorkDir ("rdcu-testcache-" + [guid]::NewGuid().ToString("N"))
New-Item -ItemType Directory -Path $cd | Out-Null
$cleared = @("RDCU_REBUILD", "INCLUDE", "LIB", "WATCOM", "CL", "_CL_", "LINK", "WCL", "WCL386", "WCC", "WCC386", "WLINK", "FORCE")
$saved = @{}
foreach ($n in $cleared) {
    $saved[$n] = [System.Environment]::GetEnvironmentVariable($n)
    [System.Environment]::SetEnvironmentVariable($n, $null)
}
$tc = Join-Path $PSScriptRoot "testcache.ps1"
$ps = (Get-Process -Id $PID).Path
$script:failed = 0
$script:cases = 0
function Report([string]$What, [bool]$Ok) {
    $script:cases++
    if ($Ok) { Write-Host "ok: $What" } else { Write-Host "FAILED: $What"; $script:failed++ }
}
function Write-Ascii([string]$Path, [string]$Text) {
    New-Item -ItemType Directory -Force -Path (Split-Path -Parent $Path) | Out-Null
    [System.IO.File]::WriteAllBytes($Path, [System.Text.Encoding]::ASCII.GetBytes($Text))
}
function Test-Changes([string]$What, [string]$Path, [string]$Text, [scriptblock]$Stamp) {
    # The stamp $Stamp gives is another once $Path holds $Text.
    $before = & $Stamp
    $old = [System.IO.File]::ReadAllBytes($Path)
    Write-Ascii $Path $Text
    $after = & $Stamp
    [System.IO.File]::WriteAllBytes($Path, $old)
    Report $What (($before -ne "") -and ($after -ne "") -and ($before -ne $after) -and ((& $Stamp) -eq $before))
}
try {
    $faultLog = Join-Path $cd "compiler.log"
    foreach ($fault in @("C1900", "C1001")) {
        Write-Ascii $faultLog "fatal error $fault`: planted compiler fault"
        Report "$fault is a compiler fault" ((Test-CompilerFault $faultLog) -and (Get-CompilerFault $faultLog) -eq $fault)
    }
    Write-Ascii $faultLog "error C2143: syntax error"
    Report "an ordinary source error is not a compiler fault" (-not (Test-CompilerFault $faultLog))
    Report "a missing build log is not a compiler fault" (-not (Test-CompilerFault (Join-Path $cd "absent.log")))
    $compile = @(Get-Content -LiteralPath (Join-Path $PSScriptRoot "test-contract.ps1") | Where-Object { $_ -match 'if \(-not \$reuse\).*Invoke-HostTestCl ' })
    if ($compile.Count -ne 1) { throw "the contract suite's compile clause was not found once" }
    $compile = [scriptblock]::Create($compile[0])
    $reuse = $false
    $i = @()
    $srcs = @()
    $exe = Join-Path $cd "standin.exe"
    $Dir = $cd
    $log = $faultLog
    function Invoke-HostTestCl {
        $script:compilerCalls++
        if ($script:compilerCalls -eq 1 -or $script:secondFault) {
            "fatal error $script:diagnostic`: planted"
            $global:LASTEXITCODE = 1
        } else { $global:LASTEXITCODE = 0 }
    }
    try {
        foreach ($diagnostic in @("C1900", "C1001", "C2143")) {
            $script:diagnostic = $diagnostic
            $script:compilerCalls = 0
            $script:secondFault = $false
            . $compile
            $expected = if ($diagnostic -eq "C2143") { 1 } else { 2 }
            $exit = if ($diagnostic -eq "C2143") { 1 } else { 0 }
            Report "$diagnostic has the expected repeat count and exit" ($script:compilerCalls -eq $expected -and $built -eq $exit)
        }
        $script:diagnostic = "C1900"
        $script:compilerCalls = 0
        $script:secondFault = $true
        . $compile
        Report "a second compiler fault fails without a third compile" ($script:compilerCalls -eq 2 -and $built -eq 1)
    } finally { Remove-Item -LiteralPath Function:Invoke-HostTestCl }
    $src = Join-Path $cd "src"
    $kit = Join-Path $cd "kit"
    $ch = Join-Path $src "dep.h"
    $cs = Join-Path $src "prog.c"
    $ce = Join-Path $src "prog.exe"
    $cc = Join-Path $kit "bin\cc.exe"
    Write-Ascii $ch "#define DEP 1`r`n"
    Write-Ascii $cs "#include `"dep.h`"`r`n#include <sys.h>`r`nint main(void) { return DEP + SYS; }`r`n"
    Write-Ascii $ce "image"
    Write-Ascii $cc "compiler"
    Write-Ascii (Join-Path $kit "bin\c2.dll") "pass two"
    Write-Ascii (Join-Path $kit "bin\cc.cfg") "-opt 1"
    Write-Ascii (Join-Path $kit "extra\helper.dll") "helper 1"
    Write-Ascii (Join-Path $kit "inc\sys.h") "#define SYS 1`r`n"
    Write-Ascii (Join-Path $kit "inc2\sys.h") "#define SYS 2`r`n"
    Write-Ascii (Join-Path $kit "lib\libc.lib") "library 1"
    $kenv = @{ INCLUDE = (Join-Path $kit "inc"); LIB = (Join-Path $kit "lib") }
    $stampOf = { Get-TestStamp $cc @($cs) @() "-W3" -ToolDirs @(Join-Path $kit "extra") -Environment $kenv }

    $s1 = & $stampOf
    $kitState = Get-TestKitState $cc -ToolDirs @(Join-Path $kit "extra") -Environment $kenv
    Report "a shared kit snapshot gives the same stamp" (
        (Get-TestStamp $cc @($cs) @() "-W3" -Kit $kitState) -ceq $s1)
    Set-TestStamp $ce $s1 ([DateTime]::UtcNow.AddMinutes(-1)) 0
    Report "a test program whose inputs are unchanged is reused" ((Test-TestReuse $ce $s1) -and (Test-Path -LiteralPath $ce))
    Test-Changes "a test program is built again when a header it includes changes" $ch "#define DEP 2`r`n" $stampOf
    Report "a test program is built again when its command line changes" ((Get-TestStamp $cc @($cs) @() "-W4" -ToolDirs @(Join-Path $kit "extra") -Environment $kenv) -ne $s1)
    Report "a test program is built again when the force switch is given" (-not (Test-TestReuse $ce $s1 -Rebuild))
    Write-Ascii $ce "image"
    Set-TestStamp $ce $s1 ([DateTime]::UtcNow.AddMinutes(-1)) 0
    $env:RDCU_REBUILD = "1"
    $forced = -not (Test-TestReuse $ce $s1)
    $env:RDCU_REBUILD = $null
    Report "a test program is built again when RDCU_REBUILD=1 is in the environment" $forced

    # The system headers, through the compiler's environment and through this process's.
    Test-Changes "a test program is built again when a system header it includes through INCLUDE changes" (Join-Path $kit "inc\sys.h") "#define SYS 3`r`n" $stampOf
    $env:INCLUDE = Join-Path $kit "inc"
    $plain = { Get-TestStamp $cc @($cs) @() "-W3" }
    Test-Changes "a test program is built again when a system header found through this process's INCLUDE changes" (Join-Path $kit "inc\sys.h") "#define SYS 4`r`n" $plain
    $env:INCLUDE = Join-Path $kit "inc2"
    $env2 = @{ INCLUDE = (Join-Path $kit "inc"); LIB = (Join-Path $kit "lib") }
    Test-Changes "the compiler's own environment is stamped, not this process's: its INCLUDE's header counts" (Join-Path $kit "inc\sys.h") "#define SYS 5`r`n" { Get-TestStamp $cc @($cs) @() "-W3" -Environment $env2 }
    $c1 = Get-TestStamp $cc @($cs) @() "-W3" -Environment @{ INCLUDE = (Join-Path $kit "inc") }
    $c2 = Get-TestStamp $cc @($cs) @() "-W3" -Environment @{ INCLUDE = (Join-Path $kit "inc2") }
    Report "the compiler's own INCLUDE, not this process's, selects the system header that is stamped" ($c1 -ne $c2)
    $env:INCLUDE = $null

    # The libraries and the toolchain.
    Test-Changes "a test program is built again when a library in LIB changes" (Join-Path $kit "lib\libc.lib") "library 2" $stampOf
    Test-Changes "a test program is built again when the compiler's image changes" $cc "compiler 2" $stampOf
    Test-Changes "a test program is built again when a pass beside the compiler changes" (Join-Path $kit "bin\c2.dll") "pass 2" $stampOf
    Test-Changes "a test program is built again when a configuration file beside the compiler changes" (Join-Path $kit "bin\cc.cfg") "-opt 2" $stampOf
    Test-Changes "a test program is built again when a file of a toolchain folder given changes" (Join-Path $kit "extra\helper.dll") "helper 2" $stampOf
    $before = & $stampOf
    Write-Ascii (Join-Path $kit "bin\new.dll") "new"
    $after = & $stampOf
    Remove-Item -LiteralPath (Join-Path $kit "bin\new.dll")
    Report "a test program is built again when a file is added beside the compiler" ($before -ne $after)
    $ow = Join-Path $cd "watcom"
    $wcl = Join-Path $ow "binnt\wcl386.exe"
    Write-Ascii $wcl "wcl386"
    Write-Ascii (Join-Path $ow "binw\wlsystem.lnk") "system begin nt"
    Write-Ascii (Join-Path $ow "lib386\nt\clib3r.lib") "clib 1"
    $owStamp = { Get-TestStamp $wcl @($cs) @() "-zq" -Environment @{ WATCOM = $ow; INCLUDE = (Join-Path $kit "inc") } }
    Test-Changes "an Open Watcom test program is built again when a library under lib386 changes" (Join-Path $ow "lib386\nt\clib3r.lib") "clib 2" $owStamp
    Test-Changes "an Open Watcom test program is built again when its linker's system file in binw changes" (Join-Path $ow "binw\wlsystem.lnk") "system begin nt 2" $owStamp

    # An #include of a macro.
    $cm = Join-Path $src "macro.c"
    Write-Ascii $cm "#define HDR `"dep.h`"`r`n#include HDR`r`nint main(void) { return DEP; }`r`n"
    $sm = Get-TestStamp $cc @($cm) @() "-W3" -Environment $kenv
    $me = Join-Path $src "macro.exe"
    Write-Ascii $me "image"
    Set-TestStamp $me $sm ([DateTime]::UtcNow.AddMinutes(-1)) 0
    Report "a test program that includes a macro is never reused, and gets no stamp" (($sm -eq "") -and -not (Test-Path -LiteralPath "$me.stamp") -and -not (Test-TestReuse $me $sm))

    # The stamp only after a build that made the image.
    Write-Ascii $ce "old image"
    (Get-Item -LiteralPath $ce).LastWriteTimeUtc = [DateTime]::UtcNow.AddHours(-1)
    $since = [DateTime]::UtcNow
    Set-TestStamp $ce $s1 $since 0
    Report "an older image that a build did not replace is not built by it, and gets no stamp" (-not (Test-TestBuilt $ce $since 0) -and -not (Test-Path -LiteralPath "$ce.stamp"))
    $since = [DateTime]::UtcNow.AddSeconds(-5)
    Write-Ascii $ce "new image"
    Set-TestStamp $ce $s1 $since 2
    Report "an image from a build that failed gets no stamp" (-not (Test-TestBuilt $ce $since 2) -and -not (Test-Path -LiteralPath "$ce.stamp"))
    Set-TestStamp $ce $s1 $since 0
    Report "an image from a build that succeeded gets its stamp" ((Test-TestBuilt $ce $since 0) -and (Test-Path -LiteralPath "$ce.stamp") -and (Test-TestReuse $ce $s1))

    # Includes followed whatever the included file's name, through every file in turn.
    $cx = Join-Path $src "chain.c"
    Write-Ascii $cx "#include `"defs.inl`"`r`nint main(void) { return CFG; }`r`n"
    Write-Ascii (Join-Path $src "defs.inl") "#include `"config.h`"`r`n"
    Write-Ascii (Join-Path $src "config.h") "#define CFG 1`r`n"
    $chainOf = { Get-TestStamp $cc @($cx) @() "-W3" -Environment $kenv }
    Test-Changes "a header reached through an included file of another name (.inl) is stamped" (Join-Path $src "config.h") "#define CFG 2`r`n" $chainOf
    Write-Ascii (Join-Path $src "defs.inl") "#define H `"config.h`"`r`n#include H`r`n"
    Report "an include of a macro inside an included file of another name gives no stamp" ((& $chainOf) -eq "")
    Write-Ascii (Join-Path $src "defs.inl") "#include `"config.h`"`r`n"
    # A preprocessor line not read with confidence gives no stamp; a line splice is joined.
    $cq = Join-Path $src "odd.c"
    foreach ($form in @("#/**/include `"config.h`"", "# /* x */ include `"config.h`"", "#include /* x */ `"config.h`"",
            "??=include `"config.h`"", "%:include `"config.h`"", "#import `"config.h`"", "#include_next <config.h>",
            "#pragma include_alias(`"a.h`", `"config.h`")", "#/* open`r`n*/include `"config.h`"")) {
        Write-Ascii $cq "$form`r`nint main(void) { return 0; }`r`n"
        Report "a line read without confidence as an include gives no stamp: $($form -replace "`r`n", ' ')" ((Get-TestStamp $cc @($cq) @() "-W3" -Environment $kenv) -eq "")
    }
    Write-Ascii $cq "#\`r`ninclude `"config.h`"`r`nint main(void) { return CFG; }`r`n"
    Test-Changes "an include split by a line splice is followed" (Join-Path $src "config.h") "#define CFG 3`r`n" { Get-TestStamp $cc @($cq) @() "-W3" -Environment $kenv }
    # MSVC looks for a quoted include in the folders of the files that enclose its includer.
    Write-Ascii (Join-Path $src "outer.c") "#include `"sub\a.h`"`r`nint main(void) { return B; }`r`n"
    Write-Ascii (Join-Path $src "sub\a.h") "#include `"b.h`"`r`n"
    Write-Ascii (Join-Path $src "b.h") "#define B 1`r`n"
    Test-Changes "a quoted include found in an enclosing file's folder is stamped" (Join-Path $src "b.h") "#define B 2`r`n" { Get-TestStamp $cc @(Join-Path $src "outer.c") @() "-W3" -Environment $kenv }

    # A caller that names the forced include directly can stamp it.
    $forcedHeader = Join-Path $src "forced.h"
    Write-Ascii $forcedHeader "#include `"forced-dep.h`"`r`n"
    $forcedDep = Join-Path $src "forced-dep.h"
    Write-Ascii $forcedDep "#define FORCE_DEP 1`r`n"
    $forcedStamp = { Get-TestStamp $cc @($cs) @() "-W3" -Environment $kenv -ForcedInclude $forcedHeader }
    Test-Changes "a change to a named forced include changes the stamp" $forcedHeader "#include `"forced-dep.h`"`r`n#define FORCE_HEADER 1`r`n" $forcedStamp
    Test-Changes "a change to a named forced include dependency changes the stamp" $forcedDep "#define FORCE_DEP 2`r`n" $forcedStamp

    # A file named only inside an option gives no stamp.
    Report "a response file on the command line gives no stamp" ((Get-TestStamp $cc @($cs) @() "-W3 @opts.rsp" -Environment $kenv) -eq "")
    Report "a forced include on the command line gives no stamp" ((Get-TestStamp $cc @($cs) @() "-W3 /FIforced.h" -Environment $kenv) -eq "")
    Report "a forced include in CL gives no stamp" ((Get-TestStamp $cc @($cs) @() "-W3" -Environment @{ INCLUDE = $kenv.INCLUDE; CL = "/FIforced.h" }) -eq "")
    Report "a response file in CL gives no stamp" ((Get-TestStamp $cc @($cs) @() "-W3" -Environment @{ INCLUDE = $kenv.INCLUDE; CL = "@opts.rsp" }) -eq "")
    Report "a forced include in WCL386 gives no stamp" ((Get-TestStamp $cc @($cs) @() "-W3" -Environment @{ INCLUDE = $kenv.INCLUDE; WCL386 = "-fi=forced.h" }) -eq "")
    Report "a FORCE variable gives no stamp" ((Get-TestStamp $cc @($cs) @() "-W3" -Environment @{ INCLUDE = $kenv.INCLUDE; FORCE = "forced.h" }) -eq "")
    $env:CL = "/FIforced.h"
    $clStamp = Get-TestStamp $cc @($cs) @() "-W3"
    $env:CL = $null
    Report "a forced include in this process's CL gives no stamp" ($clStamp -eq "")

    # Toolchain bytes replaced with the file's length and time kept are seen in the same process.
    $old = Join-Path $kit "bin\old.dll"
    Write-Ascii $old "old bytes"
    $t = [DateTime]::UtcNow.AddHours(-2)
    (Get-Item -LiteralPath $old).LastWriteTimeUtc = $t
    $b1 = & $stampOf
    Write-Ascii $old "new bytes"
    (Get-Item -LiteralPath $old).LastWriteTimeUtc = $t
    $b2 = & $stampOf
    Report "toolchain bytes replaced with the same length and time change the stamp in the same process" ($b1 -ne $b2)
    Remove-Item -LiteralPath $old

    # The image and log bound into the stamp.
    $s1 = & $stampOf
    $cl = Join-Path $src "prog.build.log"
    Write-Ascii $ce "image A"
    Write-Ascii $cl "log A"
    Set-TestStamp $ce $s1 ([DateTime]::UtcNow.AddMinutes(-1)) 0 $cl
    Write-Ascii $ce "image B"
    Report "an image that is not the one its stamp was written for is not reused" (-not (Test-TestReuse $ce $s1 $cl))
    Write-Ascii $ce "image A"
    Set-TestStamp $ce $s1 ([DateTime]::UtcNow.AddMinutes(-1)) 0 $cl
    Write-Ascii $cl "log B"
    Report "a log that is not the one its stamp was written for is not reused" (-not (Test-TestReuse $ce $s1 $cl))
    Write-Ascii $ce "image A"
    Write-Ascii $cl "log A"
    Set-TestStamp $ce $s1 ([DateTime]::UtcNow.AddMinutes(-1)) 0 $cl
    Report "the stamp is written whole: the image's and log's lines beside the inputs', no temporary left" `
        ((@([System.IO.File]::ReadAllLines("$ce.stamp")).Count -eq 3) -and (@(Get-ChildItem -LiteralPath $src | Where-Object { $_.Name -like "prog.exe.stamp.*.tmp" }).Count -eq 0) -and (Test-TestReuse $ce $s1 $cl))

    # The lock from the reuse check to the stamp: another runner waits for it.
    $le = Join-Path $src "locked.exe"
    $probe = "& { . '$tc'; if (Enter-TestLock '$le' 1) { exit 0 } else { exit 3 } }"
    [void](Test-TestReuse $le $s1)
    & $ps -NoProfile -Command $probe
    $held = $LASTEXITCODE
    Set-TestStamp $le $s1 ([DateTime]::UtcNow) 1
    & $ps -NoProfile -Command $probe
    $freed = $LASTEXITCODE
    Report "another runner cannot take an image's lock between the reuse check and the stamp, and can after" (($held -eq 3) -and ($freed -eq 0))
    Write-Ascii "$le.lock" "left"
    Report "a lock file nobody holds is taken" ((Enter-TestLock $le 2) -and ($null -eq (Exit-TestLock $le)))
    # With -Hold the lock stays until the test program has run: no other runner can put
    # another image in the place of the one built, or of the one checked for a reuse.
    $since = [DateTime]::UtcNow.AddSeconds(-5)
    [void](Test-TestReuse $le $s1)
    Write-Ascii $le "built image"
    Set-TestStamp $le $s1 $since 0 -Hold
    & $ps -NoProfile -Command $probe
    $heldBuilt = $LASTEXITCODE
    Exit-TestLock $le
    $reused = Test-TestReuse $le $s1 -Hold
    & $ps -NoProfile -Command $probe
    $heldReused = $LASTEXITCODE
    Exit-TestLock $le
    & $ps -NoProfile -Command $probe
    $freedRun = $LASTEXITCODE
    Report "with -Hold an image's lock is kept past the stamp and past a reuse until the run is over" `
        (($heldBuilt -eq 3) -and $reused -and ($heldReused -eq 3) -and ($freedRun -eq 0))
    # A stamp that cannot be read (here a folder in its place) throws from the reuse check,
    # and the lock is let go before the error leaves it.
    Remove-Item -LiteralPath "$le.stamp" -Force
    New-Item -ItemType Directory -Path "$le.stamp" | Out-Null
    $threw = $false
    try { [void](Test-TestReuse $le $s1 -Hold) } catch { $threw = $true }
    & $ps -NoProfile -Command $probe
    $freedThrow = $LASTEXITCODE
    Remove-Item -LiteralPath "$le.stamp" -Recurse -Force
    Report "a reuse check that throws on a stamp it cannot read lets the image's lock go" ($threw -and ($freedThrow -eq 0))
} finally {
    foreach ($n in $cleared) { [System.Environment]::SetEnvironmentVariable($n, $saved[$n]) }
    # The locks still held (a case that checked for a reuse and built nothing) let go first.
    foreach ($k in @($script:TestCacheLocks.Keys)) { $script:TestCacheLocks[$k].Dispose() }
    $script:TestCacheLocks.Clear()
    Remove-Item -LiteralPath $cd -Recurse -Force -ErrorAction SilentlyContinue
}
function Test-HostObjectReuse([string]$Fixture) {
    . (Join-Path $PSScriptRoot "host-test-manifest.ps1")
    $bin = Join-Path $env:WATCOM "binnt64"
    if (-not (Test-Path -LiteralPath (Join-Path $bin "wcl386.exe"))) {
        $bin = Join-Path $env:WATCOM "binnt"
    }
    $wcl = Join-Path $bin "wcl386.exe"
    $oldPath = $env:PATH
    $oldInclude = $env:INCLUDE
    $oldCache = $env:RDCU_OBJ_CACHE
    $cache = Join-Path $Fixture "cache"
    $lease = $null
    $main = Join-Path $Fixture "main.c"
    $helper = Join-Path $Fixture "helper.c"
    $header = Join-Path $Fixture "value.h"
    $compileCalls = [Collections.Generic.List[string]]::new()
    $linkCalls = [Collections.Generic.List[string]]::new()

    # Count invocations at the driver boundary and forward to the real tool.
    $start = ${function:Start-BoundedHostProgram}
    function Start-BoundedHostProgram {
        param([string]$Image, [string[]]$Arguments, [int]$Seconds, [string]$BinaryOutput,
            [string]$OutputBase, [string]$WorkDir, [hashtable]$Environment, [switch]$Merge)
        if ([IO.Path]::GetFileName($Image) -ieq "wcl386.exe") {
            if ($Arguments[0] -eq "-c") { $compileCalls.Add($Arguments[-1]) }
            else { $linkCalls.Add(($Arguments -join " ")) }
        }
        & $start @PSBoundParameters
    }

    function Build-Fixture([string]$Name, [int]$Expected, [string[]]$Extra = @(), [string[]]$Units = @($main, $helper)) {
        $dir = Join-Path $Fixture $Name
        [void][IO.Directory]::CreateDirectory($dir)
        $exe = Join-Path $dir "fixture.exe"
        $compileCalls.Clear()
        $linkCalls.Clear()
        $ErrorActionPreference = "Continue"
        $log = @(Invoke-HostTestWcl $exe -zq -w3 -bt=nt @("-i=$Fixture", "-i=$Fixture") @Extra "-fe=$exe" "-fo=$dir\" @Units 2>&1 | ForEach-Object { "$_" })
        $code = $LASTEXITCODE
        $ran = $false
        $said = @()
        if ($code -eq 0 -and (Test-Path -LiteralPath $exe)) {
            $said = @(Invoke-HostTestImage $exe -RdcuTimeoutSec 120)
            $ran = $LASTEXITCODE -eq $Expected
        }
        return @{ Code = $code; Ran = $ran; Log = $log; Compiles = @($compileCalls.ToArray());
            Said = $said; Links = $linkCalls.Count; Objects = @(Get-ChildItem -LiteralPath $cache -Filter "*.obj" -ErrorAction SilentlyContinue).Count }
    }

    try {
        $env:PATH = "$bin;$($env:WATCOM)\binw;$oldPath"
        $env:INCLUDE = "$($env:WATCOM)\h;$($env:WATCOM)\h\nt"
        Write-Ascii $main "int value(void); int main(void) { return value(); }`r`n"
        Write-Ascii $helper "#include <value.h>`r`nint value(void) { int unused; return VALUE; }`r`n"
        Write-Ascii $header "#define VALUE 3`r`n"

        $env:RDCU_OBJ_CACHE = $null
        $plain = Build-Fixture "plain" 3
        Report "Watcom without the cache uses the original build and runs" (
            $plain.Ran -and $plain.Links -eq 1 -and $plain.Compiles.Count -eq 0 -and
            -not (Test-Path -LiteralPath $cache))

        $env:RDCU_OBJ_CACHE = $cache
        $unleased = Build-Fixture "unleased" 3
        Report "a cache path without a lease uses the original build" (
            $unleased.Ran -and $unleased.Links -eq 1 -and $unleased.Compiles.Count -eq 0 -and
            -not (Test-Path -LiteralPath $cache))

        [void][IO.Directory]::CreateDirectory($cache)
        $leasePath = Join-Path $cache "active.lock"
        [IO.File]::WriteAllText($leasePath, "")
        $abandoned = Build-Fixture "abandoned" 3
        Report "an unlocked lease file uses the original build" (
            $abandoned.Ran -and $abandoned.Links -eq 1 -and $abandoned.Compiles.Count -eq 0 -and
            $abandoned.Objects -eq 0)

        $lease = [IO.File]::Open($leasePath, [IO.FileMode]::Open, [IO.FileAccess]::ReadWrite, [IO.FileShare]::None)
        $first = Build-Fixture "first" 3
        Report "Watcom compiles and caches both objects and their diagnostics" (
            $first.Ran -and $first.Compiles.Count -eq 2 -and $first.Objects -eq 2 -and
            @(Get-ChildItem -LiteralPath $cache -Filter "*.txt").Count -eq 2 -and
            ($first.Log -match "Warning.*unused"))

        Write-Ascii $main "int value(void); int main(void) { return value() + 1; }`r`n"
        $second = Build-Fixture "second" 4
        Report "changing the other source reuses the helper and replays its warning" (
            $second.Ran -and $second.Compiles.Count -eq 1 -and $second.Compiles[0] -eq $main -and
            $second.Objects -eq 3 -and ($second.Log -match "Warning.*unused"))

        Write-Ascii $header "#define VALUE 6`r`n"
        $changed = Build-Fixture "header" 7
        Report "changing a header invalidates only the source that includes it" (
            $changed.Ran -and $changed.Compiles.Count -eq 1 -and $changed.Compiles[0] -eq $helper -and
            $changed.Objects -eq 4)

        $options = Build-Fixture "options" 7 @("-ox")
        Report "changing an option invalidates both objects" (
            $options.Ran -and $options.Compiles.Count -eq 2 -and $options.Objects -eq 6)
        $hit = Build-Fixture "hit" 7 @("-ox")
        Report "an all-hit build only links and the program runs" (
            $hit.Ran -and $hit.Compiles.Count -eq 0 -and $hit.Links -eq 1 -and $hit.Objects -eq 6)

        Write-Ascii $helper "#error deliberate compile failure`r`n"
        $failed = Build-Fixture "failed" 0 @("-ox")
        Report "a failed compile returns nonzero without linking or publishing" (
            $failed.Code -ne 0 -and $failed.Compiles.Count -eq 1 -and $failed.Links -eq 0 -and
            $failed.Objects -eq 6 -and
            @(Get-ChildItem -LiteralPath $cache | Where-Object { $_.Name -ne "active.lock" }).Count -eq 12)

        # The dependency sets are identical, but the first file reached by
        # the preprocessor selects the value that the program returns.
        Write-Ascii $main "#ifndef SELECTED_SELECT`r`n#define SELECTED_SELECT 3`r`n#include `"helper.c`"`r`nint main(void) { return SELECTED_SELECT; }`r`n#endif`r`n"
        Write-Ascii $helper "#ifndef SELECTED_SELECT`r`n#define SELECTED_SELECT 4`r`n#include `"main.c`"`r`nint main(void) { return SELECTED_SELECT; }`r`n#endif`r`n"
        $cachedA = Build-Fixture "cycle-cache-a" 3 -Units @($main)
        $cachedB = Build-Fixture "cycle-cache-b" 4 -Units @($helper)
        $hitA = Build-Fixture "cycle-hit-a" 3 -Units @($main)
        $hitB = Build-Fixture "cycle-hit-b" 4 -Units @($helper)
        $env:RDCU_OBJ_CACHE = $null
        $plainA = Build-Fixture "cycle-plain-a" 3 -Units @($main)
        $plainB = Build-Fixture "cycle-plain-b" 4 -Units @($helper)
        Report "each translation unit in an include cycle builds and reuses its own object" (
            $cachedA.Ran -and $cachedB.Ran -and $hitA.Ran -and $hitB.Ran -and $plainA.Ran -and $plainB.Ran -and
            $cachedA.Compiles.Count -eq 1 -and $cachedB.Compiles.Count -eq 1 -and
            $hitA.Compiles.Count -eq 0 -and $hitB.Compiles.Count -eq 0 -and $cachedB.Objects -eq 8)

        $env:RDCU_OBJ_CACHE = $cache
        Write-Ascii $helper "/* before */ #include `"value.h`"`r`nint main(void) { return VALUE; }`r`n"
        Write-Ascii $header "#define VALUE 3`r`n"
        $tool = Join-Path $bin "wcc386.exe"
        $opaque = (Get-TestStamp $tool @($helper) @($Fixture) -ObjectStamp) -eq ""
        $hiddenA = Build-Fixture "hidden-a" 3 -Units @($helper)
        Write-Ascii $header "#define VALUE 4`r`n"
        $hiddenB = Build-Fixture "hidden-b" 4 -Units @($helper)
        $env:RDCU_OBJ_CACHE = $null
        $hiddenPlain = Build-Fixture "hidden-plain" 4 -Units @($helper)
        Report "an include hidden behind a comment gives no key and tracks a header change by rebuilding" (
            $opaque -and $hiddenA.Ran -and $hiddenB.Ran -and $hiddenPlain.Ran -and
            $hiddenA.Compiles.Count -eq 0 -and $hiddenB.Compiles.Count -eq 0 -and $hiddenB.Objects -eq 8)

        $env:RDCU_OBJ_CACHE = $cache
        Write-Ascii $helper ('#include <stdio.h>', '#include <value.h>',
            'int main(void) { puts(VALUE); return 0; }' -join [Environment]::NewLine)
        Write-Ascii $header '#define VALUE __TIME__'
        $clockA = Build-Fixture "clock-a" 0 -Units @($helper)
        Start-Sleep -Seconds 2
        $clockB = Build-Fixture "clock-b" 0 -Units @($helper)
        Report "Watcom compiles a fresh __TIME__ from a scanned header" (
            $clockA.Ran -and $clockB.Ran -and $clockA.Said.Count -eq 1 -and $clockB.Said.Count -eq 1 -and
            $clockA.Said[0] -cne $clockB.Said[0] -and $clockA.Objects -eq $clockB.Objects)
        foreach ($macro in @("__DATE__", "__TIMESTAMP__", "__TIME__")) {
            Write-Ascii $helper "const char *stamp = $macro;"
            Report "object keys decline source using $macro" (
                (Get-TestStamp $tool @($helper) @($Fixture) -ObjectStamp) -eq "")
        }

        foreach ($paste in @('#define JOIN_TIME(a, b) a ## b', '#define CLOCK __TI /* join */ ## ME__')) {
            Write-Ascii $helper $paste
            Report "object keys decline $paste" (
                (Get-TestStamp $tool @($helper) @($Fixture) -ObjectStamp) -eq "")
        }

        Write-Ascii $helper ('#include <value.h>', 'int main(void) { return VALUE; }' -join [Environment]::NewLine)
        Write-Ascii $header '#define VALUE 11'
        $beforeWait = Build-Fixture "before-wait" 11 -Units @($helper)
        $openLock = ${function:Open-HostTestObjectLock}
        $waitProbe = @{ Change = $true }
        function Open-HostTestObjectLock([string]$Path, [int]$WaitSeconds) {
            $handle = & $openLock $Path $WaitSeconds
            if ($null -ne $handle -and $waitProbe.Change) {
                $waitProbe.Change = $false
                Write-Ascii $header '#define VALUE 12'
            }
            return $handle
        }
        $afterWait = Build-Fixture "after-wait" 12 -Units @($helper)
        Report "a header change during the lock wait invalidates the pending hit" (
            $beforeWait.Ran -and $afterWait.Ran -and -not $waitProbe.Change -and $afterWait.Compiles.Count -eq 1)

        $kit = Get-TestKitState $tool -ObjectStamp
        foreach ($dll in Get-ChildItem -LiteralPath $bin -Force -File -Filter "*.dll") {
            Report "the object kit hashes $($dll.Name)" (
                $kit.Files[$dll.FullName.ToLowerInvariant()] -ceq (Get-FileHash -LiteralPath $dll.FullName).Hash.ToLowerInvariant())
        }
        Write-Ascii $helper "int main(void) { return 0; }`r`n"
        foreach ($name in @("WCC386", "WCC", "WCL386", "WCL", "WLINK", "FORCE", "CL", "_CL_", "LINK")) {
            $compilerEnv = @{}
            $compilerEnv[$name] = "-zq"
            Report "object keys decline $name options" (
                (Get-TestStamp $tool @($helper) @($Fixture) -Environment $compilerEnv -ObjectStamp) -eq "")
        }
    } finally {
        $env:PATH = $oldPath
        $env:INCLUDE = $oldInclude
        $env:RDCU_OBJ_CACHE = $oldCache
        if ($lease) { $lease.Dispose() }
        if ([IO.Directory]::Exists($Fixture)) { [IO.Directory]::Delete($Fixture, $true) }
    }
}

function Test-BuildObjectCache([string]$Fixture) {
    $parent = Join-Path $Fixture "out\obj-cache"
    $stale = Join-Path $parent ([guid]::NewGuid().ToString("N"))
    $active = Join-Path $parent ([guid]::NewGuid().ToString("N"))
    $recent = Join-Path $parent ([guid]::NewGuid().ToString("N"))
    $unrelated = Join-Path $parent "unrelated"
    foreach ($d in @($stale, $active, $recent, $unrelated)) { [void][IO.Directory]::CreateDirectory($d) }
    $lease = [IO.File]::Open((Join-Path $active "active.lock"), [IO.FileMode]::CreateNew,
        [IO.FileAccess]::ReadWrite, [IO.FileShare]::None)
    $before = $env:RDCU_OBJ_CACHE
    try {
        foreach ($d in @($stale, $active, $unrelated)) {
            [IO.Directory]::SetLastWriteTimeUtc($d, [DateTime]::UtcNow.AddDays(-2))
        }
        $steps = Join-Path $Fixture "steps.ps1"
        Write-Ascii $steps @'
@{ Name = "cache fixture"; Kind = "P"; Run = {
    if (-not [IO.Directory]::Exists($env:RDCU_OBJ_CACHE)) { return 1 }
    Write-Host ("cache=" + $env:RDCU_OBJ_CACHE)
    return 0
} }
'@
        $build = Join-Path $PSScriptRoot "build.ps1"
        $env:RDCU_OBJ_CACHE = $unrelated
        $seen = @()
        foreach ($jobs in @(1, 2)) {
            $log = @(& $ps -NoProfile -ExecutionPolicy Bypass -File $build -StepsFile $steps -Jobs $jobs)
            $ok = $LASTEXITCODE -eq 0
            $record = @($log | Where-Object { $_ -like "cache=*" })
            if ($record.Count -eq 1) { $seen += $record[0].Substring(6) }
            Report "build with $jobs worker slots gives its step a private cache and removes it" (
                $ok -and $record.Count -eq 1 -and (Split-Path -Parent $seen[-1]) -eq $parent -and
                $seen[-1] -ne $unrelated -and -not [IO.Directory]::Exists($seen[-1]))
        }
        Report "builds use distinct caches and prune only expired unused run folders" (
            $seen.Count -eq 2 -and $seen[0] -ne $seen[1] -and -not [IO.Directory]::Exists($stale) -and
            [IO.Directory]::Exists($active) -and [IO.Directory]::Exists($recent) -and [IO.Directory]::Exists($unrelated))
    } finally {
        $env:RDCU_OBJ_CACHE = $before
        try { $lease.Dispose() } finally { [IO.Directory]::Delete($Fixture, $true) }
    }
}

Test-BuildObjectCache (Join-Path $WorkDir ("rdcu-buildcache-" + [guid]::NewGuid().ToString("N")))
if ($env:WATCOM) {
    Test-HostObjectReuse (Join-Path $WorkDir ("rdcu-objcache-" + [guid]::NewGuid().ToString("N")))
} else {
    Write-Host "object reuse: NOT RUN (WATCOM)"
}
Write-Host ("test-testcache: {0} cases, {1} failed" -f $script:cases, $script:failed)
if ($script:failed -gt 0) { exit 1 }
exit 0
