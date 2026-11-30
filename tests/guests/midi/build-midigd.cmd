@echo off
rem build-midigd.cmd <MSVC 6.0 folder> <output folder>
rem Builds midigd.c, the MIDI rig's guest program, with Visual C++ 6.0 (the
rem folder that holds VC98 and Common): <output>\midigd.exe, a console
rem program of subsystem 4.0, so that Windows 98 SE, 2000 and XP run it.
rem It uses WinMM, SetupAPI, the service control manager and, loaded at run
rem time, cfgmgr32 and powrprof. This is the x86 program only; the by-hand
rem installer that needs a native amd64 build on XP x64 is midiinst.c.
rem Its SetupAPI imports are the six functions Windows 98 SE's own
rem setupapi.dll exports (SetupDiGetClassDevsA, SetupDiEnumDeviceInfo,
rem SetupDiGetDeviceInstanceIdA, SetupDiGetDeviceRegistryPropertyA,
rem SetupDiOpenDevRegKey and SetupDiDestroyDeviceInfoList); SetupDiOpenDevRegKey
rem reads the devnode's NTMPDriver on 9x, which registers no service.
rem SetupCopyOEMInfA is not one of them and stays in midiinst.exe. Not
rem tracked.
setlocal
if "%~2"=="" goto usage
set "VC=%~1"
set "OUT=%~2"
set "HERE=%~dp0"
if not exist "%VC%\VC98\BIN\CL.EXE" goto novc
if not exist "%OUT%\" md "%OUT%"
set "PATH=%VC%\VC98\BIN;%VC%\Common\MSDev98\Bin;%PATH%"
set "INCLUDE=%VC%\VC98\INCLUDE"
set "LIB=%VC%\VC98\LIB"
cl /nologo /W3 /O1 /DWIN32 /DNDEBUG /Fe"%OUT%\midigd.exe" /Fo"%OUT%\midigd.obj" "%HERE%midigd.c" "%VC%\VC98\LIB\WINMM.LIB" "%VC%\VC98\LIB\SETUPAPI.LIB" "%VC%\VC98\LIB\USER32.LIB" "%VC%\VC98\LIB\ADVAPI32.LIB"
if errorlevel 1 exit /b 1
if not exist "%OUT%\midigd.exe" exit /b 1
exit /b 0
:novc
echo no VC98\BIN\CL.EXE under %VC%
exit /b 1
:usage
echo usage: build-midigd.cmd msvc6-folder output-folder
exit /b 1
