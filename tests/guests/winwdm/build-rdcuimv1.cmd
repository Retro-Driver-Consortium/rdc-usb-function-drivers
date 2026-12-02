@echo off
rem build-rdcuimv1.cmd <MSVC 6.0 folder> <output folder>
rem Builds rdcuimv1.c, the IMAPI v1 program of case uasburn, with Visual C++
rem 6.0 (the folder that holds VC98 and Common): <output>\rdcuimv1.exe, a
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
cl /nologo /W3 /WX /O1 /MT /DWIN32 /Fe"%OUT%\rdcuimv1.exe" /Fo"%OUT%\rdcuimv1.obj" "%~dp0rdcuimv1.c" /link /subsystem:console,5.00 /incremental:no /nodefaultlib:uuid.lib kernel32.lib advapi32.lib ole32.lib oleaut32.lib
exit /b %ERRORLEVEL%
:usage
echo usage: build-rdcuimv1.cmd msvc6-folder output-folder
exit /b 1
