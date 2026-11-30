@echo off
rem MPSNAP.BAT name - the device tree (E0CM.EXE tree) to COM1 under the
rem name, with the drives that answer (each letter D to N that has a root).
%XC%:\E0CM.EXE tree>C:\E0\TREE.TXT
call %XC%:\E0SEND.BAT tree-%1 C:\E0\TREE.TXT
for %%d in (D E F G H I J K L M N) do if exist %%d:\NUL echo E0 NOTE %1 drive %%d: answers>COM1
