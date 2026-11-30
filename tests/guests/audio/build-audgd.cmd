@echo off
rem build-audgd.cmd <MSVC 6.0 folder> <output folder> [test]
rem Builds audgd.c, the audio rig's guest program, with Visual C++ 6.0 (the
rem folder that holds VC98 and Common): <output>\audgd.exe, a console program
rem of subsystem 4.0 for Windows 98 SE, 2000 and XP. It uses SetupAPI (the
rem calls Windows 98 SE's setupapi.dll exports, as the webcam rig's vidgd.exe
rem does), WinMM's wave calls, and, loaded at run time, cfgmgr32.
rem Not tracked.
rem With test, also build and run the host wizard fixture.
setlocal
if "%~2"=="" goto usage
if not "%~3"=="" if not "%~3"=="test" goto usage
set "VC=%~1"
set "OUT=%~2"
set "HERE=%~dp0"
if not exist "%VC%\VC98\BIN\CL.EXE" goto novc
if not exist "%OUT%\" md "%OUT%"
set "PATH=%VC%\VC98\BIN;%VC%\Common\MSDev98\Bin;%PATH%"
set "INCLUDE=%VC%\VC98\INCLUDE"
set "LIB=%VC%\VC98\LIB"
cl /nologo /W3 /O1 /DWIN32 /DNDEBUG /Fe"%OUT%\audgd.exe" /Fo"%OUT%\audgd.obj" "%HERE%audgd.c" /link /SUBSYSTEM:CONSOLE,4.00 SETUPAPI.LIB WINMM.LIB USER32.LIB ADVAPI32.LIB
if errorlevel 1 exit /b 1
if not exist "%OUT%\audgd.exe" exit /b 1
if not "%~3"=="test" exit /b 0
cl /nologo /W3 /O1 /DWIN32 /DNDEBUG /Fe"%OUT%\audgd-fixture.exe" /Fo"%OUT%\audgd-fixture.obj" "%HERE%test_setup98.c" /link SETUPAPI.LIB WINMM.LIB USER32.LIB ADVAPI32.LIB
if errorlevel 1 exit /b 1
"%OUT%\audgd-fixture.exe"
exit /b %errorlevel%
:novc
echo no VC98\BIN\CL.EXE under %VC%
exit /b 1
:usage
echo usage: build-audgd.cmd msvc6-folder output-folder [test]
exit /b 1
