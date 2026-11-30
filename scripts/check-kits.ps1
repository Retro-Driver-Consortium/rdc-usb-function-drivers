# check-kits.ps1 - every script that takes MSVC 6.0, Open Watcom or the
# WDK 7.1 from the environment (RDCU_MSVC6, WATCOM, RDCU_WDK71) also looks
# in the repository's tools\ folder when the variable is not set:
# tools\MSVC600 or tools\msvc6, tools\watcom, and tools\WinDDK71. This
# check parses each script and fails one that reads the variable and has no
# such fallback, word for word, as a statement of its top level before the
# variable's first read (a comment or a string does not count); with
# -SelfTest it runs the check on a script text of each kind and requires the
# verdicts.
#
#   powershell -NoProfile -ExecutionPolicy Bypass -File scripts\check-kits.ps1 [-SelfTest]
#
# Exit 0 when every script is covered; 1 otherwise.
#
# Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.

[CmdletBinding()]
param([switch]$SelfTest)

$ErrorActionPreference = "Stop"
Set-StrictMode -Version 2.0

# The fallback each script carries, statement for statement: one if
# statement per kit, at the script's top level, before any other read of
# the variable.
$Fallback = @{
    "RDCU_MSVC6" = 'if (-not $env:RDCU_MSVC6) { foreach ($kitName in @("MSVC600", "msvc6")) { $kitDir = Join-Path $Root "tools\$kitName"; if (Test-Path -LiteralPath (Join-Path $kitDir "VC98\BIN\CL.EXE")) { $env:RDCU_MSVC6 = $kitDir; break } } }'
    "WATCOM"     = 'if (-not $env:WATCOM) { $kitDir = Join-Path $Root "tools\watcom"; if (Test-Path -LiteralPath $kitDir) { $env:WATCOM = $kitDir } }'
    "RDCU_WDK71" = 'if (-not $env:RDCU_WDK71) { $kitDir = Join-Path $Root "tools\WinDDK71"; if (Test-Path -LiteralPath (Join-Path $kitDir "bin\x86\amd64\cl.exe")) { $env:RDCU_WDK71 = $kitDir } }'
}

# Returns the names of the kits that Text reads from the environment with no
# fallback to tools\ before its first read. The text is parsed as
# PowerShell, so a comment or a string that holds the fallback's words is
# not a fallback: only a statement of the script's own top level counts.
function Get-Missing([string]$Text) {
    $tokens = $null
    $errors = $null
    $ast = [System.Management.Automation.Language.Parser]::ParseInput($Text, [ref]$tokens, [ref]$errors)
    $miss = @()
    foreach ($kit in @("RDCU_MSVC6", "WATCOM", "RDCU_WDK71")) {
        $reads = @($ast.FindAll({ param($a) $a -is [System.Management.Automation.Language.VariableExpressionAst] -and
                                            $a.VariablePath.UserPath -eq "env:$kit" }, $true))
        if ($reads.Count -eq 0) { continue }
        $top = @($ast.FindAll({ param($a) $a -is [System.Management.Automation.Language.IfStatementAst] -and
                                          $a.Parent -is [System.Management.Automation.Language.NamedBlockAst] -and
                                          [object]::ReferenceEquals($a.Parent.Parent, $ast) -and
                                          $a.Extent.Text -ceq $Fallback[$kit] }, $true))
        if ($top.Count -eq 0) { $miss += $kit; continue }
        $start = $top[0].Extent.StartOffset
        if (@($reads | Where-Object { $_.Extent.StartOffset -lt $start }).Count -ne 0) { $miss += $kit }
    }
    return $miss
}

if ($SelfTest) {
    $m = $Fallback["RDCU_MSVC6"]
    $w = $Fallback["WATCOM"]
    $k = $Fallback["RDCU_WDK71"]
    $nl = "`r`n"
    $cases = @(
        @{ Name = "both fallbacks, then the reads"; Text = $m + $nl + $w + $nl + '$a = $env:RDCU_MSVC6; $b = $env:WATCOM'; Want = "" },
        @{ Name = "no kit read"; Text = '$a = 1'; Want = "" },
        @{ Name = "no MSVC fallback"; Text = $w + $nl + '$a = $env:RDCU_MSVC6; $b = $env:WATCOM'; Want = "RDCU_MSVC6" },
        @{ Name = "no Watcom fallback"; Text = $m + $nl + '$a = $env:RDCU_MSVC6; $b = $env:WATCOM'; Want = "WATCOM" },
        @{ Name = "the MSVC fallback in a line comment"; Text = '# ' + $m + $nl + $w + $nl + '$a = $env:RDCU_MSVC6'; Want = "RDCU_MSVC6" },
        @{ Name = "the Watcom assignment in a line comment"; Text = $m + $nl + '$b = $env:WATCOM' + $nl + '# $env:WATCOM = $kitDir'; Want = "WATCOM" },
        @{ Name = "the MSVC fallback in a block comment"; Text = '<#' + $nl + $m + $nl + '#>' + $nl + '$a = $env:RDCU_MSVC6'; Want = "RDCU_MSVC6" },
        @{ Name = "the Watcom fallback in a string"; Text = '$s = ''' + $w.Replace("'", "''") + '''' + $nl + '$b = $env:WATCOM'; Want = "WATCOM" },
        @{ Name = "a read before the MSVC fallback"; Text = '$a = $env:RDCU_MSVC6' + $nl + $m + $nl + $w; Want = "RDCU_MSVC6" },
        @{ Name = "the Watcom fallback with another folder"; Text = $m + $nl + $w.Replace("tools\watcom", "tools\wat") + $nl + '$b = $env:WATCOM'; Want = "WATCOM" },
        @{ Name = "the MSVC fallback inside a function"; Text = 'function f { ' + $m + ' }' + $nl + $w + $nl + '$a = $env:RDCU_MSVC6'; Want = "RDCU_MSVC6" },
        @{ Name = "all three fallbacks, then the reads"; Text = $m + $nl + $w + $nl + $k + $nl + '$a = $env:RDCU_MSVC6; $b = $env:WATCOM; $c = $env:RDCU_WDK71'; Want = "" },
        @{ Name = "no WDK fallback"; Text = $m + $nl + $w + $nl + '$c = $env:RDCU_WDK71'; Want = "RDCU_WDK71" },
        @{ Name = "the WDK fallback in a line comment"; Text = $m + $nl + $w + $nl + '# ' + $k + $nl + '$c = $env:RDCU_WDK71'; Want = "RDCU_WDK71" },
        @{ Name = "a read before the WDK fallback"; Text = '$c = $env:RDCU_WDK71' + $nl + $m + $nl + $w + $nl + $k; Want = "RDCU_WDK71" },
        @{ Name = "the WDK fallback with another folder"; Text = $m + $nl + $w + $nl + $k.Replace("tools\WinDDK71", "tools\WinDDK71b") + $nl + '$c = $env:RDCU_WDK71'; Want = "RDCU_WDK71" }
    )
    $fails = 0
    foreach ($c in $cases) {
        $got = @(Get-Missing $c.Text) -join ","
        if ($got -ne $c.Want) { Write-Host "check-kits.ps1: self-test: $($c.Name): got '$got', want '$($c.Want)'"; $fails++ }
    }
    if ($fails -ne 0) { exit 1 }
    Write-Host "check-kits.ps1: self-test passed"
    exit 0
}

$bad = 0
$n = 0
foreach ($f in (Get-ChildItem -LiteralPath $PSScriptRoot -Filter "*.ps1")) {
    if ($f.Name -eq "check-kits.ps1") { continue }
    $text = [System.IO.File]::ReadAllText($f.FullName)
    $miss = @(Get-Missing $text)
    if ($text -match 'env:RDCU_MSVC6|env:WATCOM|env:RDCU_WDK71') { $n++ }
    if ($miss.Count -ne 0) { Write-Host "check-kits.ps1: $($f.Name): no tools\ fallback for $($miss -join ', ')"; $bad++ }
}
if ($bad -ne 0) { exit 1 }
Write-Host "check-kits.ps1: $n scripts read the kits, each with its tools\ fallback"
exit 0
