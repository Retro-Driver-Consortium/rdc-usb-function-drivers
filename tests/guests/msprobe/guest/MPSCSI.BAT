@echo off
rem MPSCSI.BAT - the leg "scsi" of the storage probe on Windows 98 and ME,
rem put on the medium as E0LEG.BAT (as MPDISK.BAT is).
rem
rem   phase 1    the probe installed (MPINST.BAT)
rem   phase 2.1  a CD drive plugged with the system's CD: its SETUP.EXE read
rem              and read again; the CD ejected by the host
rem   phase 2.2  a disk of 4096-byte blocks plugged, then a disk of 3 TiB
rem              (past 2 TB); what the I/O Supervisor makes of each is read
rem              on port 0xE9 and in the device tree
set XC=%1
if exist C:\E0\P4.ON goto again
if exist C:\E0\P3.ON goto disks
if exist C:\E0\P2.ON goto cd
call %XC%:\MPINST.BAT
goto off

:cd
echo x>C:\E0\P3.ON
echo E0 PHASE 2.1 cd>COM1
echo E0 WANT plug cd>COM1
call %XC%:\MPFIND.BAT cd-read SETUP.EXE xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx
call %XC%:\MPSNAP.BAT cd
echo E0 WANT eject cd>COM1
call %XC%:\E0NAP.BAT xxx
call %XC%:\MPSNAP.BAT cd-ejected
goto off

:disks
echo x>C:\E0\P4.ON
echo E0 PHASE 2.2 disks>COM1
echo E0 WANT plug k4>COM1
call %XC%:\E0NAP.BAT xxxxxxxxx
call %XC%:\MPSNAP.BAT k4
echo E0 WANT plug tb3>COM1
call %XC%:\E0NAP.BAT xxxxxxxxx
call %XC%:\MPSNAP.BAT tb3
echo E0 END>COM1
goto off

:again
echo E0 END already>COM1
:off
echo E0 POWEROFF>COM1
rundll32.exe shell32.dll,SHExitWindowsEx 5
