@echo off
rem VPDIAG.BAT name - Windows 9x: the probe's registry entries, the device
rem map of serial ports and the configuration manager's devnodes on COM1
rem between RD lines (tests\vcomm-probe\vcprobe.py). regedit is a Windows
rem program: START /W makes the box wait for each export.
start /w regedit /e C:\VPROOT.REG "HKEY_LOCAL_MACHINE\Enum\Root\Ports"
start /w regedit /e C:\VPCHILD.REG "HKEY_LOCAL_MACHINE\Enum\RDCUSER"
start /w regedit /e C:\VPCLS.REG "HKEY_LOCAL_MACHINE\System\CurrentControlSet\Services\Class\Ports"
start /w regedit /e C:\VPMAP.REG "HKEY_LOCAL_MACHINE\Hardware\DeviceMap\SerialComm"
start /w regedit /e C:\VPDYN.REG "HKEY_DYN_DATA\Config Manager\Enum"
echo RD LOG-BEGIN %1>COM1
type C:\VPROOT.REG>COM1
type C:\VPCHILD.REG>COM1
type C:\VPCLS.REG>COM1
type C:\VPMAP.REG>COM1
type C:\VPDYN.REG>COM1
echo RD LOG-END %1>COM1
