@echo off
rem MPFIND.BAT check file xxx - a drive whose root holds the file looked for
rem every 10 s, once for each x given; then the file copied to C:\E0 and
rem compared byte for byte with the drive's own copy, read again, and, when
rem the medium holds a copy of that name in E0DATA, with that copy too.
rem Leaves the drive's letter in XF.
set XF=
set XN=
:look
for %%d in (D E F G H I J K L M N) do if exist %%d:\%2 set XF=%%d
if "%XF%"=="%XC%" set XF=
if not "%XF%"=="" goto got
if "%XN%"=="%3" goto none
choice /c:x /t:x,10 /n >NUL
set XN=%XN%x
goto look
:none
echo E0 CHECK %1 FAIL no drive with %2>COM1
goto end
:got
echo E0 NOTE %1 drive %XF%: after %XN% tens of seconds>COM1
if exist C:\E0\FIND.BIN del C:\E0\FIND.BIN
copy %XF%:\%2 C:\E0\FIND.BIN>NUL
fc /b %XF%:\%2 C:\E0\FIND.BIN>C:\E0\FC3.TXT
find "no differences" C:\E0\FC3.TXT>NUL
if errorlevel 1 goto fail
if not exist %XC%:\E0DATA\%2 goto pass
fc /b %XC%:\E0DATA\%2 C:\E0\FIND.BIN>C:\E0\FC3.TXT
find "no differences" C:\E0\FC3.TXT>NUL
if errorlevel 1 goto fail
:pass
echo E0 CHECK %1 PASS %XF%:\%2>COM1
goto end
:fail
echo E0 CHECK %1 FAIL %XF%:\%2>COM1
call %XC%:\E0SEND.BAT fc3 C:\E0\FC3.TXT
:end
set XN=
