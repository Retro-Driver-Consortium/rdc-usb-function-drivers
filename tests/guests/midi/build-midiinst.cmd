@echo off
rem build-midiinst.cmd <compiler folder> <output folder> [amd64]
rem Builds midiinst.c, the MIDI rig's installer, which is kept out of
rem midigd.exe because Windows 98 SE lacks SetupCopyOEMInfA.
rem   without amd64: <compiler folder> holds VC98 and Common (MSVC 6.0):
rem     <output>\midiinst.exe, the x86 program for 2000 and XP x86.
rem   with amd64: <compiler folder> is a Windows Driver Kit 7.1 folder:
rem     <output>\midiinst64.exe, the native amd64 program for XP x64,
rem     where DIF_INSTALLDEVICE is refused under WOW64.
rem Not tracked.
setlocal EnableExtensions
if "%~2"=="" goto usage
set "KIT=%~1"
set "OUT=%~2"
set "HERE=%~dp0"
if not exist "%OUT%\" md "%OUT%"
if /i "%~3"=="amd64" goto amd64
if not exist "%KIT%\VC98\BIN\CL.EXE" goto nokit
set "PATH=%KIT%\VC98\BIN;%KIT%\Common\MSDev98\Bin;%PATH%"
set "INCLUDE=%KIT%\VC98\INCLUDE"
set "LIB=%KIT%\VC98\LIB"
cl /nologo /W3 /O1 /DWIN32 /D_WIN32_WINNT=0x0500 /DNDEBUG /Fe"%OUT%\midiinst.exe" /Fo"%OUT%\midiinst.obj" "%HERE%midiinst.c" "%LIB%\SETUPAPI.LIB"
if errorlevel 1 exit /b 1
if not exist "%OUT%\midiinst.exe" exit /b 1
exit /b 0

:amd64
if not exist "%KIT%\bin\x86\amd64\cl.exe" goto nokit
set "PATH=%KIT%\bin\x86\amd64;%PATH%"
set "INCLUDE=%KIT%\inc\api;%KIT%\inc\crt"
set "LIB=%KIT%\lib\win7\amd64;%KIT%\lib\Crt\amd64"
cl /nologo /W3 /O1 /GS- /MT /D_AMD64_ /DAMD64 /D_WIN32_WINNT=0x0501 /DWIN32 /DNDEBUG /Fe"%OUT%\midiinst64.exe" /Fo"%OUT%\midiinst64.obj" "%HERE%midiinst.c" setupapi.lib
if errorlevel 1 exit /b 1
if not exist "%OUT%\midiinst64.exe" exit /b 1
exit /b 0

:nokit
echo no compiler under %KIT%
exit /b 1
:usage
echo usage: build-midiinst.cmd compiler-folder output-folder [amd64]
exit /b 1
