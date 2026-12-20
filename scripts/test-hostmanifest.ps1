# test-hostmanifest.ps1 - the manifest check the host-test scripts make before
# they run a test program (Assert-HostTestManifest, host-test-manifest.ps1)
# agrees with its reference, check_host_manifest.py, on the same images: the
# check runs in the host-test scripts' own process, and this test holds it to
# the reference's verdicts on whole images of each compiler and on broken
# ones (a manifest asking another level, one with uiAccess set, an image with
# no manifest, a damaged header or resource directory, a truncated image).
# An image is whole when both accept it, broken when both refuse it.
#
#   powershell -NoProfile -ExecutionPolicy Bypass -File scripts\test-hostmanifest.ps1 [-Out <dir>]
#
# Exit 0 when every image got the same verdict from both and every whole
# image was accepted and every broken one refused; 1 otherwise.
#
# Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.

[CmdletBinding()]
param([string]$Out = "")

$ErrorActionPreference = "Stop"
Set-StrictMode -Version 2.0
$Root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot "..")).Path
. (Join-Path $PSScriptRoot "host-test-manifest.ps1")
# Kits: RDCU_MSVC6 and WATCOM win when set; else tools\MSVC600 or tools\msvc6, and tools\watcom.
if (-not $env:RDCU_MSVC6) { foreach ($kitName in @("MSVC600", "msvc6")) { $kitDir = Join-Path $Root "tools\$kitName"; if (Test-Path -LiteralPath (Join-Path $kitDir "VC98\BIN\CL.EXE")) { $env:RDCU_MSVC6 = $kitDir; break } } }
if (-not $env:WATCOM) { $kitDir = Join-Path $Root "tools\watcom"; if (Test-Path -LiteralPath $kitDir) { $env:WATCOM = $kitDir } }
if ($Out -eq "") { $Out = Join-Path $Root "out\hostmanifest-test" }
$Out = Resolve-HostTestOut $Out
New-Item -ItemType Directory -Force -Path $Out | Out-Null
$python = (Get-Command python -CommandType Application -ErrorAction Stop | Select-Object -First 1).Source
$checker = Join-Path $PSScriptRoot "check_host_manifest.py"

$script:cases = 0
$script:failed = 0
function Check([string]$Name, [bool]$Ok) {
    $script:cases++
    if ($Ok) { Write-Host "ok: $Name" } else { Write-Host "FAIL: $Name"; $script:failed++ }
}

# The images are written as they come and given to the reference together, in
# one run of it, as its verdict on each file (accepted or refused, any error
# of it a refusal, as the script's own exit is).
$script:Queue = New-Object System.Collections.ArrayList
function Test-Image([string]$Name, [byte[]]$Bytes, [object]$Whole) {
    $file = Join-Path $Out ("case {0}.bin" -f $script:Queue.Count)
    [System.IO.File]::WriteAllBytes($file, $Bytes)
    [void]$script:Queue.Add(@{ Name = $Name; File = $file; Whole = $Whole; Here = ((Test-HostTestManifestBytes $Bytes) -eq "") })
}

function Complete-Images {
    $driver = Join-Path $Out "reference.py"
    [System.IO.File]::WriteAllText($driver, @"
import sys
sys.path.insert(0, sys.argv[1])
import check_host_manifest
with open(sys.argv[2], encoding="utf-8") as files:
    names = files.read().splitlines()
for index, name in enumerate(names):
    try:
        check_host_manifest.check(name)
        print("accept", index)
    except Exception:
        print("refuse", index)
"@)
    $files = @($script:Queue | ForEach-Object { $_.File })
    $list = Join-Path $Out "cases.txt"
    [IO.File]::WriteAllLines($list, [string[]]$files)
    $old = $ErrorActionPreference
    $ErrorActionPreference = "Continue"
    $said = @(Invoke-HostBuildTool $python @("-I", "-B", $driver, $PSScriptRoot, $list) (Join-Path $Out "reference") 2>&1 | ForEach-Object { "$_" })
    $code = $LASTEXITCODE
    $ErrorActionPreference = $old
    Check "reference completed successfully" ($code -eq 0 -and $said.Count -eq $script:Queue.Count)
    $verdict = @{}
    foreach ($l in $said) { if ($l -cmatch '^(accept|refuse) ([0-9]+)$') { $verdict[[int]$Matches[2]] = ($Matches[1] -ceq "accept") } }
    for ($i = 0; $i -lt $script:Queue.Count; $i++) {
        $q = $script:Queue[$i]
        if (-not $verdict.ContainsKey($i)) { Check "$($q.Name): the reference answered" $false; continue }
        $reference = $verdict[$i]
        $ok = ($reference -eq $q.Here)
        if ($null -ne $q.Whole) { $ok = $ok -and ($q.Here -eq [bool]$q.Whole) }
        Check "$($q.Name): reference $(if ($reference) { 'accepts' } else { 'refuses' }), check $(if ($q.Here) { 'accepts' } else { 'refuses' })" $ok
    }
}

function Edit-Bytes([byte[]]$Bytes, [int]$At, [byte[]]$With) {
    $copy = $Bytes.Clone()
    [Array]::Copy($With, 0, $copy, $At, $With.Length)
    return , $copy
}

function Find-Bytes([byte[]]$Bytes, [string]$Text) {
    $needle = [System.Text.Encoding]::ASCII.GetBytes($Text)
    for ($i = 0; $i -le $Bytes.Length - $needle.Length; $i++) {
        $hit = $true
        for ($k = 0; $k -lt $needle.Length; $k++) { if ($Bytes[$i + $k] -ne $needle[$k]) { $hit = $false; break } }
        if ($hit) { return $i }
    }
    return -1
}

$src = Join-Path $Out "one.c"
[System.IO.File]::WriteAllText($src, "int main(void) { return 0; }`r`n")
$images = [ordered]@{}
$oldPath = $env:PATH; $oldInc = $env:INCLUDE; $oldLib = $env:LIB
try {
    if ($env:RDCU_MSVC6) {
        $m = $env:RDCU_MSVC6
        $env:PATH = "$m\VC98\BIN;$m\Common\MSDev98\Bin;$oldPath"
        $env:INCLUDE = "$m\VC98\INCLUDE"; $env:LIB = "$m\VC98\LIB"
        $exe = Join-Path $Out "msvc6.exe"
        $ErrorActionPreference = "Continue"
        Invoke-HostTestCl $exe -nologo "-Fe$exe" "-Fo$Out\msvc6-" $src *> (Join-Path $Out "msvc6.log")
        $code = $LASTEXITCODE
        $ErrorActionPreference = "Stop"
        if ($code -ne 0) { throw "msvc6 build of the test image failed" }
        $images["msvc6"] = $exe
        $bare = Join-Path $Out "msvc6-nomanifest.exe"
        $ErrorActionPreference = "Continue"
        Invoke-HostBuildTool "cl.exe" @("-nologo", "-Fe$bare", "-Fo$Out\msvc6n-", $src) (Join-Path $Out "msvc6n.log") *> (Join-Path $Out "msvc6n.log")
        $code = $LASTEXITCODE
        $ErrorActionPreference = "Stop"
        if ($code -ne 0) { throw "msvc6 build of the image without a manifest failed" }
        $images["msvc6, no manifest"] = $bare
    } else { Write-Host "FAIL: RDCU_MSVC6 not set"; $script:failed++ }
    $env:PATH = $oldPath; $env:INCLUDE = $oldInc; $env:LIB = $oldLib
    if ($env:WATCOM) {
        $bin = Join-Path $env:WATCOM "binnt64"
        if (-not (Test-Path -LiteralPath (Join-Path $bin "wcl386.exe"))) { $bin = Join-Path $env:WATCOM "binnt" }
        $env:PATH = "$bin;$oldPath"
        $env:INCLUDE = "$($env:WATCOM)\h;$($env:WATCOM)\h\nt"; $env:LIB = ""
        $exe = Join-Path $Out "ow.exe"
        $ErrorActionPreference = "Continue"
        Invoke-HostTestWcl $exe -zq -bt=nt "-fe=$exe" "-fo=$Out\ow-" $src *> (Join-Path $Out "ow.log")
        $code = $LASTEXITCODE
        $ErrorActionPreference = "Stop"
        if ($code -ne 0) { throw "Open Watcom build of the test image failed" }
        $images["ow"] = $exe
    } else { Write-Host "FAIL: WATCOM not set"; $script:failed++ }
} finally { $env:PATH = $oldPath; $env:INCLUDE = $oldInc; $env:LIB = $oldLib }

foreach ($k in @($images.Keys)) {
    $bytes = [System.IO.File]::ReadAllBytes($images[$k])
    if ($k -like "*no manifest*") {
        Test-Image "$k" $bytes $false
        continue
    }
    Test-Image "$k, whole" $bytes $true
    Push-Location -LiteralPath $Out
    try {
        Assert-HostTestManifest (".\" + (Split-Path -Leaf $images[$k]))
        Check "$k, relative image after Push-Location" $true
    } catch {
        Check "$k, relative image after Push-Location ($($_.Exception.Message))" $false
    } finally { Pop-Location }
    # a manifest asking for another level or with uiAccess set
    $level = Find-Bytes $bytes 'level="asInvoker"'
    Check "$k`: the manifest text is in the image" ($level -ge 0)
    if ($level -ge 0) {
        Test-Image "$k, level ASINVOKER" (Edit-Bytes $bytes ($level + 7) ([Text.Encoding]::ASCII.GetBytes("ASINVOKER"))) $false
        Test-Image "$k, level asInvokeX" (Edit-Bytes $bytes ($level + 8) ([System.Text.Encoding]::ASCII.GetBytes("asInvokeX"))) $false
        Test-Image "$k, level text damaged" (Edit-Bytes $bytes ($level + 7) ([System.Text.Encoding]::ASCII.GetBytes("xxxxxxxxx"))) $false
    }
    $ui = Find-Bytes $bytes 'uiAccess="false"'
    Check "$k, the uiAccess text is in the image" ($ui -ge 0)
    if ($ui -ge 0) {
        Test-Image "$k, uiAccess FALSE" (Edit-Bytes $bytes ($ui + 10) ([Text.Encoding]::ASCII.GetBytes("FALSE"))) $false
        Test-Image "$k, uiAccess fals_" (Edit-Bytes $bytes ($ui + 14) ([System.Text.Encoding]::ASCII.GetBytes("_"))) $false
        Test-Image "$k, uiAccess tr__e" (Edit-Bytes $bytes ($ui + 10) ([System.Text.Encoding]::ASCII.GetBytes("tr_ue"))) $false
    }
    $ver = Find-Bytes $bytes 'manifestVersion="1.0"'
    if ($ver -ge 0) { Test-Image "$k, manifestVersion 2.0" (Edit-Bytes $bytes ($ver + 17) ([System.Text.Encoding]::ASCII.GetBytes("2"))) $false }
    $ns = Find-Bytes $bytes 'urn:schemas-microsoft-com:asm.v1'
    if ($ns -ge 0) { Test-Image "$k, assembly namespace changed" (Edit-Bytes $bytes ($ns + 31) ([System.Text.Encoding]::ASCII.GetBytes("2"))) $false }
    $open = Find-Bytes $bytes '<assembly xmlns='
    $close = Find-Bytes $bytes '</assembly>'
    $identity = '<assemblyIdentity type="win32" name="RdcUsb.HostTest" version="1.0.0.0" processorArchitecture="*"/>'
    $child = Find-Bytes $bytes $identity
    Check "$k, the assembly and its identity are found" ($open -ge 0 -and $close -ge 0 -and $child -ge 0)
    if ($open -ge 0 -and $close -ge 0 -and $child -ge 0) {
        # A LocalName child can hide the wrong root name through the XML adapter.
        $shadow = Edit-Bytes $bytes ($open + 8) ([byte[]][char]'X')
        $shadow = Edit-Bytes $shadow ($close + 9) ([byte[]][char]'X')
        $shadow = Edit-Bytes $shadow $child ([Text.Encoding]::ASCII.GetBytes("<LocalName>assembly</LocalName>".PadRight($identity.Length)))
        Test-Image "$k, wrong root with LocalName child" $shadow $false
    }
    # a damaged header or resource directory
    Test-Image "$k, no DOS header" (Edit-Bytes $bytes 0 ([byte[]](0x5A, 0x4D))) $false
    $pe = [BitConverter]::ToInt32($bytes, 0x3C)
    Test-Image "$k, no PE signature" (Edit-Bytes $bytes $pe ([byte[]](0x51))) $false
    $opt = $pe + 24
    # These images are PE32. The PE32+ data directories start at 112 instead.
    $dir = $opt + 96
    Test-Image "$k, resource directory size 0" (Edit-Bytes $bytes ($dir + 20) ([byte[]](0, 0, 0, 0))) $false
    Test-Image "$k, resource directory address 0" (Edit-Bytes $bytes ($dir + 16) ([byte[]](0, 0, 0, 0))) $false
    Test-Image "$k, resource directory far outside" (Edit-Bytes $bytes ($dir + 16) ([byte[]](0, 0, 0, 0x7F))) $false
    Test-Image "$k, directory count 2" (Edit-Bytes $bytes ($dir - 4) ([byte[]](2, 0, 0, 0))) $false
    Test-Image "$k, optional header magic changed" (Edit-Bytes $bytes $opt ([byte[]](0x0C, 0x01))) $false
    # truncated images, and one with the resource directory's first entry changed
    foreach ($cut in @(0, 1, 63, 64, $pe, ($pe + 24), ($pe + 200), [int]($bytes.Length / 2), ($bytes.Length - 400), ($bytes.Length - 1))) {
        if ($cut -lt 0 -or $cut -ge $bytes.Length) { continue }
        $part = New-Object byte[] $cut
        [Array]::Copy($bytes, $part, $cut)
        Test-Image "$k, cut at $cut" $part $(if ($cut -lt 1024) { $false } else { $null })
    }
    # a corpus of single changed bytes over the headers and the directory: both
    # must answer alike, whatever the answer
    $rva = [BitConverter]::ToUInt32($bytes, $dir + 16)
    $sections = [BitConverter]::ToUInt16($bytes, $pe + 6)
    $optSize = [BitConverter]::ToUInt16($bytes, $pe + 20)
    $resAt = 0
    for ($i = 0; $i -lt $sections; $i++) {
        $at = $opt + $optSize + $i * 40 + 8
        $va = [BitConverter]::ToUInt32($bytes, $at + 4); $raw = [BitConverter]::ToUInt32($bytes, $at + 12)
        if ($rva -ge $va -and $rva -lt $va + [Math]::Max([BitConverter]::ToUInt32($bytes, $at), [BitConverter]::ToUInt32($bytes, $at + 8))) { $resAt = $raw + $rva - $va }
    }
    Check "$k`: the resource directory is found" ($resAt -gt 0)
    $entryDir = $resAt
    foreach ($label in @("type", "ID", "language")) {
        # Move the sole entry to the named partition without changing the
        # total entry count or the entry bytes.
        $named = [BitConverter]::ToUInt16($bytes, $entryDir + 12)
        $ids = [BitConverter]::ToUInt16($bytes, $entryDir + 14)
        Check "$k, one numeric $label entry" ($named -eq 0 -and $ids -eq 1)
        Test-Image "$k, $label entry in named partition" (Edit-Bytes $bytes ($entryDir + 12) ([byte[]](1, 0, 0, 0))) $false
        $entryDir = $resAt + ([BitConverter]::ToUInt32($bytes, $entryDir + 20) -band 0x7FFFFFFF)
    }
    foreach ($at in @(($resAt + 12)..($resAt + 60) + ($pe + 6) + ($pe + 20) + ($dir + 16) + ($dir + 20))) {
        foreach ($v in @(0, 0xFF)) {
            Test-Image "$k, byte $at set to $v" (Edit-Bytes $bytes $at ([byte[]]($v))) $null
        }
    }
}
Complete-Images
Write-Host ("test-hostmanifest: {0} cases, {1} failed" -f $script:cases, $script:failed)
if ($script:failed -ne 0) { exit 1 }
exit 0
