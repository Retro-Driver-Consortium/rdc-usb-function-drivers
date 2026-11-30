@echo off
rem build-rdcubtin.cmd <MSVC 6.0 folder> <output folder>
rem Builds the NT boot storage installer as BOOTINST.EXE, console 3.10,
rem with no C run time. The IDE disk driver is left alone.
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
cl /nologo /c /W3 /WX /O1 /GF /Zl /GX- /Gs99999 /D_X86_=1 /DWIN32 /DNDEBUG /Fo"%OUT%\rdcubtin.obj" "%HERE%rdcubtin.c"
if errorlevel 1 exit /b 1
link /nologo /entry:mainCRTStartup /nodefaultlib /release /incremental:no /subsystem:console,3.10 /out:"%OUT%\BOOTINST.EXE" "%OUT%\rdcubtin.obj" "%VC%\VC98\LIB\KERNEL32.LIB" "%VC%\VC98\LIB\ADVAPI32.LIB" "%VC%\VC98\LIB\USER32.LIB"
if errorlevel 1 exit /b 1
exit /b 0
:novc
echo no VC98\BIN\CL.EXE under %VC%
exit /b 1
:usage
echo usage: build-rdcubtin.cmd msvc6-folder output-folder
exit /b 1
