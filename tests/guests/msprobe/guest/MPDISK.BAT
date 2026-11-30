@echo off
rem MPDISK.BAT - the leg "disk" of the storage probe on Windows 98 and ME,
rem put on the medium as E0LEG.BAT and run by rdc-usb-windows's E0POLL.BAT
rem with %1 the medium's drive letter. One phase per Windows start, chosen
rem by the marks in C:\E0; each ends by switching the machine off. The
rem guest only reports, on COM1; the probe image's lines go to port 0xE9.
rem
rem   phase 1    the probe installed (MPINST.BAT)
rem   phase 2.1  a stick plugged: found, written and compared, its own file
rem              compared, 4 MiB written and compared
rem   phase 2.2  the stick plugged, written; a file on it opened for writing
rem              and kept open (MPHOLDW.BAT, MPHOLD.VBS); pulled by the host
rem              only once the guest says it is open; what the writes met
rem              sent; plugged again, written and compared
rem   phase 2.3  a removable stick plugged, written; its medium changed by
rem              the host; the new medium's file found and compared
set XC=%1
if exist C:\E0\P5.ON goto again
if exist C:\E0\P4.ON goto media
if exist C:\E0\P3.ON goto replug
if exist C:\E0\P2.ON goto disk
call %XC%:\MPINST.BAT
goto off

:disk
echo x>C:\E0\P3.ON
echo E0 PHASE 2.1 disk>COM1
echo E0 WANT plug stick>COM1
call %XC%:\E0STICK.BAT stick xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx RAND1.BIN
call %XC%:\MPBIG.BAT big
call %XC%:\MPSNAP.BAT disk
goto off

:replug
echo x>C:\E0\P4.ON
echo E0 PHASE 2.2 replug>COM1
echo E0 WANT plug stick>COM1
call %XC%:\E0STICK.BAT stick2 xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx RAND2.BIN
call %XC%:\MPHOLDW.BAT
echo E0 WANT cut stick>COM1
call %XC%:\E0NAP.BAT xxxxxx
echo x>C:\E0\HOLD.REL
rem HOLD.END waited for, 10 s at a time, at most 60 s
set HW=
:holdw
if exist C:\E0\HOLD.END goto holde
if "%HW%"=="xxxxxx" goto holde
call %XC%:\E0NAP.BAT x
set HW=%HW%x
goto holdw
:holde
set HW=
if exist C:\E0\HOLD.END call %XC%:\E0SEND.BAT hold-end C:\E0\HOLD.END
if not exist C:\E0\HOLD.END echo E0 NOTE hold-still-open>COM1
call %XC%:\E0GONE.BAT stick-cut
call %XC%:\MPSNAP.BAT cut
echo E0 WANT plug stick>COM1
call %XC%:\E0STICK.BAT stick3 xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx RAND3.BIN
call %XC%:\MPSNAP.BAT replug
goto off

:media
echo x>C:\E0\P5.ON
echo E0 PHASE 2.3 media>COM1
echo E0 WANT plug rstick>COM1
call %XC%:\E0STICK.BAT rstick xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx RAND4.BIN
echo E0 WANT swap rstick>COM1
call %XC%:\E0NAP.BAT xxxxxx
call %XC%:\MPFIND.BAT rstick-swap TESTDAT2.BIN xxxxxxxxxxxx
call %XC%:\MPSNAP.BAT media
echo E0 END>COM1
goto off

:again
echo E0 END already>COM1
:off
echo E0 POWEROFF>COM1
rundll32.exe shell32.dll,SHExitWindowsEx 5
