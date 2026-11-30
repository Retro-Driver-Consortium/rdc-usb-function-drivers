@echo off
rem build-rdcusbw.cmd <MSVC 6.0 folder> <output folder>
rem Builds the uasbig test program into the output folder.
rem Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
setlocal
if "%~2"=="" goto usage
set "VC=%~1\VC98"
set "OUT=%~2"
if not exist "%VC%\BIN\CL.EXE" goto usage
if not exist "%OUT%\" md "%OUT%"
set "PATH=%VC%\BIN;%~1\Common\MSDev98\Bin;%PATH%"
set "INCLUDE=%VC%\INCLUDE"
set "LIB=%VC%\LIB"
cl /nologo /c /W3 /WX /O1 /MT /Fo"%OUT%\rdcusbw.obj" "%~dp0rdcusbw.c"
if errorlevel 1 exit /b 1
link /nologo /release /incremental:no /subsystem:console,4.00 /out:"%OUT%\rdcusbw.exe" "%OUT%\rdcusbw.obj" kernel32.lib advapi32.lib
exit /b %ERRORLEVEL%
:usage
echo usage: build-rdcusbw.cmd msvc6-folder output-folder
exit /b 1
