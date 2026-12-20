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
$ping = Join-Path $sys "PING.EXE"
$ps = Join-Path $sys "WindowsPowerShell\v1.0\powershell.exe"
$mark = "1" + (Get-Random -Minimum 20 -Maximum 99)
$work = Join-Path ([System.IO.Path]::GetTempPath()) ("hostrun-" + [Guid]::NewGuid().ToString("N"))
New-Item -ItemType Directory -Force -Path $work | Out-Null
$here = Get-Location
$sibling = $null
try {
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
    $sibling = Start-Process -FilePath $ping -ArgumentList "-n", $mark, "127.0.0.1" -PassThru -WindowStyle Hidden
    $clock = [System.Diagnostics.Stopwatch]::StartNew()
    $text = @(Invoke-HostTestImage $cmd -RdcuTimeoutSec 4 /d /c "echo partial&$ping -n $mark 127.0.0.1")
    $clock.Stop()
    Check "a program past its time ends with the timed out code" ($LASTEXITCODE -eq $HostTestTimedOutCode -and $HostTestTimedOutCode -lt 0)
    Check "the kill comes at the time, not at the program's end" ($clock.Elapsed.TotalSeconds -lt 60)
    Check "a killed program leaves a TIMED OUT line last" ($text.Count -gt 0 -and $text[$text.Count - 1] -match "^TIMED OUT after 4 seconds: ")
    Check "the killed program's partial output is kept" (@($text | Where-Object { $_ -eq "partial" }).Count -eq 1)
    Check "the kill takes the program's child with it" (@(Get-CimInstance Win32_Process -Filter "Name='PING.EXE'" | Where-Object { $_.CommandLine -like "*-n $mark*" -and $_.ProcessId -ne $sibling.Id }).Count -eq 0)
    Check "the kill leaves another program alone" (-not $sibling.HasExited)

    # Keep the stand-in and its output files in the work folder. The ping
    # inherits the root's standard handles and keeps them until it is killed.
    $standIn = Join-Path $work "cmd.exe"
    Copy-Item -LiteralPath $cmd -Destination $standIn
    $run = Invoke-BoundedHostProgram $standIn @("/d", "/c", "echo finished&exit 7") 10
    Check "bounded runner returns the exit code and output" ($run.Code -eq 7 -and -not $run.TimedOut -and $run.Text -contains "finished")
    $clock.Restart()
    $run = Invoke-BoundedHostProgram $standIn @("/d", "/c", "echo before-hang&echo before-error 1>&2&$ping -n $mark 127.0.0.1") 2
    $clock.Stop()
    Check "bounded runner reports a stopped timeout" ($run.TimedOut -and $run.Code -eq -2 -and $run.Stopped -and $clock.Elapsed.TotalSeconds -lt 10)
    Check "bounded runner keeps partial stdout and stderr" ((Get-Content -LiteralPath $run.Out) -contains "before-hang" -and (Get-Content -LiteralPath $run.Err) -match "^before-error")
    Check "bounded runner ends the child holding the standard handles" (@(Get-CimInstance Win32_Process -Filter "Name='PING.EXE'" -OperationTimeoutSec 5 | Where-Object { $_.CommandLine -like "*-n $mark*" -and $_.ProcessId -ne $sibling.Id }).Count -eq 0)
    Check "bounded runner leaves the sibling alive" (-not $sibling.HasExited)

    # The longer time wins when the program takes a few seconds.
    $text = @(Invoke-HostTestImage $ping -RdcuTimeoutSec 30 -n 3 127.0.0.1)
    Check "a program that takes a few seconds ends in a long time" ($LASTEXITCODE -eq 0)
} finally {
    Set-Location -LiteralPath $here
    if ($sibling -ne $null -and -not $sibling.HasExited) { try { $sibling.Kill() } catch { } }
    Remove-Item -LiteralPath $work -Recurse -Force -ErrorAction SilentlyContinue
}
Write-Host ("test-hostrun: {0} cases, {1} failed" -f $script:cases, $script:failed)
if ($script:failed -ne 0) { exit 1 }
exit 0
