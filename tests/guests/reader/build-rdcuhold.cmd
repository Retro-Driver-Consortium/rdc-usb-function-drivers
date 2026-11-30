@echo off
rem Usage: build-rdcuhold.cmd <MSVC 6.0 root> <output directory>
setlocal
if "%~2"=="" (
  echo Usage: build-rdcuhold.cmd ^<MSVC 6.0 root^> ^<output directory^>
  exit /b 2
)
set "VC=%~1"
set "OUT=%~2"
if not exist "%VC%\VC98\BIN\CL.EXE" (
  echo CL.EXE missing under "%VC%\VC98\BIN"
  exit /b 2
)
if not exist "%OUT%\" md "%OUT%"
set "PATH=%VC%\VC98\BIN;%VC%\Common\MSDev98\Bin;%PATH%"
set "INCLUDE=%VC%\VC98\INCLUDE"
set "LIB=%VC%\VC98\LIB"
cl /nologo /W4 /O1 /Fe"%OUT%\RDCUHOLD.EXE" /Fo"%OUT%\rdcuhold.obj" "%~dp0rdcuhold.c" /link /SUBSYSTEM:CONSOLE,4.0
if errorlevel 1 exit /b %ERRORLEVEL%
if not exist "%OUT%\RDCUHOLD.EXE" (
  echo RDCUHOLD.EXE missing from "%OUT%"
  exit /b 1
)
exit /b 0
