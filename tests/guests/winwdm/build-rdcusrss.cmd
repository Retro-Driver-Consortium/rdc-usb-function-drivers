@echo off
rem build-rdcusrss.cmd <MSVC 6.0 folder> <output folder>
rem Builds rdcusrss.c, the rig's serial session program, with Visual C++ 6.0
rem (the folder that holds VC98 and Common) and its kernel32.lib and
rem advapi32.lib, with no C run time: <output>\rdcusrss.exe, a console
rem program of subsystem version 3.10, so that Windows NT 3.51 runs it as
rem well as NT 4.0 and Windows 95. Not tracked.
setlocal DisableDelayedExpansion
set "VC=%RDCU_RIG_VC%"
if not defined VC set "VC=%~1"
if not defined VC goto usage
set "OUT=%RDCU_RIG_OUT%"
if not defined OUT set "OUT=%~2"
if not defined OUT goto usage
set "HERE=%~dp0"
if not exist "%VC%\VC98\BIN\CL.EXE" goto novc
if not exist "%OUT%\" md "%OUT%"
set "PATH=%VC%\VC98\BIN;%VC%\Common\MSDev98\Bin;%PATH%"
set "INCLUDE=%VC%\VC98\INCLUDE"
set "LIB="
cl /nologo /c /W3 /WX /O1 /GF /Zl /GX- /Gs99999 /D_X86_=1 /DWIN32 /DNDEBUG /Fo"%OUT%\rdcusrss.obj" "%HERE%rdcusrss.c"
if errorlevel 1 exit /b 1
link /nologo /entry:mainCRTStartup /nodefaultlib /release /incremental:no /subsystem:console,3.10 /out:"%OUT%\rdcusrss.exe" "%OUT%\rdcusrss.obj" "%VC%\VC98\LIB\KERNEL32.LIB" "%VC%\VC98\LIB\ADVAPI32.LIB"
if errorlevel 1 exit /b 1
exit /b 0
:novc
echo no VC98\BIN\CL.EXE under "%VC%"
exit /b 1
:usage
echo usage: build-rdcusrss.cmd msvc6-folder output-folder
exit /b 1
