@echo off
rem MPINST.BAT - the first phase of every leg of the storage probe on Windows
rem 98 and ME (tests/guests/msprobe/README.md), called by the leg's batch
rem file with %XC% the medium's drive letter: the system's version and its
rem source path to COM1, the probe image to SYSTEM32\DRIVERS and its INF to
rem the INF folder, the port driver file to SYSTEM\IOSUBSYS and its child
rem INF to the INF folder (design record 0034, section 2.12), the device
rem tree, and the mark of the next phase. The mark is written last, so a
rem start that ends before it runs this again.
echo E0 PHASE 1 install>COM1
ver>C:\E0\VER.TXT
call %XC%:\E0SEND.BAT ver C:\E0\VER.TXT
start /w cscript //nologo %XC%:\E0VAL.VBS C:\E0\SETUP.REG Software\Microsoft\Windows\CurrentVersion\Setup SourcePath
call %XC%:\E0SEND.BAT setup-key C:\E0\SETUP.REG
start /w cscript //nologo %XC%:\E0VAL.VBS C:\E0\CURVER.TXT Software\Microsoft\Windows\CurrentVersion Version VersionNumber SubVersionNumber ProductName
call %XC%:\E0SEND.BAT os C:\E0\CURVER.TXT
copy %XC%:\PKG\RDCUMSC.SYS C:\WINDOWS\SYSTEM32\DRIVERS\RDCUMSC.SYS>NUL
copy %XC%:\PKG\RDCUMSP.INF C:\WINDOWS\INF\RDCUMSP.INF>NUL
copy %XC%:\PKG\RDCUMSIO.PDR C:\WINDOWS\SYSTEM\IOSUBSYS\RDCUMSIO.PDR>NUL
copy %XC%:\PKG\RDCUMSPC.INF C:\WINDOWS\INF\RDCUMSPC.INF>NUL
if exist C:\WINDOWS\SYSTEM32\DRIVERS\RDCUMSC.SYS echo E0 CHECK install-sys PASS>COM1
if not exist C:\WINDOWS\SYSTEM32\DRIVERS\RDCUMSC.SYS echo E0 CHECK install-sys FAIL>COM1
if exist C:\WINDOWS\INF\RDCUMSP.INF echo E0 CHECK install-inf PASS>COM1
if not exist C:\WINDOWS\INF\RDCUMSP.INF echo E0 CHECK install-inf FAIL>COM1
if exist C:\WINDOWS\SYSTEM\IOSUBSYS\RDCUMSIO.PDR echo E0 CHECK install-pdr PASS>COM1
if not exist C:\WINDOWS\SYSTEM\IOSUBSYS\RDCUMSIO.PDR echo E0 CHECK install-pdr FAIL>COM1
if exist C:\WINDOWS\INF\RDCUMSPC.INF echo E0 CHECK install-cinf PASS>COM1
if not exist C:\WINDOWS\INF\RDCUMSPC.INF echo E0 CHECK install-cinf FAIL>COM1
if not exist C:\WINDOWS\SYSTEM32\DRIVERS\RDCUMSC.SYS goto fail
if not exist C:\WINDOWS\INF\RDCUMSP.INF goto fail
if not exist C:\WINDOWS\SYSTEM\IOSUBSYS\RDCUMSIO.PDR goto fail
if not exist C:\WINDOWS\INF\RDCUMSPC.INF goto fail
echo E0 EXIT install 0 >COM1
call %XC%:\MPSNAP.BAT install
echo x>C:\E0\P2.ON
goto end
:fail
echo E0 EXIT install 1 >COM1
call %XC%:\MPSNAP.BAT install
:end
