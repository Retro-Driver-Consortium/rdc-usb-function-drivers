@echo off
rem MPHOLDW.BAT - MPHOLD.VBS started in a window of its own on the stick in
rem XS; up to 60 s for its C:\E0\HOLD.ON; then on COM1 "E0 NOTE hold-open"
rem when the file is open and MPHOLD.VBS has not ended, else
rem "E0 NOTE hold-not-open". The host pulls the stick only after the first.
if exist C:\E0\HOLD.ON del C:\E0\HOLD.ON
if exist C:\E0\HOLD.END del C:\E0\HOLD.END
if exist C:\E0\HOLD.REL del C:\E0\HOLD.REL
if "%XS%"=="" goto no
start /m cscript //nologo %XC%:\MPHOLD.VBS %XS%:\HOLD.BIN
set XN=
:wait
if exist C:\E0\HOLD.ON goto open
if "%XN%"=="xxxxxx" goto no
choice /c:x /t:x,10 /n >NUL
set XN=%XN%x
goto wait
:open
if exist C:\E0\HOLD.END goto no
echo E0 NOTE hold-open>COM1
goto end
:no
echo E0 NOTE hold-not-open>COM1
:end
set XN=
