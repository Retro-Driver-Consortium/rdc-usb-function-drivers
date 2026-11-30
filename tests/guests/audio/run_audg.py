"""The audio rig: rdcuaud.sys, the audio core's PortCls front end, installed
natively on an overlay of an installed Windows, a real USB Audio 2.0 device
passed by QEMU's usb-host on the guest's EHCI, the guest program audgd.exe
run in phases (a recording, then, unless the leg is capture-only, a tone),
and every check of audcheck.py read from COM1 and the host's own record
(README.md).

  run_audg.py leg --system xp|98se --base <image> --pkg <folder>
                  --e0cm <E0CM.EXE> --run <folder> --qemu <exe>
                  --windows <rdc-usb-windows checkout> [--direction rec|both]
                  [--device x4] [--port N]
  run_audg.py check <run folder>/<system>
  run_audg.py selftest --windows <rdc-usb-windows checkout>

The boot, the keyboard and screen handling, the E0 poller, the phases and
the overlay are rdc-usb-windows's reading E0 (tests/guests/run_e0.py,
qemuguest.py, screens.py), imported from --windows and only read, as the
webcam rig at tests/guests/video does. What is this rig's own: the
controller, the device's plug, the guest batch file, the host's watches and
the checks.

Design record 0017, section 5.1's rules for a real device: one plug per boot, no
loops, QEMU's own isochronous settings (never isobsize=1, rule 3), the
recording before the tone (the tone is the isochronous OUT stream), and the
host decides: any libusb line other than the exact IGNORED_LIBUSB line, or
the guest silent for 60 s while its tone's transfer is outstanding, takes
the device away, ends QEMU and fails the reading.
"""

import argparse
import json
import os
import re
import shutil
import subprocess
import sys
import threading
import time
from tempfile import TemporaryDirectory

HERE = os.path.dirname(os.path.abspath(__file__))
if HERE not in sys.path:
    sys.path.insert(0, HERE)
import audcheck as ac  # noqa: E402

# The guest's own EHCI: Windows XP's usbehci.sys, or on 98 SE (no EHCI
# driver of its own) rdc-usb-windows's rdcuehci.sys from the package. One
# EHCI with no companions: the device is a high speed device. Windows
# 2000's base stops at boot on this EHCI (usbhub20.sys not found), so 2000
# is not a system of this rig. NUSB's USB2.INF (on a 98 SE base that holds
# NUSB; 3.3e names usb-ehci's ICH4 8086:24CD, later NUSB names 293A too) has
# PCI\CC_0C0320 at rdcuehci.inf's own rank, so the wizard may install usbehci:
# 98 SE gets the ICH9 EHCI (8086:293A) on a base without NUSB
# (w98se-nonusb.qcow2). One EHCI, no companions: the X4 is high speed.
CONTROLLERS = {"98se": "ich9-usb-ehci1,id=xh", "xp": "usb-ehci,id=xh"}
SYSTEMS = ("98se", "xp")
XHCI = "qemu-xhci,id=xh,p2=4,p3=0"
HOST_STACKS = {"rdc-xhci": "xp", "xhci98": "98se"}
UAC2_WAVE = "Sound Blaster X4 (wdm-free)"
UAC2_CAPTURE_WAIT = 210
XHCI_PACKAGES = {
    "rdc-xhci": ["rdcuxhci.inf", "rdcuxhci.sys", "rdcuhlpr.sys", "rdcudev.exe"],
    "xhci98": ["xhci98.inf", "xhci98.sys", "uac2wdm.inf", "uac2wdm.sys", "audgd.exe"],
}
REAL_DEVICES = {"x4": (0x041E, 0x3278, "Creative Sound Blaster X4")}
# Use the instance-id prefix of the IAD starting at interface 3 (record 0061).
# The trailing backslash restricts midiinst's prefix search to instances of it.
X4_AUDIO_INSTANCE = "USB\\VID_041E&PID_3278&MI_03\\"
IGNORED_LIBUSB = ac.IGNORED_LIBUSB
SECONDS = ac.SECONDS
STALL = 60
RESTART_TIMEOUT = 300
DETACH_TIMEOUT = 30
XHCI_RESTART = {"98se": "rundll32.exe shell32.dll,SHExitWindowsEx 2",
                "xp": "shutdown.exe -r -t 0"}
QUIET = 900
PACKAGE = {"xp": ["rdcuaud.sys", "rdcuaud.inf", "audgd.exe", "midiinst.exe"],
           "98se": ["rdcuaud.sys", "rdcuaud.inf", "audgd.exe", "rdcuehci.sys", "rdcuehci.inf"]}


def load_windows(path):
    g = os.path.join(os.path.abspath(path), "tests", "guests")
    if not os.path.exists(os.path.join(g, "run_e0.py")):
        raise SystemExit("no tests/guests/run_e0.py in " + path)
    if g not in sys.path:
        sys.path.insert(0, g)
    import run_e0      # noqa: E402
    import qemuguest   # noqa: E402
    return run_e0, qemuguest


def crlf(text):
    return text.replace("\r\n", "\n").replace("\n", "\r\n").encode("ascii")


def sha256(path):
    import hashlib
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for b in iter(lambda: f.read(1 << 20), b""):
            h.update(b)
    return h.hexdigest()


def raw_lines(path):
    try:
        with open(path, "rb") as f:
            text = f.read().decode("latin-1")
    except OSError:
        return []
    return [l.rstrip("\r") for l in text.split("\n") if l.strip()]


def play_outstanding(lines):
    """The guest has begun its tone and not ended it."""
    begin = [i for i, l in enumerate(lines) if "G PLAY begin" in l]
    end = [i for i, l in enumerate(lines) if "G PLAY end" in l]
    return bool(begin) and (not end or end[-1] < begin[-1])


# ---------------------------------------------------------------- the guest's leg

LEG9X = r"""@echo off
rem E0LEG.BAT - the audio rig's leg on Windows 98 SE, made by
rem tests/guests/audio/run_audg.py and run by rdc-usb-windows's E0POLL.BAT
rem with %1 the medium's drive letter. One phase per start:
rem   1 (no EHCI) stage the package
rem   2 the EHCI present: its wizard walked from the host, rdcuehci.sys started
rem   3 the device plugged, rdcuaud.sys bound, a recording{play_note}
rem       If the wave devices are missing, resume phase 3 after one restart.
set XC=%1
set XL=C:\E0
set MP=%XC%:\PKG
if exist %XL%\P4.ON goto afterrestart
if exist %XL%\P3.ON goto audio
if exist %XL%\P2.ON goto controller
echo E0 PHASE 1>COM1
echo G PHASE 1>COM1
md C:\AUDPKG
copy /y %MP%\*.* C:\AUDPKG>NUL
C:\AUDPKG\audgd.exe setup98-capability>COM1
if errorlevel 1 goto setuphelper
copy /y C:\AUDPKG\rdcuaud.sys C:\WINDOWS\SYSTEM32\DRIVERS\rdcuaud.sys>NUL
copy /y C:\AUDPKG\rdcuehci.sys C:\WINDOWS\SYSTEM32\DRIVERS\rdcuehci.sys>NUL
copy /y C:\AUDPKG\rdcuaud.inf C:\WINDOWS\INF\rdcuaud.inf>NUL
copy /y C:\AUDPKG\rdcuehci.inf C:\WINDOWS\INF\rdcuehci.inf>NUL
if not exist C:\WINDOWS\INF\rdcuaud.inf goto stagefail
if not exist C:\WINDOWS\INF\rdcuehci.inf goto stagefail
echo G STAGE ok=1 err=0 dest=C:\WINDOWS\INF>COM1
echo E0 EXIT install 0>COM1
echo x>%XL%\P2.ON
goto off
:setuphelper
echo G SETUP98 fail=probe-version>COM1
:stagefail
echo G STAGE ok=0 err=1>COM1
echo E0 EXIT install 1>COM1
goto done

:controller
echo E0 PHASE 2 controller>COM1
echo G PHASE 2>COM1
C:\AUDPKG\audgd.exe find rdcuehci 420 >COM1
echo x>%XL%\P3.ON
goto off

:audio
echo E0 PHASE 2 audio>COM1
echo G PHASE 3>COM1
goto plug

:afterrestart
echo E0 PHASE 2 audio-restart>COM1
echo G STACK98 phase=after-restart>COM1
C:\AUDPKG\audgd.exe stack9x>COM1
C:\AUDPKG\audgd.exe wait9x wdmaud 90 >COM1
C:\AUDPKG\audgd.exe wait9x pnp 150 >COM1
if errorlevel 2 goto setuperror
if errorlevel 1 goto setupbusy

:plug
C:\AUDPKG\audgd.exe find rdcuehci 120 >COM1
echo G STACK98 phase=before-plug>COM1
C:\AUDPKG\audgd.exe stack9x>COM1
echo G WANT plug>COM1
echo E0 WANT plug x4>COM1
ping -n 11 127.0.0.1>NUL
set RDCSTART=
C:\AUDPKG\audgd.exe find98 420 >COM1
if not errorlevel 1 set RDCSTART=1
C:\AUDPKG\audgd.exe show pnp>COM1
echo G STACK98 phase=after-start>COM1
C:\AUDPKG\audgd.exe stack9x>COM1
{wait_x4}
if not "%RDCSTART%"=="1" goto nowave
rem Reopen WinMM in a fresh process on each attempt.
set WAVEWAIT=
:wavewait
C:\AUDPKG\audgd.exe list ready >COM1
if not errorlevel 1 goto waveprobe
if "%WAVEWAIT%"=="xxxxxxxxxxxx" goto wavetimeout
set WAVEWAIT=%WAVEWAIT%x
choice /c:x /t:x,5 /n >NUL
goto wavewait
:waveprobe
{wait_x4}
C:\AUDPKG\audgd.exe rec {seconds} >COM1
{play}goto done

:wavetimeout
{wait_x4}
if exist %XL%\P4.ON goto nowave
:restart
echo G STACK98 phase=before-restart>COM1
C:\AUDPKG\audgd.exe stack9x>COM1
echo x>%XL%\P4.ON
if not exist %XL%\P4.ON goto nowave
echo E0 AUDIO RESTART>COM1
rem Let the poller close before the script asks the shell to restart.
start wscript.exe %XC%:\AUDRST.VBS
if errorlevel 1 goto nowave
exit

:setuperror
echo G SETUP98 fail=helper-error>COM1
goto finalstack

:setupbusy
echo G SETUP98 fail=dialog-timeout>COM1
echo E0 AUDIO SETUP98 blocked>COM1
goto finalstack
:nowave
echo G AUDIO probes=skipped reason=no-rdc-wave>COM1
:finalstack
echo G STACK98 phase=after-wait>COM1
C:\AUDPKG\audgd.exe stack9x>COM1
:done
echo G END>COM1
echo E0 END>COM1

:off
echo E0 POWEROFF>COM1
cscript //nologo C:\E0\E0OFF.VBS
"""

RESTART9X = """Set shell = CreateObject("WScript.Shell")
shell.Run "ping.exe -n 6 127.0.0.1", 0, True
shell.Run "rundll32.exe shell32.dll,SHExitWindowsEx 2", 0, False
"""

LEGNT = r"""@echo off
rem E0LEG.CMD - the audio rig's leg on Windows XP, made by
rem tests/guests/audio/run_audg.py and run by rdc-usb-windows's E0POLL.CMD
rem with %1 the medium's drive letter. One phase per start:
rem   1 rdcuaud.inf staged (SetupCopyOEMInf by midiinst.exe)
rem   2 the device plugged, the INF's model installed by hand on its audio
rem     function, a recording{play_note}
setlocal EnableExtensions
set "XC=%~1"
set "XL=C:\E0"
set "MP=%XC%:\PKG"
if exist %XL%\P2.ON goto audio
echo E0 PHASE 1>COM1
echo G PHASE 1>COM1
if exist C:\AUDPKG rd /s /q C:\AUDPKG
md C:\AUDPKG
copy /y "%MP%\*.*" C:\AUDPKG>NUL
copy /y C:\AUDPKG\rdcuaud.sys %SystemRoot%\system32\drivers\rdcuaud.sys>NUL
reg add "HKLM\Software\Microsoft\Windows\CurrentVersion\Setup" /v LogLevel /t REG_DWORD /d 0x0800ffff /f >NUL
echo G SETUPAPI loglevel_exit=%ERRORLEVEL%>COM1
if exist "%SystemRoot%\setupapi.log" move /y "%SystemRoot%\setupapi.log" "%XL%\setupapi-before.log" >NUL
"C:\AUDPKG\midiinst.exe" stage C:\AUDPKG\rdcuaud.inf>COM1
echo E0 EXIT install 0>COM1
echo x>%XL%\P2.ON
goto off

:audio
echo E0 PHASE 2 audio>COM1
echo G PHASE 2>COM1
echo E0 WANT quiet>COM1
echo G WANT plug>COM1
echo E0 WANT plug x4>COM1
ping -n 61 127.0.0.1>NUL
echo G PNP phase=before-install>COM1
"C:\AUDPKG\audgd.exe" show pnp>COM1
echo G INSTALL target="{instance}">COM1
"C:\AUDPKG\midiinst.exe" install C:\AUDPKG\rdcuaud.inf "{instance}">COM1
echo G PNP phase=after-install>COM1
"C:\AUDPKG\audgd.exe" show pnp>COM1
"C:\AUDPKG\audgd.exe" find rdcuaud 300 >COM1
echo G PNP phase=after-wait>COM1
"C:\AUDPKG\audgd.exe" show pnp>COM1
call :setuplog
echo G AUDIO phase=before-service-start>COM1
sc query AudioSrv >COM1 2>&1
reg query "HKLM\SOFTWARE\Microsoft\Windows NT\CurrentVersion\Drivers32" >COM1 2>&1
"C:\AUDPKG\audgd.exe" stack >COM1
"C:\AUDPKG\audgd.exe" list >COM1
net start AudioSrv >COM1 2>&1
set wave_tries=0
:wavewait
set /a wave_tries+=1 >NUL
echo G AUDIO wave_attempt=%wave_tries% >COM1
"C:\AUDPKG\audgd.exe" list ready >COM1
if not errorlevel 1 goto waveprobe
if %wave_tries% GEQ 12 goto waveprobe
ping -n 6 127.0.0.1 >NUL
goto wavewait

:waveprobe
echo G AUDIO phase=after-wave-wait>COM1
sc query AudioSrv >COM1 2>&1
reg query "HKLM\SOFTWARE\Microsoft\Windows NT\CurrentVersion\Drivers32" >COM1 2>&1
"C:\AUDPKG\audgd.exe" stack >COM1
"C:\AUDPKG\audgd.exe" rec {seconds} >COM1
{play}echo G END>COM1
echo E0 END>COM1
goto off

:setuplog
if exist "%SystemRoot%\setupapi.log" (
    echo E0 LOG-BEGIN setupapi>COM1
    type "%SystemRoot%\setupapi.log">COM1
    echo.>COM1
    echo E0 LOG-END setupapi>COM1
) else (
    echo E0 LOG-MISSING setupapi>COM1
)
goto :eof

:off
echo E0 POWEROFF>COM1
cscript //nologo C:\E0\E0OFF.VBS
"""


# WINUSB control mode on XP (--winusb DIR, DIR the release's bin\NT folder; lane winusb-ctl): usbinst /install
# (with /ehci: the XP EHCI is Windows' own, so WINUSB is given it to drive the X4 as realdev's rig does), no
# driver of ours, the device plugged in phase 2, the guest clock written every 30 s, the device tree and
# audgd's list. WINUSB has no wave device without WINAUDIO (not in the snapshot): the baseline read is whether
# the device is taken (devnode, service winusbnt), the guest keeps its clock and the host stays up.
LEGWU = r"""@echo off
rem E0LEG.CMD - the audio rig's WINUSB control leg on XP (run_audg.py --winusb), run by E0POLL.CMD.
setlocal EnableExtensions
set "XC=%~1"
set "XL=C:\E0"
set "MP=%XC%:\PKG"
if exist %XL%\P2.ON goto audio
>COM1 echo E0 PHASE 1
>COM1 echo G PHASE 1
echo E0 WANT quiet>COM1
ping -n 61 127.0.0.1>NUL
pushd %XC%:\WINUSB
usbinst.exe /install{options} >%XL%\WINUSB.TXT 2>&1
>COM1 echo E0 EXIT winusb %ERRORLEVEL%
usbinst.exe /status >%XL%\WINUSBS.TXT 2>&1
popd
call :send winusb-out %XL%\WINUSB.TXT
call :send winusb-status %XL%\WINUSBS.TXT
>COM1 echo E0 EXIT install 0
echo x>%XL%\P2.ON
goto off

:audio
>COM1 echo E0 PHASE 2 audio
>COM1 echo G PHASE 2
echo E0 WANT quiet>COM1
echo G WANT plug>COM1
echo E0 WANT plug x4>COM1
for %%n in (1 2 3 4 5 6 7 8) do call :tick %%n
"%XC%:\E0CM.EXE" tree >%XL%\TREE.TXT 2>&1
call :send tree-winusb %XL%\TREE.TXT
"%MP%\audgd.exe" show >%XL%\AUDS.TXT 2>&1
call :send audgd-show %XL%\AUDS.TXT
"%MP%\audgd.exe" list >%XL%\AUDL.TXT 2>&1
call :send audgd-list %XL%\AUDL.TXT
echo G END>COM1
echo E0 END>COM1
goto off

:tick
ping -n 31 127.0.0.1>NUL
echo E0 NOTE tick %1 guest clock %TIME%>COM1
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

:off
echo E0 POWEROFF>COM1
cscript //nologo C:\E0\E0OFF.VBS
"""


# Install the NT controller on a separate boot. The recording boot rechecks
# the binding before it asks the host to attach the physical device.
NT_XHCI_INSTALL = r"""if exist %XL%\P3.ON goto audio
if exist %XL%\P2.ON goto controller"""
NT_XHCI_PHASE = r""":controller
echo E0 PHASE 2 controller>COM1
echo E0 WANT quiet>COM1
ping -n 6 127.0.0.1>NUL
"C:\AUDPKG\rdcudev.exe" update C:\AUDPKG\rdcuxhci.inf "PCI\VEN_1B36&DEV_000D">COM1
if errorlevel 1 goto off
echo x>%XL%\P3.ON
goto off

:audio
"C:\AUDPKG\audgd.exe" find rdcuxhci 120 >COM1
if errorlevel 1 goto xhcifail"""

NT_XHCI_BIND = r""":bindxhci
"C:\AUDPKG\audgd.exe" find rdcuxhci 15 "%~1" >COM1
if not errorlevel 1 exit /b 0
"C:\AUDPKG\rdcudev.exe" havedisk C:\AUDPKG\rdcuxhci.inf "%~1" >COM1
"C:\AUDPKG\audgd.exe" find rdcuxhci 120 "%~1" >COM1
exit /b %ERRORLEVEL%

:xhcifail
"C:\AUDPKG\rdcudev.exe" tree >COM1
call :setuplog
goto off
"""


def leg_text(family, direction, winusb=None, host_stack=None):
    if winusb is not None and family == "nt":
        return LEGWU.replace("{options}", (" " + winusb) if winusb else "")
    if family == "9x":
        t, play = LEG9X, "C:\\AUDPKG\\audgd.exe play {seconds} >COM1\n"
    else:
        t, play = LEGNT, "\"C:\\AUDPKG\\audgd.exe\" play {seconds} >COM1\n"
    if host_stack == "rdc-xhci":
        t = t.replace(r"if exist %XL%\P2.ON goto audio", NT_XHCI_INSTALL)
        t = t.replace("\n:audio\n", "\n" + NT_XHCI_PHASE + "\n")
        t = t.replace("echo G WANT plug>COM1",
                      'call :bindxhci "%s"\nif errorlevel 1 goto xhcifail\necho G WANT plug>COM1'
                      % ac.RDC_ROOT_HUB)
        t = t.replace("echo G PNP phase=before-install>COM1",
                      'call :bindxhci "%s"\nif errorlevel 1 goto xhcifail\n'
                      'echo G PNP phase=before-install>COM1' % ac.RDC_X4_PARENT)
        t = t.replace("\n:off\n", "\n" + NT_XHCI_BIND + "\n:off\n")
        t = t.replace("rec {seconds} >COM1", 'rec {seconds} "(RDC)" >COM1')
        t = t.replace("echo G PNP phase=before-install>COM1",
                      r'if exist "%XL%\P4.ON" goto afterinstall' "\n"
                      "echo G PNP phase=before-install>COM1")
        t = t.replace("echo G PNP phase=after-install>COM1",
                      ":afterinstall\necho G PNP phase=after-install>COM1")
        t = t.replace("if %wave_tries% GEQ 12 goto waveprobe",
                      "if %wave_tries% GEQ 12 goto waveunavailable")
        t = t.replace("\n:setuplog\n", r"""
:waveunavailable
if exist "%XL%\P4.ON" goto waveprobe
echo G AUDIO phase=before-restart>COM1
sc query swenum >COM1 2>&1
sc query sysaudio >COM1 2>&1
sc query wdmaud >COM1 2>&1
echo x>"%XL%\P4.ON"
if not exist "%XL%\P4.ON" goto waveprobe
echo E0 AUDIO RESTART>COM1
exit /b

:setuplog
""")
    elif host_stack == "xhci98":
        t = t.replace("rdcuehci", "xhci98").replace("rdcuaud", "uac2wdm")
        t = t.replace("find xhci98 120 >COM1", "find xhci98 120 >COM1\nif errorlevel 1 goto done")
        t = t.replace("find98 420 >COM1", "find98 420 uac2wdm >COM1")
        t = t.replace("rem Reopen WinMM", r"if not exist %XL%\P4.ON goto restart" + "\nrem Reopen WinMM")
        t = t.replace("rem Let the poller close before the script asks the shell to restart.\n"
                      r"start wscript.exe %XC%:\AUDRST.VBS" "\nif errorlevel 1 goto nowave\n", "")
        t = t.replace("list ready >COM1", 'list ready "%s" >COM1' % UAC2_WAVE)
        t = t.replace("rec {seconds} >COM1",
                      'rec {seconds} "%s" %d >COM1' % (UAC2_WAVE, UAC2_CAPTURE_WAIT))
    if family == "9x":
        wait = r"C:\AUDPKG\audgd.exe wait9x x4 "
        if host_stack == "xhci98":
            wait += "300 uac2wdm >COM1"
            gate = (wait + "\nif errorlevel 2 goto setuperror\n"
                    "if errorlevel 1 " + wait + "\nif errorlevel 2 goto setuperror")
        else:
            gate = wait + "150 >COM1\nif errorlevel 2 goto setuperror"
        t = t.replace("{wait_x4}", gate + "\nif errorlevel 1 goto setupbusy")
    t = t.replace("{play}", play if direction == "both" else "")
    t = t.replace("{play_note}", ", then a tone" if direction == "both" else " (capture only)")
    # The C runtime needs two trailing backslashes before the closing quote.
    t = t.replace("{instance}", X4_AUDIO_INSTANCE + "\\")
    return t.replace("{seconds}", str(SECONDS))


# ---------------------------------------------------------------- the reading

def make_reading(run_e0, q):
    class AudReading(run_e0.Reading):
        def __init__(self, a):
            run_e0.Reading.__init__(self, a)
            self.system = a.system
            self.host_stack = getattr(a, "host_stack", None)
            self.controller = XHCI if self.host_stack else CONTROLLERS[a.system]
            self.direction = a.direction
            self.device = a.device
            self.libusb = {"ignored": 0, "other": []}
            self.libusb_stopped = False
            self.play_stall = None
            self.restart_at = None
            self.restart_timed_out = False
            self.audio_boot = None
            self.quiet_limit = QUIET
            self.max_boots = 4 if self.host_stack or self.system == "98se" else 3

        def prepare(self):
            run_e0.Reading.prepare(self)
            fam = self.p["family"]
            name = "E0LEG.BAT" if fam == "9x" else "E0LEG.CMD"
            with open(os.path.join(self.medium, name), "wb") as f:
                f.write(crlf(leg_text(fam, self.direction, getattr(self.a, "winusb_options", "")
                                      if getattr(self.a, "winusb", None) else None, self.host_stack)))
            if fam == "9x" and not self.host_stack:
                with open(os.path.join(self.medium, "AUDRST.VBS"), "wb") as f:
                    f.write(crlf(RESTART9X))
            if getattr(self.a, "winusb", None):
                shutil.copytree(self.a.winusb, os.path.join(self.medium, "WINUSB"))
            self.note("leg %s: controller %s, device %s, %s"
                      % (self.system, self.controller, self.device,
                         "a recording then a tone" if self.direction == "both" else "a recording only"))

        def controller_now(self, tag):
            """Defer controllers that need installation until after staging."""
            return not ((self.host_stack or self.p["family"] == "9x") and tag in ("setup", "b1"))

        def qemu_args(self, tag):
            a = run_e0.Reading.qemu_args(self, tag)
            i = a.index(XHCI)
            if self.controller_now(tag):
                a[i] = self.controller
                if self.host_stack:
                    a += ["-d", "trace:usb_host_*", "-D", os.path.join(self.dir, "usbhost-%s.trace" % tag)]
            else:
                del a[i - 1:i + 1]
            if getattr(self.a, "cdrom", None):
                a += ["-drive", "file=%s,media=cdrom,if=ide,index=2,readonly=on"
                      % os.path.abspath(self.a.cdrom).replace(",", ",,")]
            return a

        # -------------------------------------------------- the device

        def libusb_count(self):
            ignored, other = 0, []
            for tag in self.boots:
                for l in raw_lines(os.path.join(self.dir, "qemu-%s.err" % tag)):
                    if "libusb" not in l:
                        continue
                    if IGNORED_LIBUSB in l:
                        ignored += 1
                    else:
                        other.append("%s: %s" % (tag, l.strip()))
            self.libusb = {"ignored": ignored, "other": other}
            return self.libusb

        def stop_now(self, why):
            self.libusb_stopped = True
            self.note("STOP: " + why)
            try:
                q.qmp(self.qmp, "device_del", {"id": "audiodev"}, allow_error=True)
                time.sleep(3)
                q.qmp(self.qmp, "quit", allow_error=True)
            except Exception:
                pass

        def watch(self, tag):
            """While the boot that plugged the device runs: a libusb line
            other than the ignored one, or the guest's COM1 unchanged for
            STALL seconds while its tone is outstanding, stops the reading.
            On 98 SE also watch for the install boot to shut down."""
            serial = os.path.join(self.dir, "serial-%s.log" % tag)
            last_size, last_change = -1, time.time()
            while self.boots and self.boots[-1] == tag and not self.libusb_stopped:
                c = self.libusb_count()
                if c["other"]:
                    self.stop_now("a libusb line other than the ignored one: %s" % c["other"][0])
                    return
                restart_at = self.restart_at
                if restart_at is not None and time.monotonic() - restart_at > RESTART_TIMEOUT:
                    self.restart_timed_out = True
                    self.note("STOP: the guest did not shut down for its audio restart")
                    q.qmp(self.qmp, "quit", allow_error=True)
                    return
                try:
                    size = os.path.getsize(serial)
                except OSError:
                    size = -1
                now = time.time()
                if size != last_size:
                    last_size, last_change = size, now
                elif now - last_change >= STALL and play_outstanding(raw_lines(serial)):
                    self.play_stall = ("the guest silent %d s with its tone's OUT transfer outstanding (%s)"
                                       % (int(now - last_change), tag))
                    self.stop_now(self.play_stall)
                    return
                time.sleep(2)

        def plug_args(self, tag):
            vid, pid, _ = REAL_DEVICES[self.device]
            # QEMU's isochronous settings are left at their defaults
            # (record 0017, rule 3: never isobsize=1).
            return {"driver": "usb-host", "id": "audiodev", "bus": "xh.0", "port": "1",
                    "vendorid": vid, "productid": pid,
                    "pcap": os.path.join(self.dir, "usbhost-%s.pcap" % tag)}

        def plug(self, what):
            if what != "x4":
                return run_e0.Reading.plug(self, what)
            if what in self.plugged:
                return
            c = self.libusb_count()
            self.note("before the plug: libusb ignored %d, other %d" % (c["ignored"], len(c["other"])))
            if c["other"]:
                raise RuntimeError("libusb lines before the plug: %s" % c["other"][0])
            tag = self.boots[-1] if self.boots else "x"
            res = q.qmp(self.qmp, "device_add", self.plug_args(tag), allow_error=True)
            if isinstance(res, dict) and "error" in res:
                raise RuntimeError("usb-host device_add refused: %s" % res["error"].get("desc"))
            self.plugged.add(what)
            threading.Thread(target=self.watch, args=(tag,), daemon=True).start()
            # QMP takes one client at a time and the screen watcher uses it
            # too: the list is asked for again if the port refuses.
            text = ""
            for _ in range(10):
                time.sleep(3)
                try:
                    text = q.hmp(self.qmp, "info usb")
                    break
                except OSError:
                    continue
            self.note("plugged %s by usb-host: %s" % (REAL_DEVICES[self.device][2],
                                                      text.strip().replace("\r\n", " / ")))

        def restart_xhci(self):
            if self.boots[-1] != "b3" or "x4" not in self.plugged or self.restart_at is not None:
                raise RuntimeError("unexpected X4 audio restart request")
            q.qmp(self.qmp, "device_del", {"id": "audiodev"})
            deadline = time.monotonic() + DETACH_TIMEOUT
            while "ID: audiodev" in q.hmp(self.qmp, "info usb"):
                if time.monotonic() >= deadline:
                    raise RuntimeError("the X4 is still attached after device_del")
                time.sleep(1)
            self.plugged.remove("x4")
            self.note("unplugged X4 before the audio restart")
            self.restart_at = time.monotonic()
            self.run_box(XHCI_RESTART[self.system])

        def on_line(self, l, w):
            if l == "E0 AUDIO RESTART":
                if self.host_stack:
                    self.note("guest: " + l)
                    self.restart_xhci()
                    return
                if self.system == "98se":
                    self.restart_at = time.monotonic()
            parts = l.split()
            if l.startswith("E0 WANT plug ") and len(parts) > 3 and parts[3] == "x4":
                self.note("guest: " + l)
                self.plug("x4")
                return
            if self.system == "98se" and l == "E0 AUDIO SETUP98 blocked":
                try:
                    self.shot(self.boots[-1] + "-setup-blocked")
                except (OSError, q.QmpError) as e:
                    self.note("setup timeout screenshot unavailable: %s" % e)
            run_e0.Reading.on_line(self, l, w)

        def exited_after_poweroff(self, proc, deadline=None):
            if self.host_stack and self.restart_at is not None and not self.restart_timed_out:
                seconds = 30 if deadline is None else min(30, max(0, deadline - time.time()))
                try:
                    return proc.wait(timeout=seconds) == 0 and not self.restart_timed_out
                except subprocess.TimeoutExpired:
                    return False
            return run_e0.Reading.exited_after_poweroff(self, proc, deadline)

        def start(self, tag):
            if self.restart_timed_out:
                raise RuntimeError("the audio restart timed out; no further start")
            if self.libusb_stopped:
                raise RuntimeError("the reading was stopped by the host's rule; no further start")
            if (self.host_stack or self.system == "98se") and tag == "b4":
                requested = self.restart_at is not None
                if not self.host_stack and not requested:
                    # The guest can restart before the main loop consumes the serial tail.
                    install_serial = os.path.join(self.dir, "serial-b3.log")
                    requested = "E0 AUDIO RESTART" in q.serial_lines(install_serial)
                if not requested or self.audio_boot is None or self.audio_boot.returncode != 0:
                    raise RuntimeError("the audio install boot did not complete a requested restart")
                # The old QEMU process released the pass-through device.
                self.restart_at = None
                self.plugged.discard("x4")
            proc = run_e0.Reading.start(self, tag)
            if (self.host_stack or self.system == "98se") and tag == "b3":
                self.audio_boot = proc
            return proc

        def copy_dirs_9x(self):
            dirs = [r"C:\AUDPKG", r"C:\WIN98"]
            if getattr(self.a, "cdrom", None):
                # The package disk is D: and the matching Windows CD is E:.
                dirs.append(r"E:\WIN98")
            return dirs + run_e0.Reading.copy_dirs_9x(self)

        def texts(self):
            com = []
            for tag in self.boots:
                com += raw_lines(os.path.join(self.dir, "serial-%s.log" % tag))
            c = self.libusb_count()
            host = {"device": self.device, "libusb_ignored": c["ignored"], "libusb_other": c["other"],
                    "libusb_stopped": self.libusb_stopped, "play_stall": self.play_stall}
            if self.restart_timed_out:
                host["restart_timed_out"] = True
            return {"com": com, "host": host, "ended": any(l.startswith("G END") for l in com)}

    return AudReading


# ---------------------------------------------------------------- commands

def report(rows, code):
    for r in rows:
        print("%-7s %-16s %s" % (r["verdict"], r["check"], r["why"][:150]))
    print("exit %d" % code)
    return code


def package_files(system, host_stack):
    if host_stack == "xhci98":
        return XHCI_PACKAGES[host_stack]
    return PACKAGE[system] + XHCI_PACKAGES.get(host_stack, [])


def cmd_leg(a):
    if a.host_stack and (HOST_STACKS[a.host_stack] != a.system or a.winusb or a.direction != "rec"):
        print("--host-stack needs its matching system, --direction rec, and no --winusb")
        return 4
    if a.cdrom is not None and not os.path.isfile(a.cdrom):
        print("--cdrom is not a file: " + a.cdrom)
        return 4
    run_e0, q = load_windows(a.windows)
    if a.port is None and os.environ.get("GUESTQ_PORTBASE"):
        a.port = int(os.environ["GUESTQ_PORTBASE"])
    if a.port is None:
        a.port = 49240
    a.guest = a.system
    need = [a.base, a.e0cm] + [os.path.join(a.package, f) for f in package_files(a.system, a.host_stack)]
    if a.winusb:
        if a.system != "xp":
            print("--winusb: the audio rig's control mode is for XP")
            return 4
        need += [os.path.join(a.winusb, "usbinst.exe"), os.path.join(a.winusb, "2kxp", "i386", "winusbnt.sys")]
    if a.check:
        need += [a.qemu, os.path.join(os.path.dirname(a.qemu), "qemu-img.exe")]
    missing = [p for p in need if not os.path.isfile(p)]
    if missing:
        print("missing: " + ", ".join(missing))
        return 4
    reading_dir = os.path.join(os.path.abspath(a.run), a.guest)
    if os.path.exists(reading_dir):
        print("--run %s exists already: a reading starts from a new folder" % reading_dir)
        return 4
    a.work = a.run
    a.layout = None
    r = make_reading(run_e0, q)(a)
    if a.check:
        r.disk = os.path.join(r.dir, "disk.qcow2")
        r.medium = os.path.join(r.dir, "medium")
        r.qemu_args("setup")
        r.qemu_args("b2")
        print("PASS %s: package, media, QEMU files and arguments (%s)" % (a.system, r.controller))
        print("Guest attachment: %s" % r.plug_args("b3" if a.host_stack or a.system == "98se" else "b2"))
        return 0
    os.makedirs(os.path.abspath(a.run), exist_ok=True)
    try:
        r.prepare()
        r.setup_boot()
        r.leg()
    except Exception as e:
        r.note("stopped: %s" % e)
    finally:
        r.finish()
    t = r.texts()
    rows = ac.evaluate(a.system, a.direction, t, a.host_stack)
    v = ac.verdict(rows, t["ended"])
    code = 0 if v == "PASS" else (1 if v == "FAIL" else 2)
    rec = {"rig": "tests/guests/audio/run_audg.py leg", "system": a.system, "device": a.device,
           "controller": r.controller, "host_stack": a.host_stack, "direction": a.direction, "seconds": SECONDS,
           "checks": rows, "ended": t["ended"], "exit": code, "host": t["host"], "lines": t["com"],
           "package_sha256": {f: sha256(os.path.join(a.package, f)) for f in sorted(os.listdir(a.package))
                              if os.path.isfile(os.path.join(a.package, f))}}
    rec["start_trace"] = {
        tag: [line for line in raw_lines(os.path.join(r.dir, "debugcon-%s.log" % tag))
              if line.startswith("rdcuaud: ")]
        for tag in r.boots
    }
    with open(os.path.join(r.dir, "result.json"), "w") as f:
        json.dump(rec, f, indent=1)
    report(rows, code)
    for name in ("disk.qcow2", "stick.qcow2", "g.ppm"):
        try:
            os.remove(os.path.join(r.dir, name))
        except OSError:
            pass
    return code


def cmd_check(a):
    with open(os.path.join(a.dir, "result.json")) as f:
        rec = json.load(f)
    t = {"com": rec.get("lines", []), "host": rec.get("host", {}), "ended": rec.get("ended", False)}
    rows = ac.evaluate(rec["system"], rec["direction"], t, rec.get("host_stack"))
    v = ac.verdict(rows, t["ended"])
    return report(rows, 0 if v == "PASS" else (1 if v == "FAIL" else 2))


def cmd_selftest(a):
    fails = 0

    def ok(name, cond):
        nonlocal fails
        print("%s  %s" % ("PASS" if cond else "FAIL", name))
        if not cond:
            fails += 1

    for fam in ("9x", "nt"):
        for direction in ("rec", "both"):
            text = leg_text(fam, direction)
            name = "%s %s" % (fam, direction)
            raw = crlf(text)
            ok("%s: ASCII and CRLF" % name, all(b < 128 for b in raw) and b"\n" not in raw.replace(b"\r\n", b""))
            ok("%s: every goto has its label" % name,
               set(x.lower() for x in re.findall(r"(?im)\bgoto (\w+)$", text)) <=
               set(x.lower() for x in re.findall(r"(?im)^:(\w+)", text)))
            ok("%s: install, END and POWEROFF" % name,
               "E0 EXIT install 0" in text and "E0 END" in text and "E0 POWEROFF" in text)
            rec = text.find("audgd.exe rec %d" % SECONDS)
            if rec < 0:
                rec = text.find('audgd.exe" rec %d' % SECONDS)
            play = max(text.find("audgd.exe play"), text.find('audgd.exe" play'))
            ok("%s: one recording%s" % (name, ", then one tone after it" if direction == "both" else ", no tone"),
               rec >= 0 and text.count(" rec %d" % SECONDS) == 1 and
               ((play > rec and text.count(" play %d" % SECONDS) == 1) if direction == "both" else play < 0))
            commands = re.findall(r'(?im)^.*audgd\.exe"? (?:find|find98|rec|play|wait9x) .*$', text)
            ok("%s: numeric guest arguments survive CMD redirection" % name,
               bool(commands) and all(re.search(r"\d +>COM1$", line) for line in commands))
            ok("%s: every host request is one this rig answers" % name,
               set(re.findall(r"E0 WANT (\w+)", text)) <= {"quiet", "plug"} and text.count("E0 WANT plug x4") == 1)
            later = re.findall(r"(?m)^echo E0 PHASE (\d+)", text)
            ok("%s: the phases after the first say E0 PHASE 2" % name,
               later[0] == "1" and all(p == "2" for p in later[1:]))
    ok("9x: the EHCI driver staged and waited for", "rdcuehci.inf" in LEG9X and "audgd.exe find rdcuehci" in LEG9X)
    nt = leg_text("nt", "both")
    marks = [r"if exist %XL%\P4.ON goto afterrestart", ":controller", ":audio",
             "goto plug", ":afterrestart", "phase=after-restart", "wait9x wdmaud 90",
             "wait9x pnp 150", "if errorlevel 1 goto setupbusy", ":plug", "phase=before-plug",
             "E0 WANT plug x4", "find98 420", 'if not errorlevel 1 set RDCSTART=1',
             "show pnp", "phase=after-start", "wait9x x4 150",
             'if not "%RDCSTART%"=="1" goto nowave',
             ":wavewait", "list ready ", "if not errorlevel 1 goto waveprobe",
             '"xxxxxxxxxxxx" goto wavetimeout', "choice /c:x /t:x,5", "goto wavewait",
             ":waveprobe", "audgd.exe rec", "goto done\n\n:wavetimeout", ":wavetimeout"]
    nine = leg_text("9x", "both")
    offsets = [nine.find(mark) for mark in marks]
    ok("9x: check the inbox stack before the cold-boot plug and settle PnP before wave probes",
       sorted(offsets) == offsets and min(offsets) >= 0)
    after_start = nine.split("phase=after-start", 1)[1].split("\n:wavewait\n", 1)[0]
    wave_probe = nine.split("\n:waveprobe\n", 1)[1].split("\n:wavetimeout\n", 1)[0]
    gate = ("wait9x x4 150 >COM1\nif errorlevel 2 goto setuperror\n"
            "if errorlevel 1 goto setupbusy\n")
    ok("9x: setup must be clear before polling WinMM and before streaming",
       gate in after_start and gate in wave_probe and wave_probe.index(gate) < wave_probe.index("audgd.exe rec"))
    ok("9x: stale guest executable fails staging before the first plug",
       nine.index("setup98-capability>COM1\nif errorlevel 1 goto setuphelper") <
       nine.index("G STAGE ok=1") and
       ":setuphelper\necho G SETUP98 fail=probe-version>COM1\n:stagefail\n" in nine)
    restart = nine.split("\n:wavetimeout\n", 1)[1].split("\n:setupbusy\n", 1)[0]
    marks = [gate, r"if exist %XL%\P4.ON goto nowave", "phase=before-restart", r"echo x>%XL%\P4.ON",
             "E0 AUDIO RESTART", r"start wscript.exe %XC%:\AUDRST.VBS", "\nexit\n"]
    offsets = [restart.find(mark) for mark in marks]
    ok("9x: a wave timeout can restart once after dialogs settle and the poller closes",
       sorted(offsets) == offsets and min(offsets) >= 0 and
       RESTART9X.index('shell.Run "ping.exe -n 6 127.0.0.1", 0, True') <
       RESTART9X.index("SHExitWindowsEx 2") and RESTART9X.count("SHExitWindowsEx 2") == 1)
    blocked = nine.split("\n:setupbusy\n", 1)[1].split("\n:nowave\n", 1)[0]
    ok("9x: an uncleared setup dialog ends the reading",
       "echo G SETUP98 fail=dialog-timeout>COM1\n" in blocked and
       blocked.endswith("\ngoto finalstack"))
    ok("nt: no 9x setup probe, wait or restart",
       all(mark not in nt for mark in ("stack9x", "wait9x", "find98", "setup98-capability",
                                       "AUDRST.VBS", "SHExitWindowsEx")))
    install = [l for l in nt.splitlines() if 'midiinst.exe" install ' in l]
    ok("nt: one manual install on the X4 MI_03 instance prefix",
       len(install) == 1 and install[0].endswith(r'"USB\VID_041E&PID_3278&MI_03\\">COM1'))
    marks = ["/d 0x0800ffff", 'midiinst.exe" stage ', "G PNP phase=before-install",
             'midiinst.exe" install ', "G PNP phase=after-install", "find rdcuaud 300",
             "G PNP phase=after-wait", "E0 LOG-BEGIN setupapi", "E0 LOG-END setupapi"]
    offsets = [nt.find(mark) for mark in marks]
    ok("nt: verbose SetupAPI log and PnP snapshots bracket the install and start wait",
       sorted(offsets) == offsets and min(offsets) >= 0 and nt.count("show pnp>COM1") == 3)
    marks = ["phase=before-service-start", 'audgd.exe" list >COM1', "net start AudioSrv", ":wavewait",
             'audgd.exe" list ready >COM1', "if not errorlevel 1 goto waveprobe",
             "if %wave_tries% GEQ 12 goto waveprobe", "ping -n 6 127.0.0.1", "\n:waveprobe",
             "phase=after-wave-wait", 'audgd.exe" rec ']
    offsets = [nt.find(mark) for mark in marks]
    ok("nt: service and KS snapshots bracket a bounded fresh-process WinMM wait",
       sorted(offsets) == offsets and min(offsets) >= 0 and nt.count("sc query AudioSrv") == 2
       and nt.count('audgd.exe" stack >COM1') == 2 and nt.count("set /a wave_tries+=1") == 1)
    xp_xhci = leg_text("nt", "rec", host_stack="rdc-xhci")
    ok("XP xHCI installs the controller before the capture boot",
       r'update C:\AUDPKG\rdcuxhci.inf "PCI\VEN_1B36&DEV_000D"' in xp_xhci and
       xp_xhci.index("find rdcuxhci 120") < xp_xhci.index("G WANT plug") and
       "if errorlevel 1 goto xhcifail" in xp_xhci.split("find rdcuxhci 120")[1].split("G WANT plug")[0])
    marks = ['call :bindxhci "%s"\nif errorlevel 1 goto xhcifail' % ac.RDC_ROOT_HUB,
             "E0 WANT plug x4", 'call :bindxhci "%s"\nif errorlevel 1 goto xhcifail' % ac.RDC_X4_PARENT,
             'midiinst.exe" install ']
    offsets = [xp_xhci.find(mark) for mark in marks]
    ok("XP xHCI requires the root hub before the plug and the composite parent before audio",
       min(offsets) >= 0 and sorted(offsets) == offsets and ":bindxhci" not in nt)
    bind = xp_xhci.split("\n:bindxhci\n")[1].split("\n:xhcifail\n")[0]
    marks = ['find rdcuxhci 15 "%~1"', "if not errorlevel 1 exit /b 0",
             r'havedisk C:\AUDPKG\rdcuxhci.inf "%~1"', 'find rdcuxhci 120 "%~1"', "exit /b %ERRORLEVEL%"]
    offsets = [bind.find(mark) for mark in marks]
    ok("XP xHCI uses Have Disk when a node is unstarted and checks its state again",
       min(offsets) >= 0 and sorted(offsets) == offsets)
    fail = xp_xhci.split("\n:xhcifail\n")[1].split("\n:off\n")[0]
    ok("XP xHCI reports the device tree and SetupAPI log on binding failure",
       'rdcudev.exe" tree >COM1\ncall :setuplog\ngoto off' in fail)
    w98_xhci = leg_text("9x", "rec", host_stack="xhci98")
    ok("98 SE xHCI98 stages the control and gates capture on the controller and selected endpoint",
       "uac2wdm.inf" in w98_xhci and
       "find xhci98 120 >COM1\nif errorlevel 1 goto done" in w98_xhci and
       ('rec 5 "%s" %d >COM1' % (UAC2_WAVE, UAC2_CAPTURE_WAIT)) in w98_xhci and "rdcuehci" not in w98_xhci)
    wait = r"C:\AUDPKG\audgd.exe wait9x x4 300 uac2wdm >COM1"
    retry = (wait + "\nif errorlevel 2 goto setuperror\nif errorlevel 1 " + wait +
             "\nif errorlevel 2 goto setuperror\nif errorlevel 1 goto setupbusy")
    ok("98 SE xHCI98 retries a setup timeout once and reports helper errors separately",
       w98_xhci.count(retry) == 3 and
       ":setuperror\necho G SETUP98 fail=helper-error>COM1\ngoto finalstack" in w98_xhci)
    marks = ["find98 420 uac2wdm", retry, r"if not exist %XL%\P4.ON goto restart",
             ":wavewait", ':restart\necho G STACK98 phase=before-restart', "echo E0 AUDIO RESTART"]
    offsets = [w98_xhci.find(mark) for mark in marks]
    ok("98 SE xHCI98 defers the wave probe until the controlled restart",
       min(offsets) >= 0 and sorted(offsets) == offsets and "AUDRST.VBS" not in w98_xhci)
    marks = [r'if exist "%XL%\P4.ON" goto afterinstall', 'midiinst.exe" install', ":afterinstall",
             ":wavewait", "if %wave_tries% GEQ 12 goto waveunavailable", ":waveunavailable",
             r'if exist "%XL%\P4.ON" goto waveprobe', "echo E0 AUDIO RESTART"]
    offsets = [xp_xhci.find(mark) for mark in marks]
    ok("XP xHCI restarts once after the wave retries and reuses its audio install",
       min(offsets) >= 0 and sorted(offsets) == offsets)
    ok("play_outstanding: begun and not ended", play_outstanding(["G PLAY begin bytes=1"]))
    ok("play_outstanding: ended", not play_outstanding(["G PLAY begin bytes=1", "G PLAY end done=1"]))
    ok("play_outstanding: not begun", not play_outstanding(["G REC prepare=0"]))

    if a.windows:
        run_e0, q = load_windows(a.windows)
        base_qmp, base_hmp = q.qmp, q.hmp
        calls = []
        q.qmp = lambda port, cmd, args=None, **k: calls.append((cmd, args)) or {}
        q.hmp = lambda port, line, **k: ""
        try:
            for system in SYSTEMS:
                ns = argparse.Namespace(guest=system, work=a.run or HERE, port=49290,
                                        qemu="qemu-system-i386", layout=None, base="b", package="p",
                                        e0cm="e", system=system, direction="both", device="x4")
                r = make_reading(run_e0, q)(ns)
                ok("%s: boot limit without a host stack" % system,
                   r.max_boots == (4 if system == "98se" else 3))
                r.disk, r.medium = "d.qcow2", "m"
                r.dir = HERE
                r.note = lambda t: None
                for tag in ("setup", "b1", "b2", "b3", "b4"):
                    args = r.qemu_args(tag)
                    has = CONTROLLERS[system] in args
                    want = system == "xp" or tag not in ("setup", "b1")
                    ok("%s %s: EHCI %s" % (system, tag, "present" if want else "absent"),
                       has == want and not any("qemu-xhci" in x for x in args) and
                       not any(x.startswith("usb-host") for x in args))
                    ok("%s %s: a Windows restart exits QEMU" % (system, tag),
                       args[args.index("-action") + 1] == "reboot=shutdown")
                ns.host_stack = "rdc-xhci" if system == "xp" else "xhci98"
                xhci = make_reading(run_e0, q)(ns)
                ok("%s %s: boot limit allows the restart" % (system, ns.host_stack),
                   xhci.max_boots == 4)
                xhci.disk, xhci.medium = "d.qcow2", "m"
                ok("%s xHCI: no competing controller and one exact hotplug target" % system,
                   all(XHCI not in xhci.qemu_args(tag) for tag in ("setup", "b1")) and
                   xhci.qemu_args("b3").count(XHCI) == 1 and
                   not any("ehci" in arg or "usb-host" in arg for arg in xhci.qemu_args("b3")) and
                   xhci.plug_args("b3")["bus"] == "xh.0" and
                   xhci.plug_args("b3")["vendorid"] == 0x041E and
                   xhci.plug_args("b3")["productid"] == 0x3278)
                calls[:] = []
                xhci.boots = ["b3"]
                xhci.plugged.add("x4")
                xhci.note = lambda line: None
                xhci.run_box = lambda command: calls.append(("restart", command))
                usb = iter(("ID: audiodev", ""))
                q.hmp = lambda port, line: calls.append(("hmp", line)) or next(usb)
                orig_sleep = time.sleep
                time.sleep = lambda seconds: None
                try:
                    xhci.on_line("E0 AUDIO RESTART", None)
                finally:
                    q.hmp = lambda port, line: ""
                    time.sleep = orig_sleep
                ok("%s xHCI: detach completes before the guest restart" % system,
                   calls == [("device_del", {"id": "audiodev"}), ("hmp", "info usb"),
                             ("hmp", "info usb"), ("restart", XHCI_RESTART[system])] and
                   "x4" not in xhci.plugged and xhci.restart_at is not None)
                xhci.audio_boot = argparse.Namespace(returncode=0)
                start = run_e0.Reading.start
                run_e0.Reading.start = lambda self, tag: tag
                try:
                    boot = xhci.start("b4")
                    ok("%s xHCI: the clean restart rearms attachment on boot four" % system,
                       boot == "b4" and xhci.restart_at is None and "x4" not in xhci.plugged)
                    try:
                        xhci.start("b4")
                    except RuntimeError:
                        ok("%s xHCI: cannot rearm without a restart request" % system, True)
                    else:
                        ok("%s xHCI: cannot rearm without a restart request" % system, False)
                finally:
                    run_e0.Reading.start = start
                calls[:] = []
                xhci.plugged.add("x4")
                q.hmp = lambda port, line: "ID: audiodev"
                orig_monotonic = time.monotonic
                ticks = iter((0, DETACH_TIMEOUT + 1))
                time.monotonic = lambda: next(ticks)
                try:
                    try:
                        xhci.on_line("E0 AUDIO RESTART", None)
                    except RuntimeError as err:
                        ok("%s xHCI: a failed detach blocks the restart" % system,
                           "still attached" in str(err) and
                           calls == [("device_del", {"id": "audiodev"})] and
                           xhci.restart_at is None and "x4" in xhci.plugged)
                    else:
                        ok("%s xHCI: a failed detach blocks the restart" % system, False)
                finally:
                    time.monotonic = orig_monotonic
                    q.hmp = lambda port, line: ""
                late = r.qemu_args("b3")
                r.a.cdrom = "x,y.iso"
                cdrom = ("file=%s,media=cdrom,if=ide,index=2,readonly=on"
                         % os.path.abspath("x,,y.iso"))
                ok("%s: --cdrom adds one read-only IDE CD with escaped commas" % system,
                   r.qemu_args("b3").count(cdrom) == 1)
                if system == "98se":
                    ok("98se: the copy prompt can use the base CABs or the mounted CD",
                       r.copy_dirs_9x()[:3] == [r"C:\AUDPKG", r"C:\WIN98", r"E:\WIN98"])
                r.a.cdrom = None
                if system == "98se":
                    ok("98se: the CD path is offered only with a mounted CD",
                       r"E:\WIN98" not in r.copy_dirs_9x())
                other = [v for k, v in CONTROLLERS.items() if k != system][0]
                ok("%s: the EHCI is %s, not the other system's %s (98 SE: not USB2.INF's 8086:24CD)"
                   % (system, CONTROLLERS[system], other),
                   CONTROLLERS[system] in late and other not in late and
                   (system != "98se" or "usb-ehci,id=xh" not in late))
                d = r.plug_args("b2")
                ok("%s: the plug is usb-host 041e:3278 on the EHCI's port 1 with a pcap, QEMU's iso defaults"
                   % system,
                   d["driver"] == "usb-host" and d["vendorid"] == 0x041E and d["productid"] == 0x3278
                   and d["bus"] == "xh.0" and d["port"] == "1" and d["pcap"].endswith("usbhost-b2.pcap")
                   and "isobsize" not in d and "isobufs" not in d)
                calls[:] = []
                r.boots = ["b2"]
                r.libusb_count = lambda: {"ignored": 0, "other": []}
                r.libusb_stopped = True     # the watch thread ends at once
                orig_sleep = time.sleep
                time.sleep = lambda s: None
                try:
                    r.plug("x4")
                    r.plug("x4")
                finally:
                    time.sleep = orig_sleep
                adds = [c for c in calls if c[0] == "device_add"]
                ok("%s: a plug adds exactly one usb-host device" % system,
                   len(adds) == 1 and adds[0][1]["driver"] == "usb-host")
                r.plugged.discard("x4")
                shots = []
                r.shot = shots.append
                # Feed the generated batch's COM1 output through the leg's serial filter.
                lines = re.findall(r"^echo (.*)>COM1$", blocked, re.M)
                with TemporaryDirectory() as tmp:
                    serial = os.path.join(tmp, "serial.log")
                    with open(serial, "wb") as f:
                        f.write(crlf("\n".join(["E0 AUDIO RESTART"] + lines) + "\n"))
                    for line in q.serial_lines(serial):
                        r.on_line(line, None)
                expected_shots = ["b2-setup-blocked"] if system == "98se" else []
                ok("%s: capture the blocked setup screen only on 98se" % system, shots == expected_shots)
                if system == "98se":
                    ok("98se: a restart request starts the deadline", r.restart_at is not None)
                    r.restart_at = time.monotonic() - RESTART_TIMEOUT - 1
                    r.libusb_stopped = False
                    r.watch("b2")
                    ok("98se: a stalled restart closes QEMU", r.restart_timed_out and calls[-1][0] == "quit")
                    r.restart_timed_out = False
                    r.audio_boot = argparse.Namespace(returncode=1)
                    try:
                        r.start("b4")
                    except RuntimeError as err:
                        ok("98se: a failed install boot cannot reattach the device",
                           "did not complete a requested restart" in str(err))
                    else:
                        ok("98se: a failed install boot cannot reattach the device", False)
                    r.audio_boot.returncode = 0
                    r.plugged.add("x4")
                    r.restart_at = None
                    start = run_e0.Reading.start
                    serial_lines = q.serial_lines
                    run_e0.Reading.start = lambda self, tag: tag
                    q.serial_lines = lambda path: ["E0 AUDIO RESTART"]
                    try:
                        boot = r.start("b4")
                    finally:
                        run_e0.Reading.start = start
                        q.serial_lines = serial_lines
                    ok("98se: the serial tail of a clean install boot rearms one attachment",
                       boot == "b4" and "x4" not in r.plugged and r.restart_at is None)
        finally:
            q.qmp, q.hmp = base_qmp, base_hmp
    import test_audcheck
    fails += test_audcheck.main()
    print("selftest: %d failed" % fails)
    return 1 if fails else 0


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    sub = ap.add_subparsers(dest="cmd", required=True)
    leg = sub.add_parser("leg", help="one reading in a guest")
    leg.add_argument("--system", required=True, choices=SYSTEMS)
    leg.add_argument("--base", required=True, help="the installed disk image, only read")
    leg.add_argument("--pkg", dest="package", required=True, help="the package folder (README.md)")
    leg.add_argument("--cdrom", help="the 98 SE CD for inbox files during device installation")
    leg.add_argument("--e0cm", required=True, help="E0CM.EXE from an rdc-usb-windows build")
    leg.add_argument("--run", required=True, help="the work folder; <run>/<system> must be new")
    leg.add_argument("--qemu", required=True)
    leg.add_argument("--windows", required=True, help="an rdc-usb-windows checkout")
    leg.add_argument("--direction", choices=("rec", "both"), default="both",
                     help="rec: a recording only; both: a recording, then a tone")
    leg.add_argument("--device", choices=sorted(REAL_DEVICES), default="x4")
    leg.add_argument("--winusb", help="WINUSB control mode (XP): the release's bin\\NT folder, installed with usbinst "
                     "/install in place of this project's driver")
    leg.add_argument("--winusb-options", default="", help="usbinst options after /install (/ehci)")
    leg.add_argument("--host-stack", choices=HOST_STACKS,
                     help="capture on RDC xHCI (XP) or xHCI98 with the UAC 2.0 control (98 SE)")
    leg.add_argument("--check", action="store_true", help="check staged files and arguments without starting a guest")
    leg.add_argument("--port", type=int, help="QMP's port; VNC's is the next")
    chk = sub.add_parser("check", help="evaluate a finished reading again")
    chk.add_argument("dir", help="<run>/<system>")
    sel = sub.add_parser("selftest", help="host only: legs, QEMU arguments and the checks")
    sel.add_argument("--windows")
    sel.add_argument("--run")
    a = ap.parse_args()
    if a.cmd == "leg":
        return cmd_leg(a)
    if a.cmd == "check":
        return cmd_check(a)
    return cmd_selftest(a)


if __name__ == "__main__":
    sys.exit(main())
