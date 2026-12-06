@echo off
rem build-rdcuhit.cmd <MSVC 6.0 folder> <NASM folder> <output folder>
rem Builds the rig's Windows 95 input programs: rdcuhit.c with Visual C++ 6.0
rem (the folder that holds VC98 and Common) and its kernel32.lib and
rem user32.lib, with no C run time: <output>\rdcuhit.exe, a Windows program
rem of subsystem version 4.0; and rdcuh16.asm with NASM (the folder that
rem holds nasm.exe): <output>\rdcuh16.com. Not tracked.
setlocal DisableDelayedExpansion
set "VC=%RDCU_RIG_VC%"
if not defined VC set "VC=%~1"
if not defined VC goto usage
set "NASM=%RDCU_RIG_NASM%"
if not defined NASM set "NASM=%~2"
if not defined NASM goto usage
set "OUT=%RDCU_RIG_OUT%"
if not defined OUT set "OUT=%~3"
if not defined OUT goto usage
set "HERE=%~dp0"
if not exist "%VC%\VC98\BIN\CL.EXE" goto novc
if not exist "%NASM%\nasm.exe" goto nonasm
if not exist "%OUT%\" md "%OUT%"
set "PATH=%VC%\VC98\BIN;%VC%\Common\MSDev98\Bin;%PATH%"
set "INCLUDE=%VC%\VC98\INCLUDE"
set "LIB="
cl /nologo /c /W3 /WX /O1 /GF /Zl /GX- /Gs99999 /D_X86_=1 /DWIN32 /DNDEBUG /Fo"%OUT%\rdcuhit.obj" "%HERE%rdcuhit.c"
if errorlevel 1 exit /b 1
link /nologo /entry:WinMainCRTStartup /nodefaultlib /release /incremental:no /subsystem:windows,4.0 /out:"%OUT%\rdcuhit.exe" "%OUT%\rdcuhit.obj" "%VC%\VC98\LIB\KERNEL32.LIB" "%VC%\VC98\LIB\USER32.LIB" "%VC%\VC98\LIB\GDI32.LIB"
if errorlevel 1 exit /b 1
"%NASM%\nasm.exe" -f bin -o "%OUT%\rdcuh16.com" "%HERE%rdcuh16.asm"
if errorlevel 1 exit /b 1
exit /b 0
:novc
echo no VC98\BIN\CL.EXE under "%VC%"
exit /b 1
:nonasm
echo no nasm.exe under "%NASM%"
exit /b 1
:usage
echo usage: build-rdcuhit.cmd msvc6-folder nasm-folder output-folder
exit /b 1
