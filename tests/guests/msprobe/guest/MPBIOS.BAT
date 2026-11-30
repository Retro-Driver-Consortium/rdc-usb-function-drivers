@echo off
rem MPBIOS.BAT - the leg "bios" of the storage probe on Windows 98 and ME,
rem put on the medium as E0LEG.BAT (as MPDISK.BAT is). After the install
rem the host starts the machine with the stick already on the controller,
rem so that the firmware presents it as an INT 13h drive.
rem
rem   phase 1    the probe installed (MPINST.BAT)
rem   phase 2.1  the stick there from power-on: the drives and the device
rem              tree, then the stick found, written and compared
set XC=%1
if exist C:\E0\P3.ON goto again
if exist C:\E0\P2.ON goto bios
call %XC%:\MPINST.BAT
goto off

:bios
echo x>C:\E0\P3.ON
echo E0 PHASE 2.1 bios>COM1
call %XC%:\MPSNAP.BAT bios
call %XC%:\E0STICK.BAT bios-stick xxxxxxxxxxxx RAND5.BIN
call %XC%:\MPSNAP.BAT bios-after
echo E0 END>COM1
goto off

:again
echo E0 END already>COM1
:off
echo E0 POWEROFF>COM1
rundll32.exe shell32.dll,SHExitWindowsEx 5
