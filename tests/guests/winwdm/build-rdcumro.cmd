@echo off
rem build-rdcumro.cmd <MSVC 6.0 folder> <output folder>
setlocal
if "%~2"=="" exit /b 2
set "VC=%~1"
set "OUT=%~2"
if not exist "%VC%\VC98\BIN\CL.EXE" exit /b 2
if not exist "%OUT%\" md "%OUT%"
set "PATH=%VC%\VC98\BIN;%VC%\Common\MSDev98\Bin;%PATH%"
set "INCLUDE=%VC%\VC98\INCLUDE"
set "LIB=%VC%\VC98\LIB"
cl /nologo /c /W3 /WX /O1 /MT /Fo"%OUT%\rdcumro.obj" "%~dp0rdcumro.c"
if errorlevel 1 exit /b 1
link /nologo /incremental:no /subsystem:console,4.00 /out:"%OUT%\RDCUMRO.EXE" "%OUT%\rdcumro.obj" kernel32.lib
exit /b %ERRORLEVEL%
