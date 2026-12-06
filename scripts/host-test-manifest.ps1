# Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
$HostTestManifestDir = $PSScriptRoot
$HostTestManifestInputs = @("host-test.rc", "host-test.manifest", "host-test-manifest.ps1" | ForEach-Object {
    Join-Path $HostTestManifestDir $_
})

function Assert-HostTestManifest([string]$Image) {
    $checker = Join-Path $HostTestManifestDir "check_host_manifest.py"
    $python = Get-Command python -CommandType Application -ErrorAction Stop | Select-Object -First 1
    & $python.Source -I -B $checker $Image
    if ($LASTEXITCODE -ne 0) { throw "Refusing to run '$Image' without an embedded asInvoker manifest." }
}

# The exit code of a test program this runner killed for running past its time.
# It is below 0, as a fault is, so an altered copy that never returns counts as
# caught (with a "timed out" note), and the unaltered program fails.
$HostTestTimedOutCode = -2

# One argument of a command line, quoted as the C runtime reads it back.
function ConvertTo-HostTestArgument([string]$Value) {
    if ($Value -ne "" -and $Value -notmatch '[\s"]') { return $Value }
    $q = New-Object System.Text.StringBuilder
    [void]$q.Append('"')
    $slashes = 0
    foreach ($c in $Value.ToCharArray()) {
        if ($c -eq '\') { $slashes++; continue }
        if ($c -eq '"') { [void]$q.Append('\', 2 * $slashes + 1); [void]$q.Append('"') }
        else { [void]$q.Append('\', $slashes); [void]$q.Append($c) }
        $slashes = 0
    }
    [void]$q.Append('\', 2 * $slashes)
    [void]$q.Append('"')
    return $q.ToString()
}

# Runs a test program. Without -RdcuTimeoutSec it is the plain call, `& $Image`,
# with its output and $LASTEXITCODE as ever. With -RdcuTimeoutSec <seconds> a program still
# running after that many seconds is killed (with its children, and nothing
# else) and ends with $HostTestTimedOutCode and a last line that says it timed
# out; the output is written when the program ends, standard error first so
# that the summary stays the last line, and $LASTEXITCODE is set. The
# altered-copy runners pass a short time, as such a copy may loop for ever, and
# the unaltered program a long one, which it fails by exceeding.
function Invoke-HostTestImage {
    # No common parameters and no abbreviations of the time switch: every
    # argument but a leading -RdcuTimeoutSec <seconds> reaches the program as
    # it did through the plain call.
    param([string]$Image)
    $rest = @($args)
    $TimeoutSec = 0
    if ($rest.Count -ge 2 -and "$($rest[0])" -ceq "-RdcuTimeoutSec") {
        $TimeoutSec = [int]$rest[1]
        $rest = @($rest | Select-Object -Skip 2)
    }
    Assert-HostTestManifest $Image
    if ($TimeoutSec -le 0) {
        & $Image @rest
        return
    }
    $TimeoutSec = [Math]::Min($TimeoutSec, 2000000)
    $psi = New-Object System.Diagnostics.ProcessStartInfo
    $psi.FileName = (Resolve-Path -LiteralPath $Image).ProviderPath
    $psi.Arguments = (@($rest | ForEach-Object { ConvertTo-HostTestArgument ([string]$_) }) -join ' ')
    # The caller's current folder, as the plain call has it.
    $psi.WorkingDirectory = (Get-Location -PSProvider FileSystem).ProviderPath
    $psi.UseShellExecute = $false
    $psi.RedirectStandardOutput = $true
    $psi.RedirectStandardError = $true
    $psi.CreateNoWindow = $true
    $proc = [System.Diagnostics.Process]::Start($psi)
    $timedOut = $false
    $code = 0
    $text = ""
    try {
        # Both streams are read as the program runs, so a full pipe cannot stall it.
        $out = $proc.StandardOutput.ReadToEndAsync()
        $err = $proc.StandardError.ReadToEndAsync()
        if ($proc.WaitForExit($TimeoutSec * 1000)) {
            [void]$proc.WaitForExit(10000)
            $code = $proc.ExitCode
        } else {
            $timedOut = $true
            $code = $HostTestTimedOutCode
            # The program and its children, by its id alone; the tree kill has
            # its own time, and the root is killed whatever it says.
            try {
                $tk = Start-Process -FilePath (Join-Path $env:SystemRoot "System32\taskkill.exe") -ArgumentList "/PID", $proc.Id, "/T", "/F" -WindowStyle Hidden -PassThru
                if (-not $tk.WaitForExit(20000)) { try { $tk.Kill() } catch { } }
            } catch { }
            try { if (-not $proc.HasExited) { $proc.Kill() } } catch { }
            if (-not $proc.WaitForExit(10000)) {
                throw "Invoke-HostTestImage: $(Split-Path -Leaf $Image) ran past $TimeoutSec seconds and could not be killed"
            }
        }
        # A program that handed its pipe to a child must not hold this runner;
        # the kill above took the children, so the streams are at their end.
        [void]$err.Wait(5000)
        [void]$out.Wait(5000)
        if ($err.IsCompleted) {
            $text += $err.Result
            if ($text -ne "" -and -not $text.EndsWith("`n")) { $text += "`r`n" }
        }
        if ($out.IsCompleted) { $text += $out.Result }
    } finally {
        $proc.Dispose()
    }
    $lines = @($text -split "\r?\n")
    if ($lines.Count -gt 0 -and $lines[$lines.Count - 1] -eq "") { $lines = @($lines | Select-Object -First ($lines.Count - 1)) }
    foreach ($line in $lines) { $line }
    if ($timedOut) { "TIMED OUT after $TimeoutSec seconds: $(Split-Path -Leaf $Image)" }
    $global:LASTEXITCODE = $code
}

function Resolve-HostTestOut([string]$Out) {
    # FileSystem remembers its location even if the caller is on another provider.
    $location = Get-Location -PSProvider FileSystem
    Push-Location -LiteralPath $location.Path
    try {
        $provider = $null
        $drive = $null
        $path = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Out, [ref]$provider, [ref]$drive)
        if ($provider.Name -ne "FileSystem") { throw "Host test output must be a filesystem path: '$Out'." }
        return $path
    } finally { Pop-Location }
}

function New-HostTestResource([string]$Image, [switch]$Watcom) {
    $res = "$Image.res"
    $rc = Join-Path $HostTestManifestDir "host-test.rc"
    if ($Watcom) {
        $details = @(& wrc.exe -q -r -bt=nt "-i=$HostTestManifestDir" "-fo=$res" $rc 2>&1)
    } else {
        $details = @(& rc.exe "/i$HostTestManifestDir" "/fo$res" $rc 2>&1)
    }
    if ($LASTEXITCODE -ne 0) { throw "Could not compile the host-test manifest resource for '$Image': $details" }
    $details
}

function Invoke-HostTestCl {
    param([string]$Image)
    $res = "$Image.res"
    New-HostTestResource $Image
    $linkAt = [Array]::IndexOf($args, "/link")
    $linkOptions = @()
    $compilerArgs = $args
    if ($linkAt -ge 0) {
        $linkOptions = @($args | Select-Object -Skip ($linkAt + 1))
        $compilerArgs = @($args | Select-Object -First $linkAt)
    }
    $cl = (Get-Command cl.exe -CommandType Application | Select-Object -First 1).Source
    $machine = "IX86"
    if ($cl -match '[\\/]bin[\\/]x86[\\/](amd64|x86)[\\/]cl\.exe$') {
        # The WDK linker can generate its own manifest. Use this resource.
        $linkOptions += "/MANIFEST:NO"
        if ($Matches[1] -eq "amd64") {
            $machine = "X64"
            $linkOptions += "/MACHINE:X64"
        }
    }
    # VC6's linker converts .res through temp filenames shared by parallel
    # children. Give the converter a destination unique to this image.
    $resourceObject = "$res.obj"
    $converter = Join-Path (Split-Path -Parent $cl) "CVTRES.EXE"
    & $converter /nologo "/machine:$machine" "/out:$resourceObject" $res
    if ($LASTEXITCODE -ne 0) { throw "Could not convert the manifest resource for '$Image'." }
    # The altered-copy workers provide cl.exe with private compiler scratch space.
    & cl.exe @compilerArgs /link $resourceObject @linkOptions
}

function Invoke-HostTestWcl {
    param([string]$Image)
    $res = "$Image.res"
    New-HostTestResource $Image -Watcom
    # wcl386 writes its linker directives to a file in its working folder
    # (__wcl__.lnk): run it in the folder of this image, which no other test
    # program shares, so whatever it makes there is this image's own (the steps
    # of a build on several processes build side by side). Every path the
    # callers give is absolute.
    $workDir = Split-Path -Parent $Image
    Push-Location -LiteralPath $workDir
    try {
        & wcl386.exe @args $res
    } finally {
        $code = $LASTEXITCODE
        Pop-Location
        $global:LASTEXITCODE = $code
    }
}
