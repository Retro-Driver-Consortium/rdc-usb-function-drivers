# test-hostrun.ps1 - the cases of Invoke-HostTestImage (host-test-manifest.ps1,
# beside this script), on stand-in programs of the system, no compiler: with no
# time given it is the plain call; with -RdcuTimeoutSec the exit code and the output
# of a program that ends are given, standard error before standard output; a
# program that runs past its time is killed, alone, with the exit code
# $HostTestTimedOutCode and a "TIMED OUT" line last; the
# program runs in the caller's current folder; arguments reach it as written.
# Also checks the suite runner in altpar.ps1, including its retained output.
#
#   powershell -NoProfile -ExecutionPolicy Bypass -File <folder>\test-hostrun.ps1
#
# Exit 0 when every case behaved as expected; 1 otherwise.
#
# Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.

$ErrorActionPreference = "Stop"
Set-StrictMode -Version 2.0
. (Join-Path $PSScriptRoot "host-test-manifest.ps1")
. (Join-Path $PSScriptRoot "altpar.ps1")
# The stand-ins carry no manifest; the manifest check has its own test.
function Assert-HostTestManifest([string]$Image) { }

$script:cases = 0
$script:failed = 0
function Check([string]$Name, [bool]$Ok) {
    $script:cases++
    if ($Ok) { Write-Host "ok: $Name" } else { Write-Host "FAIL: $Name"; $script:failed++ }
}

$sys = Join-Path $env:SystemRoot "System32"
$cmd = Join-Path $sys "cmd.exe"
$ps = Join-Path $sys "WindowsPowerShell\v1.0\powershell.exe"
$work = Join-Path ([System.IO.Path]::GetTempPath()) ("hostrun-" + [Guid]::NewGuid().ToString("N"))
New-Item -ItemType Directory -Force -Path $work | Out-Null
$here = Get-Location
$sibling = $null
try {
    Set-Location -LiteralPath $work
    # The plain call, as ever.
    $text = @(Invoke-HostTestImage $cmd /d /c "echo seen&exit 3")
    Check "no time: the plain call gives the exit code" ($LASTEXITCODE -eq 3)
    Check "no time: the plain call gives the output" (@($text | Where-Object { "$_" -eq "seen" }).Count -eq 1)

    # A program that ends in time.
    $text = @(Invoke-HostTestImage $cmd -RdcuTimeoutSec 60 /d /c "echo seen&exit 3")
    Check "a program that ends gives its exit code" ($LASTEXITCODE -eq 3)
    Check "a program that ends gives its output" (@($text | Where-Object { $_ -eq "seen" }).Count -eq 1)
    Check "no timed out line for a program that ends" (@($text | Where-Object { $_ -match "TIMED OUT" }).Count -eq 0)
    $text = @(Invoke-HostTestImage $cmd -RdcuTimeoutSec 60 /d /c "echo oops 1>&2&echo summary")
    Check "standard error comes before standard output" ($text.Count -ge 2 -and ($text[0] -replace '\s+$', '') -eq "oops" -and $text[$text.Count - 1] -eq "summary")

    # The caller's folder and the arguments.
    Set-Location -LiteralPath $work
    $text = @(Invoke-HostTestImage $cmd -RdcuTimeoutSec 60 /d /c "cd")
    Check "the program runs in the caller's current folder" ($text.Count -eq 1 -and $text[0] -eq $work)
    Set-Content -LiteralPath (Join-Path $work "args.ps1") -Value '$args.Count; $args[0]' -Encoding ASCII
    $text = @(Invoke-HostTestImage $ps -RdcuTimeoutSec 60 -NoProfile -NonInteractive -ExecutionPolicy Bypass -File (Join-Path $work "args.ps1") "a b" c)
    Check "an argument with a space reaches the program whole" ($text.Count -eq 2 -and $text[0] -eq "2" -and $text[1] -eq "a b")
    Set-Location -LiteralPath $here
    Check "a path ending in a backslash is quoted as the runtime reads it" ((ConvertTo-HostTestArgument 'C:\a b\') -eq '"C:\a b\\"' -and (ConvertTo-HostTestArgument 'x"y') -eq '"x\"y"' -and (ConvertTo-HostTestArgument 'plain') -eq 'plain' -and (ConvertTo-HostTestArgument '') -eq '""')

    # A program past its time, with a sibling that must live.
    $sleep = Join-Path $work "sleep.ps1"
    Set-Content -LiteralPath $sleep -Encoding ASCII -Value 'param([int]$Seconds) Start-Sleep -Seconds $Seconds'
    $sleepArgs = @("-NoProfile", "-ExecutionPolicy", "Bypass", "-File", $sleep)
    $sibling = Start-Process -FilePath $ps -ArgumentList ($sleepArgs + @("60")) -PassThru -WindowStyle Hidden
    $hang = Join-Path $work "hang.ps1"
    Set-Content -LiteralPath $hang -Encoding ASCII -Value @'
param($Sleep)
"partial"
"before-hang"
[Console]::Error.WriteLine("before-error")
& (Get-Process -Id $PID).Path -NoProfile -ExecutionPolicy Bypass -File $Sleep 60
'@
    $hangArgs = @("-NoProfile", "-ExecutionPolicy", "Bypass", "-File", $hang, $sleep)
    $clock = [System.Diagnostics.Stopwatch]::StartNew()
    $text = @(Invoke-HostTestImage $ps -RdcuTimeoutSec 4 @hangArgs)
    $clock.Stop()
    Check "a program past its time ends with the timed out code" ($LASTEXITCODE -eq $HostTestTimedOutCode -and $HostTestTimedOutCode -lt 0)
    Check "the kill comes at the time, not at the program's end" ($clock.Elapsed.TotalSeconds -lt 60)
    Check "a killed program leaves a TIMED OUT line last" ($text.Count -gt 0 -and $text[$text.Count - 1] -match "^TIMED OUT after 4 seconds: ")
    Check "the killed program's partial output is kept" (@($text | Where-Object { $_ -eq "partial" }).Count -eq 1)
    Check "the kill leaves another program alone" (-not $sibling.HasExited)

    # Keep the stand-in and its output files in the work folder.
    $standIn = Join-Path $work "cmd.exe"
    Copy-Item -LiteralPath $cmd -Destination $standIn
    $run = Invoke-BoundedHostProgram $standIn @("/d", "/c", "echo finished&exit 7") 10 -OutputBase $standIn
    Check "bounded runner returns the exit code and output" ($run.Code -eq 7 -and -not $run.TimedOut -and $run.Text -contains "finished")
    $firstOutput = $run.Out
    $clock.Restart()
    $run = Invoke-BoundedHostProgram $ps $hangArgs 2 -OutputBase (Join-Path $work "hang")
    $clock.Stop()
    Check "bounded runner reports a stopped timeout" ($run.TimedOut -and $run.Code -eq -2 -and $run.Stopped -and $clock.Elapsed.TotalSeconds -lt 10)
    Check "bounded runner keeps partial stdout and stderr" ((Get-Content -LiteralPath $run.Out) -contains "before-hang" -and (Get-Content -LiteralPath $run.Err) -match "^before-error")
    Check "bounded runner leaves the sibling alive" (-not $sibling.HasExited)

    Check "each invocation keeps its own output" ($run.Out -ne $firstOutput -and
        (Get-Content -LiteralPath $firstOutput) -contains "finished")
    $root = Join-Path $work "root.ps1"
    Set-Content -LiteralPath $root -Encoding ASCII -Value @'
param($Child, $Seconds)
$p = Start-Process -FilePath (Get-Process -Id $PID).Path -ArgumentList "-NoProfile", "-ExecutionPolicy",
    "Bypass", "-File", ('"' + $Child + '"'), $Seconds -PassThru -WindowStyle Hidden
$p.Id
exit 0
'@
    $fixtureArgs = @("-NoProfile", "-ExecutionPolicy", "Bypass", "-File", $root, $sleep)
    $run = Invoke-BoundedHostProgram $ps ($fixtureArgs + "2") 30 -OutputBase (Join-Path $work "short-descendant")
    Check "a descendant that ends within the grace leaves a successful run" (
        $run.Code -eq 0 -and -not $run.Leftover -and -not $run.TimedOut -and $run.Stopped)
    $run = Invoke-BoundedHostProgram $ps ($fixtureArgs + "60") 30 -OutputBase (Join-Path $work "descendant")
    Check "zero exit with a live descendant fails the run" ($run.Code -ne 0 -and $run.Leftover -and -not $run.TimedOut)
    $childId = @($run.Text | Where-Object { $_ -match '^\d+$' })
    $childEnded = $false
    if ($childId.Count -eq 1) {
        $childProcess = Get-Process -Id ([int]$childId[0]) -ErrorAction SilentlyContinue
        try { $childEnded = $null -eq $childProcess -or $childProcess.WaitForExit(1000) }
        finally { if ($null -ne $childProcess) { $childProcess.Dispose() } }
    }
    Check "the descendant is stopped" ($run.Stopped -and $childEnded)

    $run = Invoke-BoundedHostProgram $ps ($fixtureArgs + "60") 6 -OutputBase (Join-Path $work "deadline-descendant")
    Check "the deadline ends the descendant grace early" (
        $run.Code -ne 0 -and $run.Leftover -and $run.TimedOut -and $run.Stopped)

    $toolTimeout = $env:RDCU_TOOL_TIMEOUT_SEC
    $nestedTimeout = $env:RDCU_NESTED_TIMEOUT_SEC
    $nested = Join-Path $work "nested.ps1"
    Set-Content -LiteralPath $nested -Encoding ASCII -Value 'param($Out) Start-Sleep -Seconds 2; "nested ran"; exit 7'
    try {
        $env:RDCU_TOOL_TIMEOUT_SEC = "1"
        $env:RDCU_NESTED_TIMEOUT_SEC = "30"
        $text = @(Invoke-HostNestedSuite $nested @{ Out = (Join-Path $work "nested") })
        Check "a nested suite has its own deadline and reports its exit" (
            $LASTEXITCODE -eq 7 -and $text -contains "nested ran")
    } finally {
        $env:RDCU_TOOL_TIMEOUT_SEC = $toolTimeout
        $env:RDCU_NESTED_TIMEOUT_SEC = $nestedTimeout
    }

    # The longer time wins when the program takes a few seconds.
    $text = @(Invoke-HostTestImage $ps -RdcuTimeoutSec 30 @sleepArgs 2)
    Check "a program that takes a few seconds ends in a long time" ($LASTEXITCODE -eq 0)
} finally {
    Set-Location -LiteralPath $here
    if ($sibling -ne $null -and -not $sibling.HasExited) { try { $sibling.Kill() } catch { } }
    Remove-Item -LiteralPath $work -Recurse -Force -ErrorAction SilentlyContinue
}
Write-Host ("test-hostrun: {0} cases, {1} failed" -f $script:cases, $script:failed)
if ($script:failed -ne 0) { exit 1 }
exit 0
