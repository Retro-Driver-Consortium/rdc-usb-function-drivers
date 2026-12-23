@echo off
rem build-rdcusrsi64.cmd WDK-7.1-folder output-folder
rem The amd64 rdcusrsi.exe for XP x64: SetupAPI installs a device there only
rem from a 64-bit process. The 64-bit program also opens the port by name.
rem Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
setlocal
set "K=%~1"
if not exist "%K%\bin\x86\amd64\cl.exe" exit /b 2
if "%~2"=="" exit /b 2
if not exist "%~2" md "%~2"
set "PATH=%K%\bin\x86\amd64;%K%\bin\x86;%PATH%"
set "INCLUDE=%K%\inc\api;%K%\inc\ddk;%K%\inc\crt"
set "LIB=%K%\lib\wnet\amd64;%K%\lib\crt\amd64"
cl /nologo /c /W3 /WX /O1 /MT /D_WIN32_WINNT=0x0502 /DWINVER=0x0502 /D_CRT_SECURE_NO_WARNINGS /Fo"%~2\rdcusrsi64.obj" "%~dp0rdcusrsi.c"
if errorlevel 1 exit /b 1
link /nologo /incremental:no /subsystem:console,5.02 /machine:x64 /out:"%~2\rdcusrsi.exe" "%~2\rdcusrsi64.obj" setupapi.lib cfgmgr32.lib advapi32.lib user32.lib
exit /b %ERRORLEVEL%
