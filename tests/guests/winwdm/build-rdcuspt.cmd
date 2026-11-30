@echo off
rem build-rdcuspt.cmd <MSVC 6.0 folder> <output folder>
rem Builds rdcuspt.c, the rig's pass-through probe (case uasf2), with Visual
rem C++ 6.0 (the folder that holds VC98 and Common) and its kernel32.lib, with
rem no C run time: <output>\rdcuspt.exe, a console program of subsystem
rem version 3.10 (32-bit; its structures are the 32-bit ones). Not tracked.
setlocal
if "%~2"=="" goto usage
set "VC=%~1"
set "OUT=%~2"
set "HERE=%~dp0"
if not exist "%VC%\VC98\BIN\CL.EXE" goto novc
if not exist "%OUT%\" md "%OUT%"
set "PATH=%VC%\VC98\BIN;%VC%\Common\MSDev98\Bin;%PATH%"
set "INCLUDE=%VC%\VC98\INCLUDE"
set "LIB="
cl /nologo /c /W3 /WX /O1 /GF /Zl /GX- /Gs99999 /D_X86_=1 /DWIN32 /DNDEBUG /Fo"%OUT%\rdcuspt.obj" "%HERE%rdcuspt.c"
if errorlevel 1 exit /b 1
link /nologo /entry:mainCRTStartup /nodefaultlib /release /incremental:no /subsystem:console,3.10 /out:"%OUT%\rdcuspt.exe" "%OUT%\rdcuspt.obj" "%VC%\VC98\LIB\KERNEL32.LIB"
if errorlevel 1 exit /b 1
exit /b 0
:novc
echo no VC98\BIN\CL.EXE under %VC%
exit /b 1
:usage
echo usage: build-rdcuspt.cmd msvc6-folder output-folder
exit /b 1
