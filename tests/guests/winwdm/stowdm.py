"""The class rig's native cases on Windows 98 first edition, 98 SE, ME, 2000,
XP, XP x64, Vista and 7: the storage image rdcumsc.sys, the UAS image
rdcuas.sys or the serial image rdcuser.sys installed natively on an overlay
of an installed system, QEMU's usb-storage, usb-bot, usb-uas or usb-serial
put on the controller the leg names, and the checks of stochecks.py read
from the image's log (port 0xE9), QEMU's trace of its USB models, COM1 and
the device tree. Reached as  run_clswdm.py wdm ...  (README.md).

The machinery is rdc-usb-windows's reading E0 (tests/guests/run_e0.py,
qemuguest.py, screens.py and its guest folder), imported from a checkout of
that repository and only read, as tests/guests/msprobe does: the overlay,
the poller set up from Start, Run, one phase per cold start, the guest
reporting on COM1, the wizards walked from the screen, E0CM.EXE for the
device tree. What is this file's own: the controller, the devices, the
leg's guest batch file (made here, put on the medium as E0LEG.BAT and
E0LEG.CMD), a COM1 watchdog and the checks. E0 handles the initial
boot wait. Once COM1 lines appear, the watchdog allows 300 seconds of
silence on physical Bulk-Only storage boots and 1200 on other boots.
"""

from pathlib import Path
import json
import os
import re
import shutil
import socket
import struct
import subprocess
import sys
import threading
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import stochecks as sc   # noqa: E402
import realmsc
import serinf
import uasburn

TEST_INF = os.path.join(HERE, "RDCUMST.INF")
CHILD_INF = os.path.join(HERE, "..", "msprobe", "RDCUMSPC.INF")
SER_REPLUG_AFTER = 90   # the adapter is given back this long after it was taken away, if the program has not asked
SYSTEMS = ("98se", "98fe", "me", "2000", "xp", "xp64", "vista", "7")
NINE_X = ("98se", "98fe", "me")
# Where each case is offered (the class drivers' release notes): storage on 98 and ME and as the NT 5 side's
# reading; UAS on 98 and ME (IOS) and on 2000 and later; serial on 98 and ME (VCOMM) and on 2000 and XP x86.
SER_SYSTEMS = ("98se", "98fe", "me", "2000", "xp")
NT6 = ("vista", "7")
CONTROLLERS = {"uhci": "piix3-usb-uhci,id=xh", "ohci": "pci-ohci,id=xh", "ehci": "usb-ehci,id=xh",
               "xhci": "qemu-xhci,id=xh,p2=4,p3=4"}
# case: (the image, its INF, how the device is put on the bus, LUNs)
CASES = {"rtsx": ("RDCUMSC.SYS", "RDCUMST.INF", "cold", 1),
         "msc": ("RDCUMSC.SYS", "RDCUMST.INF", "hot", 1),
         "msc2": ("RDCUMSC.SYS", "RDCUMST.INF", "cold", 2),
         # record 0037 U2: two units, the UAS device removed with a write in flight
         "uas2rm": ("RDCUAS.SYS", "RDCUAS.INF", "cold", 2),
         "uas": ("RDCUAS.SYS", "RDCUAS.INF", "cold", 1),
         "uasbig": ("RDCUAS.SYS", "RDCUAS.INF", "cold", 1),
         "uasburn": ("RDCUAS.SYS", "RDCUAS.INF", "cold", 0),
         "uas2": ("RDCUAS.SYS", "RDCUAS.INF", "cold", 2),
         # record 0046 F2: one unit, RdcUsbUasNoAtaPassThrough set to 1, the pass-through probe (rdcuspt.c)
         "uasf2": ("RDCUAS.SYS", "RDCUAS.INF", "cold", 1),
         # record 0038, section 10: rdcuser.sys on QEMU's usb-serial (FTDI), echoed, the adapter taken away and
         # given back; no LUN. The INF is this rig's own (RDCUSRT.INF: the FTDI id is no automatic match of the
         # shipped INFs), the session program rdcusrss.exe is in the package
         "ser": ("RDCUSER.SYS", "RDCUSRT.INF", "cold", 0),
         "ser-acm": ("RDCUSER.SYS", "RDCUSRT.INF", "cold", 0),
         serinf.CASE: ("RDCUSER.SYS", "RDCUSER2.INF", "serial-hot", 0)}
SER_CASES = ("ser", "ser-acm")
ACM_SYSTEMS = ("98se", "me")
SER_PROGRAM = "RDCUSRSS.EXE"
ACM_PORT_DRIVER = "RDCUSRPD.VXD"
SER_INF = os.path.join(HERE, "RDCUSRT.INF")
PT_PROGRAM = "RDCUSPT.EXE"
BIG_PROGRAM = "RDCUSBW.EXE"
BIG_FILE = "UASBIG.BIN"
BIG_BYTES = 4 * 1024 * 1024
UAS_IOS_FILES = ("RDCUASIO.PDR", "RDCUASIO.INF")
# Devices accepted by --device for usb-host: the StoreJet UAS reading
# and the read-only Bulk-Only readings (record 0068). Attach once per
# boot and stop on any libusb error except IGNORED_LIBUSB.
REAL_DEVICES = {"storejet": (0x174C, 0x5106, "Transcend StoreJet (ASMedia bridge)"), **realmsc.DEVICES}
REAL_SYSTEMS = ("2000", "xp", "7")
IGNORED_LIBUSB = "libusb_kernel_driver_active: -12 [NOT_SUPPORTED]"
# The root port a real device takes: EHCI's first; on qemu-xhci with p2=4,p3=4
# ports 1 to 4 are the USB 2.0 ports and 5 to 8 the SuperSpeed ones.
REAL_PORT = {"ehci": "1", "xhci": "1"}  # qemu-xhci: each port carries both speeds
REAL_SPEED = {"ehci": "480 Mb/s", "xhci": "5000 Mb/s"}
SERIAL = "RDCSTOR0001"
QUIET = 1200        # COM1 silent this long once the guest has begun: the guest is taken as stopped
SER_TRACE = ("usb_serial_*",)
TRACES = ("usb_msd_*", "usb_uas_*", "usb_set_config", "usb_set_interface", "usb_xhci_port_reset",
          "usb_ehci_port_reset", "usb_ohci_port_reset", "usb_uhci_packet_complete_stall", "usb_xhci_ep_kick",
          "usb_xhci_ep_set_dequeue", "usb_xhci_xfer_error")


def load_windows(path):
    g = os.path.join(os.path.abspath(path), "tests", "guests")
    if not os.path.exists(os.path.join(g, "run_e0.py")):
        raise SystemExit("no tests/guests/run_e0.py in " + path)
    if g not in sys.path:
        sys.path.insert(0, g)
    import run_e0      # noqa: E402
    import qemuguest   # noqa: E402
    # Windows 98 first edition (class roadmap 1.4-R and 5.1-R; the base lane w98fe-base made): 98 SE's
    # machine with no audio driver, and -icount shift=1, which the first edition's image needs
    # (tests/guests/ntwdm/wdm98fe.py and win98fe.py of rdc-usb-windows).
    if "98fe" not in run_e0.PROFILES:
        p = dict(run_e0.PROFILES["98se"], name="Windows 98 first edition")
        p.pop("audio_driver", None)
        p["hw"] = list(p["hw"]) + ["-icount", "shift=1"]
        run_e0.PROFILES["98fe"] = p
        run_e0.PORTS.setdefault("98fe", run_e0.PORTS["98se"] + 30)
    # Windows XP x64 as rdc-usb-windows's matrix and installer rigs set the machine (tests/guests/matrix/
    # run_matrix.py): XP's guest steps, the driver-signing question set to Ignore, two processors; its base is
    # run on qemu-system-x86_64.
    if "xp64" not in run_e0.PROFILES:
        run_e0.PROFILES["xp64"] = dict(
            name="Windows XP x64", family="nt", layout="dvorak", watch="xp", signing_ignore=True, arch="amd64",
            hw=["-machine", "pc", "-cpu", "qemu64", "-smp", "2", "-accel", "tcg,thread=multi", "-m", "2048",
                "-rtc", "base=localtime"], vga="VGA")
        run_e0.PORTS.setdefault("xp64", run_e0.PORTS["xp"] + 30)
    return run_e0, qemuguest


# ---------------------------------------------------------------- the guest's leg

LEG9X = r"""@echo off
rem E0LEG.BAT - the class rig's storage leg {case} on Windows 98 SE and ME,
rem made by tests/guests/winwdm/stowdm.py and run by rdc-usb-windows's
rem E0POLL.BAT with %1 the medium's drive letter. One phase per start.
rem   phase 1  {sys} to SYSTEM32\DRIVERS and {inf} to the INF folder
rem   phase 2  the device read: found, written and compared{replug_note}
set XC=%1
if exist C:\E0\P3.ON goto again
if exist C:\E0\P2.ON goto read
echo E0 PHASE 1 install>COM1
ver>C:\E0\VER.TXT
call %XC%:\E0SEND.BAT ver C:\E0\VER.TXT
start /w cscript //nologo %XC%:\E0VAL.VBS C:\E0\CURVER.TXT Software\Microsoft\Windows\CurrentVersion Version VersionNumber SubVersionNumber ProductName
call %XC%:\E0SEND.BAT os C:\E0\CURVER.TXT
copy %XC%:\PKG\{sys} C:\WINDOWS\SYSTEM32\DRIVERS\{sys}>NUL
copy %XC%:\PKG\{inf} C:\WINDOWS\INF\{inf}>NUL
if exist %XC%:\PKG\RDCUMSIO.PDR copy %XC%:\PKG\RDCUMSIO.PDR C:\WINDOWS\SYSTEM\IOSUBSYS\RDCUMSIO.PDR>NUL
if exist %XC%:\PKG\RDCUMSPC.INF copy %XC%:\PKG\RDCUMSPC.INF C:\WINDOWS\INF\RDCUMSPC.INF>NUL
if exist C:\WINDOWS\SYSTEM\IOSUBSYS\RDCUMSIO.PDR echo E0 NOTE port driver RDCUMSIO.PDR staged>COM1
if exist C:\WINDOWS\INF\RDCUMSPC.INF echo E0 NOTE child INF RDCUMSPC.INF staged>COM1
if exist C:\WINDOWS\SYSTEM32\DRIVERS\{sys} echo E0 CHECK install-sys PASS>COM1
if not exist C:\WINDOWS\SYSTEM32\DRIVERS\{sys} echo E0 CHECK install-sys FAIL>COM1
if exist C:\WINDOWS\INF\{inf} echo E0 CHECK install-inf PASS>COM1
if not exist C:\WINDOWS\INF\{inf} echo E0 CHECK install-inf FAIL>COM1
if not exist C:\WINDOWS\SYSTEM32\DRIVERS\{sys} goto fail
if not exist C:\WINDOWS\INF\{inf} goto fail
{msbv}{child9x}echo E0 EXIT install 0 >COM1
call %XC%:\STSNAP.BAT install
echo x>C:\E0\P2.ON
goto off
:fail
echo E0 EXIT install 1 >COM1
goto off
:read
echo x>C:\E0\P3.ON
echo E0 PHASE 2 {case}>COM1
{plug9x}call %XC%:\E0STICK.BAT st1 {wait9x} RAND1.BIN
call %XC%:\STSNAP.BAT st1
{replug9x}echo E0 END>COM1
goto off
:again
echo E0 END already>COM1
:off
echo E0 POWEROFF>COM1
rundll32.exe shell32.dll,SHExitWindowsEx 5
"""

# The test child INF matches RDCUMS\GenDisk and carries no file; unlike
# the release INF it needs no installation source after these direct copies.
CHILD9X = r"""if not exist C:\WINDOWS\SYSTEM\IOSUBSYS md C:\WINDOWS\SYSTEM\IOSUBSYS
copy %XC%:\PKG\RDCUMSIO.PDR C:\WINDOWS\SYSTEM\IOSUBSYS\RDCUMSIO.PDR>NUL
copy %XC%:\PKG\RDCUMSPC.INF C:\WINDOWS\INF\RDCUMSPC.INF>NUL
if exist C:\WINDOWS\SYSTEM\IOSUBSYS\RDCUMSIO.PDR echo E0 CHECK install-pdr PASS>COM1
if not exist C:\WINDOWS\SYSTEM\IOSUBSYS\RDCUMSIO.PDR echo E0 CHECK install-pdr FAIL>COM1
if exist C:\WINDOWS\INF\RDCUMSPC.INF echo E0 CHECK install-cinf PASS>COM1
if not exist C:\WINDOWS\INF\RDCUMSPC.INF echo E0 CHECK install-cinf FAIL>COM1
if not exist C:\WINDOWS\SYSTEM\IOSUBSYS\RDCUMSIO.PDR goto fail
if not exist C:\WINDOWS\INF\RDCUMSPC.INF goto fail
"""


# Keep the release child INF's CopyFiles source beside the installed INF
# for the 9x hardware wizard, as well as staging the live IOS port driver.
UASBIG_CHILD9X = r"""if not exist C:\WINDOWS\SYSTEM\IOSUBSYS md C:\WINDOWS\SYSTEM\IOSUBSYS
copy /y /b %XC%:\PKG\RDCUASIO.PDR C:\WINDOWS\SYSTEM\IOSUBSYS\RDCUASIO.PDR>NUL
copy /y /b %XC%:\PKG\RDCUASIO.PDR C:\WINDOWS\INF\RDCUASIO.PDR>NUL
copy /y /b %XC%:\PKG\RDCUASIO.INF C:\WINDOWS\INF\RDCUASIO.INF>NUL
fc /b %XC%:\PKG\RDCUASIO.PDR C:\WINDOWS\SYSTEM\IOSUBSYS\RDCUASIO.PDR>C:\E0\UASPDR.TXT
find /i "no differences" C:\E0\UASPDR.TXT>NUL
if errorlevel 1 goto fail
fc /b %XC%:\PKG\RDCUASIO.PDR C:\WINDOWS\INF\RDCUASIO.PDR>C:\E0\UASPDR.TXT
find /i "no differences" C:\E0\UASPDR.TXT>NUL
if errorlevel 1 goto fail
echo E0 CHECK install-pdr PASS>COM1
fc /b %XC%:\PKG\RDCUASIO.INF C:\WINDOWS\INF\RDCUASIO.INF>C:\E0\UASINF.TXT
find /i "no differences" C:\E0\UASINF.TXT>NUL
if errorlevel 1 goto fail
echo E0 CHECK install-cinf PASS>COM1
"""


ACM_CHILD9X = r"""copy %XC%:\PKG\RDCUSRPD.VXD C:\WINDOWS\SYSTEM\RDCUSRPD.VXD>NUL
if errorlevel 1 goto fail
echo E0 CHECK install-port-driver PASS>COM1
"""

ACM_PORT = r"""[Ser.Port]
AddReg=Ser.Port.Loader

[Ser.Port.Loader]
HKR,,DevLoader,,*vcomm
HKR,,PortDriver,,RDCUSRPD.VXD
HKR,,PortSubClass,1,01
HKR,,ConfigDialog,,serialui.dll
HKR,,EnumPropPages,,"serialui.dll,EnumPropPages"
HKR,,Contention,,*vcd
HKR,,DCB,3,1C,00,00,00,80,25,00,00,11,10,00,00,00,00,00,01,00,01,08,00,00,11,13,00,00,00,00,00

"""


def serial_inf(case):
    with open(SER_INF, "rb") as f:
        data = f.read()
    if case == "ser-acm":
        text = data.decode("ascii").replace("\r\n", "\n")
        text = text.replace(sc.SER_IDS, sc.ACM_IDS)
        text = text.replace("Class=USB\nClassGuid={36FC9E60-C465-11CF-8056-444553540000}",
                            "Class=Ports\nClassGuid={4D36E978-E325-11CE-BFC1-08002BE10318}")
        text = text.replace("[Models]\n", "[Models]\n%Port%=Ser.Port,RDCUSER\\PORT\n")
        text = text.replace("[Strings]\n", ACM_PORT + '[Strings]\nPort="USB Serial Port (RDC)"\n')
        data = crlf(text)
    return data


def serial_device(case):
    props = dict(driver="usb-serial", id="serdev", bus="xh.0", port="1", chardev="ser0")
    if case == "ser-acm":
        props.update(driver="usb-userial", kind="acm", serial="RDC-ACM-1")
    return props


def package_files(case, system=None):
    files = list(CASES[case][:2])
    if case == serinf.CASE:
        files.extend((serinf.CHILD_INF, SER_PROGRAM, serinf.PROGRAM))
    if case == "rtsx":
        files.append("RDCUMSIO.PDR")
    if case == "uasbig":
        files.extend(UAS_IOS_FILES if system in NINE_X else (BIG_PROGRAM,))
    return files


def stage_rtsx(medium):
    # Parent preparation has copied the package; supply the same child INF
    # as the storage probe before the reader's first attached boot.
    shutil.copyfile(CHILD_INF, os.path.join(medium, "PKG", "RDCUMSPC.INF"))
    with open(os.path.join(medium, "RTSXGON.BAT"), "wb") as f:
        f.write(crlf(RTSXGON9X))


REPLUG9X = r"""echo E0 WANT cut stick>COM1
call %XC%:\E0NAP.BAT xxxxxx
set XS=
for %%d in (D E F G H I J K L M N) do if exist %%d:\TESTDATA.BIN set XS=%%d
if "%XS%"=="" echo E0 CHECK st1-gone PASS>COM1
if not "%XS%"=="" echo E0 CHECK st1-gone FAIL drive %XS%: still there>COM1
call %XC%:\STSNAP.BAT gone
echo E0 WANT plug stick>COM1
call %XC%:\E0STICK.BAT st2 {wait9x} RAND2.BIN
call %XC%:\STSNAP.BAT st2
"""

# Only the card medium moves: the USB reader and its unit remain present.
RTSX9X = r"""echo E0 WANT cut card>COM1
call %XC%:\E0NAP.BAT xxxxxx
%COMSPEC% /f /c %XC%:\RTSXGON.BAT
%XC%:\E0CM.EXE tree>C:\E0\TREE.TXT
call %XC%:\E0SEND.BAT tree-gone C:\E0\TREE.TXT
echo E0 WANT plug card>COM1
rem the card is put back by the host when it reads the line above; a probe
rem of the slot before it is back would meet COMMAND.COM's not-ready prompt,
rem so the probes wait first and run under /F, which fails such a prompt
call %XC%:\E0NAP.BAT xxx
%COMSPEC% /f /c %XC%:\E0STICK.BAT st2 {wait9x} RAND2.BIN
call %XC%:\STSNAP.BAT st2
"""


# All accesses to the empty slot run in the critical-error-failing shell.
RTSXGON9X = r"""@echo off
dir %XS%:\ >C:\E0\CARDGONE.TXT
call %XC%:\E0SEND.BAT card-gone C:\E0\CARDGONE.TXT
if exist %XS%:\TESTDATA.BIN echo E0 CHECK card-absent FAIL file still readable>COM1
if not exist %XS%:\TESTDATA.BIN echo E0 CHECK card-absent PASS>COM1
"""


SNAP9X = r"""@echo off
rem STSNAP.BAT name - the device tree (E0CM.EXE tree) to COM1 under the
rem name tree-<name>, and each letter D to N that has a root.
%XC%:\E0CM.EXE tree>C:\E0\TREE.TXT
call %XC%:\E0SEND.BAT tree-%1 C:\E0\TREE.TXT
for %%d in (D E F G H I J K L M N) do if exist %%d:\NUL echo E0 NOTE %1 drive %%d: answers>COM1
"""

# Phase 2 of the serial case: the session program rdcusrss.exe (the package's, run from the medium) waits for
# COM3, runs its session, then its removal step, in which the host takes the adapter away under a pending read
# and gives it back (SR GONE-WAIT and SR GONE-REOPEN-WAIT, which the host answers); then the device tree. Its
# output is redirected to COM1 on every system: on one 98 SE UHCI reading, after the batch file's own lines on
# COM1, the program's own open (-o COM1) gave no SR line although the session echoed 8192 bytes; redirection
# uses the batch file's own output path instead of a second open of the port.
SER_BODY9X = r"""set XR=%XC%:\PKG\{prog}
%XR% note RUN-BEGIN >COM1
%XR% wait COM3 300 >COM1
%XR% sess COM3 >COM1
%XR% gone COM3 >COM1
%XR% note RUN-END >COM1
call %XC%:\STSNAP.BAT ser
"""

ACM_BODY9X = r"""set XR=%XC%:\PKG\{prog}
%XR% note RUN-BEGIN >COM1
%XR% acm 300 >COM1
%XR% note RUN-END >COM1
call %XC%:\STSNAP.BAT ser
"""

SER_BODYNT = r"""set "XR=%XC%:\PKG\{prog}"
"%XR%" note RUN-BEGIN >COM1
"%XR%" wait COM3 300 >COM1
"%XR%" sess COM3 >COM1
"%XR%" gone COM3 >COM1
"%XR%" note RUN-END >COM1
call :snap ser
"""

LEGNT = r"""@echo off
rem E0LEG.CMD - the class rig's storage leg {case} on Windows 2000 and XP,
rem made by tests/guests/winwdm/stowdm.py and run by rdc-usb-windows's
rem E0POLL.CMD with %1 the medium's drive letter. One phase per start.
rem   phase 1  {winpkg_note}{install_note}
rem   phase 2  the device read: found, written and compared{replug_note}
setlocal EnableExtensions
set "XC=%~1"
set "XL=C:\E0"
if exist %XL%\P3.ON goto again
if exist %XL%\P2.ON goto read
echo E0 PHASE 1 install>COM1
ver>%XL%\VER.TXT
call :send ver %XL%\VER.TXT
cscript //nologo %XC%:\E0LIST.VBS os >%XL%\OS.TXT 2>&1
call :send os %XL%\OS.TXT
{winpkg}{hide}{install}{letters0}{diskbase}>COM1 echo E0 EXIT install 0
call :snap install
echo x>%XL%\P2.ON
goto off
:fail
>COM1 echo E0 EXIT install 1
goto off
:read
echo x>%XL%\P3.ON
echo E0 PHASE 2 {case}>COM1
{plugnt}call :stick st1 {waitnt} RAND1.BIN
{probent}call :snap st1
{replugnt}echo E0 END>COM1
goto off

:stick
set "XS="
set /a XW=0
:st1
for %%d in (D E F G H I J K L M N) do if exist %%d:\TESTDATA.BIN set "XS=%%d"
if defined XS goto st2
if %XW% GEQ %2 goto st9
ping -n 6 127.0.0.1 >NUL 2>&1
set /a XW+=5
goto st1
:st2
>COM1 echo E0 NOTE %1 drive %XS%: after %XW% s
ping -n 31 127.0.0.1 >NUL 2>&1
if exist %XS%:\%3 del /f /q %XS%:\%3 >NUL 2>&1
copy /y %XC%:\E0DATA\RAND.BIN %XS%:\%3 >%XL%\CP.TXT 2>&1
set "XCE=%ERRORLEVEL%"
fc /b %XC%:\E0DATA\RAND.BIN %XS%:\%3 >%XL%\FC.TXT 2>&1
set "XFE=%ERRORLEVEL%"
set "XR=FAIL copy exit %XCE%, fc exit %XFE%"
if "%XCE%%XFE%"=="00" set "XR=PASS"
>COM1 echo E0 CHECK %1-write %XR% %XS%:\%3
fc /b %XC%:\E0DATA\TESTDATA.BIN %XS%:\TESTDATA.BIN >%XL%\FC2.TXT 2>&1
set "XFE=%ERRORLEVEL%"
set "XR=FAIL fc exit %XFE%"
if "%XFE%"=="0" set "XR=PASS"
>COM1 echo E0 CHECK %1-read %XR%
goto :eof
:st9
>COM1 echo E0 CHECK %1-write FAIL no drive with TESTDATA.BIN in %2 s
>COM1 echo E0 CHECK %1-read FAIL no drive
goto :eof
{probesub}{realsub}
:gone
set "XS="
for %%d in (D E F G H I J K L M N) do if exist %%d:\TESTDATA.BIN set "XS=%%d"
if defined XS (>COM1 echo E0 CHECK %1 FAIL drive %XS%: still there) else (>COM1 echo E0 CHECK %1 PASS)
goto :eof

:snap
"%XC%:\E0CM.EXE" tree >%XL%\TREE.TXT 2>&1
call :send tree-%1 %XL%\TREE.TXT
goto :eof

:send
if not exist "%~2" (
    echo E0 LOG-MISSING %1 %2>COM1
    goto :eof
)
echo E0 LOG-BEGIN %1>COM1
type "%~2">COM1
echo.>COM1
echo E0 LOG-END %1>COM1
goto :eof

:again
echo E0 END already>COM1
:off
echo E0 POWEROFF>COM1
if exist %SystemRoot%\system32\shutdown.exe (
    shutdown -s -f -t 0
) else (
    cscript //nologo C:\E0\E0OFF.VBS
)
"""

REPLUGNT = r"""echo E0 WANT cut stick>COM1
ping -n 61 127.0.0.1 >NUL 2>&1
call :gone st1-gone
call :snap gone
echo E0 WANT plug stick>COM1
call :stick st2 {waitnt} RAND2.BIN
call :snap st2
"""

WINPKG = r"""echo E0 WANT quiet>COM1
ping -n 91 127.0.0.1 >NUL 2>&1
pushd %XC%:\WINPKG
call INSTALL.BAT /console /yes /nopause /log %XL%\WINPKG.LOG >%XL%\WINPKG.TXT 2>&1
>COM1 echo E0 EXIT winpkg %ERRORLEVEL%
popd
call :send winpkg %XL%\WINPKG.LOG
"""

# The same step with rdc-usb-windows's own package (tests/guests/installer/make_pkg.py's folder, the one its
# exit matrix installs: tools\rdcuinst\RDCUINST.EXE, nt-x86 and nt-x64 beside it): the installer's console
# switches as the matrix's phase 1 gives them, the 64-bit program on 64-bit Windows.
WINPKG_RDCU = r"""echo E0 WANT quiet>COM1
ping -n 91 127.0.0.1 >NUL 2>&1
set "XP=%XC%:\WINPKG\tools\rdcuinst\RDCUINST.EXE"
if /i "%PROCESSOR_ARCHITECTURE%"=="AMD64" if exist %XC%:\WINPKG\tools\rdcuinst\RDCUIN64.EXE set "XP=%XC%:\WINPKG\tools\rdcuinst\RDCUIN64.EXE"
"%XP%" /yes /nopause /notray /log %XL%\WINPKG.LOG >%XL%\WINPKG.TXT 2>&1 <NUL
>COM1 echo E0 EXIT winpkg %ERRORLEVEL%
call :send winpkg %XL%\WINPKG.LOG
call :send winpkg-out %XL%\WINPKG.TXT
"""

# WINUSB control mode (--winusb DIR, DIR the release's bin\NT folder): instead of this project's install the
# WINUSB package (usbinst /install: its own xHCI driver and disk bus) goes in, so that the same real device is read
# with WINUSB as the baseline (lane winusb-ctl). The class image and INF of --pkg are then not installed, the
# system's usbstor.inf is left alone, and the rdcuas checks of the case fail by design: the verdict is read from
# the letter, the write, the compare and the read (st1-*), and WINUSB's own output.
WINUSB_NT = r"""echo E0 WANT quiet>COM1
ping -n 91 127.0.0.1 >NUL 2>&1
pushd %XC%:\WINUSB
usbinst.exe /install{options} >%XL%\WINUSB.TXT 2>&1
>COM1 echo E0 EXIT winusb %ERRORLEVEL%
popd
call :send winusb-out %XL%\WINUSB.TXT
{regline}"""

WINUSB_STATUS = r"""pushd %XC%:\WINUSB
usbinst.exe /status >%XL%\WINUSBS.TXT 2>&1
popd
call :send winusb-status %XL%\WINUSBS.TXT
"""


# The storage legs on 2000 and XP: the system's own match on the class
# (usbstor.inf) set aside on the overlay, so that the test INF is the only
# driver Windows finds for the stick (the first XP reading bound the
# system's own driver, a letter given, with the test INF in place).
HIDE_USBSTOR = r"""if exist %SystemRoot%\inf\usbstor.pnf del %SystemRoot%\inf\usbstor.pnf
if exist %SystemRoot%\inf\usbstor.inf ren %SystemRoot%\inf\usbstor.inf usbstor.rdc
if exist %SystemRoot%\inf\usbstor.inf (echo E0 NOTE usbstor.inf still in place>COM1) else (echo E0 NOTE usbstor.inf set aside>COM1)
"""

# Windows 2000 SP4's EHCI install omits a dependency of usbhub20.sys.
# Fill it from the guest's own cache before the guest first sees EHCI.
SETUP_USBD = r"""if not exist "%SystemRoot%\system32\drivers\usbd.sys" expand -F:usbd.sys "%SystemRoot%\Driver Cache\i386\sp4.cab" "%SystemRoot%\system32\drivers" >NUL 2>&1
if not exist "%SystemRoot%\system32\drivers\usbd.sys" (
    echo E0 CHECK ehci-usbd FAIL usbd.sys missing after SP4 cabinet repair>COM1
    goto fail
)
echo E0 CHECK ehci-usbd PASS>COM1
"""

# Phase 1 on 2000 and XP for the storage image: the image put in the
# drivers folder and the test INF, which carries no file, in the INF
# folder, before the device is plugged.
INSTALL_NT_COPY = r"""copy /y %XC%:\PKG\{sys} %SystemRoot%\system32\drivers\{sys} >NUL
copy /y %XC%:\PKG\{inf} %SystemRoot%\inf\{inf} >NUL
if exist %SystemRoot%\system32\drivers\{sys} (echo E0 CHECK install-sys PASS>COM1) else (echo E0 CHECK install-sys FAIL>COM1)
if exist %SystemRoot%\inf\{inf} (echo E0 CHECK install-inf PASS>COM1) else (echo E0 CHECK install-inf FAIL>COM1)
if not exist %SystemRoot%\system32\drivers\{sys} goto fail
if not exist %SystemRoot%\inf\{inf} goto fail
"""

# Phase 1 on 2000 and XP for the UAS image (roadmap question 861): its own
# INF, which copies the image from the folder it is installed from, put
# with the image in a folder of its own on C:, and that folder added to
# the folders Windows searches for drivers (DevicePath, E0DEVP.REG), so
# that Windows installs from it as from a driver disk, the image copied by
# the INF. Nothing is put in the INF folder or the drivers folder: an INF
# put in the INF folder by hand has no source to copy its files from. The
# first XP reading left the device with problem 1, never started; a
# request for the source disk is inferred, since no screen of it was kept.
INSTALL_NT_PATH = r"""if not exist %XL%\{folder} mkdir %XL%\{folder}
copy /y %XC%:\PKG\{sys} %XL%\{folder}\{sys} >NUL
copy /y %XC%:\PKG\{inf} %XL%\{folder}\{inf} >NUL
regedit /s %XC%:\E0DEVP.REG
if not exist %SystemRoot%\system32\pnputil.exe goto nopnp
pnputil -a %XL%\{folder}\{inf} >%XL%\PNPUTIL.TXT 2>&1
call :send pnputil %XL%\PNPUTIL.TXT
:nopnp
cscript //nologo %XC%:\E0VAL.VBS %XL%\DEVPATH.TXT Software\Microsoft\Windows\CurrentVersion DevicePath
call :send devicepath %XL%\DEVPATH.TXT
if exist %XL%\{folder}\{sys} (echo E0 CHECK install-sys PASS>COM1) else (echo E0 CHECK install-sys FAIL>COM1)
set "XR=PASS"
find /i "{folder}" %XL%\DEVPATH.TXT >NUL 2>&1
if errorlevel 1 set "XR=FAIL DevicePath does not name {folder}"
if not exist %XL%\{folder}\{inf} set "XR=FAIL no {inf} in {folder}"
>COM1 echo E0 CHECK install-inf %XR%
if not exist %XL%\{folder}\{sys} goto fail
if not "%XR%"=="PASS" goto fail
"""

# A signed inbox class match can beat the unsigned hardware-ID match.
# Use the matrix's forced update on the one attached drive before disk I/O.
STOREJET_7_BIND = r"""set "XHW=USB\VID_174C&PID_5106"
set "XTOOL=%XC%:\RDCUDEV.EXE"
set /a XWAIT=0
:uaswait
"%XTOOL%" show "%XHW%" >%XL%\UASDEV.TXT 2>&1
if not errorlevel 1 goto uasdevice
if %XWAIT% GEQ 60 goto uasbindfail
ping -n 6 127.0.0.1 >NUL 2>&1
set /a XWAIT+=5
goto uaswait
:uasdevice
call :uasstarted
if not errorlevel 1 goto uasbound
if exist %XL%\UASRESTART.ON goto uasbindfail
"%XTOOL%" update "%XL%\{folder}\{inf}" "%XHW%" >%XL%\UASUPD.TXT 2>&1
set "XUPDATE=%ERRORLEVEL%"
call :send uas-update %XL%\UASUPD.TXT
if "%XUPDATE%"=="3" (
    echo x>%XL%\UASRESTART.ON
    goto off
)
if not "%XUPDATE%"=="0" goto uasbindfail
"%XTOOL%" show "%XHW%" >%XL%\UASDEV.TXT 2>&1
if errorlevel 1 goto uasbindfail
call :uasstarted
if errorlevel 1 goto uasbindfail
:uasbound
call :send uas-device %XL%\UASDEV.TXT
>COM1 echo E0 CHECK uas-bind PASS
"""

STOREJET_7_BIND_SUB = r""":uasstarted
findstr /i /x /c:"  service = rdcuas" %XL%\UASDEV.TXT >NUL
if errorlevel 1 exit /b 1
find /i "problem = 0 (started)" %XL%\UASDEV.TXT >NUL
exit /b %ERRORLEVEL%

:uasbindfail
call :send uas-device %XL%\UASDEV.TXT
>COM1 echo E0 CHECK uas-bind FAIL rdcuas did not start
>COM1 echo E0 END
goto off

"""


# Phase 2 on 2000 and XP for the UAS cases, when no drive with TESTDATA.BIN
# was found (roadmap question 864): first the registry's facts, read only
# (reg.exe, which XP ships: the units' keys under Enum\RDCUUAS with their
# service, class and ids, the devices disk.sys holds, the mounted devices)
# and mountvol's list; then, where diskpart.exe is there (XP ships
# it, 2000 does not: content then fails) and S: is free: what diskpart
# sees (each disk, each volume with its letter and file system), then the
# partition of the one disk absent at install is given the letter S.
# If diskpart reports success, list the root and compare TESTDATA.BIN
# with the medium's copy.
DISK_BASE_NT = r"""if exist %SystemRoot%\system32\diskpart.exe call :diskbase
"""

PROBE_NT_CALL = r"""if not defined XS call :probe st1
"""

DISK_ASSIGN_NT = r""">%XL%\DP2.TXT echo select disk %XDISK%
>>%XL%\DP2.TXT echo select partition 1
>>%XL%\DP2.TXT echo assign letter=S
>>%XL%\DP2.TXT echo list volume
diskpart /s %XL%\DP2.TXT >%XL%\DPA.TXT 2>&1
call :send diskpart-assign %XL%\DPA.TXT
find /i "successfully assigned" %XL%\DPA.TXT >NUL 2>&1
"""

PROBE_NT_SUB = r""":probe
reg query HKLM\SYSTEM\CurrentControlSet\Enum\RDCUUAS /s >%XL%\REGU.TXT 2>&1
call :send reg-units %XL%\REGU.TXT
reg query HKLM\SYSTEM\CurrentControlSet\Services\Disk\Enum >%XL%\REGD.TXT 2>&1
call :send reg-disk-enum %XL%\REGD.TXT
reg query HKLM\SYSTEM\MountedDevices >%XL%\REGM.TXT 2>&1
call :send reg-mounted %XL%\REGM.TXT
mountvol >%XL%\MV.TXT 2>&1
call :send mountvol %XL%\MV.TXT
if exist %XL%\LETTERS.TXT del %XL%\LETTERS.TXT
for %%d in (D E F G H I J K L M N) do if /i not "%%d"=="%XC%" call :letter %%d
call :send letters %XL%\LETTERS.TXT
if not exist %SystemRoot%\system32\diskpart.exe (>COM1 echo E0 CHECK %1-content FAIL no diskpart.exe& goto :eof)
if exist S:\NUL (>COM1 echo E0 CHECK %1-content FAIL S: already in use& goto :eof)
>%XL%\DP1.TXT echo list disk
>>%XL%\DP1.TXT echo list volume
diskpart /s %XL%\DP1.TXT >%XL%\DPV.TXT 2>&1
call :send diskpart-volumes %XL%\DPV.TXT
if not exist %XL%\DPN0.TXT (>COM1 echo E0 CHECK %1-content FAIL no diskpart baseline& goto :eof)
for %%f in (%XL%\DPN0.TXT) do if %%~zf EQU 0 (>COM1 echo E0 CHECK %1-content FAIL no diskpart baseline& goto :eof)
call :disknums %XL%\DPV.TXT >%XL%\DPN1.TXT
for %%f in (%XL%\DPN1.TXT) do if %%~zf EQU 0 (>COM1 echo E0 CHECK %1-content FAIL could not list disks& goto :eof)
set "XDISK="
set "XDISKS="
for /f %%d in (%XL%\DPN1.TXT) do call :newdisk %%d
if not defined XDISK (>COM1 echo E0 CHECK %1-content FAIL no new disk& goto :eof)
if defined XDISKS (>COM1 echo E0 CHECK %1-content FAIL multiple new disks& goto :eof)
""" + DISK_ASSIGN_NT + r"""if errorlevel 1 (>COM1 echo E0 CHECK %1-content FAIL diskpart assignment failed for disk %XDISK%& goto :eof)
dir S:\ >%XL%\DIRS.TXT 2>&1
call :send dir-s %XL%\DIRS.TXT
fc /b %XC%:\E0DATA\TESTDATA.BIN S:\TESTDATA.BIN >%XL%\FC3.TXT 2>&1
set "XFE=%ERRORLEVEL%"
find /c ":" %XL%\FC3.TXT >%XL%\FC3N.TXT 2>&1
call :send fc-content-lines %XL%\FC3N.TXT
set "XR=FAIL fc exit %XFE%"
if "%XFE%"=="0" set "XR=PASS"
>COM1 echo E0 CHECK %1-content %XR% S:\TESTDATA.BIN
goto :eof
:diskbase
>%XL%\DP0.TXT echo list disk
diskpart /s %XL%\DP0.TXT >%XL%\DPB.TXT 2>&1
call :send diskpart-baseline %XL%\DPB.TXT
call :disknums %XL%\DPB.TXT >%XL%\DPN0.TXT
goto :eof
:disknums
for /f "tokens=2" %%d in ('findstr /r /c:"^ *Disk  *[0-9][0-9]*  " %1') do echo %%d
goto :eof
:newdisk
findstr /l /x /c:"%1" %XL%\DPN0.TXT >NUL
if not errorlevel 1 goto :eof
if defined XDISK set "XDISKS=1"
set "XDISK=%1"
goto :eof
:letter
>>%XL%\LETTERS.TXT echo == %1:
vol %1: >>%XL%\LETTERS.TXT 2>&1
dir /a %1:\ >>%XL%\LETTERS.TXT 2>&1
chkdsk %1: >>%XL%\LETTERS.TXT 2>&1
goto :eof
"""

# Case uas2rm (record 0037, section 11, U2), 2000 and XP: phase 2 is the uas2
# case's (both units found, written, compared, the tree), then a copy loop
# started in the background on the last unit's drive (300 copies of RAND.BIN
# to W<n>.BIN), and three seconds later the guest asks the host to remove
# the UAS device (E0 WANT cut uas: device_del of stdev, the whole device with
# both units, as a surprise removal). A minute on: the drives (none with
# TESTDATA.BIN left), the device tree, the service's state (sc query rdcuas)
# and what the copy loop said, then END.
UAS2RM_CUT = r"""rem U2: a write in flight when the UAS device is removed
>COM1 echo E0 NOTE inflight drive %XS%: of {luns} unit(s)
start "inflight" /b cmd /c "for /l %%i in (1,1,300) do copy /y %XC%:\E0DATA\RAND.BIN %XS%:\W%%i.BIN >NUL 2>>%XL%\FLIGHT.TXT"
ping -n 4 127.0.0.1 >NUL 2>&1
echo E0 WANT cut uas>COM1
ping -n 61 127.0.0.1 >NUL 2>&1
call :gone uas-gone
call :snap gone
sc query rdcuas >%XL%\SC.TXT 2>&1
call :send sc-rdcuas %XL%\SC.TXT
if exist %XL%\FLIGHT.TXT call :send flight %XL%\FLIGHT.TXT
"""

# Case uasf2 (record 0046, section 8, F2), 2000 and XP. Phase 2 is the uas case's
# (the unit found, written, compared, the tree), then the drive's own setting
# RdcUsbUasNoAtaPassThrough is set to 1 in the device's Device Parameters key
# (the instance key found under Enum\USB\VID_46F4&PID_0003) and the guest
# powers off; phase 3, the next cold start, has the driver read the 1 at its
# start: the unit found again, the log's setting line, the pass-through probe
# (rdcuspt.c) run against the unit's volume, the key read back, END.
UASF2_KEY = r"HKLM\SYSTEM\CurrentControlSet\Enum\USB\VID_46F4&PID_0003"

UASBIG_NOTES = ("RdcUsbUasCommandBytes RdcUsbUasCommandSource RdcUsbUasCommandStatus "
                "RdcUsbUasDeviceLimit RdcUsbUasDeviceLimitWhy")

UASBIG_WINPKG_9X = r"""echo E0 WANT quiet>COM1
choice /c:x /t:x,30 /n >NUL
%XC%:\WINPKG\tools\rdcuinst\RDCUINST.EXE /yes /nopause /notray /log C:\E0\WINPKG.LOG >C:\E0\WINPKG.TXT
call %XC%:\E0EXIT.BAT winpkg
call %XC%:\E0SEND.BAT winpkg C:\E0\WINPKG.LOG
call %XC%:\E0SEND.BAT winpkg-out C:\E0\WINPKG.TXT
"""

UASBIG_9X = r"""rem Fail drive-not-ready prompts while polling and probing.
%COMSPEC% /f /c %XC%:\UASBIG.BAT
%COMSPEC% /f /c %XC%:\STSNAP.BAT st1
start /w regedit /e C:\E0\UASIOS.TXT "HKEY_LOCAL_MACHINE\Enum\RDCUUAS\IosDisk"
call %XC%:\E0SEND.BAT reg-uas-ios C:\E0\UASIOS.TXT
start /w regedit /e C:\E0\UASPOL.TXT "HKEY_LOCAL_MACHINE\Enum\USB\VID_46F4&PID_0003"
call %XC%:\E0SEND.BAT reg-uas-policy C:\E0\UASPOL.TXT
"""

# The rig verifies the size of RAND.BIN on the medium before staging this
# probe. A successful binary compare proves the copy has that same size.
UASBIG_PROBE9X = r"""@echo off
set XS=
set XT=
:look
for %%d in (D E F G H I J K L M N O P Q R S T U V W X Y Z) do if not "%%d"=="%XC%" if exist %%d:\TESTDATA.BIN set XS=%%d
if not "%XS%"=="" goto settle
if "%XT%"=="xxxxxxxxxxxxxxxxxxxxxxxxxxxxxx" goto none
call %XC%:\E0NAP.BAT x
set XT=%XT%x
goto look
:settle
call %XC%:\E0NAP.BAT xxx
if not exist %XS%:\TESTDATA.BIN goto none
echo E0 CHECK uasbig-drive PASS %XS%:>COM1
if exist %XS%:\UASBIG.BIN del %XS%:\UASBIG.BIN
if exist C:\E0\UASBACK.BIN del C:\E0\UASBACK.BIN
if exist %XS%:\UASBIG.BIN goto comparefail
if exist C:\E0\UASBACK.BIN goto comparefail
copy /b %XC%:\E0DATA\RAND.BIN %XS%:\UASBIG.BIN>NUL
copy /b %XS%:\UASBIG.BIN C:\E0\UASBACK.BIN>NUL
fc /b %XC%:\E0DATA\RAND.BIN C:\E0\UASBACK.BIN>C:\E0\UASFC.TXT
find /i "no differences" C:\E0\UASFC.TXT>NUL
if errorlevel 1 goto comparefail
echo E0 CHECK uasbig-content PASS %XS%: {size} bytes>COM1
goto end
:none
echo E0 CHECK uasbig-drive FAIL no drive with TESTDATA.BIN>COM1
echo E0 CHECK uasbig-content FAIL no UAS drive>COM1
goto end
:comparefail
echo E0 CHECK uasbig-content FAIL %XS%: copy or compare failed>COM1
call %XC%:\E0SEND.BAT uasbig-io C:\E0\UASFC.TXT
:end
""".format(size=sc.UASBIG_9X_BYTES)

UASBIG_NT = r"""call :snap st1
"%XC%:\E0CM.EXE" find "{ids}" >%XL%\UASID.TXT 2>&1
for /f "tokens=*" %%k in (%XL%\UASID.TXT) do call :uasbig_policy "%%k"
call :send reg-uas-policy %XL%\UASPOL.TXT
if not defined XS (
    >COM1 echo E0 CHECK uasbig-content FAIL no UAS drive
) else (
    "%XC%:\PKG\{prog}" %XC%:\E0DATA\{file} %XS%:\{file} {request} >%XL%\UASBIG.TXT 2>&1
    if errorlevel 1 (>COM1 echo E0 CHECK uasbig-content FAIL) else (>COM1 echo E0 CHECK uasbig-content PASS 4194304 bytes)
    call :send uasbig-io %XL%\UASBIG.TXT
)
"""

UASBIG_HCD_NT = r""":uasbig_hcd
"%XC%:\E0CM.EXE" find "PCI\VEN_1B36&DEV_000D" >%XL%\XHCIID.TXT
set "XHCD="
for /f "usebackq tokens=*" %%k in ("%XL%\XHCIID.TXT") do (
    for /f "tokens=3" %%v in ('reg query "HKLM\SYSTEM\CurrentControlSet\Enum\%%k" /v Driver ^| findstr /i "\<Driver\>"') do (
        set "XHCD=HKLM\SYSTEM\CurrentControlSet\Control\Class\%%v"
    )
)
if not defined XHCD exit /b 1
if "%~1"=="set" reg add "%XHCD%" /v RdcUsbMaxTransferKB /t REG_DWORD /d {bus_kb} /f
if "%~1"=="set" exit /b %ERRORLEVEL%
reg query "%XHCD%" /v RdcUsbMaxTransferKB >%XL%\XHCIPOL.TXT 2>&1
exit /b %ERRORLEVEL%
"""

UASBIG_POLICY_NT = r""":uasbig_policy
{query}
goto :eof
"""

UASBIG_QUERY_2000 = (r'cscript //nologo %XC%:\E0VAL.VBS %XL%\UASPOL.TXT '
                     r'"SYSTEM\CurrentControlSet\Enum\%~1\Device Parameters" ' + UASBIG_NOTES)
UASBIG_QUERY_NT = r'reg query "HKLM\SYSTEM\CurrentControlSet\Enum\%~1\Device Parameters" >%XL%\UASPOL.TXT 2>&1'

UASF2_SET = r"""rem F2: the setting set, a cold start after it
call :f2key
if not defined XK goto f2nokey
reg add "%XK%\Device Parameters" /v RdcUsbUasNoAtaPassThrough /t REG_DWORD /d 1 /f >%XL%\RSET.TXT 2>&1
set "XE=%ERRORLEVEL%"
call :send reg-set %XL%\RSET.TXT
reg query "%XK%\Device Parameters" >%XL%\RQ.TXT 2>&1
call :send reg-device-parameters %XL%\RQ.TXT
if "%XE%"=="0" (>COM1 echo E0 CHECK f2-set PASS) else (>COM1 echo E0 CHECK f2-set FAIL reg add exit %XE%)
goto off
:f2nokey
>COM1 echo E0 CHECK f2-set FAIL no instance key under Enum USB VID_46F4 PID_0003
goto off
"""

UASF2_SUB = r""":f2key
set "XK="
for /f "tokens=*" %%k in ('reg query "{key}"') do call :f2pick "%%k"
goto :eof
:f2pick
set "XT=%~1"
if not "%XT:PID_0003\=%"=="%XT%" set "XK=%XT%"
goto :eof

:ph3
echo x>%XL%\P4.ON
echo E0 PHASE 3 uasf2>COM1
call :stick st3 300 RAND3.BIN
call :snap st3
call :f2key
if defined XK reg query "%XK%\Device Parameters" >%XL%\RQ3.TXT 2>&1
if defined XK call :send reg-device-parameters3 %XL%\RQ3.TXT
if not defined XS goto f2nodrive
"%XC%:\{pt}" %XS%: >%XL%\PT.TXT 2>&1
>COM1 echo E0 EXIT pt %ERRORLEVEL%
call :send pt %XL%\PT.TXT
goto f2end
:f2nodrive
>COM1 echo E0 CHECK f2-probe FAIL no drive with TESTDATA.BIN, the probe not run
:f2end
echo E0 END>COM1
goto off
"""

# The folder INSTALL_NT_PATH stages the UAS package in, under C:\E0.
PATH_FOLDER = "UASPKG"


def uasf2_text(text):
    """The uas case's leg made case uasf2's: the third phase's marker, its
    label and the setting set at the end of phase 2."""
    text = sub_once(text, "if exist %XL%\\P3.ON goto again\n",
                    "if exist %XL%\\P4.ON goto again\nif exist %XL%\\P3.ON goto ph3\n")
    text = sub_once(text, "echo E0 END>COM1\ngoto off\n\n:stick", UASF2_SET + ":f2end0\n\n:stick")
    return text + "goto :eof\n\n" + UASF2_SUB.format(key=UASF2_KEY, pt=PT_PROGRAM)


def sub_once(text, old, new):
    if text.count(old) != 1:
        raise ValueError("%r is not once in the leg" % old)
    return text.replace(old, new)


def path_install(family, case):
    """The case installs its own INF from a folder Windows searches
    (INSTALL_NT_PATH): the UAS cases on 2000 and XP."""
    return family == "nt" and case.startswith("uas")


def devicepath_reg():
    """E0DEVP.REG: DevicePath as Windows 2000 and XP ship it (the INF
    folder) and the staged folder after it, a REG_EXPAND_SZ in REGEDIT4's
    form (hex(2), the string's ANSI bytes and its NUL)."""
    value = "%SystemRoot%\\inf;C:\\E0\\" + PATH_FOLDER
    data = ",".join("%02x" % b for b in value.encode("ascii") + b"\0")
    return ("REGEDIT4\n\n[HKEY_LOCAL_MACHINE\\SOFTWARE\\Microsoft\\Windows\\CurrentVersion]\n"
            "\"DevicePath\"=hex(2):%s\n\n" % data)


# A real disk (--device) on 2000 and XP: no TESTDATA.BIN is on it. Phase 1
# writes the letters that answer before the device (LET0.TXT); phase 2's
# drive is the first letter that answers and is not among them nor the
# medium's, and the leg writes TESTDATA.BIN there itself when it is absent,
# so that the write, the compare and the read of the uas case run on it.
LETTERS0_NT = r"""if exist %XL%\LET0.TXT del %XL%\LET0.TXT
for %%d in (D E F G H I J K L M N) do if exist %%d:\NUL echo %%d>>%XL%\LET0.TXT
>>%XL%\LET0.TXT echo %XC%
call :send letters-before %XL%\LET0.TXT
"""

REAL_FIND_NT = r"""for %%d in (D E F G H I J K L M N) do if not defined XS if exist %%d:\NUL call :newl %%d
"""

REAL_SUB_NT = r"""
:newl
findstr /x /i "%1" %XL%\LET0.TXT >NUL 2>&1
if errorlevel 1 set "XS=%1"
goto :eof
"""

REAL_SEED_NT = r"""if not exist %XS%:\TESTDATA.BIN (
    copy /y %XC%:\E0DATA\TESTDATA.BIN %XS%:\TESTDATA.BIN >NUL 2>&1
    if exist %XS%:\TESTDATA.BIN (>COM1 echo E0 NOTE %1 TESTDATA.BIN written by the leg on %XS%:) else (>COM1 echo E0 NOTE %1 TESTDATA.BIN could not be written on %XS%:)
)
vol %XS%: >%XL%\VOL.TXT 2>&1
dir /a %XS%:\ >>%XL%\VOL.TXT 2>&1
call :send volume-%1 %XL%\VOL.TXT
"""


def real_text(text, case):
    """The case's leg for a real disk (see LETTERS0_NT)."""
    text = sub_once(text, "for %%d in (D E F G H I J K L M N) do if exist %%d:\\TESTDATA.BIN set \"XS=%%d\"\n"
                    "if defined XS goto st2\n",
                    REAL_FIND_NT + "if defined XS goto st2\n")
    text = sub_once(text, "ping -n 31 127.0.0.1 >NUL 2>&1\n", "ping -n 31 127.0.0.1 >NUL 2>&1\n" + REAL_SEED_NT)
    text = sub_once(text, "E0 CHECK %1-write FAIL no drive with TESTDATA.BIN in %2 s",
                    "E0 CHECK %1-write FAIL no new drive letter in %2 s")
    if case == "uasf2":
        text = text.replace("PID_0003", "PID_5106").replace("VID_46F4", "VID_174C")
    return text


def _dword(v):
    return int(v, 16) if v[:2].lower() == "0x" else int(v, 10)


def winusb_dword_parts(text):
    """NAME=VALUE of --winusb-dword as (name, decimal value): a plain name and a value of 0 to 4294967295."""
    m = re.match(r"^([A-Za-z][A-Za-z0-9_]{0,63})=(0x[0-9A-Fa-f]{1,8}|[0-9]{1,10})$", text or "")
    if not m or _dword(m.group(2)) > 0xFFFFFFFF:
        raise SystemExit("--winusb-dword wants NAME=VALUE, NAME letters, digits and underscores, VALUE a number "
                         "from 0 to 4294967295 (got %r)" % (text,))
    return m.group(1), str(_dword(m.group(2)))


POLICY_KEY = r"HKLM\SYSTEM\CurrentControlSet\Services\RdcUsb"
STOREJET_ID = r"USB\VID_174C&PID_5106"
STOREJET_KEY = r"HKLM\SYSTEM\CurrentControlSet\Enum" + "\\" + STOREJET_ID
POLICY_NAMES = ("RdcUsbForceBulkOnly", "RdcUsbBulkOnlyOwnId", "RdcUsbXhciStreamsOff")
REAL_BOT_POLICY = dict(zip(POLICY_NAMES[:2], (1, 0)))
REAL_BOT_PLUG = "E0 WANT plug storejet-bot"
REAL_BOT_VOLUME = "E0BOTVOL.VBS"
REAL_BOT_STICK = r"""
:stick
set "XS="
set /a XW=0
:st1
"%XC%:\E0CM.EXE" tree >%XL%\TREE.TXT 2>&1
for %%d in (D E F G H I J K L M N) do if not defined XS if exist %%d:\NUL call :newl %%d
if defined XS goto st2
if %XW% GEQ %2 goto st9
ping -n 6 127.0.0.1 >NUL 2>&1
set /a XW+=5
goto st1
:st2
call :send tree-%1 %XL%\TREE.TXT
call :send bot-volume %XL%\BOTVOL.TXT
"%XC%:\E0CM.EXE" find "USB\VID_174C&PID_5106" >%XL%\BOTIDS.TXT
call :send bot-ids %XL%\BOTIDS.TXT
set /a BOTCOUNT=0
for /f "usebackq delims=" %%i in ("%XL%\BOTIDS.TXT") do set /a BOTCOUNT+=1
if not "%BOTCOUNT%"=="1" goto st9
for /f "usebackq delims=" %%i in ("%XL%\BOTIDS.TXT") do cscript //nologo %XC%:\E0VAL.VBS %XL%\BOTSVC.TXT "SYSTEM\CurrentControlSet\Enum\%%i" Service
if errorlevel 1 goto st9
call :send bot-service %XL%\BOTSVC.TXT
"%XC%:\PKG\RDCUSBW.EXE" %XC%:\E0DATA\UASBIG.BIN %XS%:\RDCUSJ.BIN >%XL%\BOTIO.TXT 2>&1
set "XR=FAIL"
if not errorlevel 1 set "XR=PASS"
call :send bot-io %XL%\BOTIO.TXT
>COM1 echo E0 CHECK %1-write %XR% %XS%:\RDCUSJ.BIN
>COM1 echo E0 CHECK %1-read %XR% %XS%:\RDCUSJ.BIN
goto :eof
:st9
>COM1 echo E0 CHECK %1-write FAIL StoreJet volume or binding unavailable
>COM1 echo E0 CHECK %1-read FAIL StoreJet volume or binding unavailable
goto :eof
:newl
findstr /x /i "%1" %XL%\LET0.TXT >NUL 2>&1
if not errorlevel 1 goto :eof
cscript //nologo %XC%:\E0BOTVOL.VBS %1 %XL%\TREE.TXT >%XL%\BOTVOL.TXT 2>&1
if not errorlevel 1 set "XS=%1"
goto :eof
"""


def real_bot_registry():
    return ("REGEDIT4\n\n[" + POLICY_KEY.replace("HKLM", "HKEY_LOCAL_MACHINE", 1) + "]\n"
            + "".join('"%s"=dword:%08x\n' % pair for pair in REAL_BOT_POLICY.items()) + "\n")


def real_bot_policy_seen(log):
    return all('"%s"="%d"' % pair in log.splitlines() for pair in REAL_BOT_POLICY.items())


def uasbig_leg(text, bus_kb, device_bytes):
    settings = "call :uasbig_hcd set\nif errorlevel 1 goto fail\n"
    if device_bytes is not None:
        settings += (r'reg add "HKLM\SYSTEM\CurrentControlSet\Control\usbstor\46F40003" '
                     r'/v MaximumTransferLength /t REG_DWORD /d %d /f' % device_bytes)
        settings += "\nif errorlevel 1 goto fail\n"
    text = sub_once(text, ">COM1 echo E0 EXIT install 0\n", settings + ">COM1 echo E0 EXIT install 0\n")
    marker = r"call :send reg-uas-policy %XL%\UASPOL.TXT" + "\n"
    text = sub_once(text, marker, marker + "call :uasbig_hcd read\n"
                    r"call :send reg-uas-bus %XL%\XHCIPOL.TXT" + "\n")
    return sub_once(text, "\n:uasbig_policy\n", "\n" + UASBIG_HCD_NT.format(bus_kb=bus_kb) + "\n:uasbig_policy\n")


def policy_values(policy, stage):
    return dict(zip(POLICY_NAMES, (int(policy == "force"), int(stage != "st2"),
                                   2 if policy == "nostream" else 0)))


def policy_write(policy, stage):
    lines = []
    for name, value in policy_values(policy, stage).items():
        lines += ['reg add "%s" /v %s /t REG_DWORD /d %d /f >NUL 2>&1' %
                  (POLICY_KEY, name, value), "if errorlevel 1 goto fail"]
    return "\n".join(lines) + "\n"


def policy_read(stage):
    return (
        'reg query "%s" >%%XL%%\\POLICY.TXT 2>&1\n'
        'call :send policy-%s %%XL%%\\POLICY.TXT\n'
        'sc query rdcuxhci >%%XL%%\\HCD.TXT 2>&1\n'
        'call :send hcd-%s %%XL%%\\HCD.TXT\n'
        'echo E0 WANT plug storejet-%s>COM1\n'
        'call :stick %s 300 RAND%s.BIN\n'
        'call :snap %s\n'
        'reg query "%s" /s >%%XL%%\\BIND.TXT 2>&1\n'
        'call :send bind-%s %%XL%%\\BIND.TXT\n'
    ) % (POLICY_KEY, stage, stage, stage, stage, stage[-1], stage, STOREJET_KEY, stage)


def storejet_leg(text, policy):
    text = sub_once(text, ">COM1 echo E0 EXIT install 0", policy_write(policy, "st1") +
                    ">COM1 echo E0 EXIT install 0")
    text = sub_once(text, "call :stick st1 300 RAND1.BIN\nif not defined XS call :probe st1\ncall :snap st1\n",
                    policy_read("st1"))
    if policy == "force":
        text = sub_once(text, r"if exist %XL%\P3.ON goto again", r"if exist %XL%\P4.ON goto again" +
                        "\n" + r"if exist %XL%\P3.ON goto second")
        text = sub_once(text, "echo E0 END>COM1\ngoto off\n",
                        policy_write(policy, "st2") + "goto off\n:second\n" +
                        "echo x>%XL%\\P4.ON\necho E0 PHASE 3 force-own-id-0>COM1\n" +
                        policy_read("st2") + "echo E0 END>COM1\ngoto off\n")
    return text


def leg_text(family, case, system, winpkg=False, real=False, winusb=None, winusb_dword="", msbv=False,
             real_hcd=None, real_bot=False, uas_request=1048576, uas_bus_kb=None, uas_device_bytes=None):
    """The leg's guest batch file (E0LEG.BAT on 98 and ME, E0LEG.CMD on 2000
    and later) for a case; winpkg: rdc-usb-windows's package installed first
    (True: xHCI98's INSTALL.BAT form, "rdcu": its own RDCUINST.EXE); real: a
    real disk by usb-host (2000 and later); winusb: the WINUSB control mode
    (None, or the usbinst options as a string, "" for none); msbv: RDCUMSBV.VXD's
    probe installed in the first phase (98 SE and ME)."""
    if case == "rtsx" and (family != "9x" or system not in ("98se", "me")):
        raise ValueError("rtsx is a Windows 98 SE or ME case")
    sysname, inf, plug, _ = CASES[case]
    replug = case == "msc"
    # Under NT 5 the storage image's NT side gives no letter (stochecks.py):
    # the drive is looked for a minute only, to say what Windows did.
    nt_short = case.startswith("msc") and system in ("2000", "xp")
    v = {"case": case, "sys": sysname, "inf": inf,
         "replug_note": "; removed and found again, written and compared" if replug else "",
         "winpkg_note": "rdc-usb-windows's package installed (INSTALL.BAT); " if winpkg else "",
         "wait9x": "x" * 30, "waitnt": "60" if nt_short else "300"}
    v["msbv"] = ""
    if msbv and family == "9x":
        import run_clswdm as rig
        lines = rig.msbv_autoexec_lines("%XC%:", "%XC%:")
        # A failed copy must not mark the installation as complete.
        lines.insert(2, "if errorlevel 1 goto fail")
        lines.insert(1, "if errorlevel 1 goto fail")
        v["msbv"] = "\n".join(lines) + "\n"
    v["child9x"] = {"rtsx": CHILD9X, "uasbig": UASBIG_CHILD9X, "ser-acm": ACM_CHILD9X}.get(case, "")
    v["plug9x"] = "echo E0 WANT plug stick>COM1\n" if plug == "hot" else ""
    v["plugnt"] = v["plug9x"]
    v["replug9x"] = REPLUG9X.format(**v) if replug else ""
    v["replugnt"] = REPLUGNT.format(**v) if replug else ""
    if case == "rtsx":
        v["replug9x"] = RTSX9X.format(**v)
    if case == "uas2rm" and family == "nt":
        v["replugnt"] = UAS2RM_CUT.format(luns=CASES[case][3])
    v["winpkg"] = WINPKG_RDCU if winpkg == "rdcu" else (WINPKG if winpkg else "")
    # A real UAS disk also offers Bulk-Only as its first alternate, which the
    # system's usbstor.inf matches by class: set aside as for the msc cases.
    v["hide"] = HIDE_USBSTOR if system in ("2000", "xp") and (case.startswith("msc") or real) and not real_bot else ""
    v["letters0"] = LETTERS0_NT if real else ""
    v["realsub"] = REAL_SUB_NT if real else ""
    if real_bot:
        v["case"] = "storejet-bot"
        v["winpkg_note"] = "rdc-usb-windows's package installed (RDCUINST.EXE); "
        v["install_note"] = "force Bulk-Only and keep the inbox storage driver"
        v["install"] = "regedit /s %XC%:\\E0BOT.REG\nif errorlevel 1 goto fail\n"
        v["probent"], v["probesub"], v["diskbase"] = "", "", ""
        names = " ".join(REAL_BOT_POLICY)
        v["plugnt"] = (rf'cscript //nologo %XC%:\E0VAL.VBS %XL%\POLICY.TXT "{POLICY_KEY[5:]}" {names}' "\n"
                       r'call :send bot-policy %XL%\POLICY.TXT' "\n"
                       r'sc query rdcuxhci >%XL%\HCD.TXT 2>&1' "\n"
                       r'if errorlevel 1 "%XC%:\PKG\RDCUSBW.EXE" --query-service rdcuxhci >>%XL%\HCD.TXT 2>&1' "\n"
                       r'call :send hcd-st1 %XL%\HCD.TXT' "\n"
                       "echo " + REAL_BOT_PLUG + ">COM1\n")
    elif path_install(family, case):
        v["folder"] = PATH_FOLDER
        v["install_note"] = "%s and %s to C:\\E0\\%s, named in DevicePath" % (sysname, inf, PATH_FOLDER)
        v["install"] = INSTALL_NT_PATH.format(**v)
        v["probent"], v["probesub"], v["diskbase"] = PROBE_NT_CALL, PROBE_NT_SUB, DISK_BASE_NT
        if case == "uasburn":
            # The writer batch replaces the disk probe call and reads binding itself.
            v["probesub"], v["diskbase"] = "", ""
    else:
        v["probent"], v["probesub"], v["diskbase"] = "", "", ""
        v["install_note"] = "%s to system32\\drivers and %s to the INF folder" % (sysname, inf)
        v["install"] = INSTALL_NT_COPY.format(**v)
        if real_hcd:
            v["install"] = re.sub(r"(?m)^copy /y .*\n", r"\g<0>if errorlevel 1 goto fail\n", v["install"])
    if winusb is not None and family == "nt":
        regline = ""
        if winusb_dword:
            name, val = winusb_dword_parts(winusb_dword)
            # reg.exe is the system's on XP and later; on 2000 only with the Support Tools, and a missing or failed
            # write takes the install's own failure path (E0 EXIT install 1) instead of reading with UAS enabled
            regline = "".join(l + "\n" for l in (
                r"reg add HKLM\SYSTEM\CurrentControlSet\Services\winusbnt\Parameters /v %s /t REG_DWORD /d %s /f "
                r">%%XL%%\WINUSBR.TXT 2>&1" % (name, val),
                "set RGE=%ERRORLEVEL%",
                ">COM1 echo E0 NOTE winusb parameter %s=%s set, reg exit %%RGE%%" % (name, val),
                r"call :send winusb-reg %XL%\WINUSBR.TXT",
                'if not "%RGE%"=="0" goto fail'))
        v["winpkg"] = WINUSB_NT.format(options=(" " + winusb) if winusb else "", regline=regline)
        v["winpkg_note"] = "WINUSB's usbinst /install (control mode); "
        v["hide"] = ""
        v["install_note"] = "nothing of this project's"
        v["install"] = ""
        v["probent"], v["probesub"], v["diskbase"] = "", "", ""
    if case == serinf.CASE:
        if system not in serinf.SYSTEMS or family != "nt":
            raise ValueError("ser-inf is a native Windows 2000, XP or XP x64 case")
        v["install_note"] = "stage both shipped serial INFs through SetupAPI"
        v["install"] = serinf.STAGE.format(child_inf=serinf.CHILD_INF, **v)
    text = (LEG9X if family == "9x" else LEGNT).format(**v)
    if case == serinf.CASE:
        text = sub_once(text, "call :stick st1 300 RAND1.BIN\ncall :snap st1\n", serinf.BODY)
    if real and system == "7" and not real_bot:
        text = sub_once(text, "if not exist %SystemRoot%\\system32\\pnputil.exe goto nopnp\n",
                        "if not exist %SystemRoot%\\system32\\pnputil.exe (\n"
                        "    >COM1 echo E0 CHECK uas-stage FAIL pnputil.exe missing\n"
                        "    goto fail\n)\n")
        text = sub_once(text, "call :send pnputil %XL%\\PNPUTIL.TXT\n",
                        'set "XPNP=%ERRORLEVEL%"\ncall :send pnputil %XL%\\PNPUTIL.TXT\n'
                        'if not "%XPNP%"=="0" (\n    >COM1 echo E0 CHECK uas-stage FAIL pnputil exit %XPNP%\n'
                        '    goto fail\n)\n>COM1 echo E0 CHECK uas-stage PASS\n')
        text = sub_once(text, ">COM1 echo E0 EXIT install 1\n", ">COM1 echo E0 EXIT install 1\n>COM1 echo E0 END\n")
        text = sub_once(text, "\n:read\n", "\n:read\n" + STOREJET_7_BIND.format(**v))
        text = sub_once(text, "\n:snap\n", "\n" + STOREJET_7_BIND_SUB + ":snap\n")
    if winusb is not None and family == "nt":
        text = sub_once(text, "call :snap st1\n", "call :snap st1\n" + WINUSB_STATUS)
    if case in SER_CASES:
        if family == "9x":
            text = sub_once(text, "call %XC%:\\E0STICK.BAT st1 " + v["wait9x"] + " RAND1.BIN\ncall %XC%:\\STSNAP.BAT st1\n",
                            (ACM_BODY9X if case == "ser-acm" else SER_BODY9X).format(prog=SER_PROGRAM))
        else:
            text = sub_once(text, "call :stick st1 300 RAND1.BIN\ncall :snap st1\n",
                            SER_BODYNT.format(prog=SER_PROGRAM))
    if case == "uasbig":
        if family == "9x":
            if winpkg == "rdcu":
                os_log = "call %XC%:\\E0SEND.BAT os C:\\E0\\CURVER.TXT\n"
                text = sub_once(text, os_log, os_log + UASBIG_WINPKG_9X)
            text = sub_once(text, "call %XC%:\\E0STICK.BAT st1 " + v["wait9x"] +
                            " RAND1.BIN\ncall %XC%:\\STSNAP.BAT st1\n", UASBIG_9X)
        else:
            text = sub_once(text, "call :snap st1\n", UASBIG_NT.format(ids=sc.UAS_IDS,
                                                                      prog=BIG_PROGRAM, file=BIG_FILE, request=uas_request))
            query = UASBIG_QUERY_2000 if system == "2000" else UASBIG_QUERY_NT
            text = sub_once(text, "\n:gone\n", "\n" + UASBIG_POLICY_NT.format(query=query) + "\n:gone\n")
            if uas_bus_kb is not None:
                text = uasbig_leg(text, uas_bus_kb, uas_device_bytes)
    if case == "uasf2" and family == "nt":
        text = uasf2_text(text)
    if real_hcd:
        text = sub_once(text, HIDE_USBSTOR, HIDE_USBSTOR +
                        r'if exist %SystemRoot%\inf\usbstor.inf goto fail' + "\n" +
                        r'cscript //nologo %XC%:\E0STRO.VBS disable' + "\nif errorlevel 1 goto fail\n")
        if winpkg:
            text = sub_once(text, ">COM1 echo E0 EXIT winpkg %ERRORLEVEL%",
                            "set WRC=%ERRORLEVEL%\n>COM1 echo E0 EXIT winpkg %WRC%")
            text = sub_once(text, "call :send winpkg-out %XL%\\WINPKG.TXT\n",
                            "call :send winpkg-out %XL%\\WINPKG.TXT\n"
                            'if not "%WRC%"=="0" if not "%WRC%"=="3" goto fail\n')
        text = sub_once(text, ">COM1 echo E0 EXIT install 1\n", ">COM1 echo E0 EXIT install 1\necho E0 END>COM1\n")
        text = text.replace("the device read: found, written and compared" + v["replug_note"],
                            "attach the real device and read it through the probe")
        text = sub_once(text, "echo E0 WANT plug stick>COM1\ncall :stick st1 60 RAND1.BIN\ncall :snap st1\n",
                        realmsc.PROBE_NT.format(hcd=real_hcd))
        text = sub_once(text, v["replugnt"], "")
        text = text[:text.index("\n:stick\n")] + text[text.index("\n:snap\n"):]
    elif real:
        text = real_text(text, case)
    if real_bot:
        text = sub_once(text, "call :stick st1 300 RAND1.BIN\ncall :snap st1\n", "call :stick st1 300\n")
        text = text[:text.index("\n:stick\n")] + REAL_BOT_STICK + text[text.index("\n:snap\n"):]
        text = sub_once(text, ">COM1 echo E0 EXIT winpkg %ERRORLEVEL%",
                        'set "WRC=%ERRORLEVEL%"\n>COM1 echo E0 EXIT winpkg %WRC%')
        text = sub_once(text, "call :send winpkg-out %XL%\\WINPKG.TXT\n",
                        'call :send winpkg-out %XL%\\WINPKG.TXT\n'
                        'if not "%WRC%"=="0" if not "%WRC%"=="3" goto fail\n')
    return text


class Echo(threading.Thread):
    """The far end of QEMU's usb-serial (a socket chardev): every byte sent back, counted (the lines
    "echoed N bytes in all" of echo.log that the serial checks read), as the NT and Windows 95 cases' rigs do."""

    def __init__(self, port, path):
        threading.Thread.__init__(self, daemon=True)
        self.port, self.path, self.stop = port, path, False
        self.total, self.sum = 0, 0

    def note(self, msg):
        with open(self.path, "a") as f:
            f.write("%s %s\n" % (time.strftime("%H:%M:%S"), msg))

    def run(self):
        s = None
        t0 = time.time()
        while not self.stop and time.time() - t0 < 120:
            try:
                s = socket.create_connection(("127.0.0.1", self.port), 5)
                break
            except OSError:
                time.sleep(1)
        if s is None:
            self.note("no connection to the serial device's port %d" % self.port)
            return
        self.note("connected to port %d" % self.port)
        s.settimeout(1)
        last = 0
        while not self.stop:
            try:
                b = s.recv(4096)
            except socket.timeout:
                if self.total != last:
                    self.note("echoed %d bytes in all, sum %08x" % (self.total, self.sum & 0xFFFFFFFF))
                    last = self.total
                continue
            except OSError as e:
                self.note("socket ended: %s" % e)
                break
            if not b:
                self.note("closed by QEMU")
                break
            self.total += len(b)
            self.sum += sum(b)
            try:
                s.sendall(b)
            except OSError as e:
                self.note("send failed: %s" % e)
                break
        self.note("end: echoed %d bytes, sum %08x" % (self.total, self.sum & 0xFFFFFFFF))
        try:
            s.close()
        except OSError:
            pass


def real_inf(text, vid, pid):
    """The UAS INF with the real device's hardware id added to its x86 models
    section: the device's first alternate is Bulk-Only, so its compatible ids
    name protocol 50h, not the 62h the INF binds; the engine itself selects
    the UAS alternate (rdcuasiu.c)."""
    line = "%%UasDesc%%=Uas.Dev,USB\\VID_%04X&PID_%04X" % (vid, pid)
    if line in text:
        return text
    return sub_once(text, "[UasModels]\r\n", "[UasModels]\r\n" + line + "\r\n") if "\r\n" in text \
        else sub_once(text, "[UasModels]\n", "[UasModels]\n" + line + "\n")


# QEMU's vvfat gives every disk it makes the one disk signature 0xBE1AFDFA
# (block/vvfat.c, init_mbr), so the stick and each LUN image, made from it,
# would share their signature, offset and length with the medium the guest
# runs from; Windows 2000 and XP tell fixed disks apart by signature
# (roadmap question 863). Each LUN gets its own, from this base.
LUN_SIGNATURE = 0x52444300
VVFAT_SIGNATURE = 0xBE1AFDFA


def patch_signature(mbr, sig):
    """The MBR (512 bytes) with its disk signature (offset 440) set to sig;
    None when it is not an MBR (no 55AA)."""
    if len(mbr) != 512 or mbr[510:512] != b"\x55\xaa":
        return None
    return mbr[:440] + struct.pack("<I", sig) + mbr[444:]


def fat16_free_bytes(disk, mbr):
    """Count free data clusters in the first FAT16 partition."""
    if mbr[450] not in (0x04, 0x06, 0x0e):
        raise RuntimeError("the UAS stick's first partition is not FAT16")
    partition = struct.unpack_from("<I", mbr, 454)[0] * 512
    disk.seek(partition)
    boot = disk.read(512)
    sector, cluster, reserved, fats, root_entries, sectors = struct.unpack_from("<HBHBHH", boot, 11)
    fat_sectors = struct.unpack_from("<H", boot, 22)[0]
    if not sectors:
        sectors = struct.unpack_from("<I", boot, 32)[0]
    root_sectors = (root_entries * 32 + sector - 1) // sector
    clusters = (sectors - reserved - fats * fat_sectors - root_sectors) // cluster
    if not (4085 <= clusters < 65525) or (clusters + 2) * 2 > fat_sectors * sector:
        raise RuntimeError("invalid FAT16 geometry on the UAS stick")
    disk.seek(partition + reserved * sector + 4)  # skip the two reserved FAT entries
    entries = struct.unpack("<%dH" % clusters, disk.read(clusters * 2))
    return entries.count(0) * cluster * sector


def set_disk_signature(qimg, path, sig, min_free=0):
    """The qcow2 disk at path rewritten with its MBR's disk signature set to
    sig (through a raw copy beside it, deleted after). If min_free is set,
    verify that many free FAT16 bytes and return the free byte count."""
    raw = path + ".sig.raw"
    tmp = path + ".sig.qcow2"
    subprocess.run([qimg, "convert", "-f", "qcow2", "-O", "raw", path, raw], check=True, capture_output=True)
    try:
        with open(raw, "r+b") as f:
            new = patch_signature(f.read(512), sig)
            if new is None:
                raise RuntimeError("%s has no MBR to give a disk signature" % path)
            free = fat16_free_bytes(f, new) if min_free else None
            if min_free and free < min_free:
                raise RuntimeError("%s has %d free FAT16 bytes, need %d" % (path, free, min_free))
            f.seek(0)
            f.write(new)
        subprocess.run([qimg, "convert", "-f", "raw", "-O", "qcow2", raw, tmp], check=True, capture_output=True)
        os.replace(tmp, path)
        return free
    finally:
        for f in (raw, tmp):
            try:
                os.remove(f)
            except OSError:
                pass


def pad_sd_image(path):
    """sd-card's SDSC length is a power of two; keep every FAT16 byte."""
    with open(path, "r+b") as f:
        size = os.fstat(f.fileno()).st_size
        if size < 512:
            raise ValueError("SD image is shorter than a sector")
        f.truncate(1 << (size - 1).bit_length())


def crlf(text):
    return text.replace("\r\n", "\n").replace("\n", "\r\n").encode("ascii")


# ---------------------------------------------------------------- the reading

def make_reading(run_e0, q):
    class StoReading(run_e0.Reading):
        """run_e0's reading with this leg's controller, device, trace and
        guest leg, and the storage checks."""

        def __init__(self, a):
            run_e0.Reading.__init__(self, a)
            self.case = a.case
            if self.case == serinf.CASE:
                self.p = dict(self.p, signing_ignore=False)
                self.max_boots = 2
            self.cleanup_proc = None
            self.controller = a.controller
            self.cut = None
            self.silent = None
            self.began = False
            self.card = {}
            self.card_log_start = None
            self.device = getattr(a, "device", None) or "model"
            self.setup_attempt = 0
            self.policy = getattr(a, "storejet_policy", None)
            self.real_bot = self.device == "storejet" and self.policy == "force"
            self.policy_boots = {}
            self.libusb = {"ignored": 0, "other": []}
            self.libusb_stopped = False
            self.speeds = {}
            self.real_storage = self.device in realmsc.DEVICES
            self.quiet_limit = 300 if self.real_storage or self.case == serinf.CASE else QUIET
            self.real_capture = None
            self.real_attach = {}
            self.echo = None
            self.ser_inf_host = {"dialogs": [], "samples": 0, "stage_samples": {}, "steps": []}
            self.ser_inf_stage = None
            self.ser_inf_previous = {}
            self.ser_inf_wizard_keys = 0
            self.ser_cold = False
            self.ser_taken = None
            self.ser_lock = threading.Lock()
            self.ser_gen = 0                # the boot the serial handlers act for (start() moves it on)
            self.ser_proc = None
            self.ser_timer = None
            self.ser_unplug_delay = 3       # after SR GONE-WAIT, the read being under way
            self.ser_replug_wait = 10       # after the removal, before the adapter is given back

        def prepare(self):
            try:
                run_e0.Reading.prepare(self)
            except SystemExit as exc:
                # The parent reports its initial directory collision as SystemExit.
                if exc.code == "%s exists already: a reading starts from a new folder" % self.dir:
                    raise FileExistsError(str(exc)) from exc
                raise
            m = self.medium
            fam = self.p["family"]
            winpkg = winpkg_kind(getattr(self.a, "winpkg", None))
            repair_usbd = (self.a.guest, self.controller) == ("2000", "ehci")
            if repair_usbd or self.storejet_setup():
                setup = os.path.join(m, "E0SETUP.CMD")
                with open(setup, encoding="ascii") as f:
                    batch = f.read()
                if repair_usbd:
                    marker = "echo E0 SETUP OK nt>COM1\n"
                    batch = sub_once(batch, marker, SETUP_USBD + marker)
                else:
                    for status in ("OK", "FAIL"):
                        reply = "echo E0 SETUP %s nt" % status
                        batch = sub_once(batch, reply + ">COM1\n", ">COM1 " + reply + " attempt %~2\n")
                with open(setup, "wb") as f:
                    f.write(crlf(batch))
            if self.storejet_setup() and not self.real_bot:
                shutil.copyfile(self.a.rdcudev, os.path.join(m, "RDCUDEV.EXE"))
            real = self.device == "storejet"
            leg = self.leg_batch()
            if self.real_bot:
                with open(os.path.join(m, "E0BOT.REG"), "wb") as f:
                    f.write(crlf(real_bot_registry()))
                shutil.copyfile(os.path.join(HERE, REAL_BOT_VOLUME), os.path.join(m, REAL_BOT_VOLUME))
                with open(os.path.join(m, "E0DATA", BIG_FILE), "wb") as f:
                    f.write(os.urandom(BIG_BYTES))
            elif self.policy:
                leg = storejet_leg(leg, self.policy)
            self.stage_msbv()
            with open(os.path.join(m, "E0LEG.BAT" if fam == "9x" else "E0LEG.CMD"), "wb") as f:
                f.write(crlf(leg))
            if self.real_storage:
                for name, script in (("E0STRO.VBS", realmsc.USBSTOR_VBS), ("E0HCD.VBS", realmsc.HCD_VBS)):
                    with open(os.path.join(m, name), "wb") as f:
                        f.write(crlf(script))
                shutil.copyfile(os.path.join(self.a.pkg, realmsc.PROGRAM), os.path.join(m, realmsc.PROGRAM))
            if (real and not self.real_bot) or self.real_storage:
                vid, pid, _ = REAL_DEVICES[self.device]
                infs = [n for n in os.listdir(os.path.join(m, "PKG")) if n.upper() == CASES[self.case][1]]
                for n in infs:
                    p = os.path.join(m, "PKG", n)
                    with open(p, "rb") as f:
                        raw = f.read().decode("ascii")
                    with open(p, "wb") as f:
                        inf = realmsc.hardware_inf(raw, [self.device]) if self.real_storage else real_inf(raw, vid, pid)
                        f.write(inf.encode("ascii"))
                self.note("real device %s: the medium's %s given USB\\VID_%04X&PID_%04X"
                          % (self.device, ", ".join(infs) or "INF (none found)", vid, pid))
            with open(os.path.join(m, "STSNAP.BAT"), "wb") as f:
                f.write(crlf(SNAP9X))
            if self.case == "uasburn":
                uasburn.prepare(self.dir)
                uasburn.stage(m)
                if self.a.leg in uasburn.SIBLING_LEGS:
                    set_disk_signature(self.qimg, self.stick, LUN_SIGNATURE + 1)
            if self.case == "rtsx":
                stage_rtsx(m)
            if path_install(fam, self.case) and not self.real_bot:
                with open(os.path.join(m, "E0DEVP.REG"), "wb") as f:
                    f.write(crlf(devicepath_reg()))
            if self.case == "uasf2":
                shutil.copy(os.path.join(self.a.pkg, PT_PROGRAM), os.path.join(m, PT_PROGRAM))
            if self.case == "uasbig":
                if fam == "9x":
                    rand_size = os.path.getsize(os.path.join(m, "E0DATA", "RAND.BIN"))
                    if rand_size != sc.UASBIG_9X_BYTES:
                        raise ValueError("9x uasbig needs a %d-byte RAND.BIN, staged %d bytes"
                                         % (sc.UASBIG_9X_BYTES, rand_size))
                    with open(os.path.join(m, "UASBIG.BAT"), "wb") as f:
                        f.write(crlf(UASBIG_PROBE9X))
                else:
                    with open(os.path.join(m, "E0DATA", BIG_FILE), "wb") as f:
                        f.write(os.urandom(BIG_BYTES))
            if self.case in SER_CASES:
                # the rig's own INF (the FTDI id is no automatic match of the shipped INFs)
                with open(os.path.join(m, "PKG", os.path.basename(SER_INF)), "wb") as f:
                    f.write(serial_inf(self.case))
            if winpkg:
                shutil.copytree(self.a.winpkg, os.path.join(m, "WINPKG"))
            if getattr(self.a, "winusb", None):
                shutil.copytree(self.a.winusb, os.path.join(m, "WINUSB"))
            luns = 0 if self.real_storage or self.real_bot else CASES[self.case][3]
            self.luns = []
            for i in range(luns):
                if i == 0:
                    self.luns.append(self.stick)
                else:
                    p = os.path.join(self.dir, "lun%d.qcow2" % i)
                    q.make_fat_image(self.qimg, os.path.join(self.dir, "stick-src"), p)
                    self.luns.append(p)
            for i, p in enumerate(self.luns):
                if self.case == "uasbig":
                    free = set_disk_signature(self.qimg, p, LUN_SIGNATURE + i, min_free=BIG_BYTES)
                    self.note("UAS stick: %d free FAT16 bytes, need %d" % (free, BIG_BYTES))
                else:
                    set_disk_signature(self.qimg, p, LUN_SIGNATURE + i)
            if self.case == "rtsx":
                # sd-card requires a power-of-two size for an SDSC image.
                # Keep the FAT16 partition made by the common storage rig.
                self.sd = os.path.join(self.dir, "sd.img")
                subprocess.run([self.qimg, "convert", "-f", "qcow2", "-O", "raw", self.stick, self.sd],
                               check=True, capture_output=True)
                pad_sd_image(self.sd)
                self.stick = self.sd
            self.note("leg %s on %s: controller %s, %d LUN(s), medium E0LEG and STSNAP%s, disk signatures %s"
                      % (self.case, self.a.guest, self.controller, luns, ", WINPKG (%s)" % winpkg if winpkg else "",
                         ", ".join("%08X" % (LUN_SIGNATURE + i) for i in range(luns)) or "none"))

        def leg_batch(self):
            """The guest's leg batch for this reading (E0LEG.BAT or E0LEG.CMD),
            before the StoreJet policy steps; the uasburn dry run prints it."""
            leg = leg_text(self.p["family"], self.case, self.a.guest,
                           winpkg_kind(getattr(self.a, "winpkg", None)), self.device == "storejet",
                           getattr(self.a, "winusb_options", "") if getattr(self.a, "winusb", None) else None,
                           getattr(self.a, "winusb_dword", "") or "",
                           msbv=bool(getattr(self.a, "msbv", None)),
                           real_hcd=realmsc.HCD[self.a.guest][self.controller] if self.real_storage else None,
                           real_bot=self.real_bot,
                           uas_request=sc.uasbig_request_bytes(getattr(self.a, "expect_bytes", None),
                                                              getattr(self.a, "uas_bus_kb", None)),
                           uas_bus_kb=getattr(self.a, "uas_bus_kb", None),
                           uas_device_bytes=getattr(self.a, "uas_device_bytes", None))
            if self.case == "uasburn":
                leg = uasburn.guest_leg(leg, self.a.guest, self.a.leg, sub_once, DISK_ASSIGN_NT)
            return leg

        def storejet_setup(self):
            return self.a.guest == "7" and self.device == "storejet"

        def elevated_box(self, text, consent):
            if not self.storejet_setup():
                return run_e0.Reading.elevated_box(self, text, consent)
            self.setup_attempt += 1
            attempt = str(self.setup_attempt)
            # Start search on win7-base has carried Shift into the next
            # character under TCG (E0 appeared as E)). Use lowercase and
            # let the shell process each key before queuing the next one.
            q.send_chord(self.qmp, "esc")
            time.sleep(2)
            q.send_chord(self.qmp, "meta_l")
            time.sleep(5)
            q.send_text(self.qmp, text.lower() + " " + attempt, self.layout, gap=0.35)
            time.sleep(3)
            self.shot("setup-search-%s-%s" % (self.layout, text[0]))
            q.send_chord(self.qmp, "ctrl-shift-ret")
            time.sleep(10)
            self.shot("setup-consent")
            q.send_chord(self.qmp, consent, self.layout)
            # NT6 consent can appear after the first key, especially under TCG.
            # COM1 can still carry replies from an earlier drive or layout.
            serial = os.path.join(self.dir, "serial-setup.log")
            replies = {"E0 SETUP %s nt attempt %s" % (status, attempt) for status in ("OK", "FAIL")}
            for retry in range(4):
                time.sleep(15)
                if replies.intersection(q.serial_lines(serial)):
                    break
                self.shot("setup-consent-retry-%d" % (retry + 1))
                layout = ("qwerty", "dvorak")[retry % 2]
                q.send_chord(self.qmp, consent, layout)

        def com_lines(self, path):
            """A serial log's E0 lines and, in case ser, the session program's SR lines, in their order:
            rdc-usb-windows's serial_lines keeps the E0 lines alone, so without this the SR lines reached
            neither the checks nor on_line."""
            return [l for l in q.serial_lines(path, "")
                    if l.startswith("E0 ") or (self.case in SER_CASES + (serinf.CASE,) and l.startswith("SR "))
                    or (self.case == serinf.CASE and l.startswith("SI "))
                    or (self.case == "uasburn" and l.startswith(("BR ", "IM ")))]

        def all_lines(self):
            out = []
            for tag in self.boots:
                out += self.com_lines(os.path.join(self.dir, "serial-%s.log" % tag))
            return out

        def ser_follow(self, proc, tag, gen):
            """Case ser: run_e0's loop gives on_line the E0 lines alone, so the session program's
            SR GONE-WAIT and SR GONE-REOPEN-WAIT are followed here, each line acted on once, for this
            boot (gen) alone: the handlers do nothing once that boot has ended or another has started."""
            path = os.path.join(self.dir, "serial-%s.log" % tag)
            seen = 0
            while proc.poll() is None and self.ser_gen == gen:
                lines = q.serial_lines(path, "SR ")
                for l in lines[seen:]:
                    if l.startswith("SR GONE-WAIT"):
                        self.note("guest: " + l)
                        self.ser_take(gen)
                    elif l.startswith("SR GONE-REOPEN-WAIT"):
                        self.note("guest: " + l)
                        self.ser_give(gen=gen)
                seen = len(lines)
                time.sleep(1)

        def ser_live(self, gen):
            """Called under ser_lock: whether the handlers may still act for boot gen (None: the caller
            names no boot, as on_line's own calls)."""
            return gen is None or (gen == self.ser_gen and self.ser_proc is not None and self.ser_proc.poll() is None)

        def stage_msbv(self):
            """Read the overlay's installed INI and stage it beside the VxD."""
            msbv = getattr(self.a, "msbv", None)
            if not msbv:
                return
            import run_clswdm as rig
            ini = rig.msbv_ini(None, self.a, self.dir, self.disk, qimg=self.qimg)
            if ini is None:
                raise SystemExit("no %s on the installed disk: --msbv cannot be installed" % rig.MSBV_INI)
            rig.msbv_stage(self.medium, msbv, ini)
            shutil.copy(msbv, os.path.join(self.medium, rig.MSBV_NAME))

        def installed(self):
            return any(l.split()[:4] == ["E0", "EXIT", "install", "0"] for l in self.all_lines())

        def install_seen(self):
            # 98 SE and ME: every wizard is walked, never escaped (the in-box
            # controller's, then the device's own install, which the leg
            # reads), as tests/guests/msprobe does. 2000 and XP: run_e0's own
            # way until the install has succeeded (a controller's wizard
            # cancelled, since 2000 starts nothing from its Run value while
            # one is open), every wizard walked after it.
            if self.p["family"] == "9x" and not (self.case == "uasbig" and getattr(self.a, "winpkg", None)):
                return True
            return self.installed()

        def copy_dirs_9x(self):
            dirs = run_e0.Reading.copy_dirs_9x(self)
            if self.case == "uasbig" and self.installed():
                return [r"C:\WINDOWS\INF"] + dirs
            return dirs

        def qemu_args(self, tag):
            a = run_e0.Reading.qemu_args(self, tag)
            i = a.index("qemu-xhci,id=xh,p2=4,p3=0")
            if tag == "setup" and (self.a.guest, self.controller) == ("2000", "ehci"):
                del a[i - 1:i + 1]
            else:
                a[i] = CONTROLLERS[self.controller]
            for t in TRACES + (("scsi_req_parsed",) if self.case in ("uasbig", "uasf2") else ()) \
                    + (SER_TRACE if self.case in ("ser", serinf.CASE) else ()):
                a += ["-trace", t]
            if self.policy:
                a += ["-trace", "usb_xhci_xfer_start"]
            a += ["-D", os.path.join(self.dir, "trace-%s.log" % tag)]
            if self.case == "uasburn":
                a = uasburn.firmware(a, self.a.qemu_bios, self.a.guest)
                a += ["-trace", "scsi_req_parsed"]
                if self.a.leg in uasburn.HS_LEGS:
                    for event in uasburn.HS_TRACES:
                        a += ["-trace", event]
            self.ser_cold = False
            if self.case == serinf.CASE and tag not in ("setup", "<tag>") and self.installed():
                a += self.serial_socket()
            if not self.policy and CASES[self.case][2] == "cold" and tag not in ("setup", "<tag>") and self.installed():
                a += self.cold_devices(tag)
            return a

        def cold_devices(self, tag="x"):
            """The device present from power-on: usb-bot (two LUNs) or
            usb-uas, each LUN a scsi-hd over its own image; with --device the
            real device by usb-host on a root port, its capture beside; case
            ser: usb-serial (FTDI) on port 1 over a socket the echo answers."""
            if self.case == "uasburn":
                return uasburn.devices(self.dir, self.a.leg, self.stick, tag, fail_before=self.a.fail_before)
            if self.case == "rtsx":
                return ["-device", "usb-rtsx,id=crw,bus=xh.0,port=1,pid=0x0129",
                        "-blockdev", json.dumps({"driver": "raw", "node-name": "sdmedia",
                                                 "file": {"driver": "file", "filename": self.sd}}),
                        "-device", "sd-card,id=card,drive=sdmedia,bus=crw.0"]
            if self.case in SER_CASES:
                self.ser_cold = True
                dev = serial_device(self.case)
                driver = dev.pop("driver")
                return ["-chardev", "socket,id=ser0,host=127.0.0.1,port=%d,server=on,wait=off" % (self.qmp + 2),
                        "-device", driver + "," + ",".join("%s=%s" % item for item in dev.items())]
            if self.device != "model":
                vid, pid, _ = REAL_DEVICES[self.device]
                return ["-device", "usb-host,id=stdev,bus=xh.0,port=%s,vendorid=0x%04x,productid=0x%04x,pcap=%s"
                        % (REAL_PORT[self.controller], vid, pid,
                           os.path.join(self.dir, "usbhost-%s.pcap" % tag))]
            kind = "usb-uas" if self.case.startswith("uas") else "usb-bot"
            a = ["-device", "%s,id=stdev,bus=xh.0,port=1" % kind]
            for i, img in enumerate(self.luns):
                a += ["-drive", "if=none,id=stl%d,format=qcow2,file=%s" % (i, img),
                      "-device", "scsi-hd,bus=stdev.0,scsi-id=0,lun=%d,drive=stl%d,serial=%s%d"
                      % (i, i, SERIAL[:-1], i)]
            return a

        def serial_socket(self):
            return ["-chardev", "socket,id=ser0,host=127.0.0.1,port=%d,server=on,wait=off" % (self.qmp + 2)]

        def ser_inf_add(self, port):
            q.qmp(self.qmp, "device_add", {"driver": "usb-serial", "id": "serdev", "bus": "xh.0",
                                           "port": port, "chardev": "ser0", "serial": "RDCSERINF"})
            usb = q.hmp(self.qmp, "info usb")
            self.note(usb.strip())
            return next((l.strip() for l in usb.splitlines()
                         if "ID: serdev" in l and "Port %s," % port in l), None)

        def ser_inf_removed(self):
            deadline = time.monotonic() + 30
            while time.monotonic() < deadline:
                if "ID: serdev" not in q.hmp(self.qmp, "info usb"):
                    return True
                time.sleep(1)
            return False

        def leg(self, make_watcher=None):
            if self.case != serinf.CASE:
                return run_e0.Reading.leg(self, make_watcher)

            screens = run_e0.screens
            reading = self

            class SerialInstallWatcher(screens.ModalWatcher):
                def look(self):
                    stage = reading.ser_inf_stage
                    if stage is None:
                        return super().look()
                    screen = self.capture()
                    if screen is None:
                        return
                    self.check_black_screen(screen)
                    reading.ser_inf_host["samples"] += 1
                    samples = reading.ser_inf_host["stage_samples"]
                    samples[stage] = samples.get(stage, 0) + 1
                    signing_kind, signing_key = serinf.SIGNING_KEYS[reading.a.guest]
                    found = {}
                    for kind in serinf.SCREEN_DIALOGS:
                        origin = screens.window_match(screen, kind)
                        if origin is None:
                            continue
                        identity = (kind, origin)
                        previous = reading.ser_inf_previous.get(identity)
                        if previous is not None:
                            previous["samples"] += 1
                        else:
                            previous = {"kind": kind, "stage": stage,
                                        "seconds": round(time.time() - reading.t0, 1),
                                        "screen": os.path.basename(self.keep(screen, kind)), "samples": 1}
                            reading.ser_inf_host["dialogs"].append(previous)
                        found[identity] = previous
                        keys = previous.get("keys", [])
                        key = None
                        if kind == signing_kind:
                            key = signing_key
                        elif kind in serinf.WIZARD_DIALOGS and reading.ser_inf_wizard_keys < serinf.WIZARD_KEY_LIMIT:
                            page_keys = ()
                            if stage == "first-install":
                                page_keys = ("esc",)
                            elif stage == "ports-child" and reading.a.guest in serinf.XP_LINE:
                                page_keys = serinf.XP_CHILD_KEYS.get(kind, ())
                            if len(keys) < len(page_keys):
                                key = page_keys[len(keys)]
                                reading.ser_inf_wizard_keys += 1
                        if key is not None:
                            q.send_chord(self.port, key, self.layout)
                            previous["keys"] = keys + [key]
                            previous["key"] = key
                            previous["key_attempts"] = len(previous["keys"])
                            self.log("%s at %s: %s (%s)" % (kind, stage, key, previous["screen"]))
                        if kind == "unsafe-removal" and stage in ("same-socket", "other-socket"):
                            previous["expected_removal"] = True
                            self.answer(screen, kind, "ret")
                        # Specific wizard templates also match the generic title.
                        # A signing dialog can appear over the wizard on the same sample.
                        break
                    reading.ser_inf_previous = found

            return run_e0.Reading.leg(self, lambda mode: SerialInstallWatcher(
                self.qmp, self.layout, mode, self.shots, self.note))

        def start(self, tag):
            if self.silent:
                raise RuntimeError("the guest went silent (%s): no further start" % self.silent)
            if self.libusb_stopped:
                raise RuntimeError("the reading was stopped by the libusb rule: no further start")
            if tag != "setup" and (self.a.guest, self.controller) == ("2000", "ehci"):
                lines = self.com_lines(os.path.join(self.dir, "serial-setup.log"))
                if not sc.com_check(lines, "ehci-usbd"):
                    raise RuntimeError("refusing to present EHCI without setup's ehci-usbd PASS")
            self.ser_inf_stage = None
            self.ser_inf_previous = {}
            p = run_e0.Reading.start(self, tag)
            self.cleanup_proc = p
            if tag != "setup" and (self.ser_cold or (self.case == serinf.CASE and self.installed())):
                self.echo = Echo(self.qmp + 2, os.path.join(self.dir, "echo.log"))
                self.echo.start()
            if tag != "setup":
                threading.Thread(target=self.watch, args=(p, tag), daemon=True).start()
                if self.case in SER_CASES + (serinf.CASE,):
                    with self.ser_lock:
                        if self.ser_timer is not None:
                            self.ser_timer.cancel()
                        self.ser_gen += 1
                        self.ser_proc, self.ser_taken, self.ser_timer = p, None, None
                    threading.Thread(target=self.ser_follow, args=(p, tag, self.ser_gen), daemon=True).start()
                if self.device != "model":
                    threading.Thread(target=self.libusb_watch, args=(p, tag), daemon=True).start()
            return p

        def libusb_count(self):
            """The libusb lines in every boot's QEMU error output so far: the
            ignored line counted, any other kept (record 0017, rule 6)."""
            ignored, other = 0, []
            for tag in self.boots:
                try:
                    with open(os.path.join(self.dir, "qemu-%s.err" % tag), "rb") as f:
                        text = f.read().decode("latin-1")
                except OSError:
                    continue
                for l in text.splitlines():
                    if "libusb" not in l:
                        continue
                    if IGNORED_LIBUSB in l:
                        ignored += 1
                    else:
                        other.append("%s: %s" % (tag, l.strip()))
            self.libusb = {"ignored": ignored, "other": other}
            return self.libusb

        def libusb_watch(self, proc, tag):
            """While a boot with the real device runs: its speed read once
            from QEMU's list, and any libusb line other than the ignored one
            stops the reading (the device taken away, QEMU ended)."""
            time.sleep(5)
            try:
                self.speeds[tag] = q.hmp(self.qmp, "info usb").strip().replace("\r\n", " / ")
                self.note("boot %s: %s" % (tag, self.speeds[tag]))
            except Exception:
                pass
            while proc.poll() is None and not self.libusb_stopped:
                c = self.libusb_count()
                if c["other"]:
                    self.libusb_stopped = True
                    self.note("STOP: a libusb line other than the ignored one: %s" % c["other"][0])
                    try:
                        q.qmp(self.qmp, "device_del", {"id": "stdev"}, allow_error=True)
                        time.sleep(3)
                    except Exception:
                        pass
                    q.stop_qemu(proc, self.qmp)
                    return
                time.sleep(2)

        def watch(self, proc, tag):
            """Stop on COM1 silence once the boot has produced output."""
            path = os.path.join(self.dir, "serial-%s.log" % tag)
            last, n = time.monotonic(), 0
            while proc.poll() is None:
                time.sleep(15)
                if proc.poll() is not None:
                    return
                now = time.monotonic()
                lines = self.com_lines(path)
                if len(lines) != n:
                    n, last = len(lines), now
                    continue
                if n and now - last >= self.quiet_limit:
                    self.silent = {"boot": tag, "after": lines[-1] if lines else None, "seconds": round(now - last)}
                    self.note("guest silent: %s" % self.silent)
                    try:
                        self.shot("%s-silent" % tag)
                    except Exception:
                        pass
                    q.stop_qemu(proc, self.qmp)
                    return

        def plug(self, what):
            if what != "stick" or what in self.plugged:
                return run_e0.Reading.plug(self, what) if what != "stick" else None
            q.qmp(self.qmp, "blockdev-add", {"node-name": "ststk", "driver": "qcow2",
                                             "file": {"driver": "file", "filename": self.stick}}, allow_error=True)
            q.qmp(self.qmp, "device_add", {"driver": "usb-storage", "id": "ststick", "bus": "xh.0", "port": "1",
                                           "drive": "ststk", "removable": True, "serial": SERIAL})
            self.plugged.add(what)
            time.sleep(2)
            self.note("plugged stick: %s" % q.hmp(self.qmp, "info usb").strip().replace("\r\n", " / "))

        def unplug(self, what):
            if what != "stick":
                return run_e0.Reading.unplug(self, what)
            q.qmp(self.qmp, "device_del", {"id": "ststick"}, allow_error=True)
            t = time.time()
            while time.time() - t < 30 and "ststick" in q.hmp(self.qmp, "info usb"):
                time.sleep(1)
            self.plugged.discard(what)
            self.note("unplugged stick: %s" % q.hmp(self.qmp, "info usb").strip().replace("\r\n", " / "))

        def ser_take(self, gen=None):
            """SR GONE-WAIT: the program's read is pending; the adapter (serdev) is taken away, and given back
            after SER_REPLUG_AFTER seconds should the program not ask first."""
            time.sleep(self.ser_unplug_delay)
            with self.ser_lock:
                if self.ser_taken is not None or not self.ser_live(gen):
                    return
                q.qmp(self.qmp, "device_del", {"id": "serdev"}, allow_error=self.case != serinf.CASE)
                self.ser_taken = time.time()
            t = time.time()
            while time.time() - t < 30 and "ID: serdev" in q.hmp(self.qmp, "info usb"):
                time.sleep(1)
            self.note("adapter taken away: %s" % q.hmp(self.qmp, "info usb").strip().replace("\r\n", " / "))
            if self.case == serinf.CASE:
                self.ser_inf_host["same_removed"] = "ID: serdev" not in q.hmp(self.qmp, "info usb")
            tm = threading.Timer(SER_REPLUG_AFTER, self.ser_give, args=(True, gen))
            tm.daemon = True
            with self.ser_lock:
                if not self.ser_live(gen):
                    return
                self.ser_timer = tm
                tm.start()

        def ser_give(self, late=False, gen=None):
            """The adapter given back on port 1 (SR GONE-REOPEN-WAIT, ten seconds after the removal, or the
            timer's)."""
            with self.ser_lock:
                if self.ser_taken is None or self.ser_taken < 0 or not self.ser_live(gen):
                    return
                if not late:
                    wait = self.ser_replug_wait - (time.time() - self.ser_taken)
                    if wait > 0:
                        time.sleep(wait)
                if not self.ser_live(gen):
                    return
                taken = self.ser_taken
                self.ser_taken = -taken
                if self.case == serinf.CASE:
                    self.ser_inf_host["same_socket"] = self.ser_inf_add("1")
                else:
                    q.qmp(self.qmp, "device_add", serial_device(self.case))
            self.note("adapter given back%s" % (" (timer: the program did not ask)" if late else ""))

        def cut_uas(self):
            """E0 WANT cut uas: the UAS device (stdev, with its units) taken
            away by device_del, as a surprise removal."""
            q.qmp(self.qmp, "device_del", {"id": "stdev"}, allow_error=True)
            t = time.time()
            while time.time() - t < 30 and "ID: stdev" in q.hmp(self.qmp, "info usb"):
                time.sleep(1)
            self.cut = {"pulled": "ID: stdev" not in q.hmp(self.qmp, "info usb"), "device": "stdev"}
            self.note("cut uas: %s" % self.cut)

        def card_log(self):
            path = os.path.join(self.dir, "debugcon-%s.log" % self.boots[-1])
            try:
                with open(path, "rb") as f:
                    return f.read().decode("latin-1")
            except OSError:
                return ""

        def card_medium(self, inserted):
            # sd-card has change_media_cb but no tray. Removing the medium
            # calls sd_cardchange; usb-rtsx reads sdbus_get_inserted.
            if inserted:
                if self.card.get("boot") != self.boots[-1]:
                    raise RuntimeError("card insertion followed a guest restart")
                before = self.card_log()
                self.card["empty_log"] = before[self.card_log_start:]
                self.card_log_start = len(before)
                q.qmp(self.qmp, "blockdev-insert-medium", {"id": "card", "node-name": "sdmedia"})
                self.card["inserted"] = True
            else:
                self.card["boot"] = self.boots[-1]
                self.card_log_start = len(self.card_log())
                q.qmp(self.qmp, "blockdev-remove-medium", {"id": "card"})
                self.card["removed"] = True
            self.note("card medium: %s" % ("inserted" if inserted else "removed"))

        def finish(self):
            run_e0.Reading.finish(self)
            if self.case == "rtsx":
                self.card["after_log"] = self.card_log()[self.card_log_start:] if self.card.get("inserted") else ""
                with open(os.path.join(self.medium, "E0DATA", "RAND.BIN"), "rb") as f:
                    want = f.read()
                back = {}
                for name in ("RAND1.BIN", "RAND2.BIN"):
                    try:
                        got = q.fat_read_file(self.qimg, self.sd, name, self.dir)
                        back[name] = {"equal": got == want, "bytes": len(got) if got is not None else None}
                    except Exception as e:
                        back[name] = {"equal": False, "error": str(e)}
                self.card["readback"] = back

        def attach_real_storage(self):
            if self.real_capture or self.libusb_stopped or self.libusb_count()["other"]:
                return
            tag = self.boots[-1]
            lines = q.serial_lines(os.path.join(self.dir, "serial-%s.log" % tag))
            hcd = "E0 CHECK real-hcd PASS " + realmsc.HCD[self.a.guest][self.controller]
            if (not self.installed() or hcd not in lines or
                    "E0 CHECK real-usbstor PASS" not in lines):
                raise RuntimeError("refusing real storage without successful staging and binding checks")
            self.real_capture = os.path.join(self.dir, "usbhost-%s.pcap" % tag)
            vid, pid, _ = REAL_DEVICES[self.device]
            reply = q.qmp(self.qmp, "device_add", {"driver": "usb-host", "id": "stdev",
                          "bus": "xh.0", "port": "1", "vendorid": vid, "productid": pid,
                          "pcap": self.real_capture}, allow_error=True)
            if reply and "error" in reply:
                self.real_attach["error"] = reply["error"]["desc"]
            else:
                # usb-host opens the matching host device asynchronously.
                for _ in range(12):
                    info = q.hmp(self.qmp, "info usb")
                    device = next((line.strip() for line in info.splitlines() if "ID: stdev" in line), "")
                    if device:
                        self.real_attach["device"] = device
                        break
                    if self.libusb_stopped:
                        break
                    time.sleep(1)
            self.note("real storage attach: %s" % self.real_attach)

        def attach_storejet_bot(self):
            if self.policy_boots or self.libusb_stopped or self.libusb_count()["other"]:
                return
            logs = self.logs()
            if not self.installed() or not real_bot_policy_seen(logs.get("bot-policy", "")):
                raise RuntimeError("refusing BOT attach without successful staging and policy readback")
            if not sc.xhci_running(logs.get("hcd-st1", "")):
                raise RuntimeError("refusing BOT attach without a running rdcuxhci service")
            tag = self.boots[-1]
            boot = self.policy_boots["st1"] = {"tag": tag}
            vid, pid, _ = REAL_DEVICES[self.device]
            reply = q.qmp(self.qmp, "device_add", {"driver": "usb-host", "id": "stdev", "bus": "xh.0",
                          "port": REAL_PORT[self.controller], "vendorid": vid, "productid": pid,
                          "pcap": os.path.join(self.dir, "usbhost-%s.pcap" % tag)}, allow_error=True)
            if reply and "error" in reply:
                boot["error"] = reply["error"]["desc"]
                self.note("StoreJet BOT attach: " + boot["error"])
                return
            # usb-host opens the physical device asynchronously.
            for _ in range(12):
                if self.libusb_stopped:
                    break
                usb = q.hmp(self.qmp, "info usb")
                if any("ID: stdev" in line for line in usb.splitlines()):
                    boot["usb"] = usb
                    self.note(usb.strip())
                    break
                time.sleep(1)

        def on_line(self, l, w):
            if self.case == serinf.CASE:
                if l.startswith("E0 SI-WATCH "):
                    self.ser_inf_stage = l.split()[-1]
                    self.ser_inf_host["steps"].append({"stage": self.ser_inf_stage,
                                                       "seconds": round(time.time() - self.t0, 1)})
                    self.ser_inf_previous = {}
                    return
                if l == "E0 WANT plug ser-inf":
                    self.ser_inf_host["first_socket"] = self.ser_inf_add("1")
                    return
                if l == "E0 WANT move ser-inf":
                    q.qmp(self.qmp, "device_del", {"id": "serdev"})
                    self.ser_inf_host["other_removed"] = self.ser_inf_removed()
                    if self.ser_inf_host["other_removed"]:
                        self.ser_inf_host["other_socket"] = self.ser_inf_add("2")
                    return
            if self.real_bot and l == REAL_BOT_PLUG:
                self.attach_storejet_bot()
                return
            if self.policy and not self.real_bot and l.startswith("E0 WANT plug storejet-"):
                stage = l.rsplit("-", 1)[1]
                self.note("guest: " + l)
                q.qmp(self.qmp, "blockdev-add", {"node-name": "stl0", "driver": "qcow2",
                                                 "file": {"driver": "file", "filename": self.luns[0]}})
                q.qmp(self.qmp, "device_add", {"driver": "usb-uas-storejet", "id": "stdev", "bus": "xh.0",
                                               "port": "1", "drive": "stl0", "serial": SERIAL})
                usb = q.hmp(self.qmp, "info usb")
                self.note(usb.strip())
                self.policy_boots[stage] = {"tag": self.boots[-1], "usb": usb}
                return
            if self.real_storage and l == "E0 WANT plug realmsc":
                self.attach_real_storage()
            elif self.case == "rtsx" and l in ("E0 WANT cut card", "E0 WANT plug card"):
                self.note("guest: " + l)
                self.card_medium(l == "E0 WANT plug card")
            elif self.case in SER_CASES and l.startswith("SR GONE-WAIT"):
                self.note("guest: " + l)
                self.ser_take()
            elif self.case in SER_CASES and l.startswith("SR GONE-REOPEN-WAIT"):
                self.note("guest: " + l)
                self.ser_give()
            elif l.startswith("E0 WANT cut uas"):
                self.note("guest: " + l)
                if self.case == "uasburn":
                    deadline = time.monotonic() + 15
                    writer = uasburn.paths(self.dir)[0]
                    while time.monotonic() < deadline:
                        starts = uasburn.model_events(uasburn.read(writer))
                        if any(e["event"] == "busy-start" and e.get("opcode") == 0x5b and
                               e.get("duration_ms") == 200000 for e in starts):
                            self.cut_uas()
                            return
                        time.sleep(0.25)
                    self.note("writer never began the long CLOSE")
                else:
                    self.cut_uas()
            elif l.startswith("E0 WANT cut "):
                self.note("guest: " + l)
                self.unplug("stick")
                self.cut = {"pulled": "ststick" not in q.hmp(self.qmp, "info usb")}
                self.note("cut: %s" % self.cut)
            else:
                run_e0.Reading.on_line(self, l, w)

        def texts(self):
            t = gather(self.dir, self.boots, self.all_lines(), self.logs(), self.cut, self.silent, self.ended(),
                       acm=self.case == "ser-acm")
            t["host"]["card"] = self.card
            if self.case == serinf.CASE:
                t["host"][serinf.CASE] = self.ser_inf_host
            if self.device != "model":
                c = self.libusb_count()
                t["host"].update({"device": self.device, "controller": self.controller,
                                  "libusb_ignored": c["ignored"], "libusb_other": c["other"],
                                  "libusb_stopped": self.libusb_stopped, "speeds": dict(self.speeds)})
            if self.real_storage:
                t["host"]["real_attach"] = self.real_attach.get("device")
                t["host"]["real_attach_error"] = self.real_attach.get("error")
                if not t["host"]["real_attach"] and self.real_capture:
                    diagnostics = [self.real_attach.get("error", "")]
                    for tag in self.boots:
                        path = os.path.join(self.dir, "qemu-%s.err" % tag)
                        if os.path.isfile(path):
                            with open(path, encoding="latin-1") as f:
                                diagnostics.extend(f.read().splitlines())
                    t["host"]["speed_refused"] = next((line.strip() for line in diagnostics
                                                       if realmsc.SPEED_REFUSAL in line.lower()), None)
                if self.device == "sd32" and self.real_capture and os.path.isfile(self.real_capture):
                    t["host"]["interfaces"] = realmsc.capture_interfaces(self.real_capture)
            return t

    return StoReading


def gather(d, boots, com, logs, cut, silent, ended, acm=False):
    """The texts the checks read, from a reading's folder."""
    con, tr, serial_controls = [], [], []
    for tag in boots:
        if acm:
            try:
                with open(os.path.join(d, "qemu-%s.err" % tag), encoding="latin-1") as f:
                    serial_controls.extend(line.rstrip() for line in f
                                           if line.startswith(("userial: line ", "userial: dtr=")))
            except OSError:
                pass
        for name, out in (("debugcon-%s.log", con), ("trace-%s.log", tr)):
            try:
                with open(os.path.join(d, name % tag), "rb") as f:
                    out.append(f.read().decode("latin-1"))
            except OSError:
                pass
    echo = ""
    try:
        with open(os.path.join(d, "echo.log"), "rb") as f:
            echo = f.read().decode("latin-1")
    except OSError:
        pass
    return {"debugcon": "\n".join(con), "trace": "\n".join(tr), "traces": list(tr), "com": list(com), "echo": echo,
            "logs": dict(logs),
            "acm": serial_controls,
            "tree": {k: v for k, v in logs.items() if k.startswith("tree-")},
            "host": {"cut": cut, "silent": silent}, "ended": ended}

def evaluate(system, controller, case, t):
    checks = case_checks(system, controller, case, t)
    if (system, controller) == ("2000", "ehci"):
        checks.insert(0, sc.ehci_usbd_check(t.get("com", [])))
    return checks


def case_checks(system, controller, case, t):
    if case == serinf.CASE:
        return serinf.checks(serinf.facts(t))
    if case == "rtsx":
        return sc.rtsx_checks(system, controller, t)
    device = (t.get("host") or {}).get("device")
    if device in realmsc.DEVICES:
        return realmsc.checks(system, controller, device, t) + [host_libusb(t["host"])]
    if device:
        return real_checks(system, controller, case, t)
    if case in SER_CASES:
        return sc.ser_checks(system, controller, t, acm=case == "ser-acm")
    if case == "uas2rm":
        return sc.uas2rm_checks(system, controller, t)
    if case == "uasf2":
        return sc.uasf2_checks(system, controller, t)
    if case == "uasbig":
        return sc.uasbig_checks(system, controller, t)
    if case.startswith("uas"):
        return sc.uas_checks(system, controller, CASES[case][3], t)
    return sc.wdm_msc_checks(system, controller, case, t)


# These UAS checks need usb-uas or scsi-hd model events. The physical
# Bulk-Only checks use usbhost-<boot>.pcap for configuration descriptors.
MODEL_TRACE_CHECKS = ("commands", "each-lun", "queued", "check-condition", "abort-task", "no-ata-to-qemu")


def real_checks(system, controller, case, t):
    """A UAS case with a real disk by usb-host (--device): the case's own
    checks with the device's ids, those resting on QEMU's usb-uas trace not
    read, the link's speed as QEMU listed it, and the host's libusb lines."""
    host = t.get("host") or {}
    vid, pid, name = REAL_DEVICES[host["device"]]
    t = dict(t)
    t["uas_ids"] = "USB\\VID_%04X&PID_%04X" % (vid, pid)
    t["real_device"] = host["device"]
    checks = sc.uasf2_checks(system, controller, t) if case == "uasf2" else \
        sc.uas_checks(system, controller, CASES[case][3], t)
    out = []
    for c in checks:
        if c["check"] in MODEL_TRACE_CHECKS:
            out.append(sc.item(c["job"], c["check"], "not_read",
                               "rests on QEMU's usb-uas/scsi-hd trace; the real %s's traffic is in the "
                               "usb-host capture, not read by the checks (%s)" % (name, c["why"][:80])))
        else:
            out.append(c)
    # only the boots whose list shows a device: the install start has none
    speeds = dict((k, v) for k, v in (host.get("speeds") or {}).items() if "Device " in v)
    want = REAL_SPEED.get(controller, "")
    seen = [v for v in speeds.values() if want and want in v]
    out.append(sc.yes("-", "link-speed", bool(speeds) and len(seen) == len(speeds),
                      "QEMU's list at each boot with the device, wanted %s: %s"
                      % (want, " | ".join("%s: %s" % kv for kv in sorted(speeds.items())) or "not read")))
    return out + [host_libusb(host)]


def host_libusb(host):
    other = host.get("libusb_other") or []
    return sc.yes("-", "host-libusb", not other and not host.get("libusb_stopped"),
                  "libusb lines in QEMU's error output: %d of the ignored line, %d other%s"
                  % (host.get("libusb_ignored", 0), len(other), (": " + other[0]) if other else ""))



def winpkg_kind(folder):
    """How rdc-usb-windows's package in folder is installed: "rdcu" when it holds tools\\rdcuinst\\RDCUINST.EXE
    (make_pkg.py's folder), True for xHCI98's INSTALL.BAT form, False for no package."""
    if not folder:
        return False
    if os.path.exists(os.path.join(folder, "tools", "rdcuinst", "RDCUINST.EXE")):
        return "rdcu"
    return True


def report(checks, code):
    for c in checks:
        print("%-4s %-28s %-8s %s" % (c["job"], c["check"], c["verdict"], c["why"][:150]))
    print("exit %d" % code)


def msbv_result(a, t):
    """The optional probe's observations; independent of the case's checks."""
    if not getattr(a, "msbv", None):
        return {}
    import run_clswdm as rig
    return {"msbv_file": rig.msbv_file(a), "msbv": rig.msbv_observe(t["debugcon"])}


def cmd_leg(a):
    if getattr(a, "msbv", None):
        if a.system not in ("98se", "me"):
            print("--msbv is for Windows 98 SE and ME")
            return 4
        if not os.path.isfile(a.msbv):
            print("no file %s (--msbv)" % a.msbv)
            return 4
        a.msbv = os.path.abspath(a.msbv)
    if a.case == "rtsx" and (a.system not in ("98se", "me") or a.controller not in ("uhci", "ohci", "ehci")):
        print("rtsx requires --system 98se|me and --controller uhci|ohci|ehci")
        return 4
    if a.case == serinf.CASE and (a.system not in serinf.SYSTEMS or a.controller != "uhci"
                                 or a.winpkg or a.winusb or getattr(a, "device", None)):
        print("ser-inf needs native Windows 2000, XP x86 or XP x64 on UHCI and the emulated FTDI adapter")
        return 4
    run_e0, q = load_windows(a.windows)
    if a.port is None and os.environ.get("GUESTQ_PORTBASE"):
        a.port = int(os.environ["GUESTQ_PORTBASE"])
    if a.port is None:
        a.port = 49120
    device = getattr(a, "device", None) or "model"
    policy = getattr(a, "storejet_policy", None)
    real_bot = device == "storejet" and policy == "force"
    files = [BIG_PROGRAM] if real_bot else package_files(a.case, a.system)
    if a.case in SER_CASES:
        files = [CASES[a.case][0], SER_PROGRAM]
        if a.case == "ser-acm":
            files.append(ACM_PORT_DRIVER)
    need = [a.base, a.pkg, a.e0cm] + [os.path.join(a.pkg, f) for f in files]
    if a.case == "uasburn":
        if (not getattr(a, "leg", None) or a.system not in ("xp", "7", "2000")
                or not getattr(a, "qemu_bios", None) or device != "model" or a.winusb
                or getattr(a, "msbv", None)):
            print("uasburn needs --leg, Windows 2000, XP or 7 x86, the writer model and --qemu-bios")
            return 4
        high_speed = a.leg in uasburn.HS_LEGS
        if high_speed and (a.controller != "ehci" or a.winpkg):
            print("uasburn High Speed legs require --controller ehci with the inbox driver")
            return 4
        if not high_speed and a.controller != "xhci":
            print("uasburn legs without -hs require --controller xhci and RDC --winpkg")
            return 4
        if (not uasburn.compatible(a.system, a.leg)
                or (a.fail_before and a.leg not in uasburn.FAIL_BEFORE_LEGS)):
            print("uasburn: incompatible system, leg or --fail-before")
            return 4
        a.qemu = os.path.abspath(a.qemu)
        a.qemu_bios = os.path.abspath(a.qemu_bios)
        a.base = os.path.abspath(a.base)
        need += [a.qemu, os.path.join(os.path.dirname(a.qemu), "qemu-img.exe"), a.qemu_bios,
                 os.path.join(a.pkg, uasburn.PROGRAM)]
        if uasburn.needs_v1(a.system, a.leg):
            need.append(os.path.join(a.pkg, uasburn.IMAPI1))
    elif any(getattr(a, name, None) for name in ("leg", "qemu_bios", "qemu_source_id", "fail_before", "dry_run")):
        print("optical writer options require --case uasburn")
        return 4
    if a.case in SER_CASES:
        need.append(SER_INF)
    if a.case == "rtsx":
        need.append(CHILD_INF)
    if a.case == "uasf2":
        need.append(os.path.join(a.pkg, PT_PROGRAM))
    kind = winpkg_kind(a.winpkg)
    if kind is True:
        need.append(os.path.join(a.winpkg, "INSTALL.BAT"))
    elif kind == "rdcu":
        need += [os.path.join(a.winpkg, "tools", "rdcuinst", "RDCUINST.EXE"),
                 os.path.join(a.winpkg, "98-me" if a.system in NINE_X else
                              "nt-x64" if a.system == "xp64" else "nt-x86", "rdcuxhci.sys")]
        if a.system == "xp64":
            need.append(os.path.join(a.winpkg, "tools", "rdcuinst", "RDCUIN64.EXE"))
    if a.case == "uasburn" and getattr(a, "dry_run", False):
        absent = [p for p in need if not os.path.exists(p)]
        for path in absent:
            print("Dry run, input still needed:", path)
        need = []
    missing = [p for p in need if not os.path.exists(p)]
    if a.case == "uasburn" and a.controller == "xhci" and kind != "rdcu":
        missing.append("uasburn requires an RDCUINST controller package")
    bus_kb = getattr(a, "uas_bus_kb", None)
    device_bytes = getattr(a, "uas_device_bytes", None)
    if bus_kb is not None or device_bytes is not None:
        if (a.case != "uasbig" or a.system not in ("xp", "7") or a.controller != "xhci"
                or kind != "rdcu" or device != "model"):
            missing.append("UAS size settings need uasbig on XP or 7 with the RDC xHCI package and emulated UAS")
        if bus_kb is None or not 64 <= bus_kb <= 2048 or bus_kb % 4:
            missing.append("--uas-bus-kb must be 64 to 2048 in 4-KiB steps")
        elif device_bytes is not None and (not 65536 <= device_bytes < bus_kb * 1024 or device_bytes % 4096):
            missing.append("--uas-device-bytes must be smaller than the bus size and a multiple of 4096")
        elif a.expect_bytes != (device_bytes if device_bytes is not None else bus_kb * 1024):
            missing.append("--expect-bytes must match the requested UAS policy")
    if a.case == "uasbig":
        if a.expect_bytes is None or not 65536 <= a.expect_bytes <= 2097152 or a.expect_bytes % 4096:
            missing.append("--expect-bytes for uasbig (65536 to 2097152 in 4096-byte steps)")
        elif a.system in NINE_X and a.expect_bytes != 65536:
            missing.append("--expect-bytes 65536 for uasbig under VMM")
        if a.controller not in ("ehci", "xhci") or a.system == "xp64":
            missing.append("case uasbig needs an x86 guest and ehci or xhci")
    elif a.expect_bytes is not None:
        missing.append("--expect-bytes is for case uasbig")
    if a.case == "ser-acm" and (a.system not in ACM_SYSTEMS or device != "model"):
        missing.append("case ser-acm needs 98se or me and the CDC-ACM device model")
    if a.case == "ser" and a.system not in SER_SYSTEMS:
        missing.append("case ser on %s (the serial image is offered on 98, ME, 2000 and XP x86)" % a.system)
    if a.case.startswith("msc") and a.system in ("xp64",) + NT6:
        missing.append("case %s on %s (the storage image is offered on 98 SE and the NT 3 line; the system "
                       "keeps its own storage driver)" % (a.case, a.system))
    if a.system == "xp64" and os.path.basename(a.qemu).lower().startswith("qemu-system-i386"):
        missing.append("--qemu qemu-system-x86_64 for xp64")
    if a.winpkg and a.system in NINE_X and not (a.case == "uasbig" and a.controller == "xhci" and kind == "rdcu"):
        missing.append("--winpkg on %s needs case uasbig, controller xhci and an RDCUINST package" % a.system)
    if device in realmsc.DEVICES:
        hcd = realmsc.HCD.get(a.system, {}).get(a.controller)
        if a.case != "msc" or not hcd:
            missing.append("real read-only storage needs case msc, XP or 2000, and EHCI/UHCI/OHCI")
        else:
            real_files = [os.path.join(a.pkg, realmsc.PROGRAM)]
            if a.controller == "ehci":
                if kind == "rdcu":
                    real_files += [os.path.join(a.winpkg, "nt-x86", hcd + ext) for ext in (".sys", ".inf")]
                else:
                    missing.append("--winpkg with RDCUINST for real storage on EHCI")
            elif a.winpkg:
                missing.append("real storage on UHCI/OHCI needs the inbox HCD")
            for file in real_files:
                if not os.path.isfile(file):
                    missing.append(file)
            image = os.path.join(a.pkg, CASES[a.case][0])
            if os.path.isfile(image):
                with open(image, "rb") as f:
                    if realmsc.GUARD not in f.read():
                        missing.append("RDCUMSC.SYS build with -ReadOnlyProbe -LogE9")
        if getattr(a, "winusb", None) or getattr(a, "msbv", None):
            missing.append("real read-only storage cannot use --winusb or --msbv")
    elif device == "storejet":
        if a.system == "7" and not real_bot:
            a.rdcudev = getattr(a, "rdcudev", None) or os.path.join(os.path.dirname(a.e0cm), "RDCUDEV.EXE")
            if not os.path.isfile(a.rdcudev):
                missing.append("--rdcudev <x86 RDCUDEV.EXE> for Windows 7 StoreJet")
        if a.case not in ("uas", "uasf2"):
            missing.append("--device %s with case %s (a real disk serves the one-unit UAS cases uas and uasf2; "
                           "no removal with a write in flight)" % (device, a.case))
        if a.system not in REAL_SYSTEMS or a.controller not in REAL_PORT:
            missing.append("--device %s on %s %s (2000, XP or 7 x86, on ehci or xhci)"
                           % (device, a.system, a.controller))
    if getattr(a, "winusb", None):
        if a.winpkg:
            missing.append("--winusb with --winpkg (one driver set per reading)")
        if a.system not in ("2000", "xp") or device == "model":
            missing.append("--winusb on %s with %s (WINUSB control mode: 2000 or XP, a real device)" % (a.system, device))
        missing += [f for f in (os.path.join(a.winusb, "usbinst.exe"),
                                os.path.join(a.winusb, "2kxp", "i386", "winusbnt.sys"),
                                os.path.join(a.winusb, "2kxp", "winusbnt.inf")) if not os.path.exists(f)]
    if a.controller == "xhci" and not a.winpkg and not getattr(a, "winusb", None):
        missing.append("--winpkg (no in-box xHCI driver on %s)" % a.system)
    policy_target = (device == "model" and a.system == "xp") or (real_bot and a.system in REAL_SYSTEMS)
    if policy and (not policy_target or a.controller != "xhci" or a.case != "uas" or a.winusb or kind != "rdcu"):
        missing.append("--storejet-policy requires xhci, case uas and the RDC Windows package: "
                       "XP model, or force with --device storejet on 2000, XP or 7 x86")
    if missing:
        print("missing: " + ", ".join(missing))
        return 4
    a.guest, a.work, a.package, a.layout = a.system, a.run, a.pkg, None
    if getattr(a, "dry_run", False):
        reading = make_reading(run_e0, q)(a)
        uasburn.dry_plan(reading, reading.leg_batch())
        return 0
    if os.path.exists(a.run) and os.listdir(a.run):
        print("--run %s is not empty" % a.run)
        return 4
    if a.case == "uasburn":
        # Keep the accelerator selected by uasburn.firmware. This setting
        # tells qemuguest.accel_args to leave that command line alone.
        os.environ["RDCU_QEMU_ACCEL"] = "tcg"
    os.makedirs(a.run, exist_ok=True)
    r = make_reading(run_e0, q)(a)
    # The common prepare creates the guest directory and refuses an existing one.
    owned = not os.path.lexists(r.dir)
    if not owned:
        print("Guest folder already exists: %s" % r.dir)
        return 4
    try:
        try:
            r.prepare()
        except FileExistsError:
            owned = False
            raise
        except ValueError as exc:
            print("Cannot prepare the guest leg: %s" % exc)
            return 4
        if a.case == "uasburn":
            save_writer_hashes(a, r.qimg, r.dir)
        ended = False
        try:
            r.setup_boot()
            ended = r.leg()
        except Exception as e:
            r.note("stopped: %s" % e)
        finally:
            r.finish()
        t = r.texts()
        t["log_e9"] = bool(getattr(a, "log_e9", False))
        t.update(expect_bytes=a.expect_bytes, uas_bus_kb=bus_kb, uas_device_bytes=device_bytes)
        p = os.path.join(r.dir, "result.json")
        rec = {}
        if os.path.exists(p):
            with open(p) as f:
                rec = json.load(f)
        rec.update({"boots": list(r.boots), "system": a.system})
        if policy:
            rec["storejet_policy"] = policy
            rec["policy_boots"] = r.policy_boots
            rec["controller_sha256"] = sc_sha(os.path.join(a.winpkg, "nt-x86", "rdcuxhci.sys"))
            if real_bot:
                rec["transport"] = "bot"
                rec.pop("stick_readback_sha256", None)
            checks = storejet_checks(rec, t, r.dir)
        elif a.case == "uasburn":
            reading = uasburn.guest_reading(r.dir, r.boots)
            rec.update(leg=a.leg, fail_before=a.fail_before, qemu_source_id=a.qemu_source_id,
                       binaries_sha256=read_writer_hashes(r.dir),
                       writer_boot=reading[0],
                       guest_stack_sha256=uasburn.guest_hashes(reading[2].get("writer-hashes", "")))
            checks = writer_checks(rec, t, r.dir, reading)
            prefix = "function-package/"
            package_hashes = {key[len(prefix):]: value for key, value in rec["binaries_sha256"].items()
                              if key.startswith(prefix) and "/" not in key[len(prefix):]}
        else:
            checks = evaluate(a.system, a.controller, a.case, t)
        if a.case != "uasburn":
            package_hashes = {f: sc_sha(os.path.join(a.pkg, f)) for f in sorted(os.listdir(a.pkg))
                              if os.path.isfile(os.path.join(a.pkg, f))}
        code = serinf.verdict(checks, ended) if a.case == serinf.CASE else sc.verdict(checks, ended)
        rec.update({"rig": "tests/guests/winwdm/run_clswdm.py wdm", "case": a.case, "controller": a.controller,
                    "device": device,
                    "system": a.system, "log_e9": t["log_e9"], "checks": checks, "ended": ended, "exit": code,
                    "host": t["host"], "package_sha256": package_hashes})
        if a.case == "uasbig":
            rec.update(expect_bytes=a.expect_bytes, uas_bus_kb=bus_kb, uas_device_bytes=device_bytes)
            if a.system in NINE_X:
                rec["uas_ios_log"] = [line for line in sc.image_lines(t["debugcon"]) if line.startswith("rdcuasfv:")]
        if a.case == serinf.CASE:
            rec["serial_inf"] = serinf.facts(t)
            print(json.dumps(rec["serial_inf"], sort_keys=True))
        rec.update(msbv_result(a, t))
        with open(p, "w") as f:
            json.dump(rec, f, indent=1)
        report(checks, code)
        return code
    finally:
        if owned:
            if r.cleanup_proc is not None and r.cleanup_proc.poll() is None:
                try:
                    q.stop_qemu(r.cleanup_proc, r.qmp)
                except (OSError, RuntimeError, subprocess.TimeoutExpired) as exc:
                    print("Could not stop the guest during cleanup: %s" % exc)
            remove_reading_images(r.dir)


def remove_reading_images(directory):
    names = ("disk.qcow2", "stick.qcow2", "sd.img", "g.ppm", "disc.raw",
             "lun1.qcow2", "lun2.qcow2", "lun3.qcow2")
    for name in names:
        path = os.path.join(directory, name)
        for attempt in range(3):
            try:
                os.remove(path)
                break
            except FileNotFoundError:
                break
            except OSError as exc:
                print("Could not remove %s: %s" % (path, exc))
                if attempt < 2:
                    time.sleep(0.2)


WRITER_HASH_SNAPSHOT = "binaries-sha256.json"


def save_writer_hashes(a, qimg, folder):
    with (Path(folder) / WRITER_HASH_SNAPSHOT).open("w", encoding="ascii") as f:
        json.dump(writer_hashes(a, qimg), f, indent=1)


def read_writer_hashes(folder):
    try:
        with (Path(folder) / WRITER_HASH_SNAPSHOT).open(encoding="ascii") as f:
            return json.load(f)
    except FileNotFoundError:
        return {}


def writer_hashes(a, qimg):
    qimg = shutil.which(qimg) or qimg
    hashes = {}
    for label, directory in (("function-package", a.pkg), ("controller-package", a.winpkg),
                             ("firmware", a.qemu_bios)):
        if directory is None:
            continue
        for root, _, files in os.walk(directory):
            for name in sorted(files):
                path = os.path.join(root, name)
                hashes[label + "/" + os.path.relpath(path, directory).replace(os.sep, "/")] = sc_sha(path)
    for label, path in (("qemu", a.qemu), ("qemu-img", qimg), ("E0CM.EXE", a.e0cm),
                        (uasburn.IMAPI2, os.path.join(HERE, uasburn.IMAPI2.lower()))):
        hashes[label] = sc_sha(path)
    hashes.update(static_dlls((a.qemu, qimg)))
    return hashes


def pe_imports(data):
    """The DLL names of a PE image's import table (data directory 1), in
    table order. ValueError for bytes that are not a PE image or whose table
    points outside the file or its sections."""
    try:
        pe = struct.unpack_from("<I", data, 0x3c)[0]
        if data[:2] != b"MZ" or data[pe:pe + 4] != b"PE\0\0":
            raise ValueError("no PE signature")
        count, opt_size = struct.unpack_from("<2xH12xH", data, pe + 4)
        opt = pe + 24
        opt_end = opt + opt_size
        if opt_size < 2 or opt_end > len(data):
            raise ValueError("truncated optional header")
        magic = struct.unpack_from("<H", data, opt)[0]
        if magic not in (0x10b, 0x20b):
            raise ValueError("optional header magic 0x%x" % magic)
        dirs = opt + (96 if magic == 0x10b else 112)
        if dirs > opt_end:
            raise ValueError("missing directory count")
        if struct.unpack_from("<I", data, dirs - 4)[0] < 2:
            return []
        if dirs + 16 > opt_end:
            raise ValueError("missing import directory")
        rva, size = struct.unpack_from("<II", data, dirs + 8)
        if not rva and not size:
            return []
        if not rva or size < 20 or opt_end + 40 * count > len(data):
            raise ValueError("invalid import directory or section table")
        sections = [struct.unpack_from("<12xIII", data, opt_end + 40 * i) for i in range(count)]

        def span(at):
            for start, raw, pointer in sections:
                delta = at - start
                if 0 <= delta < raw and pointer + delta < len(data):
                    return pointer + delta, min(pointer + raw, len(data))
            raise ValueError("RVA 0x%x is in no section's file bytes" % at)

        at, bound = span(rva)
        if size > bound - at:
            raise ValueError("import directory exceeds its section's file bytes")
        names = []
        for offset in range(at, at + size - 19, 20):
            entry = struct.unpack_from("<5I", data, offset)
            if not any(entry):
                return names
            start, bound = span(entry[3])
            end = data.find(b"\0", start, bound)
            if end <= start:
                raise ValueError("missing or unterminated import name")
            names.append(data[start:end].decode("ascii"))
        raise ValueError("import table without an end")
    except struct.error as e:
        raise ValueError("truncated PE image: %s" % e)


def static_dlls(executables, path=None, system=None):
    """Static inventory of non-system DLL imports from both executable roots."""
    path = os.environ.get("PATH", "") if path is None else path
    system = system or os.environ.get("SystemRoot") or r"C:\Windows"
    sysroot = os.path.normcase(os.path.abspath(system))

    def under_system(d):
        d = os.path.normcase(os.path.abspath(d))
        try:
            return os.path.commonpath([d, sysroot]) == sysroot
        except ValueError:   # another drive
            return False

    path_dirs = [d.strip() for d in path.split(os.pathsep) if d.strip() and not under_system(d.strip())]
    system32 = os.path.join(system, "System32")
    out, seen = {}, set()
    queue = [(os.path.dirname(os.path.abspath(exe)), os.path.basename(exe).lower(), exe) for exe in executables]
    while queue:
        directory, name, file = queue.pop(0)
        visit = (os.path.normcase(directory), os.path.normcase(os.path.abspath(file)))
        if visit in seen:
            continue
        seen.add(visit)
        try:
            with open(file, "rb") as f:
                imports = pe_imports(f.read())
        except (OSError, ValueError) as e:
            out["qemu-dll-error/" + name] = "%s: %s" % (type(e).__name__, e)
            continue
        for dll in imports:
            key = dll.lower()
            if key.startswith(("api-ms-", "ext-ms-")):
                continue
            found = os.path.join(directory, dll)
            if not os.path.isfile(found):
                if os.path.isfile(os.path.join(system32, dll)):
                    continue
                found = next((os.path.join(d, dll) for d in path_dirs if os.path.isfile(os.path.join(d, dll))), None)
                if not found:
                    out["qemu-dll-unresolved/" + key] = "imported by " + name
                    continue
            if (os.path.normcase(directory), os.path.normcase(os.path.abspath(found))) in seen:
                continue
            try:
                digest = sc_sha(found)
            except OSError as e:
                out["qemu-dll-error/" + key] = "%s: %s" % (type(e).__name__, e)
                continue
            existing = out.setdefault("qemu-dll/" + key, digest)
            if existing != digest:
                out["qemu-dll-error/" + key] = "different files found from the executable roots"
            queue.append((directory, key, found))
    return dict(sorted(out.items()))


def writer_checks(rec, t, folder, reading):
    boot, com, logs = reading
    binding = logs.get("writer-binding-before", "") + "\n" + logs.get("writer-binding", "")
    legacy_tree = "tree-st1" if rec["leg"] == "unplug-mid-close" else "tree-afterburn"
    started = sc.device_rows(logs.get("tree-beforeburn", logs.get(legacy_tree, "")), sc.UAS_IDS)
    high_speed = rec["leg"] in uasburn.HS_LEGS
    checks = [] if high_speed else [sc.xhci_package(t["com"])]
    if high_speed and rec["system"] == "2000":
        checks.append(sc.ehci_usbd_check(t["com"]))
    checks += [sc.yes("4.12-R", name, sc.com_check(t["com"], name), sc.com_line(t["com"], name))
               for name in ("install-sys", "install-inf")]
    crashes = uasburn.qemu_crashes(folder, rec["boots"])
    system = rec["system"]
    accel = uasburn.accelerator(system)
    checks += [
        sc.yes("4.12-R", "qemu-crash", not crashes, "; ".join(crashes) or "no QEMU crash recorded"),
        sc.yes("4.12-R", "uas-started", any(sc.started(row) for row in started), str(started)),
        sc.yes("4.12-R", "optical-class", bool(re.search(r"(?im)^\s*Service\s+REG_SZ\s+cdrom\s*$", binding)),
               "optical PDO service from the guest"),
        sc.yes("4.12-R", accel, bool(rec["boots"]) and all(
            re.findall(r"-accel (\S+)", uasburn.read(os.path.join(folder, "cmdline-" + boot + ".txt")))
            == [accel] and
            uasburn.read(os.path.join(folder, "accel-" + boot + ".txt")).split(" ", 1)[0] == accel
            for boot in rec["boots"]), "%s alone on every boot's command line and in QEMU's answer" % accel),
    ]
    installed = uasburn.guest_hashes(logs.get("writer-hashes", ""))
    staged = {key.lower(): value for key, value in rec.get("binaries_sha256", {}).items()}
    expected = {"rdcuas.sys": "function-package/rdcuas.sys"}
    required = ["cdrom.sys"]
    if high_speed:
        required.append("usbehci.sys")
        detail = "installed UAS matches the snapshot and inbox usbehci.sys and cdrom.sys were hashed"
    else:
        expected["rdcuxhci.sys"] = "controller-package/nt-x86/rdcuxhci.sys"
        detail = "installed UAS and xHCI match the snapshot and cdrom.sys was hashed"
    missing_snapshot = [name for name, key in expected.items() if not staged.get(key)]
    missing_guest = [name for name in (*expected, *required) if not installed.get(name)]
    mismatch = [name for name, key in expected.items()
                if staged.get(key) and installed.get(name) and staged[key] != installed[name]]
    failures = []
    if missing_snapshot:
        failures.append("snapshot hash missing for " + ", ".join(missing_snapshot))
    if missing_guest:
        failures.append("guest hash missing for " + ", ".join(missing_guest))
    if mismatch:
        failures.append("guest hash mismatch for " + ", ".join(mismatch))
    checks.append(sc.yes("4.12-R", "driver-hashes", not failures, ". ".join(failures) or detail))
    log, _, state = uasburn.paths(folder)
    wire, trace = [], ""
    if boot:
        capture = uasburn.capture_path(folder, boot)
        # An old run's shared capture belongs to the last boot that opened it.
        if not capture.exists() and boot == rec["boots"][-1] and uasburn.PROBE_BEGIN not in com:
            capture = Path(folder) / "writer.pcap"
        wire = uasburn.wire_requests(capture)
        trace = uasburn.read(Path(folder) / f"trace-{boot}.log")
    return checks + [sc.yes(*row) for row in uasburn.evaluate(
        rec["leg"], rec["fail_before"], com, uasburn.read(log), uasburn.read(state), t["host"]["cut"], trace, wire,
        system=system)]


def sc_sha(path):
    import hashlib
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for b in iter(lambda: f.read(1 << 20), b""):
            h.update(b)
    return h.hexdigest()


def selftest(windows, work, ok):
    """Host only: each leg's guest batch file (CRLF once written, ASCII,
    every goto to a label there, every file it calls on the medium, every
    host request one the host knows), the test INF, and, with an
    rdc-usb-windows checkout, each reading's QEMU arguments with QMP and
    HMP faked."""
    big = leg_text("nt", "uasbig", "xp", "rdcu", uas_request=2097152,
                   uas_bus_kb=2048, uas_device_bytes=1048576)
    ok("uasbig: controller and device settings precede the restart",
       big.index("call :uasbig_hcd set") < big.index("MaximumTransferLength") < big.index("E0 EXIT install 0"))
    ok("uasbig: post-restart controller readback and a full bus-size request with the override",
       r"UASBIG.BIN 2097152 >%XL%\UASBIG.TXT" in big and "reg-uas-bus" in big
       and "/d 1048576 /f" in big and "/d 2048 /f" in big)
    have = {"E0SEND.BAT", "E0STICK.BAT", "E0NAP.BAT", "E0VAL.VBS", "E0LIST.VBS", "E0EXIT.BAT", "STSNAP.BAT",
            "RTSXGON.BAT", "UASBIG.BAT", "E0CM.EXE", PT_PROGRAM, REAL_BOT_VOLUME}
    for system in SYSTEMS:
        fam = "9x" if system in NINE_X else "nt"
        for case in (c for c in CASES if c not in ("uasburn", serinf.CASE)):
            if case == "ser-acm" and system not in ACM_SYSTEMS:
                continue
            if case == "rtsx" and system not in ("98se", "me"):
                continue
            packages = (False, True, "rdcu") if fam == "nt" else (False, "rdcu") if case == "uasbig" else (False,)
            variants = [(pkg, False) for pkg in packages]
            if case == "uas" and system in REAL_SYSTEMS:
                variants.append(("rdcu", True))
            for winpkg, real_bot in variants:
                text = leg_text(fam, case, system, winpkg, real=real_bot, real_bot=real_bot)
                raw = crlf(text)
                name = "%s %s%s" % (system, case, {False: "", True: " winpkg", "rdcu": " winpkg-rdcu"}[winpkg])
                if real_bot:
                    name += " real StoreJet BOT"
                ok("wdm %s: the leg is ASCII and CRLF" % name,
                   all(b < 128 for b in raw) and b"\n" not in raw.replace(b"\r\n", b""))
                labels = {x.lower() for x in re.findall(r"(?m)^:(\w+)", text)}
                gotos = {x.lower() for x in re.findall(r"(?i)\bgoto (\w+)", text)} - {":eof"}
                calls = {x.lower() for x in re.findall(r"(?i)\bcall :(\w+)", text)}
                ok("wdm %s: every goto and call has its label" % name, (gotos | calls) <= labels)
                for f in re.findall(r"(?i)%XC%:\\(\w+\.(?:BAT|EXE|VBS))", text):
                    ok("wdm %s: calls %s, which is on the medium" % (name, f), f.upper() in have)
                wants = re.findall(r"E0 WANT (\w+)(?: ([\w-]+))?", text)
                ok("wdm %s: every host request known (%s)" % (name, wants),
                   all((w, d) in (("plug", "stick"), ("cut", "stick"), ("cut", "uas"), ("cut", "card"), ("plug", "card"), ("quiet", ""))
                       or (real_bot and (w, d) == ("plug", "storejet-bot")) for w, d in wants))
                ok("wdm %s: install, then END, then POWEROFF" % name,
                   "E0 EXIT install 0" in text and "E0 END" in text and "E0 POWEROFF" in text)
                if real_bot:
                    ok("wdm %s: runs the volume and file probes with the staged settings" % name,
                       all(f in text for f in (REAL_BOT_VOLUME, BIG_PROGRAM, BIG_FILE, "E0BOT.REG")))
                else:
                    ok("wdm %s: names %s and %s" % (name, CASES[case][0], CASES[case][1]),
                       CASES[case][0] in text and CASES[case][1] in text)
                ok("wdm %s: removed and plugged again only in msc" % name,
                   ("E0 WANT cut stick" in text) == (case == "msc"))
                ok("wdm %s: rdc-usb-windows's package installed by %s" % (name, {
                    False: "nothing", True: "INSTALL.BAT", "rdcu": "RDCUINST.EXE (RDCUIN64.EXE on 64-bit Windows)"}[winpkg]),
                   ("INSTALL.BAT /console /yes /nopause" in text) == (winpkg is True) and
                   ("tools\\rdcuinst\\RDCUINST.EXE" in text and "/yes /nopause /notray" in text) == (winpkg == "rdcu") and
                   ("RDCUIN64.EXE" in text) == (winpkg == "rdcu" and fam == "nt") and
                   (("E0 EXIT winpkg" in text or "E0EXIT.BAT winpkg" in text) == bool(winpkg)))
                if case == "uasbig":
                    ok("wdm %s: UAS policy read and logged" % name,
                       "reg-uas-policy" in text and ("regedit /e" in text if fam == "9x" else
                       "E0VAL.VBS %XL%\\UASPOL.TXT" in text if system == "2000" else
                       'reg query "HKLM\\SYSTEM\\CurrentControlSet\\Enum\\%~1\\Device Parameters"' in text))
                    if fam == "9x":
                        ok("wdm %s: bridge staged before install success" % name,
                           text.index(UASBIG_CHILD9X) < text.index("echo E0 EXIT install 0") and
                           all(f in package_files(case, system) for f in UAS_IOS_FILES))
                        ok("wdm %s: 9x probe, live tree and IOS registry export" % name,
                           r"%COMSPEC% /f /c %XC%:\UASBIG.BAT" in text and "STSNAP.BAT st1" in text and
                           r'Enum\RDCUUAS\IosDisk' in text and BIG_PROGRAM not in text)
                    else:
                        ok("wdm %s: the NT large compare uses %s" % (name, BIG_PROGRAM),
                           BIG_PROGRAM in text and "uasbig-content PASS" in text and
                           all(f not in package_files(case, system) for f in UAS_IOS_FILES))
                order = [text.find(s) for s in ("RUN-BEGIN", "wait COM3", "sess COM3", "gone COM3", "RUN-END")]
                ok("wdm %s: the session program run only in ser: RUN-BEGIN, wait, sess, gone, RUN-END in order, "
                   "the tree after, its output redirected to COM1 on every line, never its own open (-o COM1)" % name,
                   (SER_PROGRAM in text) == (case in SER_CASES) and
                   (case != "ser" or (min(order) >= 0 and order == sorted(order) and
                                      "-o COM1" not in text and
                                      all(l.rstrip().endswith(">COM1") for l in text.splitlines()
                                          if l.startswith(("%XR%", '"%XR%"'))) and
                                      len([l for l in text.splitlines() if l.startswith(("%XR%", '"%XR%"'))]) == 5 and
                                      ("STSNAP.BAT ser" in text or ":snap ser" in text))))
                if case == "ser-acm":
                    ok("wdm %s: the VCOMM port driver is staged before attachment" % name,
                       text.index(ACM_CHILD9X) < text.index("echo E0 EXIT install 0"))
                    acm_order = [text.find(x) for x in ("RUN-BEGIN", "acm 300 >COM1", "RUN-END", "STSNAP.BAT ser")]
                    ok("wdm %s: ACM discovers the VCOMM port before the session and tree" % name,
                       min(acm_order) >= 0 and acm_order == sorted(acm_order))
                ok("wdm %s: the UAS device removed with a write in flight only in uas2rm on 2000 and XP" % name,
                   ("E0 WANT cut uas" in text) == (case == "uas2rm" and fam == "nt"))
                staged = path_install(fam, case)
                if real_bot:
                    ok("wdm %s: uses inbox storage and does not stage the UAS image" % name,
                       all(f not in text.lower() for f in ("e0devp.reg", "pnputil -a", "usbstor.inf", "rdcuas.sys")))
                elif fam == "nt":
                    ok("wdm %s: %s" % (name, "the UAS INF and image staged in C:\\E0\\%s, DevicePath set from the "
                                             "medium, nothing put in the INF or drivers folder" % PATH_FOLDER
                                       if staged else "the image to the drivers folder and the INF to the INF folder"),
                       ("regedit /s %XC%:\\E0DEVP.REG" in text) == staged and
                       ("%%XL%%\\%s\\%s" % (PATH_FOLDER, CASES[case][1]) in text) == staged and
                       ("%%SystemRoot%%\\inf\\%s" % CASES[case][1] in text) == (not staged) and
                       ("system32\\drivers\\%s" % CASES[case][0] in text) == (not staged))
                    ok("wdm %s: %s" % (name, "with no drive found, diskpart's view, the letter S given and "
                                             "TESTDATA.BIN compared" if staged else "no diskpart probe"),
                       ("if not defined XS call :probe st1" in text and "assign letter=S" in text and
                        "E0 CHECK %1-content" in text) == staged)
                    ok("wdm %s: pnputil stages the UAS INF in the driver store where pnputil.exe is, in the UAS cases only"
                       % name, ("pnputil -a" in text) == staged)
                    if staged:
                        ok("wdm %s: the disk baseline is saved in phase 1" % name,
                           text.index("call :diskbase") < text.index("E0 EXIT install 0"))
                        p = text[text.index(":probe\n"):]
                        ok("wdm %s: the probe fails content with no diskpart.exe, with S: in use and with no "
                           "new disk or assignment, each before the compare" % name,
                           all(p.index(g) < p.index("fc /b") for g in (
                               "FAIL no diskpart.exe", "FAIL S: already in use",
                               "FAIL no new disk", "FAIL multiple new disks",
                               "echo select disk %XDISK%",
                               'find /i "successfully assigned"',
                               "FAIL diskpart assignment failed for disk %XDISK%")))
                else:
                    ok("wdm %s: no DevicePath staging on 98 SE and ME" % name, "E0DEVP.REG" not in text)
    for system in REAL_SYSTEMS:
        for case in ("uas", "uasf2"):
            for winpkg in (False, True, "rdcu"):
                text = leg_text("nt", case, system, winpkg, True)
                name = "%s %s real%s" % (system, case, " winpkg" if winpkg else "")
                raw = crlf(text)
                ok("wdm %s: the leg is ASCII and CRLF" % name,
                   all(b < 128 for b in raw) and b"\n" not in raw.replace(b"\r\n", b""))
                labels = {x.lower() for x in re.findall(r"(?m)^:(\w+)", text)}
                gotos = {x.lower() for x in re.findall(r"(?i)\bgoto (\w+)", text)} - {":eof"}
                calls = {x.lower() for x in re.findall(r"(?i)\bcall :(\w+)", text)}
                ok("wdm %s: every goto and call has its label" % name, (gotos | calls) <= labels)
                ok("wdm %s: the letters before the device written in phase 1, the new letter taken, "
                   "TESTDATA.BIN written when absent" % name,
                   "LET0.TXT" in text and ":newl" in text and "TESTDATA.BIN written by the leg" in text
                   and text.count("if exist %%d:\\TESTDATA.BIN set") == 1)
                ok("wdm %s: no removal of the device" % name, "E0 WANT cut" not in text)
                ok("wdm %s: only Windows 2000 and XP set aside usbstor.inf" % name,
                   ("%SystemRoot%\\inf\\usbstor.inf" in text) == (system in ("2000", "xp"))
                   and "uaspstor" not in text.lower())
                ok("wdm %s: pnputil failure blocks phase 2 on 7 only" % name,
                   ('if not "%XPNP%"=="0" (\n    >COM1 echo E0 CHECK uas-stage FAIL pnputil exit %XPNP%\n'
                    '    goto fail\n)\n>COM1 echo E0 CHECK uas-stage PASS\n' in text
                    and "E0 CHECK uas-stage FAIL pnputil.exe missing" in text
                    and text.index("uas-stage PASS") < text.index("E0 EXIT install 0")
                    and ">COM1 echo E0 EXIT install 1\n>COM1 echo E0 END\n" in text)
                   if system == "7" else "uas-stage" not in text)
                if system == "7":
                    steps = ('"%XTOOL%" update "%XL%\\UASPKG\\RDCUAS.INF" "%XHW%"', 'if "%XUPDATE%"=="3"',
                             'if not "%XUPDATE%"=="0" goto uasbindfail', 'E0 CHECK uas-bind PASS', 'call :stick st1')
                    offsets = [text.upper().find(step.upper()) for step in steps]
                    ok("wdm %s: force the device-specific binding before disk I/O" % name,
                       min(offsets) >= 0 and offsets == sorted(offsets)
                       and 'set "XHW=USB\\VID_174C&PID_5106"' in text
                       and '  service = rdcuas' in text and 'problem = 0 (started)' in text
                       and 'if exist %XL%\\UASRESTART.ON goto uasbindfail' in text
                       and 'echo x>%XL%\\UASRESTART.ON\n    goto off' in text
                       and "E0 CHECK uas-bind FAIL rdcuas did not start\n>COM1 echo E0 END" in text)
                if case == "uasf2":
                    ok("wdm %s: the setting's key is the real device's" % name,
                       "VID_174C&PID_5106" in text and "PID_0003" not in text)
    inf = "[Version]\r\n\r\n[UasModels]\r\n%UasDesc%=Uas.Dev,USB\\Class_08&SubClass_06&Prot_62\r\n"
    new = real_inf(inf, 0x174C, 0x5106)
    ok("real INF: the device's hardware id added once under [UasModels], the class line kept",
       new.count("USB\\VID_174C&PID_5106") == 1 and "Prot_62" in new and real_inf(new, 0x174C, 0x5106) == new)
    rows = real_checks("xp", "ehci", "uas", {"com": ["E0 CHECK install-sys PASS", "E0 CHECK install-inf PASS",
                                                     "E0 CHECK st1-write PASS D:\\RAND1.BIN", "E0 CHECK st1-read PASS"],
                                             "tree": {}, "ended": True,
                                             "host": {"device": "storejet", "libusb_ignored": 32, "libusb_other": [],
                                                      "speeds": {"b2": "Device 0.0, Port 1, Speed 480 Mb/s"}}})
    by = {r["check"]: r["verdict"] for r in rows}
    ok("real checks: the model's trace rows not read, the speed and libusb rows read",
       by.get("commands") == "not_read" and by.get("each-lun") == "not_read" and by.get("link-speed") == "pass"
       and by.get("host-libusb") == "pass" and by.get("drive-write") == "pass")
    rows = real_checks("xp", "xhci", "uas", {"com": [], "tree": {}, "ended": True,
                                             "host": {"device": "storejet", "libusb_ignored": 0,
                                                      "libusb_other": ["b2: libusb: error [x] y"], "libusb_stopped": True,
                                                      "speeds": {"b2": "Device 0.0, Port 5, Speed 480 Mb/s"}}})
    by = {r["check"]: r["verdict"] for r in rows}
    ok("real checks: another libusb line fails host-libusb, a 480 Mb/s link on xhci fails link-speed",
       by.get("host-libusb") == "fail" and by.get("link-speed") == "fail")
    mbr = bytes(440) + struct.pack("<I", VVFAT_SIGNATURE) + bytes(66) + b"\x55\xaa"
    new = patch_signature(mbr, LUN_SIGNATURE + 1)
    ok("disk signature: set at offset 440, the rest of the MBR kept, a sector without 55AA refused",
       new is not None and len(new) == 512 and struct.unpack_from("<I", new, 440)[0] == LUN_SIGNATURE + 1
       and new[:440] == mbr[:440] and new[444:] == mbr[444:] and patch_signature(bytes(512), 1) is None)
    ok("disk signature: each LUN's differs from vvfat's, which the medium keeps",
       all(LUN_SIGNATURE + i != VVFAT_SIGNATURE for i in range(4)))
    reg = devicepath_reg()
    m = re.search(r'"DevicePath"=hex\(2\):([0-9a-f,]+)\n', reg)
    ok("E0DEVP.REG: REGEDIT4, DevicePath under CurrentVersion, the INF folder then C:\\E0\\%s" % PATH_FOLDER,
       reg.startswith("REGEDIT4\n\n[HKEY_LOCAL_MACHINE\\SOFTWARE\\Microsoft\\Windows\\CurrentVersion]\n")
       and m is not None and
       bytes(int(x, 16) for x in m.group(1).split(",")) == b"%SystemRoot%\\inf;C:\\E0\\" + PATH_FOLDER.encode() + b"\0")
    with open(TEST_INF, "rb") as f:
        raw = f.read()
    t = raw.decode("ascii")
    ok("RDCUMST.INF: ASCII, CRLF", b"\n" not in raw.replace(b"\r\n", b""))
    ok("RDCUMST.INF: binds USB\\VID_46F4&PID_0001 to RDCUMSC.SYS on 98 and ME and as a kernel service on NT",
       "USB\\VID_46F4&PID_0001" in t and "NTMPDriver,,RDCUMSC.SYS" in t and "*NTKERN" in t and
       "[Stor.NT.Services]" in t and "ServiceBinary=%12%\\RDCUMSC.SYS" in t)
    # The optional VxD uses the same overlay reader and INI editor as w95.
    import run_clswdm as rig
    from types import SimpleNamespace

    class ProbeBase:
        def __init__(self, a):
            self.a, self.dir, self.qimg = a, a.work, "image-reader"
            self.p = {"family": "9x"}
            self.note = lambda text: None

        def prepare(self):
            self.disk = os.path.join(self.dir, "disk.qcow2")
            self.medium = os.path.join(self.dir, "medium")
            os.makedirs(self.medium, exist_ok=True)
            self.stick = os.path.join(self.dir, "stick.qcow2")

    probe = make_reading(SimpleNamespace(Reading=ProbeBase), None)
    old_reader, old_signature = rig.disk_file, set_disk_signature
    original = b"[boot]\r\nshell=Explorer.exe\r\n[386Enh]\r\ndevice=existing.vxd\r\n"
    reads = []
    try:
        def read_ini(qimg, disk, path, work):
            reads.append((qimg, disk, path, work))
            return original

        rig.disk_file = read_ini
        globals()["set_disk_signature"] = lambda *args: None
        d = os.path.join(work, "wdm-msbv")
        os.makedirs(d, exist_ok=True)
        vxd = os.path.join(d, rig.MSBV_NAME)
        with open(vxd, "wb") as f:
            f.write(b"probe image")
        for system in ("98se", "me"):
            for enabled in (False, True):
                folder = os.path.join(d, system + ("-probe" if enabled else "-plain"))
                os.makedirs(folder, exist_ok=True)
                a = SimpleNamespace(work=folder, case="msc", controller="uhci", guest=system,
                                    winpkg=None, msbv=vxd if enabled else None)
                r = probe(a)
                reads[:] = []
                r.prepare()
                with open(os.path.join(r.medium, "E0LEG.BAT"), "rb") as f:
                    batch = f.read().decode("ascii")
                name = "wdm %s%s" % (system, " --msbv" if enabled else "")
                ok(name + ": only --msbv reads the installed INI from the overlay",
                   reads == ([(r.qimg, r.disk, rig.MSBV_INI, r.dir)] if enabled else []))
                ok(name + ": optional VxD and INI on the medium",
                   all(os.path.isfile(os.path.join(r.medium, n)) == enabled
                       for n in (rig.MSBV_NAME, "SYSTEM.INI")))
                if enabled:
                    with open(os.path.join(r.medium, "SYSTEM.INI"), "rb") as f:
                        ini = f.read()
                    with open(os.path.join(r.medium, rig.MSBV_NAME), "rb") as f:
                        image = f.read()
                    ok(name + ": edited INI keeps existing entries, device first in 386Enh, VxD whole",
                       ini == original.replace(b"[386Enh]\r\n", b"[386Enh]\r\ndevice=rdcumsbv.vxd\r\n")
                       and image == b"probe image")
                    lines = rig.msbv_autoexec_lines("%XC%:", "%XC%:")
                    order = [batch.index(line) for line in lines]
                    order += [batch.index("echo E0 EXIT install 0"), batch.index("echo x>C:\\E0\\P2.ON"),
                              batch.index("rundll32.exe shell32.dll,SHExitWindowsEx 5")]
                    ok(name + ": copies, reports, install success and phase marker before restart",
                       order == sorted(order) and batch.count("if errorlevel 1 goto fail") == 2)
                    # The device-reading phase and all its own checks are unchanged.
                    plain = crlf(leg_text("9x", "msc", system)).decode("ascii")
                    ok(name + ": device-reading phase unchanged",
                       batch[batch.index(":read\r\n"):] == plain[plain.index(":read\r\n"):])
                else:
                    ok(name + ": no probe installation in the guest batch", "rdcumsbv" not in batch.lower())
                dbg = ("rdcumsbv: device-init t=10 state=10000000\n"
                       "rdcumsbv: hooked t=11 state=10000000 int13=yes\n"
                       "rdcumsbv: spin t=78 slot=init pit-clocks=80000 ms=67\n"
                       "rdcumsbv: init-complete t=900 state=20000000\n")
                rec = msbv_result(a, {"debugcon": dbg})
                ok(name + ": observations present only with --msbv", ("msbv" in rec) == enabled)
                if enabled:
                    m = rec["msbv"]
                    ok(name + ": spin clocks and milliseconds, lifecycle times and full lines retained",
                       m["spin"][0]["pit-clocks"] == "80000" and m["spin"][0]["ms"] == "67"
                       and [(x["kind"], x["t"]) for x in m["clock"]] ==
                       [("device-init", "10"), ("hooked", "11"), ("init-complete", "900")]
                       and "pit-clocks=80000" in m["spin"][0]["line"]
                       and rec["msbv_file"]["sha256"] == rig.sha256(vxd))
                    ok(name + ": an empty console still records the requested observation",
                       msbv_result(a, {"debugcon": ""})["msbv"]["loaded"] is False)
                    rig.disk_file = lambda *args: None
                    try:
                        r.stage_msbv()
                    except SystemExit:
                        refused = True
                    else:
                        refused = False
                    finally:
                        rig.disk_file = read_ini
                    ok(name + ": missing installed INI refused", refused)
    finally:
        rig.disk_file = old_reader
        globals()["set_disk_signature"] = old_signature
    ok("RDCUMST.INF: the reader hardware id binds through Stor",
       "%Stor%=Stor,USB\\VID_0BDA&PID_0129" in t)
    ok("rtsx: empty-slot directory and file probes run under COMMAND.COM /F",
       "%COMSPEC% /f /c %XC%:\\RTSXGON.BAT" in RTSX9X and
       "if exist %XS%:\\TESTDATA.BIN" in RTSXGON9X and "STSNAP.BAT gone" not in RTSX9X)
    probe = UASBIG_PROBE9X
    labels = set(re.findall(r"(?m)^:(\w+)", probe))
    ok("uasbig 9x: probe fits COMMAND.COM and all branches have labels",
       set(re.findall(r"\bgoto (\w+)", probe)) <= labels and
       all(len(line) < 127 for line in probe.splitlines()) and
       probe.encode("ascii") == crlf(probe).replace(b"\r\n", b"\n"))
    steps = (r"if exist %%d:\TESTDATA.BIN", r"copy /b %XC%:\E0DATA\RAND.BIN %XS%:\UASBIG.BIN",
             r"copy /b %XS%:\UASBIG.BIN C:\E0\UASBACK.BIN",
             r"fc /b %XC%:\E0DATA\RAND.BIN C:\E0\UASBACK.BIN")
    offsets = [probe.find(step) for step in steps]
    ok("uasbig 9x: marker, copy to stick and back, binary compare",
       min(offsets) >= 0 and offsets == sorted(offsets))
    gate_and_pass = (r"fc /b %XC%:\E0DATA\RAND.BIN C:\E0\UASBACK.BIN>C:\E0\UASFC.TXT" "\n"
                     r'find /i "no differences" C:\E0\UASFC.TXT>NUL' "\n"
                     "if errorlevel 1 goto comparefail\n"
                     "echo E0 CHECK uasbig-content PASS %XS%: {size} bytes>COM1\n"
                     "goto end\n").format(size=sc.UASBIG_9X_BYTES)
    ok("uasbig 9x: PASS follows the comparefail gate",
       probe.count("uasbig-content PASS") == 1 and "\n" + gate_and_pass in probe)
    path = os.path.join(work, "sd-pad-selftest.img")
    data = bytes(range(256)) * 5
    try:
        with open(path, "wb") as f:
            f.write(data)
        pad_sd_image(path)
        with open(path, "rb") as f:
            got = f.read()
        ok("SD image: padded to a power of two without changing the partition bytes",
           len(got) == 2048 and got[:len(data)] == data and got[len(data):] == bytes(2048 - len(data)))
        pad_sd_image(path)
        ok("SD image: an already suitable length is kept", os.path.getsize(path) == 2048)
    finally:
        if os.path.exists(path):
            os.remove(path)
    ok("rtsx: package requires the port driver alongside the storage image and parent INF",
       package_files("rtsx") == ["RDCUMSC.SYS", "RDCUMST.INF", "RDCUMSIO.PDR"])
    for system in ("98se", "me"):
        text = leg_text("9x", "rtsx", system)
        for name, dest in (("RDCUMSIO.PDR", r"SYSTEM\IOSUBSYS"), ("RDCUMSPC.INF", "INF")):
            copy = r"copy %%XC%%:\PKG\%s C:\WINDOWS\%s\%s>NUL" % (name, dest, name)
            guard = r"if not exist C:\WINDOWS\%s\%s goto fail" % (dest, name)
            ok("rtsx %s: %s copied and guarded before install success" % (system, name),
               copy in text and guard in text and text.index(copy) < text.index(guard) < text.index("echo E0 EXIT install 0"))
        for check in ("install-pdr", "install-cinf"):
            ok("rtsx %s: %s reports both outcomes" % (system, check),
               "E0 CHECK %s PASS>COM1" % check in text and "E0 CHECK %s FAIL>COM1" % check in text)
    medium = os.path.join(work, "rtsx-medium")
    os.makedirs(medium, exist_ok=True)
    try:
        os.mkdir(os.path.join(medium, "PKG"))
        stage_rtsx(medium)
        with open(CHILD_INF, "rb") as f:
            source = f.read()
        with open(os.path.join(medium, "PKG", "RDCUMSPC.INF"), "rb") as f:
            staged = f.read()
        ok("rtsx: the medium supplies the unchanged child binding for the disk and port driver",
           staged == source and b"%Disk%=Child,RDCUMS\\GenDisk" in staged and
           b"HKR,,DevLoader,,*IOS" in staged and b"HKR,,PortDriver,,RDCUMSIO.PDR" in staged)
        ok("rtsx: the medium supplies the empty-card probe", os.path.isfile(os.path.join(medium, "RTSXGON.BAT")))
    finally:
        shutil.rmtree(medium)

    from test_stochecks import ser_acm
    for system in ACM_SYSTEMS:
        fixture = ser_acm(system)
        checks = evaluate(system, "uhci", "ser-acm", fixture)
        ok("ser-acm %s: complete session and transfers" % system, sc.verdict(checks, True) == 0)
        for target, old, new in (
                ("burst-64", "ms=50 ok", "ms=501 ok"),
                ("burst-128", "got=128", "got=64"),
                ("stream-65536", "sumgot=007f8000", "sumgot=007f8001"),
                ("stream-524288", "bps=262144", "bps=1"),
                ("port-open", "SR OPEN COM4", "SR OPEN COM3")):
            changed = dict(fixture, com=[line.replace(old, new) for line in fixture["com"]])
            checks = evaluate(system, "uhci", "ser-acm", changed)
            ok("ser-acm %s: altered %s fails" % (system, target),
               any(c["check"] == target and c["verdict"] == "fail" for c in checks))
    with open(SER_INF, "rb") as f:
        raw = f.read()
    t = raw.decode("ascii")
    ok("RDCUSRT.INF: ASCII, CRLF", b"\n" not in raw.replace(b"\r\n", b""))
    ok("RDCUSRT.INF: binds USB\\VID_0403&PID_6001 to RDCUSER.SYS through *NTKERN with RdcUsbSerialVcomm 1 on 98 and ME, "
       "and as the kernel service rdcuser on NT",
       "USB\\VID_0403&PID_6001" in t and "NTMPDriver,,RDCUSER.SYS" in t and "*NTKERN" in t and
       "RdcUsbSerialVcomm,0x00000003,01,00,00,00" in t and "[Ser.NT.Services]" in t and
       "AddService=rdcuser," in t and "ServiceBinary=%12%\\RDCUSER.SYS" in t)
    pk = os.path.join(work, "winpkg-kind")
    os.makedirs(os.path.join(pk, "tools", "rdcuinst"), exist_ok=True)
    open(os.path.join(pk, "tools", "rdcuinst", "RDCUINST.EXE"), "wb").close()
    ok("winpkg_kind: none, a folder with no installer of its own (INSTALL.BAT's form), make_pkg.py's folder",
       winpkg_kind(None) is False and winpkg_kind(HERE) is True and winpkg_kind(pk) == "rdcu")
    if not windows:
        return
    run_e0, q = load_windows(windows)
    ok("xp64: a 64-bit NT profile of XP's guest steps, on a machine of its own",
       run_e0.PROFILES["xp64"]["family"] == "nt" and run_e0.PROFILES["xp64"]["watch"] == "xp" and
       run_e0.PROFILES["xp64"].get("arch") == "amd64" and "xp64" in run_e0.PORTS)
    ok("vista and 7: NT profiles of the Vista and 7 guest steps",
       run_e0.PROFILES["vista"]["watch"] == "nt6" and run_e0.PROFILES["7"]["watch"] == "nt6")
    R = make_reading(run_e0, q)
    from unittest.mock import call, patch, mock_open
    folder = os.path.join(work, "wdm-setup-%d" % time.time_ns())
    os.mkdir(folder)
    package = os.path.join(folder, "pkg")
    os.mkdir(package)
    source_inf = os.path.join(rig.REPO, "src", "basic", "uas", "rdcuas.inf")
    shutil.copyfile(source_inf, os.path.join(package, "rdcuas.inf"))
    helper = os.path.join(folder, "rdcudev.exe")
    with open(helper, "wb") as f:
        f.write(b"RDCUDEV fixture")
    with open(os.path.join(run_e0.GUEST_DIR, "E0SETUP.CMD"), "rb") as f:
        setup_source = f.read()
    for system, ctl, device in (("2000", "ehci", "model"), ("2000", "ehci", "storejet"),
                                ("2000", "xhci", "model"), ("7", "ehci", "model"), ("7", "ehci", "storejet"),
                                ("7", "xhci", "storejet")):
        ns = SimpleNamespace(guest=system, work=os.path.join(folder, "%s-%s-%s" % (system, ctl, device)),
                             port=49190, qemu="qemu-system-i386", layout=None, base="base.qcow2",
                             package=package, e0cm=helper, rdcudev=helper, case="uas", controller=ctl,
                             winpkg=None, device=device)
        r = R(ns)
        with patch.object(q, "image_format", return_value="qcow2"), patch.object(q, "new_overlay"), patch.object(
                q, "make_fat_image"), patch(__name__ + ".set_disk_signature"), patch.object(r, "note"):
            r.prepare()
        with open(os.path.join(r.medium, "E0SETUP.CMD"), "rb") as f:
            setup = f.read()
        repair = (system, ctl) == ("2000", "ehci")
        name = "wdm %s %s %s" % (system, ctl, device)
        if repair:
            marker = b"echo E0 SETUP OK nt>COM1\r\n"
            ok(name + ": checkout's actual setup batch gets the gated USBD repair in ASCII/CRLF",
               setup == crlf(setup_source.decode("ascii")).replace(marker, crlf(SETUP_USBD) + marker)
               and b"ehci-usbd FAIL" in setup
               and b"goto fail\r\n)\r\necho E0 CHECK ehci-usbd PASS>COM1\r\n" + marker in setup
               and b"\n" not in setup.replace(b"\r\n", b""))
        elif r.storejet_setup():
            expected = crlf(setup_source.decode("ascii"))
            for status in (b"OK", b"FAIL"):
                reply = b"echo E0 SETUP " + status + b" nt"
                expected = expected.replace(reply + b">COM1\r\n", b">COM1 " + reply + b" attempt %~2\r\n")
            ok(name + ": staged setup tags both replies with its second argument", setup == expected)
        else:
            ok(name + ": original setup is copied byte for byte", setup == setup_source)
        if r.storejet_setup():
            ok(name + ": highest-run-level poller without a test signing step",
               b"/sc onlogon /rl highest" in setup and b"testsigning" not in setup.lower())
            with open(os.path.join(r.medium, "PKG", "rdcuas.inf"), "rb") as f:
                inf = f.read()
            with open(os.path.join(package, "rdcuas.inf"), "rb") as f:
                untouched = f.read()
            with open(os.path.join(r.medium, "RDCUDEV.EXE"), "rb") as f:
                tool = f.read()
            ok(name + ": force-update tool and hardware ID are staged only on the medium",
               tool == b"RDCUDEV fixture" and inf.count(b"USB\\VID_174C&PID_5106") == 1
               and b"USB\\VID_174C&PID_5106" not in untouched)
    r.layout = "dvorak"
    serial = os.path.join(r.dir, "serial-setup.log")
    command = r"E:\E0SETUP.CMD E"
    previous = "E0 SETUP FAIL nt attempt 1"
    with patch.object(time, "sleep"), patch.object(q, "send_chord") as chord, patch.object(
            q, "send_text"), patch.object(r, "shot"), patch.object(q, "serial_lines", return_value=[previous]):
        r.elevated_box(r"D:\E0SETUP.CMD D", r.p["elevated"])
        ok("wdm 7 StoreJet: the current attempt's failure stops consent retries", chord.call_count == 4)
    with patch.object(time, "sleep") as sleep, patch.object(q, "send_chord") as chord, patch.object(
            q, "send_text") as typed, patch.object(r, "shot") as shot, patch.object(q, "serial_lines",
                side_effect=[[previous], [previous, previous],
                             [previous, previous, "E0 SETUP OK nt attempt 2"]]) as replies:
        r.elevated_box(command, r.p["elevated"])
        ok("wdm 7 StoreJet: type the lowercase setup command slowly and capture Start search",
           typed.call_args.args == (r.qmp, r"e:\e0setup.cmd e 2", "dvorak")
           and typed.call_args.kwargs == {"gap": 0.35}
           and shot.call_args_list[0].args == ("setup-search-dvorak-E",))
        ok("wdm 7 StoreJet: UAC retries ignore stale and late replies from the preceding launch",
           [c.args[1:] for c in chord.call_args_list] ==
           [("esc",), ("meta_l",), ("ctrl-shift-ret",), ("alt-y", "dvorak"),
            ("alt-y", "qwerty"), ("alt-y", "dvorak")]
           and [c.args for c in sleep.call_args_list[-3:]] == [(15,)] * 3
           and [c.args for c in replies.call_args_list] == [(serial,)] * 3)
    with patch.object(time, "sleep"), patch.object(q, "send_chord") as chord, patch.object(
            q, "send_text"), patch.object(r, "shot"), patch.object(q, "serial_lines", return_value=[]):
        r.elevated_box(command, r.p["elevated"])
        ok("wdm 7 StoreJet: retries stop after one minute of silence",
           [c.args[2] for c in chord.call_args_list if c.args[1] == "alt-y"] ==
           ["dvorak", "qwerty", "dvorak", "qwerty", "dvorak"])
    for system, device in (("xp", "storejet"), ("2000", "storejet"), ("7", "model")):
        ns = SimpleNamespace(**vars(r.a))
        ns.guest, ns.device = system, device
        other = R(ns)
        with patch.object(run_e0.Reading, "elevated_box", autospec=True) as inherited:
            other.elevated_box(command, "alt-y")
            ok("wdm %s %s: shared setup launch" % (system, device),
               inherited.call_args.args == (other, command, "alt-y"))
    calls = []
    q_qmp, q_hmp = q.qmp, q.hmp
    q.qmp = lambda port, cmd, args=None, **k: calls.append((cmd, args)) or {}
    q.hmp = lambda port, line, **k: calls.append(("hmp", line)) or ""
    import argparse
    try:
        for system in serinf.SYSTEMS:
            ns = argparse.Namespace(guest=system, work=work, port=49190, qemu="qemu-system-i386", layout=None,
                                    base="b", package="p", e0cm="e", case=serinf.CASE, controller="uhci", winpkg=None)
            r = R(ns)
            r.disk, r.medium = "d.qcow2", "m"
            r.note = lambda text: None
            r.all_lines = lambda: ["E0 EXIT install 0"]
            args = r.qemu_args("b2")
            ok("wdm %s ser-inf: keep the base signing policy and wait to attach" % system,
               not r.p["signing_ignore"] and "usb_serial_*" in args and
               any(arg.startswith("socket,id=ser0,") for arg in args) and
               not any(arg.startswith("usb-serial,") for arg in args))
            calls.clear()
            with patch.object(q, "hmp", side_effect=["Device 0.0, Port 1, ID: serdev",
                                                    "", "Device 0.0, Port 2, ID: serdev"]):
                r.on_line("E0 WANT plug ser-inf", None)
                r.on_line("E0 WANT move ser-inf", None)
            ok("wdm %s ser-inf: attach on UHCI socket 1 and move the same adapter to socket 2" % system,
               [cmd for cmd, _ in calls] == ["device_add", "device_del", "device_add"] and
               [d["port"] for cmd, d in calls if cmd == "device_add"] == ["1", "2"] and
               len({d["serial"] for cmd, d in calls if cmd == "device_add"}) == 1 and
               r.ser_inf_host["other_removed"] and "Port 2" in r.ser_inf_host["other_socket"])
            calls.clear()
            screens = run_e0.screens
            kind, key = serinf.SIGNING_KEYS[system]
            with patch.object(run_e0.Reading, "leg") as leg, patch.object(q, "send_chord") as send:
                r.leg()
                watcher = leg.call_args.args[1]("xp")
                watcher.capture = lambda: object()
                watcher.keep = lambda screen, label: label + ".png"
                r.on_line("E0 SI-WATCH stage", watcher)
                with patch.object(screens, "window_match",
                                  side_effect=lambda screen, label: (10, 20) if label == kind else None):
                    watcher.look()
                    watcher.look()
                    r.on_line("E0 SI-WATCH ports-child", watcher)
                    watcher.look()
                with patch.object(screens, "window_match",
                                  side_effect=lambda screen, label: (10, 20) if label == "xp-fnh" else None):
                    watcher.look()
            seen = r.ser_inf_host["dialogs"]
            ok("wdm %s ser-inf: answer signing and record each stage and wizard" % system,
               send.call_args_list == [call(watcher.port, key, watcher.layout)] * 3 +
               ([call(watcher.port, "ret", watcher.layout)] if system in serinf.XP_LINE else [])
               and [(d["kind"], d["stage"], d["samples"]) for d in seen] ==
               [(kind, "stage", 2), (kind, "ports-child", 1), ("xp-fnh", "ports-child", 1)])
        for system in SYSTEMS:
            for ctl in CONTROLLERS:
                for case in (c for c in CASES if c not in ("uasburn", serinf.CASE)):
                    if case == "ser-acm" and system not in ACM_SYSTEMS:
                        continue
                    if case == "rtsx" and (system not in ("98se", "me") or ctl == "xhci"):
                        continue
                    ns = argparse.Namespace(guest=system, work=work, port=49190, qemu="qemu-system-i386", layout=None,
                                            base="b", package="p", e0cm="e", case=case, controller=ctl, winpkg=None)
                    r = R(ns)
                    r.disk, r.medium, r.stick = "d.qcow2", "m", "s.qcow2"
                    r.sd = "sd.img"
                    r.luns = ["s.qcow2"] + ["l%d.qcow2" % i for i in range(1, CASES[case][3])]
                    r.all_lines = lambda: ["E0 EXIT install 0"]
                    a = r.qemu_args("b2")
                    name = "%s %s %s" % (system, ctl, case)
                    ok("wdm %s: model setup omits only Windows 2000 EHCI" % name,
                       (CONTROLLERS[ctl] in r.qemu_args("setup")) == ((system, ctl) != ("2000", "ehci")))
                    ok("wdm %s: the controller is %s alone" % (name, ctl),
                       CONTROLLERS[ctl] in a and sum(1 for x in a if x in CONTROLLERS.values()) == 1)
                    ok("wdm %s: QEMU's trace of the USB models to trace-b2.log" % name,
                       "usb_msd_*" in a and "usb_uas_*" in a and a[a.index("-D") + 1].endswith("trace-b2.log"))
                    ok("wdm %s: trace SCSI requests for the UAS command checks" % name,
                       ("scsi_req_parsed" in a) == (case in ("uasbig", "uasf2")))
                    if system in NINE_X and case == "uasbig":
                        ok("wdm %s: the IOS wizard can copy the staged PDR" % name,
                           r"C:\WINDOWS\INF" in r.copy_dirs_9x())
                    cold = CASES[case][2] == "cold"
                    dev = "usb-rtsx" if case == "rtsx" else "usb-uas" if case.startswith("uas") else (serial_device(case)["driver"] if case in SER_CASES else "usb-bot")
                    devid = "crw" if case == "rtsx" else ("serdev" if case in SER_CASES else "stdev")
                    ok("wdm %s: the device from power-on only for a cold case after the install" % name,
                       any(x.startswith(dev + ",id=" + devid + ",bus=xh.0") for x in a) == cold)
                    ok("wdm %s: usb-serial's socket and trace only in ser" % name,
                       any(x.startswith("socket,id=ser0,host=127.0.0.1,port=%d," % (49190 + 2)) for x in a)
                       == (case in SER_CASES) and ("usb_serial_*" in a) == (case == "ser") and
                       (case != "ser" or "usb-serial,id=serdev,bus=xh.0,port=1,chardev=ser0" in a))
                    ok("wdm %s: one scsi-hd for each LUN" % name,
                       sum(1 for x in a if x.startswith("scsi-hd,bus=stdev.0")) == (CASES[case][3] if cold and case != "rtsx" else 0))
                    r.all_lines = lambda: ["E0 EXIT install 1"]
                    ok("wdm %s: no device at power-on after a failed install" % name,
                       not any(x.startswith(dev) for x in r.qemu_args("b3")))
                    if case == "rtsx":
                        ok("wdm %s: SD card on the reader over a raw medium" % name,
                           "sd-card,id=card,drive=sdmedia,bus=crw.0" in a and
                           json.loads(a[a.index("-blockdev") + 1]) ==
                           {"driver": "raw", "node-name": "sdmedia", "file": {"driver": "file", "filename": "sd.img"}})
                        r.note = lambda t: None
                        r.boots = ["b2"]
                        card_text = ["before\n"]
                        r.card_log = lambda: card_text[0]
                        calls[:] = []
                        r.on_line("E0 WANT cut card", None)
                        card_text[0] += "Realtek RTS5129: card removed\n"
                        r.on_line("E0 WANT plug card", None)
                        ok("wdm %s: only the card medium moves, errors are not suppressed" % name,
                           calls == [("blockdev-remove-medium", {"id": "card"}),
                                     ("blockdev-insert-medium", {"id": "card", "node-name": "sdmedia"})]
                           and r.card.get("removed") and r.card.get("inserted"))
                        card_text[0] += "Realtek RTS5129: card inserted\n"
                        ok("wdm %s: only the live card intervals are read" % name,
                           r.card["empty_log"] == "Realtek RTS5129: card removed\n" and
                           r.card_log()[r.card_log_start:] == "Realtek RTS5129: card inserted\n")
                        r.boots.append("b3")
                        try:
                            r.card_medium(True)
                            refused = False
                        except RuntimeError:
                            refused = True
                        ok("wdm %s: a reboot between card actions is refused" % name, refused)
                        # Exercise post-run byte comparisons with the file
                        # reader and parent finish faked: no process runs.
                        r.qimg = "unused"
                        with patch.object(run_e0.Reading, "finish", lambda self: None), patch.object(
                                q, "fat_read_file", lambda *args: b"card bytes"), patch(
                                    "builtins.open", mock_open(read_data=b"card bytes")):
                            r.finish()
                        ok("wdm %s: both SD files compared on the host" % name,
                           all(v["equal"] and v["bytes"] == 10 for v in r.card["readback"].values()))
                        with patch.object(run_e0.Reading, "finish", lambda self: None), patch.object(
                                q, "fat_read_file", lambda *args: b"wrong"), patch(
                                    "builtins.open", mock_open(read_data=b"card bytes")):
                            r.finish()
                        ok("wdm %s: differing SD bytes fail both host comparisons" % name,
                           all(not v["equal"] for v in r.card["readback"].values()))

                    if case in ("uas", "uasf2") and system in REAL_SYSTEMS and ctl in REAL_PORT:
                        ns.device = "storejet"
                        rr = R(ns)
                        rr.disk, rr.medium, rr.stick, rr.luns = "d.qcow2", "m", "s.qcow2", ["s.qcow2"]
                        rr.all_lines = lambda: []
                        setup_args, install_args = rr.qemu_args("setup"), rr.qemu_args("b1")
                        ok("wdm %s storejet: only the Windows 2000 EHCI setup omits the controller" % name,
                           (CONTROLLERS[ctl] in setup_args) == ((system, ctl) != ("2000", "ehci"))
                           and CONTROLLERS[ctl] in install_args)
                        ok("wdm %s storejet: the physical drive waits for install success" % name,
                           not any(arg.startswith("usb-host,") for arg in setup_args + install_args))
                        rr.all_lines = lambda: ["E0 EXIT install 1", "E0 END"]
                        ok("wdm %s storejet: failed staging keeps the physical drive disconnected" % name,
                           not any(arg.startswith("usb-host,") for arg in rr.qemu_args("b2")))
                        rr.all_lines = lambda: ["E0 EXIT install 0"]
                        a2 = rr.qemu_args("b2")
                        hosts = [x for x in a2 if x.startswith("usb-host,")]
                        ok("wdm %s storejet: usb-host 174c:5106 alone on root port %s with a capture, no usb-uas "
                           "or scsi-hd" % (name, REAL_PORT[ctl]),
                           len(hosts) == 1 and "port=%s," % REAL_PORT[ctl] in hosts[0] and
                           "vendorid=0x174c,productid=0x5106" in hosts[0] and "pcap=" in hosts[0] and
                           not any(x.startswith(("usb-uas", "scsi-hd")) for x in a2))
                        ns.device = None
                    if case == "ser-acm":
                        ok("wdm %s: ACM uses the matching test INF and echo chardev" % name,
                           sc.ACM_IDS.encode("ascii") in serial_inf(case) and
                           sc.SER_IDS.encode("ascii") not in serial_inf(case) and
                           b"Ser.Port,RDCUSER\\PORT" in serial_inf(case) and
                           b"HKR,,PortDriver,,RDCUSRPD.VXD" in serial_inf(case) and
                           "usb-userial,id=serdev,bus=xh.0,port=1,chardev=ser0,kind=acm,serial=RDC-ACM-1" in a)
                        calls.clear()
                        r.ser_unplug_delay = r.ser_replug_wait = 0
                        r.ser_taken = time.time()
                        r.note = lambda line: None
                        r.on_line("SR GONE-REOPEN-WAIT", None)
                        ok("wdm %s: replug restores the ACM adapter" % name,
                           ("device_add", serial_device(case)) in calls)
                    if case == "ser" and system in ("98se", "xp64"):
                        r.note = lambda t: None
                        r.ser_unplug_delay = r.ser_replug_wait = 0
                        calls[:] = []
                        r.on_line("SR GONE-WAIT", None)
                        ok("wdm %s ser: SR GONE-WAIT deletes serdev, once" % name,
                           [c for c in calls if c[0] == "device_del"] == [("device_del", {"id": "serdev"})])
                        calls[:] = []
                        r.on_line("SR GONE-REOPEN-WAIT", None)
                        adds = [c for c in calls if c[0] == "device_add"]
                        ok("wdm %s ser: SR GONE-REOPEN-WAIT adds usb-serial serdev on port 1 over ser0" % name,
                           len(adds) == 1 and adds[0][1] == {"driver": "usb-serial", "id": "serdev", "bus": "xh.0",
                                                             "port": "1", "chardev": "ser0"})
                        calls[:] = []
                        r.on_line("SR GONE-REOPEN-WAIT", None)
                        ok("wdm %s ser: the adapter is given back once" % name, not calls)
                        import uuid
                        d0, boots0 = r.dir, r.boots
                        r.dir = os.path.join(work, "wdm-serial-" + uuid.uuid4().hex)
                        os.mkdir(r.dir)
                        with open(os.path.join(r.dir, "serial-b2.log"), "wb") as f:
                            f.write(b"E0 PHASE 2 ser\r\nSR RUN-BEGIN\r\nnoise\r\nSR GONE-WAIT\r\nE0 NOTE x\r\n"
                                    b"SR GONE-REOPEN-WAIT\r\nSR GONE-END\r\nSR partial")
                        r.boots = ["b2"]
                        ok("wdm %s ser: the checks' lines hold the SR lines among the E0 lines, in order, no other "
                           "and no partial line" % name,
                           type(r).all_lines(r) == ["E0 PHASE 2 ser", "SR RUN-BEGIN", "SR GONE-WAIT", "E0 NOTE x",
                                             "SR GONE-REOPEN-WAIT", "SR GONE-END"])
                        seen_lines = []
                        t0, g0 = r.ser_take, r.ser_give
                        r.ser_take = lambda gen=None: seen_lines.append(("take", gen))
                        r.ser_give = lambda late=False, gen=None: seen_lines.append(("give", gen))
                        polls = [None, None, 0]
                        r.ser_gen = 7
                        r.ser_follow(type("P", (), {"poll": lambda self: polls.pop(0) if len(polls) > 1 else 0})(),
                                     "b2", 7)
                        r.ser_take, r.ser_give = t0, g0
                        ok("wdm %s ser: the SR follower acts on SR GONE-WAIT and SR GONE-REOPEN-WAIT once each over "
                           "two polls, for its own boot" % name, seen_lines == [("take", 7), ("give", 7)])
                        live = type("P", (), {"poll": lambda self: None})()
                        gone = type("P", (), {"poll": lambda self: 0})()
                        for label, proc, gen in (("an earlier boot", live, 6), ("an ended boot", gone, 7)):
                            r.ser_gen, r.ser_proc, r.ser_taken = 7, proc, None
                            calls[:] = []
                            r.ser_take(gen)
                            ok("wdm %s ser: no removal for %s" % (name, label), not calls and r.ser_taken is None)
                            r.ser_taken = time.time() - 100
                            r.ser_give(True, gen)
                            ok("wdm %s ser: no adapter given back by %s's timer" % (name, label), not calls)
                        r.ser_gen, r.ser_proc, r.ser_taken = 7, live, None
                        calls[:] = []
                        r.ser_take(7)
                        if r.ser_timer is not None:
                            r.ser_timer.cancel()
                        ok("wdm %s ser: the removal for the live boot" % name,
                           [c for c in calls if c[0] == "device_del"] == [("device_del", {"id": "serdev"})])
                        r.ser_gen, r.ser_proc, r.ser_taken, r.ser_timer = 0, None, None, None
                        r.case = "msc"
                        ok("wdm %s: no SR line among the checks' lines outside case ser" % name,
                           type(r).all_lines(r) == ["E0 PHASE 2 ser", "E0 NOTE x"])
                        r.case = case
                        shutil.rmtree(r.dir, ignore_errors=True)
                        r.dir, r.boots = d0, boots0
                    if case == "msc" and system == "98se":
                        r.note = lambda t: None
                        r.plugged = set()
                        calls[:] = []
                        r.plug("stick")
                        adds = [c for c in calls if c[0] == "device_add"]
                        ok("wdm %s: plug stick adds usb-storage on xh.0 over its node" % ctl,
                           len(adds) == 1 and adds[0][1]["driver"] == "usb-storage" and adds[0][1]["bus"] == "xh.0"
                           and adds[0][1]["drive"] == "ststk")
                        calls[:] = []
                        r.on_line("E0 WANT cut uas", None)
                        ok("wdm %s: cut uas deletes stdev and records the pull" % ctl,
                           ("device_del", {"id": "stdev"}) in calls and r.cut is not None and r.cut["device"] == "stdev")
                        calls[:] = []
                        r.on_line("E0 WANT cut stick", None)
                        ok("wdm %s: cut stick deletes the device and records the pull" % ctl,
                           ("device_del", {"id": "ststick"}) in calls and r.cut == {"pulled": True})
    finally:
        q.qmp, q.hmp = q_qmp, q_hmp


def capture_bot(path, payload):
    """Find this run's file data in QEMU's usb-host Linux mmapped capture."""
    # QEMU saves only the first 256 bytes of each bulk payload. Match a
    # 32-byte prefix from any 512-byte sector of the random test file.
    markers = {payload[i:i + 32] for i in range(0, len(payload), 512)}
    written, read = set(), set()
    tag = None
    with open(path, "rb") as f:
        header = f.read(24)
        order = {b"\xd4\xc3\xb2\xa1": "<", b"\xa1\xb2\xc3\xd4": ">"}.get(header[:4])
        if len(header) != 24 or not order or struct.unpack_from(order + "I", header, 20)[0] != 220:
            return False, "expected a usb-host USB Linux mmapped capture"
        while True:
            record = f.read(16)
            if not record:
                break
            if len(record) != 16:
                return False, "truncated capture record"
            size = struct.unpack_from(order + "I", record, 8)[0]
            if not 64 <= size <= 65536:
                return False, "invalid capture record size"
            packet = f.read(size)
            if len(packet) != size:
                return False, "truncated USB packet"
            event, transfer, endpoint = packet[8:11]
            setup = packet[40:48]
            # USB 2.0 section 9.4.10: SET_INTERFACE names its alternate in wValue.
            if (event == ord("S") and transfer == 2 and endpoint == 0 and packet[14] == 0
                    and setup[:2] == b"\x01\x0b" and setup[2:4] != b"\0\0"):
                return False, "capture requests a nonzero interface alternate"
            if transfer != 3:
                continue
            data = packet[64:]
            incoming = bool(endpoint & 0x80)
            status = struct.unpack_from(order + "i", packet, 28)[0]
            # USB Mass Storage Bulk-Only Transport sections 5.1 and 5.2.
            # SBC READ(10)/WRITE(10): the CDB block count is in bytes 7-8.
            if event == ord("S") and not incoming and len(data) == 31 and data[:4] == b"USBC":
                tag = None
                opcode = data[15]
                blocks = int.from_bytes(data[22:24], "big")
                length = int.from_bytes(data[8:12], "little")
                if (opcode in (0x2A, 0x28) and data[14] == 10 and blocks
                        and length in (blocks * 512, blocks * 4096)
                        and data[12] == (0x80 if opcode == 0x28 else 0)):
                    tag, seen = data[4:8], set()
            elif tag is not None and event == ord("C") and incoming and len(data) == 13 and data[:4] == b"USBS":
                if data[4:8] == tag and status == 0 and data[8:] == bytes(5):
                    if opcode == 0x2A:
                        written.update(seen)
                    else:
                        read.update(seen & written)
                tag = None
            elif tag is not None and data[:32] in markers:
                if (opcode == 0x2A and event == ord("S") and not incoming
                        or opcode == 0x28 and event == ord("C") and incoming and status == 0):
                    seen.add(data[:32])
    why = "test payload in successful WRITE(10) and subsequent READ(10)"
    if not read:
        why = ("no successful WRITE(10) carrying the test payload" if not written
               else "no successful subsequent READ(10) carrying the same test payload")
    return bool(read), why


def real_bot_tree(logs):
    """Return the StoreJet instance and its started RDC xHCI tree path."""
    path = []
    storejets = []
    for row in sc.tree_rows(logs.get("tree-st1", "")):
        while path and path[-1][0] >= row[0]:
            path.pop()
        if row[3].upper().startswith(STOREJET_ID + "\\"):
            storejets.append(path[-2:] + [row])
        path.append(row)
    if len(storejets) != 1:
        return "", False
    path = storejets[0]
    controller = (len(path) == 3 and all(sc.started(row) for row in path)
                  and path[0][0] + 1 == path[1][0] == path[2][0] - 1
                  and re.match(r"PCI\\VEN_1B36&DEV_000D[&\\]", path[0][3], re.I)
                  and path[1][3].upper().startswith("USB\\RDCUXHCI_ROOT_HUB\\"))
    return path[-1][3].upper(), bool(controller)


def real_bot_volume(logs, instance):
    volume = re.fullmatch(r"([D-N]): (USBSTOR\\[^\r\n]+)", logs.get("bot-volume", "").strip(), re.I)
    rows = sc.tree_rows(logs.get("tree-st1", ""))
    for i, row in enumerate(rows):
        if volume and instance and row[3].upper() == instance:
            for disk in rows[i + 1:]:
                if disk[0] <= row[0]:
                    break
                if disk[0] == row[0] + 1 and disk[3].upper() == volume[2].upper() and sc.started(disk):
                    return volume[1].upper()
    return None


def real_storejet_bot_checks(rec, t, directory):
    boot = rec.get("policy_boots", {}).get("st1", {})
    tag = boot.get("tag")
    error = boot.get("error")
    usb = next((line for line in boot.get("usb", "").splitlines() if "ID: stdev" in line), "")
    ok, why = False, "no boot recorded for the physical attach"
    if tag and tag in rec.get("boots", []) and not error:
        try:
            with open(os.path.join(directory, "medium", "E0DATA", BIG_FILE), "rb") as f:
                payload = f.read()
            if len(payload) == BIG_BYTES:
                ok, why = capture_bot(os.path.join(directory, "usbhost-%s.pcap" % tag), payload)
            else:
                why = "staged test payload is not the expected size"
        except OSError:
            why = "usb-host capture or staged test payload missing or unreadable"
    com = t["com"]
    logs = t.get("logs", {})
    instance, controller = real_bot_tree(logs)
    letter = real_bot_volume(logs, instance)
    ids = [line.upper() for line in sc.lines_of(logs.get("bot-ids", ""))]
    job = "BOT"
    out = [sc.xhci_package(com),
           sc.yes(job, "bot-policy", "E0 EXIT install 0" in com
                  and real_bot_policy_seen(logs.get("bot-policy", "")),
                  "forced Bulk-Only with the standard instance ID before attach"),
           sc.yes(job, "controller-service", sc.xhci_running(logs.get("hcd-st1", "")), "rdcuxhci service running"),
           sc.yes(job, "controller-tree", controller, "started StoreJet under the RDC xHCI root hub and QEMU controller"),
           sc.yes(job, "link-speed", "Port 1, Speed 5000 Mb/s," in usb,
                  usb or "physical device absent from QEMU's list"),
           sc.yes(job, "bot-binding", bool(instance) and ids == [instance]
                  and logs.get("bot-service", "").strip().lower() == '"service"="usbstor"',
                  "StoreJet instances %s, service %s" % (ids, logs.get("bot-service") or "unread")),
           sc.yes(job, "bot-volume", bool(letter), logs.get("bot-volume") or "no StoreJet volume identity"),
           sc.yes(job, "bot-traffic", ok, "QMP device_add: " + error if error else why),
           sc.yes(job, "no-fault", not t["host"].get("silent"), "the guest did not time out in silence"),
           host_libusb(t["host"])]
    for verb in ("write", "read"):
        check = "st1-" + verb
        line = sc.com_line(com, check)
        out.append(sc.yes(job, "bot-" + verb, bool(letter)
                          and line == "E0 CHECK %s PASS %s:\\RDCUSJ.BIN" % (check, letter), line))
    # Ask the native UAS checker for this system's rows. An engine-bound
    # fixture includes the conditional unit count in the list.
    inventory = {"real_device": "storejet", "debugcon": "rdcuasfd: UAS engine bound, 1 units"}
    for row in sc.uas_checks(rec["system"], "xhci", 1, inventory):
        if row["check"] not in ("xhci-package", "no-fault"):
            out.append(sc.item(row["job"], row["check"], "not_read", "forced BOT reading uses the inbox storage driver"))
    return out


def storejet_checks(rec, t, directory):
    if rec.get("transport") == "bot":
        return real_storejet_bot_checks(rec, t, directory)
    out = [sc.xhci_package(t["com"]),
           sc.yes("5.3-R", "install", "E0 EXIT install 0" in t["com"],
                  "controller, test INF and initial policy staged before attaching the model"),
           sc.yes("5.3-R", "no-fault", not t["host"].get("silent"), "the guest did not time out in silence")]
    policy = rec["storejet_policy"]
    for stage in (("st1", "st2") if policy == "force" else ("st1",)):
        boot = rec.get("policy_boots", {}).get(stage, {})
        trace = ""
        if boot.get("tag") in rec.get("boots", []):
            path = os.path.join(directory, "trace-%s.log" % boot["tag"])
            if os.path.isfile(path):
                with open(path, encoding="latin-1") as f:
                    trace = f.read()
        out += sc.storejet_checks(policy, stage, policy_values(policy, stage), SERIAL, boot, trace, rec, t)
    if policy == "force":
        boots = rec.get("policy_boots", {})
        tags = [boots.get(stage, {}).get("tag") for stage in ("st1", "st2")]
        out.append(sc.yes("5.3-R", "reenumerated", all(tags) and tags[0] != tags[1],
                          "the same StoreJet model and serial attached in two separate boots"))
    return out


def cmd_check(a):
    """The checks again over a finished reading's folder (<run>/<system>)."""
    with open(os.path.join(a.dir, "result.json")) as f:
        rec = json.load(f)
    if rec.get("case") == "hub-topology":
        print("Read the topology verdict in result.json. The disk images are removed when the run ends.")
        return 4
    logs = {}
    ld = os.path.join(a.dir, "logs")
    if os.path.isdir(ld):
        for n in os.listdir(ld):
            with open(os.path.join(ld, n), encoding="latin-1") as f:
                logs[n[:-4]] = f.read()
    h = rec.get("host", {})
    t = gather(a.dir, rec.get("boots", []), rec.get("lines", []), logs, h.get("cut"), h.get("silent"),
               rec.get("ended", False), acm=rec["case"] == "ser-acm")
    t["host"] = h
    t["log_e9"] = bool(rec.get("log_e9"))
    t.update({key: rec.get(key) for key in ("expect_bytes", "uas_bus_kb", "uas_device_bytes")})
    if rec["case"] == "uasburn":
        checks = writer_checks(rec, t, a.dir, uasburn.guest_reading(a.dir, rec["boots"]))
    elif rec.get("storejet_policy"):
        checks = storejet_checks(rec, t, a.dir)
    else:
        checks = evaluate(rec["system"], rec["controller"], rec["case"], t)
    if rec["case"] == serinf.CASE:
        print(json.dumps(serinf.facts(t), sort_keys=True))
    verdict = serinf.verdict if rec["case"] == serinf.CASE else sc.verdict
    code = verdict(checks, rec.get("ended", False))
    report(checks, code)
    return code
