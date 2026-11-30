# Attach a Win9x version resource as the final step of an LE VxD link.
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.

function Get-VxdVersionTools([string]$Ddk98) {
    $kit = if ($env:RDCU_VXD_TOOLS) { $env:RDCU_VXD_TOOLS } else { Join-Path $Ddk98 "bin\win98" }
    $dosbox = if ($env:RDCU_DOSBOX_X) { $env:RDCU_DOSBOX_X } else {
        (Get-Command dosbox-x.exe -CommandType Application -ErrorAction Stop).Source
    }
    $kit = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($kit)
    $dosbox = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($dosbox)
    return @{
        Kit = $kit
        DosBox = $dosbox
        Rc = Join-Path $kit "bin16\RC.EXE"
        Attach = Join-Path $kit "ADRC2VXD.EXE"
    }
}

function Add-VxdVersion([string]$Image, [string]$Resource, [string]$Header, [hashtable]$Tools, [string]$WorkRoot, [string]$Log) {
    $kit = (Resolve-Path -LiteralPath $Tools.Kit).Path
    $dosbox = (Resolve-Path -LiteralPath $Tools.DosBox).Path
    $root = (Resolve-Path -LiteralPath $WorkRoot).Path
    $temp = Join-Path $root ("rdcu-vxd-" + [guid]::NewGuid().ToString("N"))
    $work = Join-Path $temp "src\ios\driver"
    $include = Join-Path $temp "src\include"
    $name = [IO.Path]::GetFileNameWithoutExtension($Image)
    $savedVideo = $env:SDL_VIDEODRIVER
    try {
        # Preserve the relative include and mount the caller's scratch directory for DOS writes.
        New-Item -ItemType Directory -Path $work, $include -Force | Out-Null
        Copy-Item -LiteralPath $Header -Destination $include
        Copy-Item -LiteralPath $Resource, $Image -Destination $work
        @"
@echo off
cd \src\ios\driver
d:\bin16\rc.exe -r $name.rc > c:\rc.log
if errorlevel 1 goto done
d:\adrc2vxd.exe $name.pdr $name.res > c:\attach.log
if errorlevel 1 goto done
echo OK>c:\done.txt
:done
exit
"@ | Set-Content -LiteralPath "$temp\build.bat" -Encoding ASCII
        $env:SDL_VIDEODRIVER = "dummy"
        $argsDos = @("-defaultconf", "-fastlaunch", "-silent", "-exit",
            "-c", ('"mount c \"{0}\""' -f $temp), "-c", ('"mount d \"{0}\" -ro"' -f $kit),
            "-c", "c:", "-c", "build.bat")
        $proc = Start-Process -FilePath $dosbox -ArgumentList $argsDos -WorkingDirectory $temp -WindowStyle Hidden -PassThru
        try {
            if (-not $proc.WaitForExit(30000)) {
                # A PATH shim can launch DOSBox-X as a child process.
                try {
                    & "$env:SystemRoot\System32\taskkill.exe" /PID $proc.Id /T /F 2>&1 | Out-Null
                } finally {
                    throw "DOSBox-X timed out after 30 seconds building $name.pdr; see $Log"
                }
            }
            $exitCode = $proc.ExitCode
        } finally {
            $proc.Dispose()
        }
        $result = Join-Path $work "$name.pdr"
        if ($exitCode -ne 0 -or -not (Test-Path -LiteralPath "$temp\done.txt") -or
            (Get-Item -LiteralPath $result).Length -le (Get-Item -LiteralPath $Image).Length) {
            throw "Win98 RC16 or ADRC2VXD failed for $name.pdr; see $Log"
        }
        Copy-Item -LiteralPath $result -Destination $Image
    } finally {
        $env:SDL_VIDEODRIVER = $savedVideo
        try {
            foreach ($file in @("rc.log", "attach.log")) {
                if (Test-Path -LiteralPath "$temp\$file") {
                    [IO.File]::AppendAllText($Log, [IO.File]::ReadAllText("$temp\$file"))
                }
            }
        } finally {
            if (Test-Path -LiteralPath $temp) {
                $resolvedTemp = (Resolve-Path -LiteralPath $temp).Path
                if ($resolvedTemp -eq [IO.Path]::GetFullPath($temp)) {
                    Remove-Item -LiteralPath $resolvedTemp -Recurse -Force
                }
            }
        }
    }
}
