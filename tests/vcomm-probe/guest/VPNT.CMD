@echo off
rem VPNT.CMD step - Windows 2000 and XP: the probe image started as a
rem kernel service, never as a device (tests\vcomm-probe\vcprobe.py). Its
rem lines on COM1 between RD lines. Run from the medium, whatever its letter
rem (the floppy on these guests: vcprobe.py start --floppy).
rem   VPNT inst   rdcuser.sys copied to System32\drivers, the service
rem               rdcuser installed (demand start) and started, the value
rem               absent; then stopped
rem   VPNT one    RdcUsbSerialVcomm 1 written by hand into the service key,
rem               the service started and stopped again
rem   VPNT zero   the value 0, started and stopped again
rem   VPNT del    the service deleted
echo RD STEP-BEGIN %1>COM1
if "%1"=="inst" goto inst
if "%1"=="one" goto one
if "%1"=="zero" goto zero
if "%1"=="del" goto del
goto end
:inst
copy %~d0\RDCUSER.SYS %SystemRoot%\System32\drivers\RDCUSER.SYS >COM1
%~d0\RDCUVPT.EXE svc install rdcuser %SystemRoot%\System32\drivers\RDCUSER.SYS>COM1
%~d0\RDCUVPT.EXE svc start rdcuser>COM1
%~d0\RDCUVPT.EXE svc stop rdcuser>COM1
goto end
:one
%~d0\RDCUVPT.EXE regdw SYSTEM\CurrentControlSet\Services\rdcuser RdcUsbSerialVcomm 1 >COM1
%~d0\RDCUVPT.EXE svc start rdcuser>COM1
%~d0\RDCUVPT.EXE svc stop rdcuser>COM1
goto end
:zero
%~d0\RDCUVPT.EXE regdw SYSTEM\CurrentControlSet\Services\rdcuser RdcUsbSerialVcomm 0 >COM1
%~d0\RDCUVPT.EXE svc start rdcuser>COM1
%~d0\RDCUVPT.EXE svc stop rdcuser>COM1
goto end
:del
%~d0\RDCUVPT.EXE svc delete rdcuser>COM1
goto end
:end
echo RD STEP-END %1>COM1
