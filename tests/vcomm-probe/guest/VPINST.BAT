@echo off
rem VPINST.BAT - Windows 9x: the probe's test program copied where the
rem steps run it (tests\vcomm-probe\vcprobe.py). The probe image itself is
rem installed from rdcuvp.inf with the Add New Hardware wizard. On COM1.
copy D:\RDCUVPT.EXE C:\WINDOWS\RDCUVPT.EXE > NUL
if exist C:\WINDOWS\RDCUVPT.EXE echo RD VPINST copied>COM1
echo RD VPINST done>COM1
