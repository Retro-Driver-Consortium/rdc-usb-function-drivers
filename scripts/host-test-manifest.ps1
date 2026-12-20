# Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
$HostTestManifestDir = $PSScriptRoot
. (Join-Path $HostTestManifestDir "altpar.ps1")
$HostTestManifestInputs = @("host-test.rc", "host-test.manifest", "host-test-manifest.ps1", "altpar.ps1" | ForEach-Object {
    Join-Path $HostTestManifestDir $_
})

# RDCU_PROFILE=<file>: each timed phase of a host test build appends one line
# (phase, seconds) to the file; with it unset nothing is measured.
function Start-HostTestTimer {
    if ($env:RDCU_PROFILE) { return [System.Diagnostics.Stopwatch]::StartNew() }
    return $null
}

function Stop-HostTestTimer($Timer, [string]$Phase) {
    if ($null -eq $Timer) { return }
    for ($try = 0; $try -lt 5; $try++) {
        try { [System.IO.File]::AppendAllText($env:RDCU_PROFILE, ("{0}`t{1:N3}`n" -f $Phase, $Timer.Elapsed.TotalSeconds)); return } catch { Start-Sleep -Milliseconds 20 }
    }
}

# The check of check_host_manifest.py, made in this process: a program that
# reads the image and walks its PE resource directory to the one process
# manifest (type 24, ID 1) and checks it asks asInvoker with uiAccess false.
# It gives the same verdicts as check_host_manifest.py (the reference; the
# script test-hostmanifest.ps1 runs both over a set of images, whole and
# broken), without the start of another program for every test program.
function Test-HostTestManifestBytes([byte[]]$Image) {
    # Returns "" when the image's manifest is as required, else the reason.
    try {
        $u16 = { param([int]$o) if ($o -lt 0 -or $o + 2 -gt $Image.Length) { throw "range" }; [int][BitConverter]::ToUInt16($Image, $o) }
        $u32 = { param([int]$o) if ($o -lt 0 -or $o + 4 -gt $Image.Length) { throw "range" }; [int64][BitConverter]::ToUInt32($Image, $o) }
        if ($Image.Length -lt 2 -or $Image[0] -ne 0x4D -or $Image[1] -ne 0x5A) { return "missing DOS header" }
        $pe = & $u32 0x3C
        if ($pe + 4 -gt $Image.Length -or $Image[$pe] -ne 0x50 -or $Image[$pe + 1] -ne 0x45 -or $Image[$pe + 2] -ne 0 -or $Image[$pe + 3] -ne 0) { return "missing PE signature" }
        $sections = & $u16 ($pe + 6)
        $optSize = & $u16 ($pe + 20)
        $opt = $pe + 24
        $magic = & $u16 $opt
        $directory = 0
        if ($magic -eq 0x10B) { $directory = 96 } elseif ($magic -eq 0x20B) { $directory = 112 }
        if ($directory -eq 0 -or $optSize -lt $directory + 24) { return "missing PE resource directory" }
        $count = & $u32 ($opt + $directory - 4)
        $rva = & $u32 ($opt + $directory + 16)
        $size = & $u32 ($opt + $directory + 20)
        if ($count -lt 3 -or $rva -eq 0 -or $size -eq 0) { return "missing PE resource directory" }
        $fileOffset = {
            param([int64]$r, [int64]$n)
            for ($i = 0; $i -lt $sections; $i++) {
                $at = $opt + $optSize + $i * 40 + 8
                $virtualSize = & $u32 $at; $address = & $u32 ($at + 4); $rawSize = & $u32 ($at + 8); $raw = & $u32 ($at + 12)
                $delta = $r - $address
                if ($delta -ge 0 -and $delta -lt [Math]::Max($virtualSize, $rawSize) -and $n -le $rawSize - $delta -and $raw + $delta + $n -le $Image.Length) { return ($raw + $delta) }
            }
            throw "resource outside the image"
        }
        $base = & $fileOffset $rva $size
        $subdir = 2147483648
        # The entries of a directory at an offset of the resource: its keys and
        # its values, in two lists. Named entries precede numeric IDs.
        $entries = {
            param([int64]$off)
            if ($off + 16 -gt $size) { throw "range" }
            $named = & $u16 ($base + $off + 12)
            $ids = & $u16 ($base + $off + 14)
            $keys = New-Object 'System.Collections.Generic.List[int64]'
            $values = New-Object 'System.Collections.Generic.List[int64]'
            for ($i = 0; $i -lt $named + $ids; $i++) {
                $at = $base + $off + 16 + $i * 8
                if ($at + 8 -gt $base + $size) { throw "range" }
                $keys.Add((& $u32 $at))
                $values.Add((& $u32 ($at + 4)))
            }
            return @{ Keys = $keys; Values = $values; Named = $named }
        }
        $offset = 0
        foreach ($resourceId in @(24, 1)) {
            $e = & $entries $offset
            $at = -1
            $found = 0
            for ($i = $e.Named; $i -lt $e.Keys.Count; $i++) { if ($e.Keys[$i] -eq $resourceId) { $found++; $at = $i } }
            if ($found -ne 1 -or ($e.Values[$at] -band $subdir) -eq 0) { return "expected one embedded process manifest (type 24, ID 1)" }
            $offset = $e.Values[$at] -band 0x7FFFFFFF
        }
        $e = & $entries $offset
        if ($e.Named -ne 0 -or $e.Keys.Count -ne 1 -or $e.Keys[0] -gt 0xFFFF -or ($e.Values[0] -band $subdir) -ne 0) { return "expected one process manifest language" }
        $dataAt = $base + $e.Values[0]
        if ($dataAt + 16 -gt $base + $size) { throw "range" }
        $dataRva = & $u32 $dataAt
        $length = & $u32 ($dataAt + 4)
        if ($length -eq 0) { return "empty process manifest" }
        $start = & $fileOffset $dataRva $length
        $text = New-Object System.Xml.XmlDocument
        $text.XmlResolver = $null
        $ms = New-Object System.IO.MemoryStream($Image, [int]$start, [int]$length)
        try { $text.Load($ms) } finally { $ms.Dispose() }
        $root = $text.psbase.DocumentElement
        $ordinal = [StringComparison]::Ordinal
        if (-not [string]::Equals($root.psbase.NamespaceURI, "urn:schemas-microsoft-com:asm.v1", $ordinal) -or
            -not [string]::Equals($root.psbase.LocalName, "assembly", $ordinal) -or
            -not [string]::Equals($root.psbase.GetAttribute("manifestVersion"), "1.0", $ordinal)) { return "invalid assembly element" }
        $ns = New-Object System.Xml.XmlNamespaceManager($text.psbase.NameTable)
        $ns.AddNamespace("v3", "urn:schemas-microsoft-com:asm.v3")
        $levels = @($root.psbase.SelectNodes("v3:trustInfo/v3:security/v3:requestedPrivileges/v3:requestedExecutionLevel", $ns))
        if ($levels.Count -ne 1) { return "manifest must request asInvoker with uiAccess disabled" }
        $level = $levels[0].psbase
        # XPath attributes exclude namespace declarations, as the reference does.
        if ($level.SelectNodes("@*").Count -ne 2 -or
            -not [string]::Equals($level.GetAttribute("level"), "asInvoker", $ordinal) -or
            -not [string]::Equals($level.GetAttribute("uiAccess"), "false", $ordinal)) { return "manifest must request asInvoker with uiAccess disabled" }
        return ""
    } catch {
        return "unreadable image or manifest: $($_.Exception.Message)"
    }
}

function Assert-HostTestManifest([string]$Image) {
    $timer = Start-HostTestTimer
    $reason = ""
    try {
        $path = (Resolve-Path -LiteralPath $Image -ErrorAction Stop).ProviderPath
        $bytes = [System.IO.File]::ReadAllBytes($path)
    } catch { $bytes = $null; $reason = "$($_.Exception.Message)" }
    if ($null -ne $bytes) { $reason = Test-HostTestManifestBytes $bytes }
    Stop-HostTestTimer $timer "manifest-check"
    if ($reason -ne "") { throw "Refusing to run '$Image' without an embedded asInvoker manifest ($reason)." }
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
    $Image = (Resolve-Path -LiteralPath $Image -ErrorAction Stop).ProviderPath
    Assert-HostTestManifest $Image
    if ($TimeoutSec -le 0) {
        & $Image @rest
        return
    }
    $run = Invoke-BoundedHostProgram $Image $rest ([Math]::Min($TimeoutSec, 2000000)) `
        -OutputBase (Join-Path ([IO.Path]::GetTempPath()) "host-test")
    $global:LASTEXITCODE = $run.Code
    $run.Text
    if (-not $run.Stopped) { throw "Could not stop the test job: $Image; logs $($run.Out), $($run.Err)" }
    if ($run.Leftover) { throw "Test program left a descendant running: $Image; logs $($run.Out), $($run.Err)" }
    if ($run.TimedOut) { "TIMED OUT after $TimeoutSec seconds: $(Split-Path -Leaf $Image)" }
    Remove-Item -LiteralPath $run.Out, $run.Err -Force
}

function Get-HostToolTimeout {
    if (-not $env:RDCU_TOOL_TIMEOUT_SEC) { return 900 }
    $seconds = 0
    if (-not [int]::TryParse($env:RDCU_TOOL_TIMEOUT_SEC, [ref]$seconds) -or $seconds -le 0) {
        throw "RDCU_TOOL_TIMEOUT_SEC must be a positive integer"
    }
    return $seconds
}

function Write-HostToolResult($Run, $Result, [string]$ToolName) {
    $global:LASTEXITCODE = $Result.Code
    $Result.Text
    if (-not $Result.Stopped -or $Result.TimedOut -or $Result.Leftover) {
        $why = if (-not $Result.Stopped) { "job did not stop within 5 seconds" }
            elseif ($Result.TimedOut) { "TIMED OUT after $($Run.Seconds) seconds" }
            else { "left a descendant running" }
        $report = "$ToolName ${why}; log: $($Run.Out)"
        if ($Run.Err -ne $Run.Out) { $report += ", $($Run.Err)" }
        throw $report
    }
    $logs = @($Run.Out, $Run.Err) | Select-Object -Unique
    Remove-Item -LiteralPath $logs -Force
}

function Invoke-HostBuildTool {
    param([string]$Tool, [string[]]$Arguments, [string]$OutputBase, [string]$ToolName)
    $private = $null
    $environment = @{}
    $workerTemp = Get-Variable AltParTemp -ValueOnly -ErrorAction SilentlyContinue
    if ($workerTemp -and [IO.Path]::GetFileName($Tool) -ieq "cl.exe") {
        $private = "$workerTemp-$([guid]::NewGuid().ToString('N'))"
        [void][IO.Directory]::CreateDirectory($private)
        $environment = @{ TEMP = $private; TMP = $private }
    }
    try {
        $run = Start-BoundedHostProgram $Tool $Arguments (Get-HostToolTimeout) -OutputBase $OutputBase `
            -Environment $environment -Merge
        $result = Receive-BoundedHostProgram $run
        if (-not $ToolName) { $ToolName = $Tool }
        Write-HostToolResult $run $result $ToolName
    } finally {
        if ($private) { [IO.Directory]::Delete($private, $true) }
    }
}

function Invoke-HostNestedSuite {
    param([string]$Suite, [hashtable]$Parameters)
    $seconds = 7200
    if ($env:RDCU_NESTED_TIMEOUT_SEC -and
        (-not [int]::TryParse($env:RDCU_NESTED_TIMEOUT_SEC, [ref]$seconds) -or $seconds -le 0)) {
        throw "RDCU_NESTED_TIMEOUT_SEC must be a positive integer"
    }
    $base = "$($Parameters.Out).$([guid]::NewGuid().ToString('N'))"
    [void][IO.Directory]::CreateDirectory((Split-Path -Parent $base))
    $wrapper = "$base.ps1"
    $payload = "$wrapper.xml"
    try {
        Export-Clixml -LiteralPath $payload -Depth 10 -InputObject @{ Suite = $Suite; Parameters = $Parameters }
        @'
        $ErrorActionPreference = "Stop"
        $call = Import-Clixml -LiteralPath "$PSCommandPath.xml"
        $parameters = $call.Parameters
        $suite = $call.Suite
        & $suite @parameters
        exit $LASTEXITCODE
'@ | Set-Content -LiteralPath $wrapper -Encoding ASCII
        $run = Start-BoundedHostProgram (Get-Process -Id $PID).Path @("-NoProfile", "-NonInteractive",
            "-ExecutionPolicy", "Bypass", "-File", $wrapper) $seconds -OutputBase $base -Merge
        $result = Receive-BoundedHostProgram $run
        Write-HostToolResult $run $result $Suite
    } finally {
        [IO.File]::Delete($payload)
        [IO.File]::Delete($wrapper)
    }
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

# The resource every test program carries (its manifest) is the same for all of
# them, so it is made once for each resource compiler (and linker input form)
# and kept under out\host-test-res, named for the bytes of host-test.rc and
# host-test.manifest, the tool and the machine; every image's link takes that
# file. A resource is made in a folder of its own and moved into place, so
# parallel runners never see half of one; a runner that finds it made uses it.
# Returns the path of the file, which is read only.
function Get-HostTestResource([string]$Form, [string]$Machine, [string]$Tool) {
    $compiler = (Get-Command $(if ($Form -eq "wcl") { "wrc.exe" } else { "rc.exe" }) -CommandType Application -ErrorAction Stop | Select-Object -First 1).Source
    $converter = if ($Form -ne "wcl") {
        (Resolve-Path -LiteralPath (Join-Path (Split-Path -Parent $Tool) "CVTRES.EXE") -ErrorAction Stop).ProviderPath
    }
    $rcBytes = [IO.File]::ReadAllBytes((Join-Path $HostTestManifestDir "host-test.rc"))
    $manifestBytes = [IO.File]::ReadAllBytes((Join-Path $HostTestManifestDir "host-test.manifest"))
    $identity = @($Form, $Machine, $compiler, $converter)
    $folders = @($compiler, $converter) | Where-Object { $_ } |
        ForEach-Object { Split-Path -Parent $_ } | Sort-Object -Unique
    $identity += @(foreach ($folder in $folders) {
        foreach ($file in Get-ChildItem -LiteralPath $folder -File -Force -ErrorAction Stop | Sort-Object FullName) {
            $file.FullName
            (Get-FileHash -Algorithm SHA256 -LiteralPath $file.FullName -ErrorAction Stop).Hash
        }
    })
    $identity += @([Convert]::ToBase64String($rcBytes), [Convert]::ToBase64String($manifestBytes))
    # The separator cannot occur in a Windows path or in base64.
    $sha = [Security.Cryptography.SHA256]::Create()
    try {
        $keyBytes = $sha.ComputeHash([Text.Encoding]::UTF8.GetBytes(($identity -join "|")))
        $key = [BitConverter]::ToString($keyBytes).Replace("-", "")
    } finally { $sha.Dispose() }
    $store = [System.IO.Path]::GetFullPath((Join-Path $HostTestManifestDir "..\out\host-test-res"))
    $dir = Join-Path $store "$Form-$key"
    $file = Join-Path $dir $(if ($Form -eq "wcl") { "host-test.res" } else { "host-test.res.obj" })
    if (Test-Path -LiteralPath $file -PathType Leaf) { return $file }
    $mine = Join-Path $store ("make-" + [guid]::NewGuid().ToString("N"))
    New-Item -ItemType Directory -Force -Path $mine | Out-Null
    try {
        $rcFile = Join-Path $mine "host-test.rc"
        [IO.File]::WriteAllBytes($rcFile, $rcBytes)
        [IO.File]::WriteAllBytes((Join-Path $mine "host-test.manifest"), $manifestBytes)
        $res = Join-Path $mine "host-test.res"
        $timer = Start-HostTestTimer
        if ($Form -eq "wcl") {
            $details = @(Invoke-HostBuildTool $compiler @("-q", "-r", "-bt=nt", "-i=$mine", "-fo=$res", $rcFile) "$mine-wrc")
        } else {
            $details = @(Invoke-HostBuildTool $compiler @("/i$mine", "/fo$res", $rcFile) "$mine-rc")
        }
        Stop-HostTestTimer $timer "resource-rc"
        if ($LASTEXITCODE -ne 0) { throw "Could not compile the host-test manifest resource: $details" }
        if ($Form -ne "wcl") {
            # VC6's linker converts .res through temp filenames shared by
            # parallel children, so the converter is run here, once, and its
            # object is what the links take.
            $timer = Start-HostTestTimer
            $details = @(Invoke-HostBuildTool $converter @("/nologo", "/machine:$Machine", "/out:$res.obj", $res) "$mine-cvtres")
            Stop-HostTestTimer $timer "resource-cvtres"
            if ($LASTEXITCODE -ne 0) { throw "Could not convert the host-test manifest resource: $details" }
            Remove-Item -LiteralPath $res -Force
        }
        $artifact = Join-Path $mine (Split-Path -Leaf $file)
        if (-not [IO.File]::Exists($artifact)) { throw "Missing host-test resource: $artifact" }
        # Serialize publication so stale-folder cleanup cannot remove a winner.
        $publish = New-Object System.Threading.Mutex($false, "rdcu-host-test-res-$key")
        try {
            try { if (-not $publish.WaitOne(120000)) { throw "Get-HostTestResource: the publication lock was not free within 120 seconds" } } catch [System.Threading.AbandonedMutexException] { }
            try {
                try { [IO.Directory]::Move($mine, $dir) } catch [IO.IOException] {
                    if (-not [IO.File]::Exists($file)) {
                        if (-not [IO.Directory]::Exists($dir)) { throw }
                        [IO.Directory]::Delete($dir, $true)
                        [IO.Directory]::Move($mine, $dir)
                    }
                }
                if (-not [IO.File]::Exists($file)) { throw "Missing published host-test resource: $file" }
            } finally { $publish.ReleaseMutex() }
        } finally { $publish.Dispose() }
    } finally {
        if (Test-Path -LiteralPath $mine) { Remove-Item -LiteralPath $mine -Recurse -Force -ErrorAction SilentlyContinue }
    }
    return $file
}

function Expand-HostBuildArguments([object[]]$Arguments) {
    # Native calls expand arrays supplied inline, as well as explicit splats.
    foreach ($argument in $Arguments) {
        foreach ($value in $argument) { [string]$value }
    }
}

function Invoke-HostTestCl {
    param([string]$Image)
    $timerAll = Start-HostTestTimer
    $arguments = @(Expand-HostBuildArguments $args)
    $linkAt = [Array]::IndexOf($arguments, "/link")
    $linkOptions = @()
    $compilerArgs = $arguments
    if ($linkAt -ge 0) {
        $linkOptions = @($arguments | Select-Object -Skip ($linkAt + 1))
        $compilerArgs = @($arguments | Select-Object -First $linkAt)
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
    # children, so it is given the converted object, made once.
    $resourceObject = Get-HostTestResource "cl" $machine $cl
    # The altered-copy workers provide cl.exe with private compiler scratch space.
    $timer = Start-HostTestTimer
    Invoke-HostBuildTool $cl ($compilerArgs + @("/link", $resourceObject) + $linkOptions) $Image
    Stop-HostTestTimer $timer "cl"
    Stop-HostTestTimer $timerAll "cl-total"
}

function Publish-HostTestCacheFile([string]$Path, [scriptblock]$Write) {
    $temporary = "$Path.$([guid]::NewGuid().ToString('N')).tmp"
    try {
        & $Write $temporary
        try { [IO.File]::Move($temporary, $Path) }
        catch [IO.IOException] { if (-not [IO.File]::Exists($Path)) { throw } }
    } finally { [IO.File]::Delete($temporary) }
}

function Open-HostTestObjectLock([string]$Path, [int]$WaitSeconds) {
    $timer = [Diagnostics.Stopwatch]::StartNew()
    while ($true) {
        try {
            return [IO.FileStream]::new($Path, [IO.FileMode]::OpenOrCreate, [IO.FileAccess]::ReadWrite,
                [IO.FileShare]::None, 4096, [IO.FileOptions]::DeleteOnClose)
        } catch [IO.IOException], [UnauthorizedAccessException] {
            if ($timer.Elapsed.TotalSeconds -ge $WaitSeconds) { return $null }
            Start-Sleep -Milliseconds 100
        }
    }
}

function Invoke-HostTestWclObjects {
    param([string]$Cache, [string]$ObjectDir, [string]$ImageOption,
        [string[]]$Options, [string[]]$Inputs, [string]$Resource, [string]$Driver, [string]$Tool,
        [hashtable]$Keys, [hashtable]$WorkDirs, [string[]]$IncludeDirs, [string]$CmdLine, [string]$Image, $Kit, [ref]$Fallback)

    $compileTimer = Start-HostTestTimer
    $objects = @()
    $pending = [Collections.Generic.Queue[object]]::new()
    $code = 0
    $restamps = @{}
    try {
        for ($i = 0; $i -lt $Inputs.Count -or $pending.Count -gt 0;) {
            # Drain pending compiles before waiting on another worker's lock.
            while ($code -eq 0 -and $i -lt $Inputs.Count -and $pending.Count -lt 3) {
                $source = $Inputs[$i]
                if (-not $Keys.ContainsKey($source)) {
                    $objects += $source
                    $i++
                    continue
                }
                $obj = Join-Path $ObjectDir ([IO.Path]::GetFileNameWithoutExtension($source) + ".obj")
                $key = $Keys[$source]
                $cacheObject = Join-Path $Cache "$key.obj"
                $cacheLog = Join-Path $Cache "$key.txt"
                $lock = $compile = $null
                $work = $WorkDirs[$source]
                $pins = [Collections.Generic.List[IDisposable]]::new()
                try {
                    $hit = $false
                    if ($key) {
                        $wait = if ($pending.Count -eq 0) { 60 } else { 0 }
                        $lock = Open-HostTestObjectLock "$cacheObject.lock" $wait
                        if ($null -eq $lock -and $wait -eq 0) { break }
                        $hit = $null -ne $lock -and [IO.File]::Exists($cacheObject) -and [IO.File]::Exists($cacheLog)
                        $snapshot = if ($hit) { $null } else { $Kit }
                        $current = try {
                            Get-TestStamp $Tool @($source) $IncludeDirs $CmdLine -WorkDir $work -Kit $snapshot `
                                -ObjectStamp -PinnedInputs $pins
                        } catch { "" }
                        if ($current -cne $key) {
                            $restamps[$source] = 1 + [int]$restamps[$source]
                            if (-not $current -or $restamps[$source] -ge 3) {
                                $Fallback.Value = $true
                                return
                            }
                            $Keys[$source] = $current
                            continue
                        }
                    }
                    if (-not $hit) {
                        [IO.File]::Delete($obj)
                        $compile = Start-BoundedHostProgram $Driver (@("-c") + $Options + @("-fo=$ObjectDir", $source)) `
                            (Get-HostToolTimeout) -OutputBase $Image -WorkDir $work -Environment @{ PATH = (Split-Path -Parent $Driver) }
                    }
                    $pending.Enqueue(@{ Object = $obj; CachedObject = $cacheObject; CachedLog = $cacheLog
                        Compile = $compile; Lock = $lock; Source = $source; Key = $key; Pins = $pins })
                    $lock = $compile = $pins = $null
                } finally {
                    try { if ($null -ne $compile) { $compile.Job.Dispose() } }
                    finally {
                        foreach ($pin in $pins) { $pin.Dispose() }
                        if ($null -ne $lock) { $lock.Dispose() }
                    }
                }
                $objects += $obj
                $i++
            }

            if ($pending.Count -eq 0) { break }
            $unit = $pending.Dequeue()
            $compile = $unit.Compile
            try {
                if ($null -eq $compile) {
                    [IO.File]::Copy($unit.CachedObject, $unit.Object, $true)
                    [IO.File]::ReadAllLines($unit.CachedLog)
                    continue
                }
                $run = Receive-BoundedHostProgram $compile -StdoutFirst
                Write-HostToolResult $compile $run "$Driver ($($unit.Source))"
                $exitCode = $run.Code
                $messages = $run.Text
                if ($exitCode -eq 0 -and -not [IO.File]::Exists($unit.Object)) {
                    "wcl386 did not produce $($unit.Object)"
                    $exitCode = 1
                }
                if ($exitCode -ne 0) {
                    if ($code -eq 0) { $code = $exitCode }
                } elseif ($null -ne $unit.Lock) {
                    $after = try { Get-TestStamp $Tool @($unit.Source) $IncludeDirs $CmdLine -WorkDir $WorkDirs[$unit.Source] -ObjectStamp }
                        catch { "" }
                    if ($after -ceq $unit.Key) {
                        # An interrupted publication can leave an orphan log.
                        [IO.File]::Delete($unit.CachedObject)
                        [IO.File]::Delete($unit.CachedLog)
                        Publish-HostTestCacheFile $unit.CachedLog { param($tmp) [IO.File]::WriteAllLines($tmp, [string[]]$messages) }
                        Publish-HostTestCacheFile $unit.CachedObject { param($tmp) [IO.File]::Copy($unit.Object, $tmp) }
                    }
                }
            } finally {
                try { if ($null -ne $compile) { $compile.Job.Dispose() } }
                finally {
                    foreach ($pin in $unit.Pins) { $pin.Dispose() }
                    if ($null -ne $unit.Lock) { $unit.Lock.Dispose() }
                }
            }
        }
    } finally {
        foreach ($unit in $pending) {
            try {
                try {
                    if ($null -ne $unit.Compile) {
                        try { [void](Stop-AltParJob $unit.Compile.Job) } finally { $unit.Compile.Job.Dispose() }
                    }
                } finally {
                    foreach ($pin in $unit.Pins) { $pin.Dispose() }
                    if ($null -ne $unit.Lock) { $unit.Lock.Dispose() }
                }
            } catch { Write-Warning "Could not release object compile for $($unit.Source): $_" }
        }
        Stop-HostTestTimer $compileTimer "wcl-compile"
    }
    if ($code -ne 0) {
        $global:LASTEXITCODE = $code
        return
    }

    $linkTimer = Start-HostTestTimer
    try { Invoke-HostBuildTool $Driver ($Options + @($ImageOption) + $objects + @($Resource)) $Image }
    finally { Stop-HostTestTimer $linkTimer "wcl-link" }
}

function Test-HostObjectCacheLease([string]$Cache) {
    $leasePath = Join-Path $Cache "active.lock"
    $item = Get-Item -LiteralPath $leasePath -Force -ErrorAction SilentlyContinue
    if (-not $item -or $item.PSIsContainer -or ($item.Attributes -band [IO.FileAttributes]::ReparsePoint)) {
        return $false
    }
    try {
        # The build holds the lease with FileShare.None until its steps end.
        $probe = [IO.File]::Open($leasePath, [IO.FileMode]::Open, [IO.FileAccess]::Read, [IO.FileShare]::ReadWrite)
        $probe.Dispose()
        return $false
    } catch [IO.IOException] {
        return $_.Exception.GetBaseException().HResult -eq -2147024864 # ERROR_SHARING_VIOLATION
    } catch [UnauthorizedAccessException] {
        return $false
    }
}

function Invoke-HostTestWcl {
    param([string]$Image)
    $arguments = @(Expand-HostBuildArguments $args)
    $Image = Resolve-HostTestOut $Image
    $res = Get-HostTestResource "wcl" "x86"
    $scratch = $null
    # wcl386 writes its linker directives to a file in its working folder
    # (__wcl__.lnk): run it in the folder of this image, which no other test
    # program shares, so whatever it makes there is this image's own (the steps
    # of a build on several processes build side by side). Every path the
    # callers give is absolute.
    $workDir = Split-Path -Parent $Image
    Push-Location -LiteralPath $workDir
    $timer = Start-HostTestTimer
    try {
        $cache = $null
        if ($env:RDCU_OBJ_CACHE) {
            try {
                $requestedCache = Resolve-HostTestOut $env:RDCU_OBJ_CACHE
                if (Test-HostObjectCacheLease $requestedCache) { $cache = $requestedCache }
            } catch { }
            if (-not $cache) { Write-Host "Object reuse skipped because RDCU_OBJ_CACHE has no active build lease." }
        }
        if ($cache -and (Get-Command Get-TestStamp -ErrorAction SilentlyContinue)) {
            $options = @()
            $inputs = @()
            $sources = @()
            $objectDir = ""
            $imageOption = ""
            $supported = $true
            foreach ($arg in $arguments) {
                if ($arg -match '[\r\n"]') { $supported = $false; break }
                if ($arg -cmatch '^[-/]fe=.+$' -and -not $imageOption) { $imageOption = $arg }
                elseif ($arg -cmatch '^[-/]fo=.+[\\/]$' -and -not $objectDir) { $objectDir = $arg.Substring(4) }
                elseif ($arg -cmatch '^[-/](?:zq|w[0-9]+|wx|we|bt=nt|j|d[A-Za-z_]\w*(?:=[^ \t]+)?|i=.+|od|ox|bm|s|zp[1248]?|[3-6][rs]|d[12]|h[wdc]|z[cael])$') {
                    $options += $arg
                } elseif ($arg -match '^(?:[a-z]:[\\/]|[\\/]{2})[^*?]+\.(c|obj|lib|res)$') {
                    $inputs += $arg
                    if ($arg -match '\.c$') { $sources += $arg }
                } else { $supported = $false; break }
            }
            $uniqueNames = @($sources | ForEach-Object { [IO.Path]::GetFileNameWithoutExtension($_) } |
                Sort-Object -Unique)
            $prebuiltNames = @($inputs | Where-Object { $_ -match '\.obj$' } |
                ForEach-Object { [IO.Path]::GetFileNameWithoutExtension($_) })
            if (@($uniqueNames | Where-Object { $_ -in $prebuiltNames }).Count) { $supported = $false }
            if ($supported -and $sources.Count -gt 0 -and $sources.Count -eq $uniqueNames.Count -and $imageOption -and $objectDir) {
                $driver = Get-Command wcl386.exe -CommandType Application -ErrorAction SilentlyContinue | Select-Object -First 1
                if ($driver) {
                    $tool = Join-Path (Split-Path -Parent $driver.Source) "wcc386.exe"
                    $cmdLine = ($options | ForEach-Object { ConvertTo-HostTestArgument $_ }) -join " "
                    $includeDirs = @($options | Where-Object { $_ -cmatch '^[-/]i=' } |
                        ForEach-Object { $_.Substring(3) -split ";" })
                    $keys = @{}
                    $workDirs = @{}
                    $pathTool = Get-Command wcc386.exe -CommandType Application -ErrorAction SilentlyContinue | Select-Object -First 1
                    if ($pathTool -and $pathTool.Source -ieq $tool -and
                        -not (Test-Path -LiteralPath (Join-Path $workDir "wcc386.exe") -PathType Leaf)) {
                        try {
                            # Relative include options would change meaning in compiler scratch.
                            if (@($includeDirs | Where-Object { $_ -notmatch '^(?:[a-z]:[\\/]|[\\/]{2})' }).Count) {
                                throw "Relative Watcom include folder"
                            }
                            $scratch = Join-Path $cache ("compile-" + [guid]::NewGuid().ToString("N"))
                            $kit = Get-TestKitState $tool -ObjectStamp
                            foreach ($source in $sources) {
                                $work = Join-Path $scratch ([string]$workDirs.Count)
                                [void][IO.Directory]::CreateDirectory($work)
                                $workDirs[$source] = $work
                                $key = Get-TestStamp $tool @($source) $includeDirs $cmdLine -WorkDir $work -Kit $kit -ObjectStamp
                                # Preserve the original behavior if its working folder supplies an include.
                                if ($key -and (Get-TestStamp $tool @($source) $includeDirs $cmdLine -WorkDir $workDir -Kit $kit -ObjectStamp) -cne $key) { break }
                                if (-not $key) { break }
                                $keys[$source] = $key
                            }
                        } catch { $keys.Clear() }
                    }
                    if ($keys.Count -eq $sources.Count) {
                        $objectDir = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($objectDir)
                        $objectDir = $objectDir.TrimEnd('\', '/') + '\'
                        [void][IO.Directory]::CreateDirectory($cache)
                        [void][IO.Directory]::CreateDirectory($objectDir)
                        $recipe = @{ Cache = $cache; ObjectDir = $objectDir; ImageOption = $imageOption; Options = $options
                            Inputs = $inputs; Resource = $res; Driver = $driver.Source; Tool = $tool
                            Keys = $keys; WorkDirs = $workDirs; IncludeDirs = $includeDirs; CmdLine = $cmdLine; Image = $Image }
                        $fallback = $false
                        $diagnostics = @(Invoke-HostTestWclObjects @recipe -Kit $kit -Fallback ([ref]$fallback))
                        if (-not $fallback) {
                            $diagnostics
                            return
                        }
                    }
                }
            }
        }
        Invoke-HostBuildTool "wcl386.exe" ($arguments + @($res)) $Image
    } finally {
        try {
            if ($scratch -and [IO.Directory]::Exists($scratch)) { [IO.Directory]::Delete($scratch, $true) }
        } finally {
            Stop-HostTestTimer $timer "wcl"
            Pop-Location
        }
    }
}
