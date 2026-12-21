@echo off
rem build-rdcusrsi.cmd MSVC6-folder output-folder XP-DDK-folder
setlocal
set "VC=%~1"
if not defined VC exit /b 2
if "%~2"=="" exit /b 2
if not exist "%~3\inc\w2k\cfgmgr32.h" exit /b 2
if not exist "%~2" md "%~2"
set "PATH=%VC%\VC98\BIN;%VC%\Common\MSDev98\Bin;%PATH%"
set "INCLUDE=%~3\inc\w2k;%VC%\VC98\INCLUDE"
set "LIB=%~3\lib\w2k\i386;%VC%\VC98\LIB"
cl /nologo /c /W3 /WX /O1 /Fo"%~2\rdcusrsi.obj" "%~dp0rdcusrsi.c"
if errorlevel 1 exit /b 1
link /nologo /incremental:no /subsystem:console,5.00 /out:"%~2\rdcusrsi.exe" "%~2\rdcusrsi.obj" setupapi.lib cfgmgr32.lib advapi32.lib user32.lib
exit /b %ERRORLEVEL%
