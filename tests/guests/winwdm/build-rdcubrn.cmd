@echo off
rem build-rdcubrn.cmd <MSVC 6.0 folder> <output folder>
rem Builds rdcubrn.c, the SPTI writer program of case uasburn, with Visual C++
rem 6.0 (the folder that holds VC98 and Common): <output>\rdcubrn.exe, a
rem 32-bit console program of subsystem version 5.00. Not tracked.
rem Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
setlocal
if "%~2"=="" goto usage
set "VC=%~1"
set "OUT=%~2"
if not exist "%VC%\VC98\BIN\CL.EXE" goto usage
if not exist "%OUT%\" md "%OUT%"
set "PATH=%VC%\VC98\BIN;%VC%\Common\MSDev98\Bin;%PATH%"
set "INCLUDE=%VC%\VC98\INCLUDE"
set "LIB=%VC%\VC98\LIB"
cl /nologo /W3 /WX /O1 /MT /DWIN32 /Fe"%OUT%\rdcubrn.exe" /Fo"%OUT%\rdcubrn.obj" "%~dp0rdcubrn.c" /link /subsystem:console,5.00 /incremental:no kernel32.lib advapi32.lib
exit /b %ERRORLEVEL%
:usage
echo usage: build-rdcubrn.cmd msvc6-folder output-folder
exit /b 1
