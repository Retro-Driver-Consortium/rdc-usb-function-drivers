@echo off
rem VPSTEP.BAT step [args] - one step of rdcuvpt.exe, its lines on COM1
rem between RD lines (tests\vcomm-probe\vcprobe.py).
if not exist C:\WINDOWS\RDCUVPT.EXE copy D:\RDCUVPT.EXE C:\WINDOWS\RDCUVPT.EXE > NUL
echo RD STEP-BEGIN %1 %2 %3>COM1
C:\WINDOWS\RDCUVPT.EXE %1 %2 %3 %4>COM1
echo RD STEP-END %1>COM1
