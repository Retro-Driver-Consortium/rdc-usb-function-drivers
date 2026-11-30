# Build the Windows 95 StoreJet probe with MSVC 6.0; no C runtime.
param([Parameter(Mandatory=$true)][string]$Out,
      [string]$Msvc=$env:RDCU_MSVC6)
$ErrorActionPreference='Stop'
$Out=[IO.Path]::GetFullPath($Out)
[void](New-Item -ItemType Directory -Force -Path $Out)
$source=Join-Path $PSScriptRoot 'st95.c'
$build=Join-Path $Out 'build-st95.cmd'
@"
@echo off
call "$Msvc\VC98\Bin\VCVARS32.BAT"
cl /nologo /W4 /WX /Os /Zl /c "$source" /Fo"$Out\st95.obj"
if errorlevel 1 exit /b 1
link /nologo /nodefaultlib /entry:start@0 /subsystem:console,4.0 /machine:ix86 /out:"$Out\RST95.EXE" "$Out\st95.obj" kernel32.lib
"@ | Set-Content -LiteralPath $build -Encoding ascii
& cmd /c $build
exit $LASTEXITCODE
