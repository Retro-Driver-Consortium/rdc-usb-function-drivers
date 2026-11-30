@echo off
rem build-vidgd.cmd <MSVC 6.0 folder> <Windows 2000 DDK folder> <output folder>
rem Builds vidgd.c, the webcam rig's guest program, with Visual C++ 6.0 (the
rem folder that holds VC98 and Common) and the Windows 2000 DDK's ks.h and
rem ksmedia.h (its inc folder, ahead of VC98's own, older ks.h, as usb-wdm-free's
rem src/video/uvc98/m1cap.cmd sets them): <output>\vidgd.exe, a console
rem program of subsystem 4.0 for Windows 98 SE, 2000 and XP. It uses SetupAPI
rem (the device interface calls Windows 98 SE's setupapi.dll exports, as
rem m1cap.exe read there), Video for Windows' capGetDriverDescriptionA, and,
rem loaded at run time, cfgmgr32 and ksuser. Not tracked.
setlocal
if "%~3"=="" goto usage
set "VC=%~1"
set "DDK=%~2"
set "OUT=%~3"
set "HERE=%~dp0"
if not exist "%VC%\VC98\BIN\CL.EXE" goto novc
if not exist "%DDK%\inc\ks.h" goto noddk
if not exist "%OUT%\" md "%OUT%"
set "PATH=%VC%\VC98\BIN;%VC%\Common\MSDev98\Bin;%PATH%"
set "INCLUDE=%DDK%\inc;%VC%\VC98\INCLUDE"
set "LIB=%VC%\VC98\LIB"
cl /nologo /W3 /O1 /DWIN32 /DNDEBUG /Fe"%OUT%\vidgd.exe" /Fo"%OUT%\vidgd.obj" "%HERE%vidgd.c" /link /SUBSYSTEM:CONSOLE,4.00 SETUPAPI.LIB VFW32.LIB USER32.LIB ADVAPI32.LIB VERSION.LIB
if errorlevel 1 exit /b 1
if not exist "%OUT%\vidgd.exe" exit /b 1
exit /b 0
:novc
echo no VC98\BIN\CL.EXE under %VC%
exit /b 1
:noddk
echo no inc\ks.h under %DDK%
exit /b 1
:usage
echo usage: build-vidgd.cmd msvc6-folder w2k-ddk-folder output-folder
exit /b 1
