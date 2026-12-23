@echo off
rem Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
rem build-rdcusr16.cmd <compiler folder> <output folder>
setlocal DisableDelayedExpansion
set "WATCOM=%~f1"
set "OUT=%~f2"
if "%~1"=="" goto usage
if "%~2"=="" goto usage
set "BIN=%WATCOM%\binnt"
if not exist "%BIN%\wcl.exe" set "BIN=%WATCOM%\binnt64"
if not exist "%BIN%\wcl.exe" goto usage
if not exist "%OUT%\" md "%OUT%"
set "PATH=%BIN%;%PATH%"
set "INCLUDE=%WATCOM%\h;%WATCOM%\h\win"
pushd "%OUT%" || exit /b 1
wcl -q -bt=windows -l=windows -ms -wx -fe=rdcusr16.exe "%~dp0rdcusr16.c"
set "RC=%ERRORLEVEL%"
popd
exit /b %RC%
:usage
echo usage: build-rdcusr16.cmd compiler-folder output-folder
exit /b 1
