# suitelegs.ps1 - compiler legs scheduled separately by the build.
#
# Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.

# Audio shares generated inputs across its parts, and its codegen part needs
# an MSVC leg. CD/DVD requires both host legs to enable its DDK compile checks.
# HID and CD/DVD have no -NoMutants switch.
# The optional switch keeps suite-wide checks on the first emitted leg.
$SuiteLegs = [ordered]@{}
$SuiteLegInfo = @{}
foreach ($entry in @(
    @{ Script = "test-uas.ps1"; Name = "host suite: UAS"; Legs = @("msvc6", "ow"); Heavy = $true; SkipShared = "-NoMapper" }
    @{ Script = "test-contract.ps1"; Name = "host suite: contract"; Legs = @("msvc6", "ow"); Heavy = $true; SkipShared = "-NoHeaders" }
    @{ Script = "test-urbad.ps1"; Name = "host suite: the URB adapter's pure part"; Legs = @("msvc6", "ow", "wdk71-amd64"); Heavy = $true }
    @{ Script = "test-midi.ps1"; Name = "host suite: MIDI"; Legs = @("msvc6", "msvc6o2", "ow", "wdk7"); Heavy = $true }
    @{ Script = "test-video.ps1"; Name = "host suite: video"; Legs = @("msvc6", "ow"); Heavy = $true; SkipShared = "-NoLegs" }
    @{ Script = "test-videosm.ps1"; Name = "host suite: the webcam's WDM file"; Legs = @("msvc6", "ow"); Heavy = $true }
    @{ Script = "test-videofl.ps1"; Name = "host suite: the webcam front end's request policy"; Legs = @("msvc6", "ow"); Heavy = $true }
    @{ Script = "test-videofe.ps1"; Name = "host suite: the webcam's formats and conversion"; Legs = @("msvc6", "ow"); Heavy = $true }
    @{ Script = "test-videopc.ps1"; Name = "host suite: the webcam's controls map"; Legs = @("msvc6", "ow"); Heavy = $true }
    @{ Script = "test-aues.ps1"; Name = "host suite: the audio stream engine"; Legs = @("msvc6", "ow"); Heavy = $true }
    @{ Script = "test-aucore.ps1"; Name = "host suite: the audio core's class table"; Legs = @("msvc6", "ow"); Heavy = $true }
    @{ Script = "test-aufe.ps1"; Name = "host suite: the audio front end's pure part"; Legs = @("msvc6", "ow"); Heavy = $true }
    @{ Script = "test-serial.ps1"; Name = "host suite: serial"; Legs = @("msvc6", "ow", "wdk64"); Heavy = $true }
    @{ Script = "test-srnt.ps1"; Name = "host suite: the serial front end and NT side"; Legs = @("msvc6", "ow"); Heavy = $true }
    @{ Script = "test-printer.ps1"; Name = "host suite: printers"; Legs = @("msvc6", "ow") }
    @{ Script = "test-uasfe.ps1"; Name = "host suite: the UAS WDM front end"; Legs = @("msvc6", "ow", "wdk71-amd64") }
    @{ Script = "test-msxp.ps1"; Name = "host suite: the UAS units on Windows 98 and ME"; Legs = @("msvc6", "ow") }
    @{ Script = "test-msnt.ps1"; Name = "host suite: the storage upper side on NT 3.1 to 4.0"; Legs = @("msvc6", "ow") }
    @{ Script = "test-msis.ps1"; Name = "host suite: the storage upper side to the I/O Supervisor"; Legs = @("msvc6", "ow", "wdk71-amd64") }
    @{ Script = "test-mswd.ps1"; Name = "host suite: the storage WDM front end"; Legs = @("msvc6", "ow", "wdk71-amd64") }
    @{ Script = "test-msfe.ps1"; Name = "host suite: the storage front ends' SRB part"; Legs = @("msvc6", "ow", "wdk71-amd64") }
    @{ Script = "test-prnmon.ps1"; Name = "host suite: the printer port monitor's part"; Legs = @("msvc6", "ow") }
)) {
    $SuiteLegs.Add($entry.Script, $entry.Legs)
    $SuiteLegInfo.Add($entry.Script, $entry)
}

function Get-SuiteLegName([string]$Script, [string]$Leg) {
    return "$($SuiteLegInfo[$Script].Name) ($Leg)"
}
