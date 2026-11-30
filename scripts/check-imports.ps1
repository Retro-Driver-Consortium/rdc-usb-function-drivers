# check-imports.ps1 - the import check (roadmap tasks 0.4 and 0.10), a
# scaffold ready for the WDM class-driver binaries: each binary built under
# -BinDir may import only what its own list allows, and every import it
# makes must be one that Windows 98 first edition and Windows 98 Second
# Edition both export (AGENTS.md, "The rules that define this repository").
#
#   powershell -NoProfile -ExecutionPolicy Bypass -File scripts\check-imports.ps1
#       [-BinDir <dir>] [-ListDir <dir>] [-Amd64] [-Dll] [-NoFloors] [-SelfTest] [-ExactExe <file>]
#
# Files read, all in -ListDir (default scripts\imports):
#
#   <binary>.imports       one per binary, named as the binary with its
#                          extension replaced (rdcumsc.sys -> rdcumsc.imports):
#                          the imports it may use, one "module!function" per
#                          line, "#" comments and blank lines ignored. A binary
#                          with no such file fails the check.
#   win98-first.exports    the exports of Windows 98 first edition that a
#   win98-second.exports   driver may import, and the same for Second Edition,
#                          in the same line form. They are made from the
#                          Windows 98 DDK libraries and the systems' files
#                          (task 0.10); until they exist, a binary to check
#                          fails the check for lack of them.
#
# Binaries: every *.sys under -BinDir (default out\bin, git-ignored); with
# -Dll, every *.dll instead (the user-mode DLLs, such as the printer port
# monitor rdcuprmn.dll). A VxD is an LE image with no import table and is not
# read here. With no binary there is nothing to check and the check passes:
# it is trivially true until binaries exist.
#
# -NoFloors: the two Windows 98 kernel lists are not read, for a user-mode
# image, whose modules (kernel32, user32, advapi32, winspool.drv) are no
# kernel's. Its own list is then the only check, as it is for the test
# miniport's usbndis5.measure.
#
# -ExactExe <file>: check one user-mode executable. Its import list
# must match both ways, and the kernel floors do not apply.
#
# The import tables are read from the PE image directly (PE32 and PE32+),
# with no tool of any toolchain.
#
# -Amd64: the binaries are for the 64-bit systems (Windows XP x64 and later):
# each must be an amd64 image, its list is <binary>.amd64.imports, and the two
# Windows 98 lists are not read. Without it an amd64 *.sys is held to the
# Windows 98 lists like any other, so one built into the wrong folder fails.
#
# -SelfTest reads the imports of a system program, then plants an import
# outside a list and expects the check to fail. Exit 0 when the check
# passes (or, with -SelfTest, when every case is judged as expected); 1
# otherwise.
#
# Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.

[CmdletBinding()]
param(
    [string]$BinDir = "",
    [string]$ListDir = "",
    [switch]$Amd64,
    [switch]$Dll,
    [switch]$NoFloors,
    [switch]$SelfTest,
    [string]$ExactExe = ""
)

$ErrorActionPreference = "Stop"
Set-StrictMode -Version 2.0
if ($ListDir -eq "") { $ListDir = Join-Path $PSScriptRoot "imports" }
if ($BinDir -eq "") { $BinDir = Join-Path $PSScriptRoot "..\out\bin" }

function Get-PeImports {
    # The imports of a PE image as "module!function" (ordinals as "module!#n"),
    # or $null when the bytes are not a PE image.
    param([byte[]]$D)
    if ($D.Length -lt 0x40 -or $D[0] -ne 0x4D -or $D[1] -ne 0x5A) { return $null }
    $pe = [BitConverter]::ToInt32($D, 0x3C)
    if ($pe -lt 0 -or $pe + 24 -gt $D.Length -or [BitConverter]::ToUInt32($D, $pe) -ne 0x4550) { return $null }
    $nsec = [BitConverter]::ToUInt16($D, $pe + 6)
    $optSize = [BitConverter]::ToUInt16($D, $pe + 20)
    $opt = $pe + 24
    $magic = [BitConverter]::ToUInt16($D, $opt)
    if ($magic -eq 0x10B) { $dirs = $opt + 96; $thunk = 4 } elseif ($magic -eq 0x20B) { $dirs = $opt + 112; $thunk = 8 } else { return $null }
    $secs = $opt + $optSize
    $rvaToOff = {
        param([uint32]$Rva)
        for ($s = 0; $s -lt $nsec; $s++) {
            $h = $secs + 40 * $s
            $va = [BitConverter]::ToUInt32($D, $h + 12)
            $raw = [BitConverter]::ToUInt32($D, $h + 16)
            $size = [Math]::Max([BitConverter]::ToUInt32($D, $h + 8), $raw)
            if ($Rva -ge $va -and $Rva -lt $va + $size) { return [int]($Rva - $va + [BitConverter]::ToUInt32($D, $h + 20)) }
        }
        return -1
    }
    $str = {
        param([int]$Off)
        $e = $Off
        while ($e -lt $D.Length -and $D[$e] -ne 0) { $e++ }
        return [System.Text.Encoding]::ASCII.GetString($D, $Off, $e - $Off)
    }
    $out = New-Object System.Collections.Generic.List[string]
    $impRva = [BitConverter]::ToUInt32($D, $dirs + 8)
    if ($impRva -eq 0) { return @() }
    $ent = & $rvaToOff $impRva
    while ($ent -ge 0 -and $ent + 20 -le $D.Length) {
        $nameRva = [BitConverter]::ToUInt32($D, $ent + 12)
        if ($nameRva -eq 0) { break }
        $mod = & $str (& $rvaToOff $nameRva)
        $t = [BitConverter]::ToUInt32($D, $ent)
        if ($t -eq 0) { $t = [BitConverter]::ToUInt32($D, $ent + 16) }
        $p = & $rvaToOff $t
        while ($p -ge 0) {
            if ($thunk -eq 4) { $v = [uint64][BitConverter]::ToUInt32($D, $p); $ordBit = [uint64]2147483648 }
            else { $v = [BitConverter]::ToUInt64($D, $p); $ordBit = [uint64]::Parse("9223372036854775808") }
            if ($v -eq 0) { break }
            if (($v -band $ordBit) -ne 0) { $out.Add(("{0}!#{1}" -f $mod, ($v -band 0xFFFF))) }
            else { $out.Add(("{0}!{1}" -f $mod, (& $str ((& $rvaToOff ([uint32]$v)) + 2)))) }
            $p += $thunk
        }
        $ent += 20
    }
    return @($out)
}

function ConvertTo-ImportKey {
    # "module!function" with the module (a file name) lower-cased and the
    # function left exactly as written: function names are case-sensitive.
    param([string]$Name)
    $bang = $Name.IndexOf('!')
    if ($bang -lt 0) { return $Name.ToLowerInvariant() }
    return $Name.Substring(0, $bang).ToLowerInvariant() + $Name.Substring($bang)
}

function Read-NameList {
    # A list file as a set of "module!function" names (module case-insensitive,
    # function exact).
    param([string]$Path)
    $set = New-Object System.Collections.Generic.HashSet[string]
    foreach ($l in [System.IO.File]::ReadAllLines($Path)) {
        $t = $l.Trim()
        if ($t -eq "" -or $t.StartsWith("#")) { continue }
        [void]$set.Add((ConvertTo-ImportKey $t))
    }
    return ,$set
}

function Test-Binary {
    # Messages for one binary against its list and the floors; none when it passes.
    param([string]$Path, [string]$ListDir, [bool]$UseFloors, [bool]$Is64 = $false, [bool]$Exact = $false)
    $msgs = New-Object System.Collections.Generic.List[string]
    $name = [System.IO.Path]::GetFileName($Path)
    $bytes = [System.IO.File]::ReadAllBytes($Path)
    $imports = Get-PeImports $bytes
    if ($null -eq $imports) { $msgs.Add("${name}: not a PE image"); return @($msgs) }
    $suffix = ".imports"
    if ($Is64) {
        $suffix = ".amd64.imports"
        if ([BitConverter]::ToUInt16($bytes, [BitConverter]::ToInt32($bytes, 0x3C) + 4) -ne 0x8664) { $msgs.Add("${name}: not an amd64 image") }
    }
    $listFile = Join-Path $ListDir ([System.IO.Path]::GetFileNameWithoutExtension($Path) + $suffix)
    if (-not (Test-Path -LiteralPath $listFile -PathType Leaf)) {
        $msgs.Add("${name}: no import list at $listFile")
        return @($msgs)
    }
    $allowed = Read-NameList $listFile
    foreach ($i in $imports) {
        $key = ConvertTo-ImportKey $i
        if (-not $allowed.Contains($key)) { $msgs.Add("${name}: imports $i, which its list does not allow") }
        elseif ($Exact) { [void]$allowed.Remove($key) }
    }
    if ($Exact) {
        foreach ($key in $allowed) { $msgs.Add("${name}: listed import $key is missing from the image") }
    }
    if ($UseFloors) {
        foreach ($floor in @("win98-first", "win98-second")) {
            $f = Join-Path $ListDir "$floor.exports"
            if (-not (Test-Path -LiteralPath $f -PathType Leaf)) {
                $msgs.Add("${name}: no export list $f (roadmap task 0.10), so its imports cannot be held to that system")
                continue
            }
            $ex = Read-NameList $f
            foreach ($i in $imports) {
                if (-not $ex.Contains((ConvertTo-ImportKey $i))) { $msgs.Add("${name}: imports $i, which $floor does not export") }
            }
        }
    }
    return @($msgs)
}

if ($SelfTest) {
    $failures = 0
    $total = 7
    $sample = Join-Path $env:SystemRoot "System32\cmd.exe"
    if (-not (Test-Path -LiteralPath $sample)) { Write-Host "self-test: no sample program at $sample"; exit 1 }
    $base = Join-Path ([System.IO.Path]::GetTempPath()) ("rdcu-imp-" + [guid]::NewGuid().ToString("N"))
    try {
        $lists = Join-Path $base "lists"
        New-Item -ItemType Directory -Force -Path $lists | Out-Null
        $copy = Join-Path $base "sample.sys"
        Copy-Item -LiteralPath $sample -Destination $copy
        $imports = @(Get-PeImports ([System.IO.File]::ReadAllBytes($copy)))
        if ($imports.Count -lt 5) { Write-Host "self-test FAILED: read only $($imports.Count) imports from the sample"; $failures++ }
        $listFile = Join-Path $lists "sample.imports"
        function Put { param([string]$P, [string[]]$Lines) [System.IO.File]::WriteAllText($P, ((@("# a list") + $Lines) -join "`r`n") + "`r`n") }
        # Case 1: every import listed: passes.
        Put $listFile $imports
        $m = @(Test-Binary $copy $lists $false)
        if ($m.Count -ne 0) { Write-Host "self-test FAILED: a complete list did not pass: $($m -join '; ')"; $failures++ }
        # Case 2: one import planted outside the list: fails and names it.
        Put $listFile @($imports | Select-Object -Skip 1)
        $m = @(Test-Binary $copy $lists $false)
        if ($m.Count -ne 1 -or $m[0] -notmatch [regex]::Escape($imports[0])) { Write-Host "self-test FAILED: a planted import was not named: $($m -join '; ')"; $failures++ }
        # Case 3: no list for the binary: fails.
        Remove-Item -LiteralPath $listFile
        $m = @(Test-Binary $copy $lists $false)
        if ($m.Count -ne 1 -or $m[0] -notmatch "no import list") { Write-Host "self-test FAILED: a binary with no list did not fail"; $failures++ }
        # Case 4: the floors absent: fails when a binary is to be checked.
        Put $listFile $imports
        $m = @(Test-Binary $copy $lists $true)
        if ($m.Count -lt 1 -or $m[0] -notmatch "no export list") { Write-Host "self-test FAILED: absent export lists did not fail"; $failures++ }
        # Case 5: a floor that lacks one import: fails and names it.
        Put (Join-Path $lists "win98-first.exports") @($imports | Select-Object -Skip 1)
        Put (Join-Path $lists "win98-second.exports") $imports
        $m = @(Test-Binary $copy $lists $true)
        if ($m.Count -ne 1 -or $m[0] -notmatch "win98-first does not export") { Write-Host "self-test FAILED: a gap in the first-edition floor was not named: $($m -join '; ')"; $failures++ }
        # Case 6: both floors complete: passes.
        Put (Join-Path $lists "win98-first.exports") $imports
        $m = @(Test-Binary $copy $lists $true)
        if ($m.Count -ne 0) { Write-Host "self-test FAILED: complete floors did not pass: $($m -join '; ')"; $failures++ }
        # Case 7: bytes that are not a PE image: fails.
        [System.IO.File]::WriteAllBytes((Join-Path $base "junk.sys"), [byte[]](1, 2, 3, 4))
        $m = @(Test-Binary (Join-Path $base "junk.sys") $lists $true)
        if ($m.Count -ne 1 -or $m[0] -notmatch "not a PE") { Write-Host "self-test FAILED: a non-PE file did not fail"; $failures++ }
        # Case 8: a function name differing only in case is not the listed one
        # (the module's case does not matter): fails against list and floor.
        $total++
        $flip = $imports[0]
        $bang = $flip.IndexOf('!')
        $fn = $flip.Substring($bang + 1)
        $swapped = if ($fn -cmatch '[a-z]') { $fn.ToUpperInvariant() } else { $fn.ToLowerInvariant() }
        if ($swapped -ceq $fn) { Write-Host "self-test FAILED: no case to swap in $flip"; $failures++ }
        $variant = $flip.Substring(0, $bang).ToUpperInvariant() + "!" + $swapped
        Put $listFile @(@($variant) + @($imports | Select-Object -Skip 1))
        Put (Join-Path $lists "win98-first.exports") $imports
        $m = @(Test-Binary $copy $lists $false)
        if ($m.Count -ne 1 -or $m[0] -notmatch "does not allow") { Write-Host "self-test FAILED: an import differing only in function case passed the list: $($m -join '; ')"; $failures++ }
        Put $listFile $imports
        Put (Join-Path $lists "win98-first.exports") @(@($variant) + @($imports | Select-Object -Skip 1))
        $m = @(Test-Binary $copy $lists $true)
        if ($m.Count -ne 1 -or $m[0] -notmatch "win98-first does not export") { Write-Host "self-test FAILED: an import differing only in function case passed the floor: $($m -join '; ')"; $failures++ }
        # Case 9: a PE32 image built here, one named import and one by ordinal
        # (flag 0x80000000 set), decodes to exactly those two.
        $total++
        $fx = New-Object byte[] 0x400
        $put = {
            param([int]$At, [uint32]$V, [int]$Len)
            [Array]::Copy([BitConverter]::GetBytes($V), 0, $fx, $At, $Len)
        }
        $fx[0] = 0x4D; $fx[1] = 0x5A
        & $put 0x3C 0x40 4
        & $put 0x40 0x4550 4                 # PE signature
        & $put 0x46 1 2                      # one section
        & $put 0x54 0xE0 2                   # optional header size
        & $put 0x58 0x10B 2                  # PE32 magic
        & $put (0x58 + 96 + 8) 0x1000 4      # import directory RVA
        & $put 0x140 0x200 4                 # section: virtual size
        & $put 0x144 0x1000 4                # section: virtual address
        & $put 0x148 0x200 4                 # section: raw size
        & $put 0x14C 0x200 4                 # section: raw pointer
        $s = 0x200                           # RVA 0x1000 is file offset 0x200
        & $put ($s + 0)  0x1030 4            # descriptor: OriginalFirstThunk
        & $put ($s + 12) 0x1050 4            # descriptor: name
        & $put ($s + 16) 0x1030 4            # descriptor: FirstThunk
        & $put ($s + 0x30) 0x1060 4          # thunk 1: hint/name RVA
        & $put ($s + 0x34) 2147483664 4      # thunk 2: ordinal 16
        [Array]::Copy([System.Text.Encoding]::ASCII.GetBytes("test.dll"), 0, $fx, $s + 0x50, 8)
        [Array]::Copy([System.Text.Encoding]::ASCII.GetBytes("Foo"), 0, $fx, $s + 0x62, 3)
        $got = @(Get-PeImports $fx)
        if ($got.Count -ne 2 -or $got[0] -cne "test.dll!Foo" -or $got[1] -cne "test.dll!#16") { Write-Host "self-test FAILED: the built PE32 decoded to: $($got -join ', ')"; $failures++ }
        # An amd64 image with -Amd64: its own list, no Windows 98 list; and a
        # 32-bit one refused.
        $total += 2
        Put (Join-Path $lists "sample.amd64.imports") $imports
        $m = @(Test-Binary $copy $lists $false $true)
        $want = if ([BitConverter]::ToUInt16([System.IO.File]::ReadAllBytes($copy), [BitConverter]::ToInt32([System.IO.File]::ReadAllBytes($copy), 0x3C) + 4) -eq 0x8664) { 0 } else { 1 }
        if ($m.Count -ne $want) { Write-Host "self-test FAILED: an amd64 image did not pass its amd64 list: $($m -join '; ')"; $failures++ }
        [System.IO.File]::WriteAllBytes((Join-Path $base "fx.sys"), $fx)
        Put (Join-Path $lists "fx.amd64.imports") $got
        $m = @(Test-Binary (Join-Path $base "fx.sys") $lists $false $true)
        if ($m.Count -ne 1 -or $m[0] -notmatch "not an amd64 image") { Write-Host "self-test FAILED: a 32-bit image passed as amd64: $($m -join '; ')"; $failures++ }
        # Case 10: a PE32 image (32-bit system program, when present) reads
        # its imports, with ordinals told from names, and passes its own list.
        $wow = Join-Path $env:SystemRoot "SysWOW64\cmd.exe"
        if (Test-Path -LiteralPath $wow) {
            $total++
            $copy32 = Join-Path $base "sample32.sys"
            Copy-Item -LiteralPath $wow -Destination $copy32
            $d32 = [System.IO.File]::ReadAllBytes($copy32)
            $imp32 = @(Get-PeImports $d32)
            $pe32 = [BitConverter]::ToInt32($d32, 0x3C)
            if ([BitConverter]::ToUInt16($d32, $pe32 + 24) -ne 0x10B) { Write-Host "self-test FAILED: $wow is not PE32"; $failures++ }
            if ($imp32.Count -lt 5 -or @($imp32 | Where-Object { $_ -notmatch '^[^!]+!(#\d+|[A-Za-z_@?$][\w@?$.]*)$' }).Count -ne 0) { Write-Host "self-test FAILED: PE32 imports read wrongly ($($imp32.Count))"; $failures++ }
            Put (Join-Path $lists "sample32.imports") $imp32
            $m = @(Test-Binary $copy32 $lists $false)
            if ($m.Count -ne 0) { Write-Host "self-test FAILED: a complete PE32 list did not pass: $($m -join '; ')"; $failures++ }
        } else {
            Write-Host "self-test: no 32-bit sample at $wow, PE32 case skipped"
        }
        # Case 11: a user-mode DLL (-Dll -NoFloors): its own list is the
        # check, and an import outside the list fails.
        $total += 2
        [System.IO.File]::WriteAllBytes((Join-Path $base "fx.dll"), $fx)
        Put (Join-Path $lists "fx.imports") $got
        $m = @(Test-Binary (Join-Path $base "fx.dll") $lists $false)
        if ($m.Count -ne 0) { Write-Host "self-test FAILED: a DLL with its complete list did not pass: $($m -join '; ')"; $failures++ }
        Put (Join-Path $lists "fx.imports") @($got | Select-Object -Skip 1)
        $m = @(Test-Binary (Join-Path $base "fx.dll") $lists $false)
        if ($m.Count -ne 1 -or $m[0] -notmatch "does not allow") { Write-Host "self-test FAILED: a DLL import outside its list passed: $($m -join '; ')"; $failures++ }
        # Case 12: -ExactExe rejects differences in either direction.
        $total += 2
        $exe = Join-Path $base "exact.exe"
        $exactList = Join-Path $lists "exact.imports"
        [System.IO.File]::WriteAllBytes($exe, $fx)
        Put $exactList ($got + @("KERNEL32.DLL!AbsentFromFixture"))
        $m = @(Test-Binary $exe $lists $false $false $true)
        if ($m.Count -ne 1 -or $m[0] -notmatch "listed import.*is missing from the image") { Write-Host "self-test FAILED: -ExactExe accepted a missing import: $($m -join '; ')"; $failures++ }
        Put $exactList @($got | Select-Object -Skip 1)
        $m = @(Test-Binary $exe $lists $false $false $true)
        if ($m.Count -ne 1 -or $m[0] -notmatch "does not allow") { Write-Host "self-test FAILED: -ExactExe accepted an extra import: $($m -join '; ')"; $failures++ }
    } finally {
        Remove-Item -LiteralPath $base -Recurse -Force -ErrorAction SilentlyContinue
    }
    Write-Host "check-imports self-test: $total cases, $failures failures"
    if ($failures -gt 0) { exit 1 }
    exit 0
}

if ($ExactExe) {
    $msgs = @(Test-Binary $ExactExe $ListDir $false $false $true)
    if ($msgs.Count) {
        $msgs | ForEach-Object { Write-Host "ERROR: import check: $_" }
        exit 1
    }
    Write-Host "OK: executable imports exactly match its list"
    exit 0
}

$bins = @()
$pattern = if ($Dll) { "*.dll" } else { "*.sys" }
if (Test-Path -LiteralPath $BinDir -PathType Container) {
    $bins = @(Get-ChildItem -LiteralPath $BinDir -Filter $pattern -File -Recurse)
}
if ($bins.Count -eq 0) {
    if ($Dll) { Write-Host "OK: import check: no DLL under $BinDir yet, nothing to check" }
    else { Write-Host "OK: import check: no WDM binary under $BinDir yet, nothing to check" }
    exit 0
}
$bad = 0
foreach ($b in $bins) {
    $msgs = @(Test-Binary $b.FullName $ListDir ((-not $Amd64) -and (-not $NoFloors)) ([bool]$Amd64))
    foreach ($m in $msgs) { Write-Host "ERROR: import check: $m"; $bad++ }
}
if ($bad -gt 0) { exit 1 }
if ($Amd64) { Write-Host "OK: import check: $($bins.Count) amd64 binaries within their lists" }
elseif ($Dll -and $NoFloors) { Write-Host "OK: import check: $($bins.Count) DLLs within their lists" }
elseif ($Dll) { Write-Host "OK: import check: $($bins.Count) DLLs within their lists and both Windows 98 floors" }
else { Write-Host "OK: import check: $($bins.Count) binaries within their lists and both Windows 98 floors" }
exit 0
