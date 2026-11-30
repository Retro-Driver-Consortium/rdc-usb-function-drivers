"""The MIDI rig: the shape's RDC driver on an overlay of an installed
Windows, the MIDI loopback of mididev.py exported to
QEMU over usbredir, the guest program midigd.exe run in phases, and every
check of midicheck.py read from COM1, the model's trace and the host's own
record (README.md).

  run_midig.py leg --system 2000|98se|me|xp|xp64 --base <image> --pkg <folder>
                   --e0cm <E0CM.EXE> --run <folder> --qemu <exe>
                   --windows <rdc-usb-windows checkout> [--controller uhci|ehci]
                   [--shape lone|umtab|combo|ump]
  run_midig.py check <folder>/<system>
  run_midig.py definitions
  run_midig.py selftest

The boot, the keyboard and screen handling, the E0 poller, the phases and
the overlay are rdc-usb-windows's reading E0 (tests/guests/run_e0.py,
qemuguest.py, screens.py), imported from --windows and only read, as the
class rig at tests/guests/winwdm does. What is this rig's own: the
controller, the usbredir device and its model, the guest batch file, the
host's answers to its requests, and the checks.

The package holds the shape's driver and class INF, midigd.exe and the
system's installer (none on 98 SE and ME). Lone and ump use rdcumidi.sys;
umtab and combo use rdcuaud.sys. Umtab also stages rdcumidm.inf, now bound
to the audio driver (record 0050 section 18). A real device on 2000 always
takes the umtab package: rdcumidm.inf is staged before the first plug, so
that plug binds rdcuaud.sys and not 2000's own usbaudio.sys (record 0020
section 9.2). Definitions lists the native
and blocked hosted-system cells without starting a guest.
"""

import argparse
import json
import ntpath
import os
import re
import shutil
import struct
import subprocess
import sys
import threading
import time

HERE = os.path.dirname(os.path.abspath(__file__))
if HERE not in sys.path:
    sys.path.insert(0, HERE)
import midicheck as mc  # noqa: E402

CONTROLLERS = {"uhci": "piix3-usb-uhci,id=xh", "ehci": "usb-ehci,id=xh", "ohci": "pci-ohci,id=xh",
               # ICH9's EHCI with its three UHCI companions: a full speed device
               # on the EHCI's port is handed to a companion, as on a real board
               "ehcic": "ich9-usb-ehci1,id=xh"}
COMPANIONS = ["-device", "ich9-usb-uhci1,masterbus=xh.0,firstport=0",
              "-device", "ich9-usb-uhci2,masterbus=xh.0,firstport=2",
              "-device", "ich9-usb-uhci3,masterbus=xh.0,firstport=4"]
SYSTEMS = {"98se": ("98se", False), "me": ("me", False), "2000": ("2000", False),
           "xp": ("xp", True), "xp64": ("xp64", True)}
HWID = r"USB\Class_01&SubClass_03&Prot_00"
# The model's shapes (mididev.py --shape): the id the leg waits for, and the
# extra INF staged beside the shape's class INF that binds it. A lone MIDIStreaming
# interface is its own function and rdcumidi.inf's class line binds it; the
# captured set umtab's audio control and MIDIStreaming interfaces are one
# function, named by the audio control interface, which the manufacturer
# set's rdcumidm.inf binds by its id (design record 0020, sections 9.1 and
# 9.2; record 0050 section 18 repoints it to rdcuaud.sys).
SHAPES = {"lone": (HWID, None),
          "umtab": (r"USB\VID_0582&PID_0168&MI_00", "rdcumidm.inf"),
          "combo": (r"USB\Class_01&SubClass_01&Prot_00", None),
          "ump": (HWID, None)}
DRIVERS = {"lone": "rdcumidi", "umtab": "rdcuaud", "combo": "rdcuaud", "ump": "rdcumidi"}
BLOCKED_SYSTEMS = ("95rtm", "95osr2", "95osr25", "nt31", "nt350", "nt351", "nt4")


def leg_definitions():
    """Record 0050 section 9 cells, definitions only; starts no process.
    The current backend supports four controller arrangements, no xHCI.
    Section 4.5's hosts need their WinMM bridge before those cells run.
    """
    rows = []
    for system in ("98se", "me", "2000", "xp") + BLOCKED_SYSTEMS:
        blocked = system in BLOCKED_SYSTEMS
        controllers = ("uhci", "ohci", "ehci", "xhci") if blocked else tuple(CONTROLLERS)
        for controller in controllers:
            for shape in SHAPES:
                rows.append(dict(system=system, controller=controller, shape=shape,
                                 driver=DRIVERS[shape] + ".sys", runnable=not blocked,
                                 family=("hosted" if blocked else "9x" if system in ("98se", "me") else "nt"),
                                 manual=(None if blocked else SYSTEMS[system][1]),
                                 package=package_files(system, shape),
                                 steps=(["install rdc-winwdm host and wave/MIDI driver for programs",
                                         "load hosted RDC image through HOSTCTL.EXE" if system.startswith("nt")
                                         else "load hosted RDC image through WINWDM.386"] if blocked else
                                        ["stage package", "install at provisioning plug"]) +
                                       (["write and read back device-key RdcUsbMidiUmp=1"]
                                        if shape == "ump" else []) +
                                       ["cold reading plug", "check binding and WinMM ports", "note loopback",
                                        "STOP held OUT", "standby/resume when offered", "surprise removal"],
                                 host=("WINWDM.386" if system.startswith("95") else
                                       "WDMHOST.SYS" if blocked else "WDM"),
                                 before_reading_plug=({"RdcUsbMidiUmp": 1} if shape == "ump" else {}),
                                 blocked_by=("rdc-winwdm wave and MIDI driver for programs not merged"
                                             if blocked else None)))
    return rows


def cmd_definitions(a):
    print(json.dumps(leg_definitions(), indent=2))
    return 0

# Real devices this rig can plug by QEMU's usb-host in place of the model
# (--device): the vendor and product ids, nothing else is ever attached.
# Design record 0017, section 5.1's rules apply: no plug loops, and the
# host's libusb lines decide; only the exact IGNORED_LIBUSB line is counted
# apart, any other libusb line ends the reading at once.
REAL_DEVICES = {"umone": (0x0582, 0x0168, "Roland UM-ONE mk2")}
# A real class-compliant USB MIDI 1.0 device has an AudioControl interface
# before its MIDIStreaming one, and Windows makes one function of the two,
# whose ids are the AudioControl interface's (USB\Class_01&SubClass_01):
# the INF's class line for a lone MIDIStreaming interface does not match it.
# The rig therefore shows what the class line finds, then installs the INF's
# model by hand on the function the device's own ids name.
REAL_HWID = {"umone": r"USB\VID_0582&PID_0168&MI_00"}
# Windows 2000 installs its own usbaudio.sys at the function's first plug,
# and that install stops the guest (docs/issues/midi-real-device-function.md),
# so no install by hand can follow it there: on 2000 the function's id is
# named by rdcumidm.inf, staged before the first plug (record 0020, section
# 9.2, question 1150), and the plug itself binds rdcuaud.sys.
REAL_STAGED = ("2000",)
MANUFACTURER_STAGE = "manufacturer-stage"


def real_install_mode(system, winusb):
    if winusb:
        return "winusb"
    return MANUFACTURER_STAGE if system in REAL_STAGED else "manual"


def real_shape(system, standalone):
    """The shape a real device's leg takes: umtab (rdcuaud.sys, rdcumidm.inf
    staged) on 2000 whatever --standalone says; elsewhere lone with
    --standalone (rdcumidi.sys by hand), umtab without it."""
    if system in REAL_STAGED:
        return "umtab"
    return "lone" if standalone else "umtab"

REAL_PRE = r"""ping -n 61 127.0.0.1>NUL
"%MP%\midigd.exe" show "USB\Class_01&SubClass_03&Prot_00">COM1
"%MP%\midigd.exe" show "%HWID%">COM1
"%XC%:\E0CM.EXE" tree>%XL%\TREE2.TXT 2>&1
echo G TREE begin>COM1
type %XL%\TREE2.TXT>COM1
echo G TREE end>COM1
"""
IGNORED_LIBUSB = "libusb_kernel_driver_active: -12 [NOT_SUPPORTED]"
# The installer program each system runs: XP x64 refuses
# DIF_INSTALLDEVICE under WOW64, so it gets the native amd64 build.
INSTALLER = {"2000": "midiinst.exe", "xp": "midiinst.exe", "xp64": "midiinst64.exe"}
QUIET = 900         # COM1 silent this long once the guest has begun: taken as stopped
REAL_PLUG_INTERVAL = 300
REAL_PLUG_MARGIN = 1
CREATE_NO_WINDOW = 0x08000000 if os.name == "nt" else 0

# Windows XP x64: run_e0 has no profile for it. The same keys and watcher,
# a long-mode processor, and the memory the x64 images are installed with.
XP64_PROFILE = dict(name="Windows XP x64", family="nt", layout="dvorak", watch="xp",
                    signing_ignore=True,
                    hw=["-machine", "pc", "-cpu", "qemu64", "-smp", "2",
                        "-accel", "tcg,thread=multi", "-m", "2048",
                        "-rtc", "base=localtime"], vga="VGA")


def load_windows(path):
    g = os.path.join(os.path.abspath(path), "tests", "guests")
    if not os.path.exists(os.path.join(g, "run_e0.py")):
        raise SystemExit("no tests/guests/run_e0.py in " + path)
    if g not in sys.path:
        sys.path.insert(0, g)
    import run_e0      # noqa: E402
    import qemuguest   # noqa: E402
    run_e0.PROFILES.setdefault("xp64", XP64_PROFILE)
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


def pe_machine(data):
    """The IMAGE_FILE_MACHINE of a PE image's bytes (0x014c i386, 0x8664
    amd64), or None; every read is checked against the bytes that remain."""
    if len(data) < 64 or data[:2] != b"MZ":
        return None
    offset = struct.unpack_from("<I", data, 0x3c)[0]
    if offset + 6 > len(data) or data[offset:offset + 4] != b"PE\0\0":
        return None
    return struct.unpack_from("<H", data, offset + 4)[0]


def package_files(system, shape="lone"):
    """The files <run>/<system> needs beyond the disk image and E0CM.EXE."""
    files = [DRIVERS[shape] + ".sys", DRIVERS[shape] + ".inf", "midigd.exe"]
    if SHAPES[shape][1]:
        files.append(SHAPES[shape][1])
    if system in INSTALLER:
        files.append(INSTALLER[system])
    return files


# ---------------------------------------------------------------- the guest's leg

LEG9X = r"""@echo off
rem E0LEG.BAT - the MIDI rig's leg on Windows 98 SE and ME, made by
rem tests/guests/midi/run_midig.py and run by rdc-usb-windows's E0POLL.BAT
rem with %1 the medium's drive letter. One phase per start: the INF copied
rem into the INF folder, the device plugged and the driver installed, then
rem the ports and the transfers read.
set XC=%1
set XL=C:\E0
set MP=%XC%:\PKG
if exist %XL%\P3.ON goto check
if exist %XL%\P2.ON goto install
echo E0 PHASE 1>COM1
echo G PHASE 1>COM1
md C:\MIDIPKG
copy /y %MP%\rdcumidi.sys C:\MIDIPKG\rdcumidi.sys>NUL
copy /y %MP%\rdcumidi.inf C:\MIDIPKG\rdcumidi.inf>NUL
copy /y C:\MIDIPKG\rdcumidi.sys C:\WINDOWS\SYSTEM\rdcumidi.sys>NUL
copy /y C:\MIDIPKG\rdcumidi.inf C:\WINDOWS\INF\rdcumidi.inf>NUL
if not exist C:\WINDOWS\INF\rdcumidi.inf goto stagefail
{stage9x}echo G STAGE ok=1 err=0 dest=C:\WINDOWS\INF\{inf}>COM1
goto staged
:stagefail
echo G STAGE ok=0 err=1>COM1
:staged
echo x>%XL%\P2.ON
goto off

:install
echo E0 PHASE 2>COM1
echo G PHASE 2>COM1
echo G WANT plug>COM1
echo E0 WANT plug midi>COM1
ping -n 11 127.0.0.1>NUL
%MP%\midigd.exe wait "{hwid}" 300>COM1
if errorlevel 1 goto installbad
echo E0 EXIT install 0>COM1
goto installed
:installbad
echo E0 EXIT install 1>COM1
:installed
echo x>%XL%\P3.ON
goto off

:check
echo E0 PHASE 3>COM1
echo G PHASE 3>COM1
echo G WANT plug>COM1
echo E0 WANT plug midi>COM1
ping -n 21 127.0.0.1>NUL
%MP%\midigd.exe wait "{hwid}" 180>COM1
%MP%\midigd.exe show "{hwid}">COM1
%MP%\midigd.exe list>COM1
%MP%\midigd.exe loop>COM1
%MP%\midigd.exe stop>COM1
%MP%\midigd.exe power>COM1
%MP%\midigd.exe hold 120 "{hwid}">COM1
echo G END>COM1
echo E0 END>COM1

:off
echo E0 POWEROFF>COM1
cscript //nologo C:\E0\E0OFF.VBS
"""

LEGNT = r"""@echo off
rem E0LEG.CMD - the MIDI rig's leg on Windows 2000 and later, made by
rem tests/guests/midi/run_midig.py and run by rdc-usb-windows's E0POLL.CMD
rem with %1 the medium's drive letter. One phase per start: the INF staged
rem (or, picked by hand, not staged) and the package kept at C:\MIDIPKG, the
rem device plugged and its driver installed, then the ports and the
rem transfers read.
setlocal EnableExtensions
set "XC=%~1"
set "XL=C:\E0"
set "MP=%XC%:\PKG"
set "HWID=USB\Class_01&SubClass_03&Prot_00"
if exist %XL%\P3.ON goto check
if exist %XL%\P2.ON goto install
echo E0 PHASE 1>COM1
echo G PHASE 1>COM1
if exist C:\MIDIPKG rd /s /q C:\MIDIPKG
md C:\MIDIPKG
copy /y "%MP%\rdcumidi.sys" C:\MIDIPKG\rdcumidi.sys>NUL
copy /y "%MP%\rdcumidi.inf" C:\MIDIPKG\rdcumidi.inf>NUL
copy /y C:\MIDIPKG\rdcumidi.sys %SystemRoot%\system32\drivers\rdcumidi.sys>NUL
copy /y C:\MIDIPKG\rdcumidi.inf %SystemRoot%\inf\rdcumidi.inf>NUL
{setupapi_enable}{stage}
echo x>%XL%\P2.ON
goto off

:install
echo E0 PHASE 2>COM1
echo G PHASE 2>COM1
echo E0 WANT quiet>COM1
echo G WANT plug>COM1
echo E0 WANT plug midi>COM1
ping -n 11 127.0.0.1>NUL
{install}"%MP%\midigd.exe" wait "%HWID%" 300>COM1
if errorlevel 1 (echo E0 EXIT install 1>COM1) else (echo E0 EXIT install 0>COM1)
{setupapi_install}echo x>%XL%\P3.ON
goto off

:check
echo E0 PHASE 3>COM1
echo G PHASE 3>COM1
echo G WANT plug>COM1
echo E0 WANT plug midi>COM1
ping -n 21 127.0.0.1>NUL
"%MP%\midigd.exe" wait "%HWID%" {cold_wait}>COM1
"%MP%\midigd.exe" show "%HWID%">COM1
"%MP%\midigd.exe" svc rdcumidi>COM1
{setupapi_cold}"%MP%\midigd.exe" list>COM1
"%MP%\midigd.exe" loop>COM1
"%MP%\midigd.exe" stop>COM1
"%MP%\midigd.exe" power>COM1
"%MP%\midigd.exe" hold 120 "%HWID%">COM1
echo G END>COM1
echo E0 END>COM1

:off
echo E0 POWEROFF>COM1
cscript //nologo C:\E0\E0OFF.VBS
{setupapi_send}"""


# WINUSB control mode (--winusb DIR, DIR the release's bin\NT folder; lane winusb-ctl): WINUSB's usbinst /install
# in place of this project's staging, the real device plugged in phase 2, and no driver of ours anywhere. The
# guest's own clock is written every 30 s while the device is plugged (a stopped clock is the freeze realdev's O1
# found at Windows 2000's own usbaudio install), then the device tree and what midigd.exe sees.
LEGWU = r"""@echo off
rem E0LEG.CMD - the MIDI rig's WINUSB control leg (run_midig.py --winusb), run by E0POLL.CMD with %1 the medium.
setlocal EnableExtensions
set "XC=%~1"
set "XL=C:\E0"
set "MP=%XC%:\PKG"
if exist %XL%\P3.ON goto off
if exist %XL%\P2.ON goto plug
>COM1 echo E0 PHASE 1
>COM1 echo G PHASE 1
echo E0 WANT quiet>COM1
ping -n 61 127.0.0.1>NUL
{setupapi_enable}pushd %XC%:\WINUSB
usbinst.exe /install{options} >%XL%\WINUSB.TXT 2>&1
>COM1 echo E0 EXIT winusb %ERRORLEVEL%
usbinst.exe /status >%XL%\WINUSBS.TXT 2>&1
popd
call :send winusb-out %XL%\WINUSB.TXT
call :send winusb-status %XL%\WINUSBS.TXT
{setupapi_install}echo x>%XL%\P2.ON
goto off

:plug
echo x>%XL%\P3.ON
>COM1 echo E0 PHASE 2
>COM1 echo G PHASE 2
echo E0 WANT quiet>COM1
echo G WANT plug>COM1
echo E0 WANT plug midi>COM1
>COM1 echo E0 EXIT install 0
for %%n in (1 2 3 4 5 6 7 8) do call :tick %%n
"%XC%:\E0CM.EXE" tree >%XL%\TREE.TXT 2>&1
call :send tree-winusb %XL%\TREE.TXT
"%MP%\midigd.exe" list >%XL%\MIDIL.TXT 2>&1
call :send midigd-list %XL%\MIDIL.TXT
"%MP%\midigd.exe" show "USB\VID_0582&PID_0168&MI_00" >%XL%\MIDIS.TXT 2>&1
call :send midigd-show %XL%\MIDIS.TXT
{setupapi_cold}echo G END>COM1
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

SETUPAPI_ENABLE = r"""start "" /wait regedit.exe /s "%XC%:\MIDI-LOG.REG"
echo G SETUPAPI loglevel_exit=%ERRORLEVEL%>COM1
if exist "%SystemRoot%\setupapi.log" move /y "%SystemRoot%\setupapi.log" "%XL%\setupapi-before.log" >NUL
"""

SETUPAPI_SEND = r"""goto :eof

:send
if not exist "%~2" (
    echo E0 LOG-MISSING %1>COM1
    goto :eof
)
echo E0 LOG-BEGIN %1>COM1
type "%~2">COM1
echo.>COM1
echo E0 LOG-END %1>COM1
goto :eof
"""


def setupapi_reg(system):
    # REGEDIT4 also works on a Windows 2000 image without reg.exe.
    value = "0000ffff" if system == "2000" else "0800ffff"
    return ('REGEDIT4\n\n[HKEY_LOCAL_MACHINE\\Software\\Microsoft\\Windows\\CurrentVersion\\Setup]\n'
            '"LogLevel"=dword:' + value + '\n')


def _leg_text(family, manual, system, shape="lone", real=None, winusb=None):
    """The guest batch file: on 98 SE and ME the INF is copied where 98 SE
    looks for it; on 2000 an INF picked by hand is not staged, and the
    device's driver is installed over the INF instead. The installer is
    midiinst.exe on x86 and midiinst64.exe on XP x64. With the umtab shape
    the legacy template waits for the function's own id, and rdcumidm.inf is copied or
    staged after rdcumidi.inf (an INF picked by hand is rdcumidi.inf's
    model, installed on that id). With a real device (real: a REAL_DEVICES
    key) the device's function id replaces the class line, what the class
    line finds and the device tree are shown first, and the INF's model is
    installed by hand on that function; on 2000 with the umtab shape there
    is no install by hand: rdcumidm.inf alone, staged in phase 1, binds
    the function at its first plug (REAL_STAGED)."""
    hwid, extra = SHAPES[shape]
    if family == "9x":
        stage9x = ""
        if extra:
            stage9x = ("copy /y %%MP%%\\%s C:\\MIDIPKG\\%s>NUL\n"
                       "copy /y C:\\MIDIPKG\\%s C:\\WINDOWS\\INF\\%s>NUL\n"
                       "if not exist C:\\WINDOWS\\INF\\%s goto stagefail\n") % ((extra,) * 5)
        return LEG9X.replace("{stage9x}", stage9x).replace("{inf}", extra or "rdcumidi.inf") \
            .replace("{hwid}", hwid)
    if winusb is not None:
        return LEGWU.replace("{options}", (" " + winusb) if winusb else "")
    stage = "" if manual else '"%MP%\\midiinst.exe" stage C:\\MIDIPKG\\rdcumidi.inf>COM1'
    # A real device on 2000: only rdcumidm.inf is staged and the class INF
    # is kept out of the INF folder, since its audio control class line
    # would match the function's compatible id too.
    only_extra = bool(real and system in REAL_STAGED and extra)
    if only_extra:
        stage = ""
    if extra:
        copy = ('copy /y "%%MP%%\\%s" C:\\MIDIPKG\\%s>NUL\n' % (extra, extra))
        stage = copy + (stage + "\n" if stage else "") + \
            ("" if manual else '"%%MP%%\\midiinst.exe" stage C:\\MIDIPKG\\%s>COM1' % extra)
    install = ""
    if manual or (real and not only_extra):
        install = '"%MP%\\' + INSTALLER[system] + \
            '" install C:\\MIDIPKG\\rdcumidi.inf "%HWID%">COM1\n'
    text = LEGNT.replace('set "HWID=' + HWID + '"', 'set "HWID=' + (REAL_HWID[real] if real else hwid) + '"')
    if real:
        install = REAL_PRE + install
    if only_extra:
        text = text.replace('copy /y C:\\MIDIPKG\\rdcumidi.inf %SystemRoot%\\inf\\rdcumidi.inf>NUL\n', '')
        text = re.sub(r"(?m)^copy /y .+$", r"\g<0>\nif errorlevel 1 goto stagefail", text)
        stage = stage.replace("\n", "\nif errorlevel 1 goto stagefail\n")
        stage += "\nif errorlevel 1 goto stagefail"
        text = text.replace("\n:install\n", """
:stagefail
>COM1 echo G STAGE ok=0 err=%ERRORLEVEL% package=rdcumidm.inf
>COM1 echo E0 EXIT install 1
echo E0 END>COM1
goto off

:install
""")
        text = text.replace("{setupapi_install}", r'"%MP%\midigd.exe" binding "%HWID%" >COM1' + "\n{setupapi_install}")
    # The cold guest's initial 20 s pause plus this wait cover a full
    # host cooldown, with time left for enumeration.
    return text.replace("{stage}", stage).replace("{install}", install) \
        .replace("{cold_wait}", "300" if real else "180")


def leg_text(family, manual, system, shape="lone", real=None, winusb=None):
    text = _leg_text(family, manual, system, shape, real, winusb)
    text = text.replace("{setupapi_enable}", SETUPAPI_ENABLE if real else "")
    for phase in ("install", "cold"):
        send = 'call :send setupapi-%s "%%SystemRoot%%\\setupapi.log"\n' % phase
        text = text.replace("{setupapi_" + phase + "}", send if real else "")
    text = text.replace("{setupapi_send}", SETUPAPI_SEND if real else "")
    if winusb is not None:
        return text
    if DRIVERS[shape] != "rdcumidi":
        text = text.replace("rdcumidi", DRIVERS[shape])
    if shape == "ump":
        # The phase-2 provisioning plug creates the driver key. The next
        # cold plug (phase 3) reads the DWORD written here, not an INF edit.
        hwid = SHAPES[shape][0] if family == "9x" else "%HWID%"
        command = ('"%MP%\\midigd.exe" ump "' + hwid + '">COM1\n'
                   'if errorlevel 1 goto off\n')
        text = text.replace("echo x>%XL%\\P3.ON", command + "echo x>%XL%\\P3.ON")
    return text


# ---------------------------------------------------------------- the reading

def make_reading(run_e0, q):
    def asked(fn, *args, **kw):
        """One monitor command, asked again while the port refuses the
        connection: QEMU's monitor takes one client at a time, and the
        screen watcher uses it too. A refused connection ran nothing, so
        asking again does not run a command twice."""
        for left in range(9, -1, -1):
            try:
                return fn(q_port[0], *args, **kw)
            except ConnectionRefusedError:
                if not left:
                    raise
                time.sleep(3)

    def qmp_try(command, arguments=None, allow_error=False):
        return asked(q.qmp, command, arguments, allow_error=allow_error)

    def hmp_try(line):
        return asked(q.hmp, line)

    q_port = [0]

    class MidiReading(run_e0.Reading):
        def __init__(self, a):
            run_e0.Reading.__init__(self, a)
            self.system = a.system
            self.manual = a.manual
            self.shape = getattr(a, "shape", "lone") or "lone"
            self.removed = False
            self.power_mark = None
            self.g_ended = False
            self.model_proc = None
            self.model_port = self.qmp + 3
            q_port[0] = self.qmp
            self.quiet_limit = QUIET
            self.max_boots = 4
            self.device = getattr(a, "device", "model") or "model"
            self.libusb = {"ignored": 0, "other": []}
            self.libusb_stopped = False
            self.last_real_plug = None

        def prepare(self):
            run_e0.Reading.prepare(self)
            fam = self.p["family"]
            name = "E0LEG.BAT" if fam == "9x" else "E0LEG.CMD"
            with open(os.path.join(self.medium, name), "wb") as f:
                f.write(crlf(leg_text(fam, self.manual, self.system, self.shape,
                                      None if self.device == "model" else self.device,
                                      getattr(self.a, "winusb_options", "") if getattr(self.a, "winusb", None) else None)))
            if self.device != "model":
                with open(os.path.join(self.medium, "MIDI-LOG.REG"), "wb") as f:
                    f.write(crlf(setupapi_reg(self.system)))
            if getattr(self.a, "winusb", None):
                shutil.copytree(self.a.winusb, os.path.join(self.medium, "WINUSB"))
            self.note("leg %s%s on %s: controller %s, model %s, model port %d"
                      % (self.system, " (INF picked by hand)" if self.manual else "",
                         self.a.guest, self.a.controller, self.shape, self.model_port))

        def qemu_args(self, tag):
            a = run_e0.Reading.qemu_args(self, tag)
            i = a.index("qemu-xhci,id=xh,p2=4,p3=0")
            a[i] = CONTROLLERS[self.a.controller]
            if self.a.controller == "ehcic":
                a[i + 1:i + 1] = COMPANIONS
            return a

        # -------------------------------------------------- the device

        def start_model(self):
            self.stop_model()
            log = os.path.join(self.dir, "midi.jsonl")
            # One connection's trace: a new model starts a new file, so
            # QEMU's per-connection packet ids in this boot cannot be read
            # as an earlier boot's requests (midicheck.py's power row).
            try:
                os.remove(log)
            except OSError:
                pass
            err = open(os.path.join(self.dir, "mididev.err"), "wb")
            cmd = [sys.executable, "-u", os.path.join(HERE, "mididev.py"),
                   "--port", str(self.model_port), "--log", log, "--shape", self.shape]
            self.model_proc = subprocess.Popen(cmd, stdout=subprocess.DEVNULL, stderr=err,
                                               stdin=subprocess.DEVNULL,
                                               creationflags=CREATE_NO_WINDOW)
            t = time.time()
            while time.time() - t < 15:
                if self.model_proc.poll() is not None:
                    raise RuntimeError("mididev.py exited before it listened")
                if not q.port_free(self.model_port):
                    return
                time.sleep(0.2)
            raise RuntimeError("mididev.py did not listen on port %d" % self.model_port)

        def stop_model(self):
            if self.model_proc is not None and self.model_proc.poll() is None:
                self.model_proc.terminate()
                try:
                    self.model_proc.wait(10)
                except subprocess.TimeoutExpired:
                    self.model_proc.kill()
                    self.model_proc.wait(5)
            self.model_proc = None

        def libusb_count(self):
            """The libusb lines in every boot's QEMU error output so far:
            the ignored line counted, any other kept (record 0017, rule 6)."""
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

        def libusb_watch(self, tag):
            """While the boot that plugged the real device runs: any libusb
            line other than the ignored one stops the reading (the device
            taken away, QEMU ended, no further start)."""
            while self.boots and self.boots[-1] == tag and not self.libusb_stopped:
                c = self.libusb_count()
                if c["other"]:
                    self.libusb_stopped = True
                    self.note("STOP: a libusb line other than the ignored one: %s" % c["other"][0])
                    try:
                        q.qmp(self.qmp, "device_del", {"id": "mididev"}, allow_error=True)
                        time.sleep(3)
                        q.qmp(self.qmp, "quit", allow_error=True)
                    except Exception:
                        pass
                    return
                time.sleep(2)

        def wait_real_plug(self):
            now = time.monotonic()
            ready = now
            if self.last_real_plug is not None and now - self.last_real_plug < REAL_PLUG_INTERVAL:
                ready = self.last_real_plug + REAL_PLUG_INTERVAL + REAL_PLUG_MARGIN
                self.note("real device: wait %.3f seconds before the next plug" % (ready - now))
            last_output, seen = now, 0
            while True:
                if self.proc.poll() is not None or self.libusb_stopped:
                    return False
                lines = q.serial_lines(self.serial, prefix="")
                now = time.monotonic()
                if any(line in ("E0 POWEROFF", "E0 END", "G END") for line in lines[seen:]):
                    self.note("real device: guest ended before the plug")
                    return False
                if len(lines) != seen:
                    last_output, seen = now, len(lines)
                if now - last_output >= self.quiet_limit:
                    raise RuntimeError("guest silent for %d s while waiting for the real device"
                                       % self.quiet_limit)
                if now >= ready:
                    return True
                time.sleep(min(2, ready - now, last_output + self.quiet_limit - now))

        def plug_real(self):
            if not self.wait_real_plug():
                return False
            vid, pid, name = REAL_DEVICES[self.device]
            c = self.libusb_count()
            self.note("before the plug: libusb ignored %d, other %d" % (c["ignored"], len(c["other"])))
            if c["other"]:
                raise RuntimeError("libusb lines before the plug: %s" % c["other"][0])
            tag = self.boots[-1] if self.boots else "x"
            res = q.qmp(self.qmp, "device_add", {"driver": "usb-host", "id": "mididev",
                                                 "bus": "xh.0", "port": "1",
                                                 "vendorid": vid, "productid": pid,
                                                 "pcap": os.path.join(self.dir, "usbhost-%s.pcap" % tag)},
                        allow_error=True)
            if isinstance(res, dict) and "error" in res:
                raise RuntimeError("usb-host device_add refused: %s" % res["error"].get("desc"))
            # Measure from QEMU's reply so the interval covers the attach itself.
            self.last_real_plug = time.monotonic()
            threading.Thread(target=self.libusb_watch, args=(tag,), daemon=True).start()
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
            self.note("plugged %s (%04x:%04x) by usb-host: %s"
                      % (name, vid, pid, text.strip().replace("\r\n", " / ")))
            return True

        def plug(self, what):
            if what != "midi":
                return run_e0.Reading.plug(self, what)
            if self.device != "model":
                if self.plug_real():
                    self.plugged.add(what)
                return
            self.start_model()
            # QEMU's own trace events asked by name or pattern (--trace),
            # written to its error output (qemu-<boot>.err)
            for name in (self.a.trace.split(",") if getattr(self.a, "trace", None) else []):
                qmp_try("trace-event-set-state", {"name": name, "enable": True}, allow_error=True)
            # The chardev is made now, not at power-on: QEMU's socket
            # connects the moment it is added, when the model listens.
            res = qmp_try("chardev-add", {
                "id": "midichr",
                "backend": {"type": "socket", "data": {
                    "addr": {"type": "inet", "data": {
                        "host": "127.0.0.1",
                        "port": str(self.model_port)}},
                    "server": False}}}, allow_error=True)
            if isinstance(res, dict) and "error" in res:
                raise RuntimeError("chardev-add refused: %s" % res["error"].get("desc"))
            # The socket connects in the main loop's next turns; the device
            # is put on the bus once it has.
            time.sleep(2)
            qmp_try("device_add", {"driver": "usb-redir", "id": "mididev",
                                   "bus": "xh.0", "port": "1", "chardev": "midichr"})
            self.plugged.add(what)
            time.sleep(2)
            self.note("plugged MIDI: " + hmp_try("info usb").strip().replace("\r\n", " / "))

        def unplug(self, what):
            if what != "midi":
                return run_e0.Reading.unplug(self, what)
            res = qmp_try("device_del", {"id": "mididev"}, allow_error=True)
            if self.device != "model":
                sent = isinstance(res, dict) and "error" not in res
                t = time.time()
                text = q.hmp(self.qmp, "info usb")
                while time.time() - t < 30 and "Device " in text:
                    time.sleep(1)
                    text = q.hmp(self.qmp, "info usb")
                self.removed = sent and "Device " not in text
                self.plugged.discard(what)
                c = self.libusb_count()
                self.note("unplugged the real device (%s); libusb ignored %d, other %d"
                          % ("confirmed" if self.removed else "not confirmed", c["ignored"], len(c["other"])))
                return
            sent = isinstance(res, dict) and "error" not in res
            # The MIDI device is the only one on this controller, so the
            # host's list of USB devices holds it until the removal.
            t = time.time()
            text = hmp_try("info usb")
            while time.time() - t < 30 and ("Device " in text or "usb-redir" in text.lower()):
                time.sleep(1)
                text = hmp_try("info usb")
            self.removed = sent and "Device " not in text and "usb-redir" not in text.lower()
            if not self.removed:
                self.note("the removal was not confirmed by QEMU: del %s, list %r"
                          % ("accepted" if sent else "refused", text.strip()[:200]))
            qmp_try("chardev-remove", {"id": "midichr"}, allow_error=True)
            self.plugged.discard(what)
            self.note("unplugged MIDI: " + hmp_try("info usb").strip().replace("\r\n", " / "))

        def model_events(self):
            ev = []
            try:
                with open(os.path.join(self.dir, "midi.jsonl"), encoding="utf-8") as f:
                    for line in f:
                        line = line.strip()
                        if line:
                            try:
                                ev.append(json.loads(line))
                            except ValueError:
                                pass
            except OSError:
                pass
            return ev

        def wake(self, tag):
            """A system standby ends when the host sends the wake event; the
            guest's RESUMED line ends this thread."""
            t = time.time()
            path = os.path.join(self.dir, "serial-%s.log" % tag)
            while time.time() - t < 180:
                try:
                    q.qmp(self.qmp, "system_wakeup", allow_error=True)
                except Exception:
                    pass
                if any(l.rstrip().startswith("G RESUMED") for l in raw_lines(path)):
                    return
                time.sleep(5)

        def on_line(self, l, w):
            parts = l.split()
            if l.startswith("E0 WANT plug ") and parts[3] == "midi":
                self.note("guest: " + l)
                self.plug("midi")
                return
            if l.startswith("E0 WANT unplug ") and parts[3] == "midi":
                self.note("guest: " + l)
                self.unplug("midi")
                return
            if l.startswith("E0 WANT wake"):
                self.power_mark = len(self.model_events())
                self.note("guest: %s (model events before the wake: %d)" % (l, self.power_mark))
                threading.Thread(target=self.wake, args=(self.boots[-1],), daemon=True).start()
                return
            run_e0.Reading.on_line(self, l, w)

        def start(self, tag):
            self.stop_model()
            if self.libusb_stopped:
                raise RuntimeError("the reading was stopped by the libusb rule; no further start")
            self.proc = run_e0.Reading.start(self, tag)
            return self.proc

        def finish(self):
            self.stop_model()
            run_e0.Reading.finish(self)

        def texts(self):
            com = []
            for tag in self.boots:
                com += raw_lines(os.path.join(self.dir, "serial-%s.log" % tag))
            host = {"removed": self.removed, "power_mark": self.power_mark}
            if self.device != "model":
                c = self.libusb_count()
                host.update({"device": self.device, "libusb_ignored": c["ignored"],
                             "libusb_other": c["other"], "libusb_stopped": self.libusb_stopped})
            return {"com": com, "model": self.model_events(), "host": host,
                    "ended": any(l.startswith("G END") for l in com), "shape": self.shape}

    return MidiReading


def raw_lines(path):
    try:
        with open(path, "rb") as f:
            text = f.read().decode("latin-1")
    except OSError:
        return []
    return [l.rstrip("\r") for l in text.split("\n") if l.strip()]


# ---------------------------------------------------------------- commands

def report(rows, code):
    for r in rows:
        print("%-4s %-20s %s" % (r["verdict"], r["check"], r["why"][:150]))
    print("exit %d" % code)
    return code


def evaluate(system, manual, t):
    rows = mc.evaluate(system, manual, t)
    if (t.get("host") or {}).get("device"):
        rows = real_rows(rows, t, system)
    return rows, mc.verdict(rows, t.get("ended", False))


def real_rows(rows, t, system=None):
    """A real device in place of the model (--device): what rests on the
    model's own trace or on a loopback is not read; the notes going out,
    the removal as the guest and QEMU saw it, and the host's libusb lines
    are read instead. With no DIN loopback cable nothing comes back."""
    lines = mc._lines(t.get("com", []))
    host = t.get("host") or {}
    cls = [l for l in lines if l.startswith("G DEVICE ") and "Class_01&SubClass_03" in l]
    fn = [l for l in lines if l.startswith("G DEVICE ")]
    mode = t.get("install_mode")
    where = "before the install by hand"
    if mode == MANUFACTURER_STAGE:
        where = "during the automatic install attempt"
    elif mode is None and system in REAL_STAGED and t.get("shape") == "umtab":
        if not mc._last(lines, "G INSTALL ") and mc._last(lines, "G STAGE "):
            where = "during the legacy staged run"
    out = [mc.row("class-line", "NOTREAD",
                  "what the INF's class line USB\\Class_01&SubClass_03&Prot_00 finds with the real device "
                  "plugged, %s: %s; the device's function then: %s"
                  % (where, cls[0] if cls else "no line", fn[1] if len(fn) > 1 else "no line"))]
    if mode == MANUFACTURER_STAGE:
        stage = mc._last(lines, "G STAGE ")
        binding = mc._last(lines, "G BIND ")
        dest = ntpath.basename((stage or "").partition(" dest=")[2].strip()).lower()
        selected = (mc._field(binding, "inf") or "").lower()
        matched = (mc._field(binding, "match") or "").upper()
        hwid = REAL_HWID[host["device"]]
        ok = (mc._field(stage, "ok", int) == 1 and re.fullmatch(r"oem[0-9]+\.inf", dest)
              and selected == dest and matched == hwid)
        out.append(mc.row("manufacturer-bind", "PASS" if ok else "FAIL",
                          "rdcumidm.inf staged as %s, selected %s, matching ID %s"
                          % (dest or "unavailable", selected or "unavailable", matched or "unavailable")))
    for r in rows:
        c = r["check"]
        if c == "loop":
            loop = mc._last(lines, "G LOOP received=")
            done = mc._field(loop, "outputDone", int)
            errs = mc._field(loop, "errors", int)
            out.append(mc.row("loop-out", "PASS" if done == 1 and errs == 0 else "FAIL",
                              "32 notes and a 258-byte SysEx sent to the real device: %s" % loop))
            out.append(mc.row("loop-in", "NOTREAD",
                              "a real device with no DIN loopback cable sends nothing back (%s)"
                              % mc._last(lines, "G LOOP final=")))
        elif c in ("stop-returned", "stop-device-cancel"):
            out.append(mc.row(c, "NOTREAD", "a real device does not hold an OUT transfer as the model "
                              "does; the guest's line: %s" % mc._last(lines, "G STOP reset=")))
        elif c == "power" and r["verdict"] != "NOTREAD":
            out.append(mc.row(c, "NOTREAD", "the boundary and the echo after the resume are the model's; "
                              "the guest's lines: %s; %s" % (mc._last(lines, "G POWER armed="),
                                                            mc._last(lines, "G POWER resumed"))))
        elif c == "remove":
            hold_open = mc._last(lines, "G HOLD opened=")
            hold = mc._last(lines, "G HOLD gone=")
            ms = mc._field(hold, "ms", int)
            ok = bool(host.get("removed") and mc._field(hold_open, "opened", int) == 1
                      and mc._field(hold, "gone", int) == 1 and mc._field(hold, "inclose", int) == 0
                      and mc._field(hold, "outclose", int) == 0
                      and ms is not None and ms < 30000
                      and mc._last(lines, "G HOLD PASS") is not None)
            out.append(mc.row(c, "PASS" if ok else "FAIL",
                              "%s; %s; QEMU removed the device %s" % (hold_open, hold,
                                                                      "yes" if host.get("removed") else "no")))
        else:
            out.append(r)
    other = host.get("libusb_other") or []
    out.append(mc.row("host-libusb", "FAIL" if other or host.get("libusb_stopped") else "PASS",
                      "libusb lines in QEMU's error output: %d of the ignored line, %d other%s"
                      % (host.get("libusb_ignored", 0), len(other), (": " + other[0]) if other else "")))
    return out


def cmd_leg(a):
    if a.standalone and (a.device == "model" or a.winusb):
        print("--standalone needs a real device with the RDC MIDI driver")
        return 4
    if a.device != "model" and not a.winusb:
        a.shape = real_shape(a.system, a.standalone)
        if a.standalone and a.shape != "lone":
            print("--standalone: not on %s; rdcumidm.inf is staged before the first plug "
                  "and binds rdcuaud.sys" % a.system)
    run_e0, q = load_windows(a.windows)
    if a.port is None and os.environ.get("GUESTQ_PORTBASE"):
        a.port = int(os.environ["GUESTQ_PORTBASE"])
    if a.port is None:
        a.port = 49120
    system, manual = SYSTEMS[a.system]
    a.guest = system
    a.manual = manual
    if a.device != "model" and SYSTEMS[a.system][0] in ("98se", "me"):
        print("--device %s: 98 SE has no installer by hand in this rig" % a.device)
        return 4
    need = [a.base, a.package, a.e0cm]
    if a.winusb:
        if a.device == "model" or system not in ("2000", "xp"):
            print("--winusb needs a real device on 2000 or XP")
            return 4
        need += [os.path.join(a.winusb, "usbinst.exe"), os.path.join(a.winusb, "2kxp", "i386", "winusbnt.sys")]
    need += [os.path.join(a.package, f) for f in package_files(system, a.shape)]
    missing = [p for p in need if not os.path.exists(p)]
    if missing:
        print("missing: " + ", ".join(missing))
        return 4
    if system in INSTALLER:
        path = os.path.join(a.package, INSTALLER[system])
        with open(path, "rb") as f:
            machine = pe_machine(f.read(4096))
        want = 0x8664 if system == "xp64" else 0x014c
        if machine != want:
            print("%s is machine %s, not %04x: the installer must be built for the guest"
                  % (path, "none" if machine is None else "%04x" % machine, want))
            return 4
    reading_dir = os.path.join(os.path.abspath(a.run), a.guest)
    if os.path.exists(reading_dir):
        print("--run %s exists already: a reading starts from a new folder" % reading_dir)
        return 4
    os.makedirs(os.path.abspath(a.run), exist_ok=True)
    a.work = a.run
    a.layout = None
    r = make_reading(run_e0, q)(a)
    ended = False
    try:
        r.prepare()
        r.setup_boot()
        ended = r.leg()
    except Exception as e:
        r.note("stopped: %s" % e)
    finally:
        r.finish()
    t = r.texts()
    t["controller"] = a.controller
    if a.device != "model":
        t["install_mode"] = real_install_mode(system, a.winusb)
    rows, verdict = evaluate(a.system, manual, t)
    code = 0 if verdict == "PASS" else (1 if verdict == "FAIL" else 2)
    rec = {}
    p = os.path.join(r.dir, "result.json")
    if os.path.exists(p):
        try:
            with open(p) as f:
                rec = json.load(f)
        except ValueError:
            rec = {}
    rec.update({"rig": "tests/guests/midi/run_midig.py leg", "system": a.system, "device": a.device,
                "manual": manual, "controller": a.controller, "guest": a.guest,
                "shape": a.shape,
                "checks": rows, "ended": t["ended"], "exit": code,
                "host": t["host"], "lines": t["com"], "model": t["model"],
                "package_sha256": {f: sha256(os.path.join(a.package, f))
                                   for f in sorted(os.listdir(a.package))
                                   if os.path.isfile(os.path.join(a.package, f))}})
    if a.device != "model":
        rec["install_mode"] = t["install_mode"]
        rec["start_trace"] = {
            tag: [line for line in raw_lines(os.path.join(r.dir, "debugcon-%s.log" % tag))
                  if line.startswith(DRIVERS[a.shape] + ": ")]
            for tag in r.boots
        }
        rec["setupapi_logs"] = [
            "logs/" + name + ".txt" for name in ("setupapi-install", "setupapi-cold")
            if os.path.isfile(os.path.join(r.dir, "logs", name + ".txt"))
        ]
    with open(p, "w") as f:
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
    t = {"com": rec.get("lines", []), "model": rec.get("model", []),
         "host": rec.get("host", {}), "ended": rec.get("ended", False),
         "controller": rec.get("controller"), "shape": rec.get("shape", "lone"),
         "install_mode": rec.get("install_mode")}
    rows, verdict = evaluate(rec["system"], rec["manual"], t)
    code = 0 if verdict == "PASS" else (1 if verdict == "FAIL" else 2)
    return report(rows, code)


def cmd_selftest(a):
    fails = 0
    cases = (("98se", "9x", False, "lone"), ("2000", "nt", False, "lone"),
             ("xp", "nt", True, "lone"), ("xp64", "nt", True, "lone"),
             ("98se", "9x", False, "umtab"), ("2000", "nt", False, "umtab"),
             ("xp", "nt", True, "umtab")) + tuple(
                 (system, "9x" if system in ("98se", "me") else "nt", SYSTEMS[system][1], shape)
                 for system in ("98se", "me", "2000", "xp") for shape in ("combo", "ump")) + (
                     ("me", "9x", False, "umtab"), ("me", "9x", False, "lone"))
    for system, family, manual, shape in cases:
        text = leg_text(family, manual, system, shape)
        raw = crlf(text)
        name = system + (" manual" if manual else "") + (" " + shape if shape != "lone" else "")
        installer = INSTALLER.get(system)
        checks = [
            ("%s: ASCII and CRLF" % name,
             all(b < 128 for b in raw) and b"\n" not in raw.replace(b"\r\n", b"")),
            ("%s: every goto has its label" % name,
             set(x.lower() for x in re.findall(r"(?im)^\s*goto (\w+)", text)) <=
             set(x.lower() for x in re.findall(r"(?im)^:(\w+)", text))),
            ("%s: install, END and POWEROFF" % name,
             "E0 EXIT install 0" in text and "E0 END" in text and "E0 POWEROFF" in text),
            ("%s: the wait and the checks are run" % name,
             "midigd.exe" in text and " wait " in text and " loop" in text and
             " stop" in text and " power" in text and " hold 120" in text),
            # 98 SE and ME register no service: the INF's Loader9x section
            # writes NTMPDriver and the installation is read from it.
            ("%s: %s" % (name, "no service query (9x registers none)" if family == "9x"
                         else "the NT service is queried"),
             ("svc " not in text) if family == "9x" else ("svc " + DRIVERS[shape] in text)),
            ("%s: every host request is one this rig answers" % name,
             set(re.findall(r"E0 WANT (\w+)", text)) <= {"quiet", "plug", "unplug", "quit", "wake"}),
            ("%s: midigd.exe no longer stages or installs" % name,
             "midigd.exe stage" not in text and "midigd.exe install" not in text),
            # the shape's function: waited for and shown by its own id, and
            # no other id waited for (record 0020, section 9.1)
            ("%s: every wait and show names %s" % (name, SHAPES[shape][0]),
             set(re.findall(r'midigd\.exe" (?:wait|show) "([^"]+)"', text) +
                 re.findall(r'midigd\.exe (?:wait|show) "([^"]+)"', text)) <=
             {SHAPES[shape][0], "%HWID%"} and
             (family == "9x" or 'set "HWID=%s"' % SHAPES[shape][0] in text)),
        ]
        if SHAPES[shape][1]:
            inf = SHAPES[shape][1]
            if family == "9x":
                staged = ("C:\\WINDOWS\\INF\\%s" % inf) in text and \
                    text.index("C:\\WINDOWS\\INF\\%s.inf" % DRIVERS[shape]) < text.index("C:\\WINDOWS\\INF\\%s" % inf)
            elif manual:
                staged = "midiinst.exe\" stage" not in text and ("C:\\MIDIPKG\\%s" % inf) in text
            else:
                staged = (('stage C:\\MIDIPKG\\%s.inf' % DRIVERS[shape]) in text and
                          ('stage C:\\MIDIPKG\\%s' % inf) in text)
            checks.append(("%s: %s copied or staged with the class INF" % (name, inf), staged))
        if installer is None:
            checks.append(("%s: no installer program is run (98 SE copies the INF)" % name,
                           "midiinst" not in text))
        else:
            used = '"%%MP%%\\%s" %s' % (installer, "install" if manual else "stage")
            checks.append(("%s: the installer is %s, run as %s"
                           % (name, installer, used.split()[-1]), used in text))
        checks.append(("%s: package and commands select the expected driver" % name,
                       DRIVERS[shape] + ".sys" in text and DRIVERS[shape] + ".inf" in text and
                       DRIVERS[shape] + ".sys" in package_files(system, shape)))
        if shape == "ump":
            checks.append(("%s: setting written before phase 3 is enabled" % name,
                           text.index('midigd.exe" ump ') < text.index("echo x>%XL%\\P3.ON") and
                           'if errorlevel 1 goto off' in text))
        for what, cond in checks:
            print("%s  %s" % ("PASS" if cond else "FAIL", what))
            if not cond:
                fails += 1

    # On 2000 the real device's leg is umtab whatever --standalone says:
    # rdcumidm.inf staged in phase 1, before the plug of phase 2, and no
    # install by hand after it (REAL_STAGED); XP keeps both choices.
    for standalone in (True, False):
        shape = real_shape("2000", standalone)
        text = leg_text("nt", SYSTEMS["2000"][1], "2000", shape, real="umone")
        plug = text.index("E0 WANT plug midi")
        passed = (shape == "umtab" and
                  -1 < text.find('midiinst.exe" stage C:\\MIDIPKG\\rdcumidm.inf') < plug and
                  text.count('midiinst.exe" stage') == 1 and
                  '%SystemRoot%\\inf\\rdcuaud.inf' not in text and
                  'copy /y "%MP%\\rdcuaud.sys" C:\\MIDIPKG\\rdcuaud.sys' in text and
                  "midiinst.exe\" install" not in text and "rdcumidi" not in text and
                  'svc rdcuaud' in text and 'wait "%HWID%" 300' in text and
                  'rdcumidm.inf' in package_files("2000", shape) and
                  'rdcuaud.sys' in package_files("2000", shape) and
                  real_install_mode("2000", None) == MANUFACTURER_STAGE and
                  "echo E0 END>COM1\ngoto off\n\n:install" in text and
                  text.count("if errorlevel 1 goto stagefail") == 5 and
                  '"%MP%\\midigd.exe" binding "%HWID%" >COM1' in text)
        print("%s  2000 real%s: rdcumidm.inf alone staged before the first plug, rdcuaud.sys, no install by hand"
              % ("PASS" if passed else "FAIL", " --standalone" if standalone else ""))
        fails += not passed
    stage = r"G STAGE ok=1 err=0 dest=C:\WIN NT\inf\oem12.inf"
    binding = r"G BIND inf=OEM12.INF match=usb\vid_0582&pid_0168&mi_00"
    sample = {"shape": "umtab", "host": {"device": "umone"}}
    for description, com, want in (
            ("the selected INF and ID agree", [stage, binding], "PASS"),
            ("the selected INF differs", [stage, binding.replace("OEM12", "OEM2")], "FAIL"),
            ("the matching ID differs", [stage, binding.replace("mi_00", "mi_01")], "FAIL"),
            ("the binding proof is absent", [stage], "FAIL"),
            ("staging failed", ["G STAGE ok=0 err=1"], "FAIL")):
        rows = real_rows([], dict(sample, install_mode=MANUFACTURER_STAGE, com=com), "2000")
        passed = next(r["verdict"] for r in rows if r["check"] == "manufacturer-bind") == want
        print("%s  2000 real: %s" % ("PASS" if passed else "FAIL", description))
        fails += not passed
    legacy = real_rows([], dict(sample, com=["G INSTALL ok=1"]), "2000")
    passed = (all(r["check"] != "manufacturer-bind" for r in legacy) and
              "before the install by hand" in legacy[0]["why"])
    print("%s  2000 real: a legacy manual run keeps its interpretation" % ("PASS" if passed else "FAIL"))
    fails += not passed

    passed = (real_shape("xp", True) == "lone" and real_shape("xp", False) == "umtab" and
              'install C:\\MIDIPKG\\rdcuaud.inf "%HWID%"' in
              leg_text("nt", SYSTEMS["xp"][1], "xp", "umtab", real="umone"))
    print("%s  xp real: lone with --standalone, umtab without, both installed by hand"
          % ("PASS" if passed else "FAIL"))
    fails += not passed

    for system in ("2000", "xp"):
        shape = real_shape(system, True)
        text = leg_text("nt", SYSTEMS[system][1], system, shape, real="umone")
        expected = (
            'regedit.exe /s',
            'set "HWID=USB\\VID_0582&PID_0168&MI_00"',
            ('stage C:\\MIDIPKG\\rdcumidm.inf' if system in REAL_STAGED
             else 'install C:\\MIDIPKG\\rdcumidi.inf "%HWID%"'),
            'call :send setupapi-install "%SystemRoot%\\setupapi.log"',
            'call :send setupapi-cold "%SystemRoot%\\setupapi.log"',
            'E0 LOG-BEGIN %1', 'E0 LOG-END %1',
        )
        passed = (all(token in text for token in expected) and
                  text.index('regedit.exe /s') < text.index('E0 WANT plug midi') and
                  'wait "%HWID%" 300' in text[text.index(':check\n'):] and
                  ("dword:0000ffff" if system == "2000" else "dword:0800ffff") in setupapi_reg(system) and
                  "MIDI-LOG.REG" not in leg_text("nt", SYSTEMS[system][1], system))
        print("%s  %s: %s and cold-plug SetupAPI capture"
              % ("PASS" if passed else "FAIL", system,
                 "staged real bind" if system in REAL_STAGED else "standalone real install"))
        fails += not passed

    def pe(machine):
        data = bytearray(80)
        data[0:2] = b"MZ"
        struct.pack_into("<I", data, 0x3c, 64)
        data[64:68] = b"PE\0\0"
        struct.pack_into("<H", data, 68, machine)
        return bytes(data)

    bad_offset = bytearray(b"MZ" + b"\x00" * 62)
    struct.pack_into("<I", bad_offset, 0x3c, 4096)
    for what, data, want in (
            ("i386", pe(0x014c), 0x014c),
            ("amd64", pe(0x8664), 0x8664),
            ("not a PE image", b"MZ", None),
            ("empty", b"", None),
            ("header beyond the bytes read", bytes(bad_offset), None)):
        got = pe_machine(data)
        print("%s  pe_machine reads the %s machine type" % ("PASS" if got == want else "FAIL", what))
        if got != want:
            fails += 1
    ok = package_files("xp64")
    print("%s  xp64 needs midiinst64.exe and not the x86 midiinst.exe"
          % ("PASS" if "midiinst64.exe" in ok and "midiinst.exe" not in ok else "FAIL"))
    if not ("midiinst64.exe" in ok and "midiinst.exe" not in ok):
        fails += 1
    ok = package_files("98se")
    print("%s  98se needs no installer program"
          % ("PASS" if all(not f.startswith("midiinst") for f in ok) else "FAIL"))
    if not all(not f.startswith("midiinst") for f in ok):
        fails += 1
    definitions = leg_definitions()
    for what, cond in (
            ("definitions: every native system/controller/shape cell",
             sum(r["runnable"] for r in definitions) == 4 * len(CONTROLLERS) * len(SHAPES)),
            ("definitions: all 95 and NT cells blocked on their program driver",
             all(not r["runnable"] and r["blocked_by"] for r in definitions
                 if r["system"] in BLOCKED_SYSTEMS)),
            ("definitions: UMP setting is 1 before the reading plug",
             all(r["before_reading_plug"] == {"RdcUsbMidiUmp": 1}
                 for r in definitions if r["shape"] == "ump"))):
        print("%s  %s" % ("PASS" if cond else "FAIL", what))
        if not cond:
            fails += 1
    # Exercise the real-device path without QEMU or USB hardware, including
    # a boot change: the last plug belongs to the reading, not to a boot.
    from types import SimpleNamespace
    from unittest.mock import Mock, patch

    class FakeReading:
        def __init__(self, args):
            self.qmp = 49190
            self.boots = []
            self.dir = HERE

        def start(self, tag):
            self.boots.append(tag)
            self.serial = "serial-%s.log" % tag
            self.plugged = set()
            return Mock(poll=Mock(return_value=None))

    ns = SimpleNamespace(system="2000", manual=False, device="umone")
    for elapsed, delay, stop, label in (
            (282, 19, None, "wait 19 seconds across boots"),
            (299.999, 1.001, None, "wait 1.001 seconds at 299.999 s"),
            (300, 0, None, "plug now at 300 s"),
            (282, None, "guest", "cancel on guest poweroff"),
            (282, None, "qemu", "cancel on QEMU exit"),
            (282, None, "silence", "cancel on COM1 silence")):
        attach_times = []
        notes = []
        q = SimpleNamespace(hmp=Mock(return_value=""),
                            serial_lines=Mock(return_value=["E0 WANT plug midi"]))
        with patch.object(time, "monotonic", return_value=1000) as now, \
                patch.object(time, "sleep") as sleep, patch.object(threading, "Thread"):
            q.qmp = Mock(side_effect=lambda *args, **kw: attach_times.append(now()) or {})
            r = make_reading(SimpleNamespace(Reading=FakeReading), q)(ns)
            r.note = notes.append
            r.libusb_count = lambda: {"ignored": 0, "other": []}
            r.start("b2")
            r.plug("midi")
            r.start("b3")
            now.return_value = 1000 + elapsed

            def advance(seconds):
                now.return_value += seconds
                if stop == "guest":
                    q.serial_lines.return_value.append("E0 POWEROFF")
                elif stop == "qemu":
                    r.proc.poll.return_value = 0

            sleep.side_effect = advance
            if stop == "silence":
                r.quiet_limit = 4
            error = ""
            try:
                r.plug("midi")
            except RuntimeError as exc:
                error = str(exc)
            if stop:
                cond = (attach_times == [1000] and r.last_real_plug == 1000 and "midi" not in r.plugged
                        and error.startswith("guest silent") == (stop == "silence"))
            else:
                expected = 1000 + elapsed + delay
                waits = [line for line in notes if "seconds before the next plug" in line]
                cond = (attach_times == [1000, expected] and r.last_real_plug == expected
                        and "midi" in r.plugged and not error
                        and waits == (["real device: wait %.3f seconds before the next plug" % delay]
                                      if delay else []))
        print("%s  real device: %s" % ("PASS" if cond else "FAIL", label))
        if not cond:
            fails += 1

    if a.windows:
        run_e0, q = load_windows(a.windows)
        import argparse as ap
        ns = ap.Namespace(guest="2000", work=a.run or HERE, port=49190, qemu="qemu-system-i386",
                          layout=None, base="b", package="p", e0cm="e", system="2000",
                          manual=False, controller="uhci")
        base_qmp, base_hmp = q.qmp, q.hmp
        calls = []
        q.qmp = lambda port, cmd, args=None, **k: calls.append((cmd, args)) or {}
        q.hmp = lambda port, line, **k: calls.append(("hmp", line)) or ""
        try:
            r = make_reading(run_e0, q)(ns)
            r.disk, r.medium = "d.qcow2", "m"
            a1 = r.qemu_args("b2")
            cond = (CONTROLLERS["uhci"] in a1 and
                    sum(1 for x in a1 if x in CONTROLLERS.values()) == 1 and
                    not any(x.startswith("usb-redir") for x in a1) and
                    not any(x.startswith("socket,id=midichr") for x in a1))
            print("%s  leg 2000: the UHCI controller and no device or chardev at power-on"
                  % ("PASS" if cond else "FAIL"))
            if not cond:
                fails += 1
            r.note = lambda t: None
            r.start_model = lambda: None
            calls[:] = []
            r.plug("midi")
            add = [c for c in calls if c[0] == "chardev-add"]
            dev = [c for c in calls if c[0] == "device_add"]
            cond = (len(add) == 1 and
                    add[0][1]["backend"]["data"]["addr"]["data"]["port"] == str(ns.port + 3) and
                    len(dev) == 1 and dev[0][1]["driver"] == "usb-redir" and
                    dev[0][1]["chardev"] == "midichr" and dev[0][1]["bus"] == "xh.0")
            print("%s  leg 2000: a plug adds the model's chardev and usb-redir on it"
                  % ("PASS" if cond else "FAIL"))
            if not cond:
                fails += 1
            refusals = [2]

            def refusing(port, cmd, args=None, **k):
                if refusals[0]:
                    refusals[0] -= 1
                    raise ConnectionRefusedError("one client at a time")
                calls.append((cmd, args))
                return {}
            q.qmp = refusing
            calls[:] = []
            sleep = time.sleep
            time.sleep = lambda t: None
            try:
                r.plug("midi")
            finally:
                time.sleep = sleep
            cond = [c[0] for c in calls][:2] == ["chardev-add", "device_add"] and refusals[0] == 0
            print("%s  leg 2000: a plug asks again while the monitor refuses the connection"
                  % ("PASS" if cond else "FAIL"))
            if not cond:
                fails += 1
        finally:
            q.qmp, q.hmp = base_qmp, base_hmp
    import test_mididev
    import test_midicheck
    fails += test_mididev.main() + test_midicheck.main()
    print("selftest: %d failed" % fails)
    return 1 if fails else 0


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    sub = ap.add_subparsers(dest="cmd", required=True)
    sub.add_parser("definitions", help="list record 0050 legs only; no guest or installed base")
    leg = sub.add_parser("leg", help="one reading in a guest")
    leg.add_argument("--system", required=True, choices=sorted(SYSTEMS))
    leg.add_argument("--base", required=True, help="the installed disk image, only read")
    leg.add_argument("--pkg", dest="package", required=True, help="the shape's driver, INF, midigd.exe and system installer")
    leg.add_argument("--e0cm", required=True, help="E0CM.EXE from an rdc-usb-windows build")
    leg.add_argument("--run", required=True, help="the work folder; <run>/<system> must be new")
    leg.add_argument("--qemu", required=True)
    leg.add_argument("--windows", required=True, help="an rdc-usb-windows checkout")
    leg.add_argument("--controller", choices=sorted(CONTROLLERS), default="uhci")
    leg.add_argument("--winusb", help="WINUSB control mode: the release's bin\\NT folder, installed with usbinst "
                     "/install in place of this project's driver (a real device on 2000 or XP)")
    leg.add_argument("--winusb-options", default="", help="usbinst options after /install (/all, /ehci)")
    leg.add_argument("--port", type=int, help="QMP's port; the model's is this plus 3")
    leg.add_argument("--trace", help="QEMU trace events to enable at the plug, comma-separated names or patterns")
    leg.add_argument("--shape", choices=sorted(SHAPES), default="lone",
                     help="the model's shape (mididev.py): lone, umtab, combo or ump")
    leg.add_argument("--device", choices=["model"] + sorted(REAL_DEVICES), default="model",
                     help="the loopback model (default) or a real device by QEMU's usb-host")
    leg.add_argument("--standalone", action="store_true",
                     help="manually bind rdcumidi.sys to the real function for the F5 probe; not on 2000, "
                     "where the real device's leg stages rdcumidm.inf and binds rdcuaud.sys")
    chk = sub.add_parser("check", help="evaluate a finished reading again")
    chk.add_argument("dir", help="<run>/<system>")
    sel = sub.add_parser("selftest", help="host only: legs, QEMU arguments and the tests")
    sel.add_argument("--windows")
    sel.add_argument("--run")
    a = ap.parse_args()
    if a.cmd == "definitions":
        return cmd_definitions(a)
    if a.cmd == "leg":
        return cmd_leg(a)
    if a.cmd == "check":
        return cmd_check(a)
    return cmd_selftest(a)


if __name__ == "__main__":
    sys.exit(main())
