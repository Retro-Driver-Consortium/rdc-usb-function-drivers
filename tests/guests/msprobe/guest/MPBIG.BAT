@echo off
rem MPBIG.BAT check - the medium's BIG.BIN (4 MiB, more than the largest
rem transfer of a DCB) copied to the drive in XS under the same name and
rem compared byte for byte.
if "%XS%"=="" goto none
if exist %XS%:\BIG.BIN del %XS%:\BIG.BIN
copy %XC%:\E0DATA\BIG.BIN %XS%:\BIG.BIN>NUL
fc /b %XC%:\E0DATA\BIG.BIN %XS%:\BIG.BIN>C:\E0\FC4.TXT
find "no differences" C:\E0\FC4.TXT>NUL
if errorlevel 1 goto fail
echo E0 CHECK %1 PASS %XS%:\BIG.BIN>COM1
goto end
:fail
echo E0 CHECK %1 FAIL %XS%:\BIG.BIN>COM1
call %XC%:\E0SEND.BAT fc4 C:\E0\FC4.TXT
goto end
:none
echo E0 CHECK %1 FAIL no drive>COM1
:end
