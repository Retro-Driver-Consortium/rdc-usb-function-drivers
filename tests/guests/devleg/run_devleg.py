"""The device legs: one device of QEMU's on the controller the leg names, read
in a guest of rdc-usb-windows's reading E0 with none of rdc-usb-windows's
drivers installed (README.md). Device and signing cases:

  rndis  Windows' own RNDIS driver bound to QEMU's usb-net by rdcurnds.inf
         (src/class/inf), on XP, XP x64, Vista and 7 (x86): the INF staged,
         the device plugged, the adapter, its DHCP address on QEMU's user-mode
         network and a ping of its gateway read.
  uac1   the test set's USB Audio 1.0 driver rdcuuac1.sys bound to QEMU's
         usb-audio, on 98 SE: the INF staged, the device plugged, the device
         tree and the driver's image read.

  devnode  a named device, its binding and start, then clean removal.

  sign   a throwaway signed package and its unsigned control on x64 Windows.

  run_devleg.py leg --case rndis|uac1|sign|devnode --system <profile>
                    --controller uhci|ohci|ehci --base <image> --pkg <folder>
                    --e0cm <E0CM.EXE> --run <folder> --qemu <exe>
                    --windows <rdc-usb-windows checkout> [--cdrom <iso>] [--port N]
  run_devleg.py check <run folder>/<system>
  run_devleg.py selftest

The boot, the screen handling, the E0 poller, the phases and the overlay are
rdc-usb-windows's reading E0 (tests/guests/run_e0.py, qemuguest.py,
screens.py), imported from --windows and only read, as the audio rig at
tests/guests/audio does. This rig's own: the controller, the device's plug,
the guest's leg and the checks (devcheck.py).
"""

import importlib.util
import argparse
import json
import os
import re
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
if HERE not in sys.path:
    sys.path.insert(0, HERE)
import devcheck as dc  # noqa: E402
sys.path.insert(0, os.path.join(HERE, "..", "signing"))
import rigsign  # noqa: E402
import devnode  # noqa: E402

# The controller as the class rig's NT kind gives it (tests/guests/winwdm/run_clswdm.py, NT_CTL): all on bus
# x1.0; EHCI is ICH9's set, an EHCI with three UHCI companions, a high speed device on the EHCI and a full speed
# one on a companion.
CONTROLLERS = {
    "uhci": ["piix3-usb-uhci,id=x1,addr=0x5"],
    "ohci": ["pci-ohci,id=x1,addr=0x5"],
    "ehci": ["ich9-usb-ehci1,id=x1,addr=1d.7,multifunction=on",
             "ich9-usb-uhci1,masterbus=x1.0,firstport=0,addr=1d.0,multifunction=on",
             "ich9-usb-uhci2,masterbus=x1.0,firstport=2,addr=1d.1,multifunction=on",
             "ich9-usb-uhci3,masterbus=x1.0,firstport=4,addr=1d.2,multifunction=on"],
}
CASES = {"rndis": ("xp", "xp64", "vista", "7"), "uac1": ("98se",), "sign": ("1064pc", "8164", "764", "vista64", "xp64"),
         "devnode": ("2000", "me", "xp", "xp64", "vista", "7", "98se", "1064pc", "8164", "764", "vista64")}
PACKAGE = {"rndis": ["rdcurnds.inf"], "uac1": ["rdcuuac1.inf", "rdcuuac1.sys"], "sign": ["rigtest.cer"], "devnode": []}
XHCI_ARG = "qemu-xhci,id=xh,p2=4,p3=0"
DEVICES = {"net": {"driver": "usb-net", "id": "e0net", "bus": "x1.0", "port": "1", "netdev": "n0"},
           "audio": {"driver": "usb-audio", "id": "e0audio", "bus": "x1.0", "port": "1", "audiodev": "e0snd"}}

# XP x64 as rdc-usb-windows's matrix defines it (tests/guests/matrix/run_matrix.py): its base's machine.
XP64 = dict(name="Windows XP x64", family="nt", layout="dvorak", watch="xp", signing_ignore=True, arch="amd64",
            hw=["-machine", "pc", "-cpu", "qemu64", "-smp", "2", "-accel", "tcg,thread=multi", "-m", "2048",
                "-rtc", "base=localtime"], vga="VGA")

# The x64 profiles follow the Windows matrix's base machines.
SIGN_PROFILES = {"xp64": XP64}
for key, name, elevate in (("vista64", "Windows Vista x64", "alt-c"),
                           ("764", "Windows 7 x64", "alt-y"),
                           ("1064pc", "Windows 10 x64 (i440FX base)", "runbox"),
                           ("8164", "Windows 8.1 x64 (i440FX base)", "winx")):
    SIGN_PROFILES[key] = dict(name=name, family="nt", arch="amd64", watch="nt6",
        layout="qwerty" if key in ("1064pc", "8164") else "dvorak", elevated=elevate,
        hw=["-machine", "pc", "-cpu", "qemu64", "-smp", "2", "-accel", "tcg,thread=multi",
            "-m", "4096" if key in ("1064pc", "8164") else "2048", "-rtc", "base=localtime"], vga="VGA")
    if key in ("vista64", "764"):
        SIGN_PROFILES[key]["boot_menu"] = True


def sign_members(folder):
    """One flat package, with matching unsigned control names; safe CMD names."""
    members = []
    for ext in (".inf", ".sys", ".cat"):
        names = [n for n in os.listdir(folder) if n.lower().endswith(ext)]
        if len(names) != 1 or not re.fullmatch(r"[A-Za-z0-9_.-]+", names[0]):
            raise ValueError("sign package needs one plainly named " + ext)
        members.append(names[0])
    for n in members[:2]:
        if not os.path.isfile(os.path.join(folder, "unsigned", n)):
            raise ValueError("missing unsigned control " + n)
    if any(n.lower().endswith(".cat") for n in os.listdir(os.path.join(folder, "unsigned"))):
        raise ValueError("unsigned control must have no catalog")
    return members


SIGN_UAS_ID = r"USB\VID_46F4&PID_0003"


def sign_leg(inf="rig.inf", image="rig.sys", system="764", uas=False):
    text = r'''@echo off
setlocal EnableExtensions
set "XC=%~1"
set "XL=C:\E0"
if exist %XL%\SIGNDONE.ON goto again
@PNPSTART@
if exist %XL%\SIGN0.ON goto ph1
echo x>%XL%\SIGN0.ON
call :phase0 "%XC%:\PKG\rigtest.cer"
goto off
:ph1
>COM1 echo E0 PHASE 1 signing
if not exist %SystemRoot%\system32\bcdedit.exe goto nobcd
bcdedit /enum {current} >%XL%\BOOTBCD.TXT 2>&1
call :send signing-current %XL%\BOOTBCD.TXT
:nobcd
xcopy /e /i /y "%XC%:\PKG" C:\RIGSIGN >%XL%\COPY.TXT 2>&1
>COM1 echo E0 EXIT signing-copy %ERRORLEVEL%
call :send signing-copy %XL%\COPY.TXT
rem The unsigned control runs first: staging the signed package installs its catalog, which may also validate the
rem unsigned copy of the same image (Authenticode hashes ignore an embedded signature).
if not exist %SystemRoot%\system32\pnputil.exe goto nocontrolstage
>COM1 echo E0 NOTE unsigned-stage begin
pnputil @ADD@ "C:\RIGSIGN\unsigned\@INF@" >%XL%\UNSIGNED.TXT 2>&1
>COM1 echo E0 EXIT unsigned-stage %ERRORLEVEL%
call :send unsigned-stage %XL%\UNSIGNED.TXT
>COM1 echo E0 NOTE unsigned-stage end
:nocontrolstage
call :service unsigned "C:\RIGSIGN\unsigned\@SYS@"
if not exist %SystemRoot%\system32\pnputil.exe goto nostage
pnputil @ADD@ "C:\RIGSIGN\@INF@" >%XL%\SIGNED.TXT 2>&1
set "XSTAGE=%ERRORLEVEL%"
>COM1 echo E0 EXIT signed-stage %XSTAGE%
call :send signed-stage %XL%\SIGNED.TXT
pnputil @LIST@ >%XL%\PUBLISHED.TXT 2>&1
call :send signed-published %XL%\PUBLISHED.TXT
type nul >%XL%\INFNAME.TXT
for %%I in ("%SystemRoot%\inf\oem*.inf") do call :matchinf "%%~fI"
call :send signed-inf-match %XL%\INFNAME.TXT
:nostage
@KERNEL@
:signend
echo x>%XL%\SIGNDONE.ON
>COM1 echo E0 END
goto off
:again
>COM1 echo E0 END already
:off
>COM1 echo E0 POWEROFF
shutdown -s -f -t 0
goto :eof
:service
if not exist "%~2" goto :eof
sc create rig%1 type= kernel start= demand binPath= "%~2" >%XL%\CREATE.TXT 2>&1
set "XRC=%ERRORLEVEL%"
>COM1 echo E0 EXIT %1-create %XRC%
call :send %1-create %XL%\CREATE.TXT
if not "%XRC%"=="0" goto :eof
sc qc rig%1 >%XL%\CONFIG.TXT 2>&1
call :send %1-config %XL%\CONFIG.TXT
sc start rig%1 >%XL%\START.TXT 2>&1
>COM1 echo E0 EXIT %1-start %ERRORLEVEL%
call :send %1-start %XL%\START.TXT
sc stop rig%1 >NUL 2>&1
sc delete rig%1 >NUL 2>&1
goto :eof
:matchinf
fc /b "%~1" "C:\RIGSIGN\@INF@" >NUL 2>&1
if not errorlevel 1 echo %~nx1>>%XL%\INFNAME.TXT
goto :eof
@PNP@
:send
if not exist "%~2" goto :eof
>COM1 echo E0 LOG-BEGIN %1
type "%~2">COM1
echo.>COM1
>COM1 echo E0 LOG-END %1
goto :eof
:phase0
'''
    pnp = r''':pnp
>COM1 echo E0 PHASE 2 signed UAS
set /a XW=0
:pnpwait
%XC%:\E0CM.EXE tree >%XL%\SIGNTREE.TXT 2>&1
set "XTRC=%ERRORLEVEL%"
cscript //nologo %XC%:\DEVQ.VBS "@UASID@" nt %XL%\SIGNTREE.TXT >%XL%\SIGNNODE.TXT 2>&1
if not errorlevel 1 if "%XTRC%"=="0" goto pnpread
if %XW% GEQ 36 goto pnpread
ping -n 6 127.0.0.1 >NUL
set /a XW+=1
goto pnpwait
:pnpread
>COM1 echo E0 EXIT signed-tree %XTRC%
call :send signed-tree %XL%\SIGNTREE.TXT
call :send signed-nodes %XL%\SIGNNODE.TXT
sc qc rdcuas >%XL%\CONFIG.TXT 2>&1
call :send signed-config %XL%\CONFIG.TXT
sc query rdcuas >%XL%\START.TXT 2>&1
>COM1 echo E0 EXIT signed-query %ERRORLEVEL%
call :send signed-service %XL%\START.TXT
fc /b "%SystemRoot%\system32\drivers\rdcuas.sys" "C:\RIGSIGN\rdcuas.sys" >%XL%\IMAGE.TXT 2>&1
>COM1 echo E0 EXIT signed-image %ERRORLEVEL%
call :send signed-image %XL%\IMAGE.TXT
goto signend''' if uas else ""
    reboot = ('if not "%XSTAGE%"=="0" goto signend\n'
              'echo x>%XL%\\SIGNSTAGED.ON\n'
              '>COM1 echo E0 NOTE signed-UAS-reboot\ngoto off')
    return (text.replace("@INF@", inf).replace("@SYS@", image)
            .replace("@KERNEL@", reboot if uas else 'call :service signed "C:\\RIGSIGN\\%s"' % image)
            .replace("@PNPSTART@", r'if exist %XL%\SIGNSTAGED.ON goto pnp' if uas else "")
            .replace("@PNP@", pnp.replace("@UASID@", SIGN_UAS_ID))
            .replace("@ADD@", "/add-driver" if system == "1064pc" else "-a")
            .replace("@LIST@", "/enum-drivers" if system == "1064pc" else "-e")
            + rigsign.PHASE0)


def crlf(text):
    return text.replace("\r\n", "\n").replace("\n", "\r\n").encode("ascii")


# ---------------------------------------------------------------- the guest's legs

NETQ_VBS = r"""' NETQ.VBS - the adapters of USB devices (NIC), the configurations that have an address (CFG) and
' the driver of the device (DRV), one per line, as WMI lists them. Windows XP to 7.
On Error Resume Next
Dim svc, e
Set svc = GetObject("winmgmts:{impersonationLevel=impersonate}!\\.\root\cimv2")
For Each e In svc.ExecQuery("select * from Win32_NetworkAdapter")
    If InStr(1, e.PNPDeviceID & "", "USB\", 1) = 1 Then
        WScript.Echo "NIC|" & e.Name & "|" & e.PNPDeviceID & "|" & e.NetConnectionStatus & "|" & e.MACAddress & "|" & e.ServiceName & "|" & e.Index
    End If
Next
For Each e In svc.ExecQuery("select * from Win32_NetworkAdapterConfiguration where IPEnabled = true")
    WScript.Echo "CFG|" & e.Description & "|" & e.DHCPEnabled & "|" & Join(e.IPAddress, ",") & "|" & Join(e.DefaultIPGateway, ",") & "|" & e.Index
Next
For Each e In svc.ExecQuery("select * from Win32_PnPSignedDriver where DeviceID like 'USB\\VID_0525%'")
    WScript.Echo "DRV|" & e.InfName & "|" & e.DriverProviderName & "|" & e.DriverVersion & "|" & e.DeviceName
Next
"""

LEG_NET = r"""@echo off
rem E0LEG.CMD - the RNDIS leg on Windows XP to 7, made by tests/guests/devleg/run_devleg.py and run by
rem E0POLL.CMD from the medium, %1 the medium's drive letter. One phase, in one start:
rem   rdcurnds.inf staged (XP: into the INF folder; Vista and 7: pnputil -a), usb-net plugged by the host,
rem   the address waited for, the gateway pinged, the device tree and WMI's adapters read, END.
setlocal EnableExtensions
set "XC=%~1"
set "XL=C:\E0"
set "XCM=%XC%:\E0CM.EXE"
if exist %XL%\P2.ON goto again
echo x>%XL%\P2.ON
>COM1 echo E0 PHASE 1 rndis
cscript //nologo %XC%:\E0LIST.VBS os >%XL%\OS.TXT 2>&1
call :send os %XL%\OS.TXT
>COM1 echo E0 WANT quiet
ping -n 31 127.0.0.1 >NUL 2>&1
if not exist C:\RNDIS\NUL md C:\RNDIS
copy /y %XC%:\PKG\rdcurnds.inf C:\RNDIS\rdcurnds.inf >NUL
ver | find " 6." >NUL
if errorlevel 1 goto stagexp
pnputil -a C:\RNDIS\rdcurnds.inf >%XL%\STAGE.TXT 2>&1
set "XRC=%ERRORLEVEL%"
goto staged
:stagexp
copy /y C:\RNDIS\rdcurnds.inf %SystemRoot%\INF\rdcurnds.inf >%XL%\STAGE.TXT 2>&1
set "XRC=%ERRORLEVEL%"
if not exist %SystemRoot%\INF\rdcurnds.inf set "XRC=1"
:staged
>COM1 echo E0 EXIT install %XRC%
call :send stage %XL%\STAGE.TXT
>COM1 echo E0 WANT plug net
set /a XW=0
:wait
ipconfig | find "10.0.2." >NUL 2>&1
if not errorlevel 1 goto have
if %XW% GEQ 420 goto have
ping -n 11 127.0.0.1 >NUL 2>&1
set /a XW+=10
goto wait
:have
>COM1 echo E0 NOTE address wait %XW% s
ping -n 21 127.0.0.1 >NUL 2>&1
ping -n 4 10.0.2.2 >%XL%\PING.TXT 2>&1
>COM1 echo E0 EXIT ping %ERRORLEVEL%
"%XCM%" tree >%XL%\TREE.TXT 2>&1
cscript //nologo %XC%:\NETQ.VBS >%XL%\NETQ.TXT 2>&1
ipconfig /all >%XL%\IPC.TXT 2>&1
call :send tree %XL%\TREE.TXT
call :send netq %XL%\NETQ.TXT
call :send ipconfig %XL%\IPC.TXT
call :send ping %XL%\PING.TXT
>COM1 echo E0 END
goto off
:again
>COM1 echo E0 END already
:off
>COM1 echo E0 POWEROFF
if exist %SystemRoot%\system32\shutdown.exe (
    shutdown -s -f -t 0
) else (
    cscript //nologo C:\E0\E0OFF.VBS
)
goto :eof

:send
if not exist "%~2" (
    >COM1 echo E0 LOG-MISSING %1 %2
    goto :eof
)
>COM1 echo E0 LOG-BEGIN %1
type "%~2">COM1
echo.>COM1
>COM1 echo E0 LOG-END %1
goto :eof
"""

LEG_UAC1 = r"""@echo off
rem E0LEG.BAT - the uac1 leg on Windows 98 SE, made by tests/guests/devleg/run_devleg.py and run by E0POLL.BAT
rem from the medium, %1 the medium's drive letter. One phase a start:
rem   1  the test uac1's INF staged where Windows looks (E0UAC1.BAT stage), then off
rem   2  usb-audio plugged by the host, its wizard answered from the host, the image and the device tree read, END
set XC=%1
set XL=C:\E0
if exist %XL%\P3.ON goto again
if exist %XL%\P2.ON goto ph2
echo x>%XL%\P2.ON
echo E0 PHASE 1 stage>COM1
ver>%XL%\VER.TXT
call %XC%:\E0SEND.BAT ver %XL%\VER.TXT
call %XC%:\E0UAC1.BAT stage
echo E0 EXIT install 0 >COM1
goto off

:ph2
echo x>%XL%\P3.ON
echo E0 PHASE 2 plug>COM1
echo E0 WANT plug audio>COM1
call %XC%:\E0NAP.BAT xxxxxxxxxxxx
call %XC%:\E0UAC1.BAT check
%XC%:\E0CM.EXE tree>%XL%\TREE.TXT
call %XC%:\E0SEND.BAT tree %XL%\TREE.TXT
echo E0 END>COM1
goto off

:again
echo E0 END already>COM1
:off
echo E0 POWEROFF>COM1
rundll32.exe shell32.dll,SHExitWindowsEx 5
"""


def guest_files(case, inf="rig.inf", image="rig.sys", system="764", **kwargs):
    """The guest's leg for the case, by the names E0POLL looks for, and the files it uses."""
    if case == "devnode":
        return devnode.guest_files(system=system, **kwargs)
    if case == "sign":
        uas = kwargs.get("uas", False)
        files = {"E0LEG.CMD": sign_leg(inf, image, system, uas)}
        if uas:
            files["DEVQ.VBS"] = devnode.query_text("rdcuas", "USB Attached SCSI Storage (RDC)")
        return files
    if case == "rndis":
        return {"E0LEG.CMD": LEG_NET, "NETQ.VBS": NETQ_VBS}
    return {"E0LEG.BAT": LEG_UAC1}


# ---------------------------------------------------------------- the reading

def load_windows(path):
    g = os.path.join(os.path.abspath(path), "tests", "guests")
    if not os.path.exists(os.path.join(g, "run_e0.py")):
        raise SystemExit("no tests/guests/run_e0.py in " + path)
    if g not in sys.path:
        sys.path.insert(0, g)
    import run_e0      # noqa: E402
    import qemuguest   # noqa: E402
    return run_e0, qemuguest


def make_reading(run_e0, q):
    for key, profile in SIGN_PROFILES.items():
        run_e0.PROFILES.setdefault(key, profile)

    class Leg(run_e0.Reading):
        def __init__(self, a):
            super().__init__(a)
            self.device_actions = []
            self.reject_unsigned = False
            if self.p.get("boot_menu"):
                path = os.path.join(a.windows, "tests", "guests", "rdcu-nt", "run_rdcu.py")
                keep = list(sys.path)
                try:
                    spec = importlib.util.spec_from_file_location("devleg_rdcu", path)
                    mod = importlib.util.module_from_spec(spec)
                    spec.loader.exec_module(mod)
                finally:
                    sys.path[:] = keep
                self.boot_menu = mod.Reading.boot_menu.__get__(self)

        def wait_desktop(self, proc, minimum, maximum):
            if not self.p.get("boot_menu"):
                return super().wait_desktop(proc, minimum, maximum)
            t = time.time()
            while time.time() - t < maximum:
                if proc.poll() is not None:
                    return False
                if self.boot_menu():
                    continue
                if time.time() - t > minimum and q.settled(self.qmp, os.path.join(self.dir, "g.ppm"), 8):
                    return True
                time.sleep(3)
            return True

        def leg(self):
            if not self.p.get("boot_menu") and self.a.case != "sign":
                return super().leg()
            original = run_e0.screens.Watcher
            reading = self

            class MenuWatcher(original):
                def look(self):
                    if reading.p.get("boot_menu") and reading.boot_menu():
                        return
                    return super().look()

                def looknt6(self, screen):
                    if reading.reject_unsigned and run_e0.screens.nt6_red(screen) >= 100:
                        name = self.keep(screen, "unsigned-refused")
                        q.send_chord(self.port, "esc")
                        self.log("nt6 unsigned question: Escape (%s)" % name)
                        time.sleep(5)
                        return
                    return super().looknt6(screen)

            run_e0.screens.Watcher = MenuWatcher
            try:
                return super().leg()
            finally:
                run_e0.screens.Watcher = original

        def on_line(self, line, watcher):
            if self.a.case == "sign":
                if line == "E0 NOTE unsigned-stage begin":
                    self.reject_unsigned = True
                elif line == "E0 NOTE unsigned-stage end":
                    self.reject_unsigned = False
                elif line == "E0 PHASE 2 signed UAS" and self.a.sign_uas:
                    devices = q.hmp(self.qmp, "info qtree")
                    if 'id "e0uas"' in devices and 'id "e0uasdisk"' in devices:
                        self.device_actions.append("HOST SIGN UAS present")
            return super().on_line(line, watcher)

        def prepare(self):
            super().prepare()
            m = self.medium
            for n in ("E0LEG.CMD", "E0LEG.BAT"):
                p = os.path.join(m, n)
                if os.path.exists(p):
                    os.remove(p)
            kwargs = {}
            if self.a.case == "sign":
                inf, image, _ = sign_members(self.a.package)
                kwargs = dict(inf=inf, image=image, system=self.a.guest, uas=self.a.sign_uas)
            if self.a.case == "devnode":
                kwargs = dict(system=self.a.guest, hwid=self.a.hwid, service=self.a.service,
                              infs=() if self.a.inbox else package_infs(self.a.package),
                              binding=self.a.expect_binding, inbox=self.a.inbox, hid_status=self.a.hid_status)
            files = guest_files(self.a.case, **kwargs)
            for n, text in files.items():
                with open(os.path.join(m, n), "wb") as f:
                    f.write(crlf(text))
            self.note("medium: the %s leg (%s), package %s" % (
                self.a.case, ", ".join(sorted(files)), ", ".join(sorted(os.listdir(self.a.package)))))

        def qemu_args(self, tag):
            a = super().qemu_args(tag)
            i = a.index(XHCI_ARG)
            devs = CONTROLLERS[self.a.controller]
            a[i - 1:i + 1] = ["-device", devs[0]]
            for d in reversed(devs[1:]):
                a[i + 1:i + 1] = ["-device", d]
            a[a.index("-name") + 1] = "dl-%s-%s" % (self.a.case, self.a.guest)
            if self.a.case == "rndis":
                a += ["-netdev", "user,id=n0"]
            if (self.a.sign_uas or
                    self.a.case == "devnode" and devnode.device_args(self.a.device_args)["driver"] == "usb-storage"):
                a += ["-drive", "if=none,id=devstick,format=qcow2,file=" + self.stick]
            if self.a.sign_uas and "E0 NOTE signed-UAS-reboot" in self.all_lines():
                a += ["-device", "usb-uas,id=e0uas,bus=x1.0,port=1",
                      "-device", "scsi-hd,id=e0uasdisk,bus=e0uas.0,scsi-id=0,lun=0,drive=devstick"]
            if self.a.cdrom:
                a += ["-drive", "if=none,id=cd0,media=cdrom,readonly=on,file=" + self.a.cdrom,
                      "-device", "ide-cd,drive=cd0,bus=ide.1,unit=0"]
            return a

        def plug(self, what):
            if what in self.plugged:
                return
            if what == "dev" and self.a.case == "devnode":
                q.qmp(self.qmp, "device_add", devnode.device_args(self.a.device_args))
                self.plugged.add(what)
                self.device_actions.append("HOST DEV plug OK")
                self.note("plugged dev on " + self.a.controller)
                return
            if what == "dev2" and self.a.case == "devnode" and self.a.hid_status:
                q.qmp(self.qmp, "device_add", dict(devnode.HID2))
                self.plugged.add(what)
                self.device_actions.append("HOST DEV2 plug OK")
                self.note("plugged dev2 on " + self.a.controller)
                return
            if what not in DEVICES:
                self.note("unknown device " + what)
                return
            if what == "audio" and self.audio_left_out():
                self.not_plugged.add(what)
                self.note("%s not plugged: %s" % (what, self.audio_left_out()))
                return
            q.qmp(self.qmp, "device_add", dict(DEVICES[what]))
            self.plugged.add(what)
            time.sleep(2)
            self.note("plugged %s on %s: %s" % (what, self.a.controller,
                                                 q.hmp(self.qmp, "info usb").strip().replace("\r\n", " / ")))

        def copy_dirs_9x(self):
            paths = super().copy_dirs_9x()
            return [r"C:\DEVPKG"] + paths if self.a.case == "devnode" else paths

        def unplug(self, what):
            if what != "dev" or self.a.case != "devnode":
                return super().unplug(what)
            if what not in self.plugged:
                self.note("unplug requested without a successful plug")
                return
            q.qmp(self.qmp, "device_del", {"id": "e0dev"})
            end = time.monotonic() + 30
            while time.monotonic() < end:
                devices = q.hmp(self.qmp, "info qtree")
                if devices and 'id "e0dev"' not in devices:
                    self.plugged.remove(what)
                    self.device_actions.append("HOST DEV unplug OK")
                    self.note("unplugged dev")
                    return
                time.sleep(1)
            self.note("QMP did not confirm removal of e0dev")

    return Leg


def check(a):
    d = a.dir
    with open(os.path.join(d, "result.json")) as f:
        rec = json.load(f)
    logs = {}
    ld = os.path.join(d, "logs")
    if os.path.isdir(ld):
        for n in os.listdir(ld):
            if n.endswith(".txt"):
                with open(os.path.join(ld, n), encoding="latin-1") as f:
                    logs[n[:-4]] = f.read()
    lines = rec.get("lines", [])
    case = rec.get("case") or a.case
    options = {k: rec.get(k) for k in ("hwid", "service", "expect_binding")}
    options["system"] = rec.get("guest")
    if case == "devnode":
        if options["system"] not in CASES["devnode"]:
            raise ValueError("devnode reading has an unsupported or missing guest profile: %r" % options["system"])
        if not all(options.values()):
            raise ValueError("devnode reading has no saved expectations")
    # Only the signing case sets sign_uas; the devnode case does not expect it.
    options["sign_uas"] = rec.get("sign_uas", False)
    options["cycle_count"] = rec.get("device_cycle_boots")
    options["hid_status"] = rec.get("hid_status") is True
    items = checks_of(case, logs, lines + rec.get("device_actions", []), options)
    ended = any(l.startswith("E0 END") for l in lines)
    if case != "devnode":
        items.append(("ended", dc.PASS if ended else dc.FAIL if rec.get("boots") else dc.NOTREAD,
                  "the guest said E0 END" if ended else "the guest did not reach E0 END"))
    text = dc.report(items)
    with open(os.path.join(d, "check.txt"), "w") as f:
        f.write(text)
    with open(os.path.join(d, "check.json"), "w") as f:
        json.dump({"case": case, "system": rec.get("guest"), "controller": rec.get("controller"),
                   "items": [dict(zip(("key", "verdict", "detail"), x)) for x in items]}, f, indent=1)
    print(text)
    return reading_verdict(case, options["system"], items, ended)


def reading_verdict(case, system, items, ended):
    # 9x has no NT service state to read for an otherwise complete devnode leg.
    if case == "devnode" and system in ("98se", "me"):
        items = [item for item in items if item[0] != "service-running"]
    return dc.verdict(items, ended)


def leg(a):
    run_e0, q = load_windows(a.windows)
    if a.system not in CASES[a.case]:
        raise SystemExit("the %s case is for %s" % (a.case, ", ".join(CASES[a.case])))
    for n in PACKAGE[a.case]:
        if not os.path.isfile(os.path.join(a.pkg, n)):
            print("missing: %s" % os.path.join(a.pkg, n))
            return 4
    if a.inbox and (a.case != "devnode" or a.system in SIGN_PROFILES):
        raise SystemExit("--inbox requires a 32-bit devnode case")
    if a.sign_uas and (a.case != "sign" or a.controller != "ehci" or a.system == "xp64"):
        raise SystemExit("--sign-uas requires the signing case on EHCI with PnPUtil")
    if a.hid_status and (a.case != "devnode" or a.system != "98se" or a.inbox):
        raise SystemExit("--hid-status requires a 98se devnode case with a package")
    if a.case == "devnode":
        try:
            if a.hid_status:
                hid_status_package(a.pkg)
                if (a.hwid, a.service) != (devnode.HID1_HWID, devnode.HID1_SERVICE):
                    raise ValueError("--hid-status takes --hwid %s and --service %s" % (devnode.HID1_HWID, devnode.HID1_SERVICE))
            devnode.device_args(a.device_args)
            devnode.validate(a.hwid, a.service, a.expect_binding)
            if not a.inbox:
                package_infs(a.pkg)
                storage_bridge(a.pkg, a.system)
            if a.system in SIGN_PROFILES and not os.path.isfile(os.path.join(a.pkg, "rigtest.cer")):
                raise ValueError("x64 devnode package needs rigtest.cer")
        except (ValueError, OSError) as e:
            print(str(e))
            return 4
    if a.case == "sign":
        try:
            inf, image, _ = sign_members(a.pkg)
            if a.sign_uas and (inf.lower(), image.lower()) != ("rdcuas.inf", "rdcuas.sys"):
                raise ValueError("--sign-uas needs an rdcuas package")
        except (OSError, ValueError) as e:
            print(str(e))
            return 4
    for n in (a.base, a.e0cm, a.qemu):
        if not os.path.exists(n):
            print("missing: %s" % n)
            return 4
    if not a.port:
        print("no --port and no GUESTQ_PORTBASE")
        return 4
    run = os.path.abspath(a.run)
    if os.path.exists(os.path.join(run, a.system)):
        print("run folder exists, refusing: %s" % os.path.join(run, a.system))
        return 4
    ns = argparse.Namespace(guest=a.system, base=a.base, package=a.pkg, work=run, e0cm=a.e0cm, port=a.port,
                            qemu=a.qemu, layout=None, cdrom=a.cdrom, uac1=a.pkg if a.case == "uac1" else None,
                            case=a.case, controller=a.controller, windows=a.windows,
                            device_args=a.device_args, hwid=a.hwid, service=a.service,
                            expect_binding=a.expect_binding, inbox=a.inbox, sign_uas=a.sign_uas,
                            hid_status=a.hid_status)
    os.makedirs(os.path.join(run, a.system), exist_ok=True)
    os.rmdir(os.path.join(run, a.system))
    r = make_reading(run_e0, q)(ns)
    r.max_boots = 3
    ok = False
    try:
        r.prepare()
        r.setup_boot()
        ok = r.leg()
    except Exception as e:
        r.note("stopped: %s" % e)
    finally:
        r.finish()
    r.note("reading %s" % ("ended (E0 END seen)" if ok else "did not reach its end"))
    with open(os.path.join(r.dir, "result.json")) as f:
        rec = json.load(f)
    rec.update({"case": a.case, "controller": a.controller})
    if a.sign_uas:
        rec.update(sign_uas=True, device_actions=r.device_actions)
    if a.case == "devnode":
        rec.update({k: getattr(a, k) for k in ("device_args", "hwid", "service", "expect_binding")})
        rec["inbox"] = a.inbox
        rec["hid_status"] = a.hid_status
        rec["device_actions"] = r.device_actions
        rec["device_cycle_boots"] = sum(
            any(dc.DEVNODE_CYCLE.match(line) for line in q.serial_lines(
                os.path.join(r.dir, "serial-%s.log" % tag)))
            for tag in rec["boots"])
    with open(os.path.join(r.dir, "result.json"), "w") as f:
        json.dump(rec, f, indent=1)
    a.dir = r.dir
    return check(a)


# ---------------------------------------------------------------- the host's own test

TREE_NET = """0 | status=0x180200a | problem=0 | ROOT\\ACPI | root
2 | status=0x180200a | problem=0 | USB\\VID_0525&PID_A4A2\\5&1 | USB Ethernet (RNDIS, Windows driver) (RDC)
"""
NETQ = ("NIC|USB Ethernet (RNDIS, Windows driver) (RDC)|USB\\VID_0525&PID_A4A2\\5&1|2|52:54:00:12:34:56|usb_rndisx|7\n"
        "CFG|Other adapter|True|192.168.1.5|192.168.1.1|3\n"
        "CFG|USB Ethernet (RNDIS, Windows driver) (RDC)|True|10.0.2.15|10.0.2.2|7\n"
        "DRV|oem7.inf|Retro Driver Consortium|0.1.0.0|USB Ethernet (RNDIS, Windows driver) (RDC)\n")
PING = ("Pinging 10.0.2.2 with 32 bytes of data:\nReply from 10.0.2.2: bytes=32 time=1ms TTL=255\n"
        "Reply from 10.0.2.2: bytes=32 time=1ms TTL=255\n")
TREE_AUD = """0 | status=0x180200a | problem=0 | ROOT\\ACPI | root
2 | status=0x180200a | problem=0 | USB\\VID_46F4&PID_0002\\5&1 | QEMU USB Audio test (RDC)
3 | status=0x180200a | problem=0 | USB\\VID_46F4&PID_0002&MI_00\\6&1 | USB Audio 1.0 for testing (RDC)
"""


def made(case):
    if case == "devnode":
        return dc.devnode_sample()
    if case == "sign":
        return dc.sign_sample()
    if case == "rndis":
        logs = {"tree": TREE_NET, "netq": NETQ, "ipconfig": "IP Address. . . : 10.0.2.15\n", "ping": PING, "stage": "ok\n"}
        lines = ["E0 BOOT nt", "E0 EXIT install 0", "E0 EXIT ping 0", "E0 END"]
    else:
        logs = {"tree": TREE_AUD}
        lines = ["E0 BOOT 9x", "E0 CHECK audio-uac1-stage PASS", "E0 EXIT install 0 ", "E0 CHECK audio-uac1-file PASS",
                 "E0 END"]
    return logs, lines


def checks_of(case, logs, lines, options=None):
    if case == "devnode":
        if options:
            items = dc.devnode_checks(logs, lines, options["hwid"], options["service"], options["expect_binding"],
                                      nt=options["system"] not in ("98se", "me"),
                                      cycle_count=options.get("cycle_count"))
            if options.get("system") in SIGN_PROFILES:
                items += dc.sign_checks(logs, lines)[:3]
            if options.get("hid_status"):
                items += dc.hid_status_checks(logs, lines, ((devnode.HID1_ID, devnode.HID1_SERVICE + ".sys"),
                                                            (devnode.HID2_ID, devnode.HID2_DRIVER)), devnode.HID_CLASS_SIZE)
            return items
        return dc.devnode_checks(logs, lines)
    if case == "sign":
        return dc.sign_checks(logs, lines, uas=bool(options and options.get("sign_uas")))
    return dc.net_checks(logs, lines) if case == "rndis" else dc.uac1_checks(logs, lines)


def selftest(a):
    failed = []

    def want(ok, what):
        if not ok:
            failed.append(what)

    n = 0
    for case in sorted(CASES):
        logs, lines = made(case)
        base = checks_of(case, logs, lines)
        want(all(x[1] == dc.PASS for x in base), "%s: the made-up reading does not pass: %s" % (case, base))
        n += 1
        # Each log taken away, each line taken away: a check is not PASS.
        for k in sorted(logs):
            if k in ("ipconfig", "signed-setupapi", "unsigned-stage"):
                continue
            if case == "rndis" and k == "stage":
                continue
            l2 = dict(logs)
            del l2[k]
            want(any(x[1] != dc.PASS for x in checks_of(case, l2, lines)), "%s: log %s taken away still passes" % (case, k))
            n += 1
        for i, l in enumerate(lines):
            if case != "devnode" and l in ("E0 BOOT nt", "E0 BOOT 9x", "E0 END", "E0 EXIT unsigned-stage 0"):
                continue
            want(any(x[1] != dc.PASS for x in checks_of(case, logs, lines[:i] + lines[i + 1:])),
                 "%s: line '%s' taken away still passes" % (case, l))
            n += 1
    # Altered copies, each of which a check must call FAIL.
    alt = []
    L, ln = made("rndis")
    direct = dict(L, netq=NETQ.replace("oem7.inf", "RDCURNDS.INF"))
    want(any(k == "bound" and v == dc.PASS for k, v, _ in checks_of("rndis", direct, ln)),
         "rndis: the original INF filename does not pass")
    no_driver = dict(L, netq="\n".join(line for line in NETQ.splitlines() if not line.startswith("DRV|")))
    want(any(k == "bound" and v == dc.NOTREAD for k, v, _ in checks_of("rndis", no_driver, ln)),
         "rndis: the missing driver record is not marked unread")
    n += 2
    alt.append(("rndis: wrong INF filename", "bound", dict(L, netq=NETQ.replace("oem7.inf", "netrndis.inf")), ln))
    alt.append(("rndis: wrong INF provider", "bound", dict(L, netq=NETQ.replace("Retro Driver Consortium", "Microsoft")), ln))
    alt.append(("rndis: driver names another device", "bound",
                dict(L, netq=NETQ.replace("0.1.0.0|USB Ethernet", "0.1.0.0|Other USB Ethernet")), ln))
    alt.append(("rndis: Windows' own name", "bound", dict(L, tree=TREE_NET.replace("(RDC)", "")), ln))
    alt.append(("rndis: code 10", "started", dict(L, tree=TREE_NET.replace("problem=0 | USB", "problem=10 | USB")), ln))
    alt.append(("rndis: no adapter", "nic", dict(L, netq=NETQ.split("\n", 1)[1]), ln))
    alt.append(("rndis: not connected", "connected", dict(L, netq=NETQ.replace("|2|52", "|7|52")), ln))
    alt.append(("rndis: no address", "dhcp", dict(L, netq=NETQ.replace("10.0.2.15", "169.254.1.1")), ln))
    alt.append(("rndis: address on another adapter", "dhcp", dict(L, netq=NETQ.replace("|usb_rndisx|7", "|usb_rndisx|9")), ln))
    alt.append(("rndis: static address", "dhcp", dict(L, netq=NETQ.replace("|True|10.0.2.15", "|False|10.0.2.15")), ln))
    alt.append(("rndis: no reply", "ping", dict(L, ping="Reply from 10.0.2.15: Destination host unreachable.\n"), ln))
    alt.append(("rndis: ping exit 1", "ping", L, [x.replace("EXIT ping 0", "EXIT ping 1") for x in ln]))
    alt.append(("rndis: staging failed", "stage", L, [x.replace("EXIT install 0", "EXIT install 1") for x in ln]))
    L, ln = made("uac1")
    alt.append(("uac1: usbaudio.sys's name", "bound",
                dict(L, tree=TREE_AUD.replace("QEMU USB Audio test (RDC)", "USB Audio Device").replace(
                    "USB Audio 1.0 for testing (RDC)", "USB Audio Device")), ln))
    alt.append(("uac1: problem 10", "started", dict(L, tree=TREE_AUD.replace("problem=0 | USB\\VID_46F4&PID_0002&MI",
                                                                          "problem=10 | USB\\VID_46F4&PID_0002&MI")), ln))
    alt.append(("uac1: no image", "file", L, [x.replace("audio-uac1-file PASS", "audio-uac1-file FAIL") for x in ln]))
    alt.append(("uac1: not staged", "stage", L, [x.replace("uac1-stage PASS", "uac1-stage FAIL") for x in ln]))
    for what, key, lg, li in alt:
        case = what.split(":")[0]
        got = dict((x[0], x[1]) for x in checks_of(case, lg, li)).get(key)
        want(got == dc.FAIL, "%s: %s is %s, not FAIL" % (what, key, got))
        n += 1
    # The guest's files: ASCII, no digit before a redirect on an echo line (CMD would take it as a handle).
    for case in sorted(CASES):
        for name, text in guest_files(case).items():
            try:
                crlf(text)
            except UnicodeEncodeError:
                want(False, "%s is not ASCII" % name)
            for l in text.splitlines():
                if re.match(r"^\s*echo .*\d>COM1", l) and name.endswith(".CMD"):
                    want(False, "%s: a digit before >COM1: %s" % (name, l))
            n += 1
        t = "".join(guest_files(case).values())
        for must in (("E0 PHASE 0", "E0 PHASE 1", "E0 END", "E0 POWEROFF") if case == "sign" else
                     ("E0 EXIT install", "E0 WANT plug", "E0 END", "E0 POWEROFF")):
            want(must in t, "%s leg lacks '%s'" % (case, must))
            n += 1
    # The controllers: one device each, EHCI with its three companions, none the xHCI.
    for c, devs in CONTROLLERS.items():
        want(devs[0].split(",")[0] in ("piix3-usb-uhci", "pci-ohci", "ich9-usb-ehci1") and "id=x1" in devs[0],
             "%s: first device %s" % (c, devs[0]))
        want(len(devs) == (4 if c == "ehci" else 1), "%s: %d devices" % (c, len(devs)))
        n += 2
    for system in CASES["sign"]:
        t = sign_leg(system=system)
        want(("pnputil /add-driver" in t) == (system == "1064pc"), system + ": staging syntax")
        want("call :phase0" in t and t.index("goto off") < t.index(":ph1"), system + ": separate signing start")
        want(t.index('call :service unsigned') < t.index('call :service signed') and t.index('E0 EXIT unsigned-stage') < t.index('E0 EXIT signed-stage'),
             system + ": the unsigned control runs before the signed catalog is staged")
        want(SIGN_PROFILES[system]["arch"] == "amd64", system + ": architecture")
        n += 4
    for system in ("vista64", "764"):
        files = guest_files("sign", "rdcuas.inf", "rdcuas.sys", system, uas=True)
        text = files["E0LEG.CMD"]
        want(text.index("call :service unsigned") < text.index("pnputil -a \"C:\\RIGSIGN\\rdcuas.inf\"")
             < text.index("E0 NOTE signed-UAS-reboot") and "call :service signed" not in text
             and r'if exist %XL%\SIGNSTAGED.ON goto pnp' in text
             and "sc qc rdcuas" in text and "E0 EXIT signed-image" in text
             and "DEVQ.VBS" in files, system + ": demand-start UAS device path")
        n += 1
    for system in ("1064pc", "8164"):
        p = SIGN_PROFILES[system]
        want(p["layout"] == "qwerty" and p["hw"][p["hw"].index("-m")+1] == "4096", system + ": base machine")
        n += 1
    n += dc.sign_selftest(want)
    n += dc.devnode_selftest(want)
    n += devnode_selftest(want)
    n += hid_status_selftest(want)
    print("devleg selftest: %d checks, %d failed" % (n, len(failed)))
    for f in failed:
        print("FAILED: " + f)
    return 1 if failed else 0

def package_infs(folder):
    names = sorted(n for n in os.listdir(folder) if n.lower().endswith('.inf') and os.path.isfile(os.path.join(folder, n)))
    if not names or any(not re.fullmatch(r'[A-Za-z0-9_.-]+', n) for n in names):
        raise ValueError('devnode package needs plainly named flat INFs')
    return names


def hid_status_package(folder):
    """--hid-status: the reader is in the package and the stand-in is not (98 SE has its own HID class)."""
    names = {n.upper() for n in os.listdir(folder)}
    missing = [n for n in devnode.HID_PACKAGE if n not in names]
    if missing:
        raise ValueError("--hid-status needs in the package: " + ", ".join(missing))
    if [n for n in names if n.endswith(".INF")] != ["RDCUHDT.INF"]:
        raise ValueError("--hid-status takes a package of RDCUHDT.INF alone")
    if "HIDCLASS.SYS" in names:
        raise ValueError("--hid-status refuses a package with hidclass.sys: the system's own class is read")


def storage_bridge(folder, system):
    """On 98 SE and ME the storage image's I/O Supervisor side needs its port
    driver bridge (rdcumsio.inf, RDCUMSIO.PDR) for the unit's child devnode;
    a package of the image without it is not the release package."""
    if system not in ("98se", "me"):
        return
    names = {n.lower() for n in os.listdir(folder) if os.path.isfile(os.path.join(folder, n))}
    if "rdcumsc.sys" in names:
        missing = [n for n in ("rdcumsio.inf", "rdcumsio.pdr") if n not in names]
        if missing:
            raise ValueError("98 SE and ME storage package lacks " + ", ".join(missing))


def query_selftest(query, want):
    import subprocess
    import tempfile
    from pathlib import Path

    # Substitute only the WMI connection and inventory for the NT query.
    query, substitutions = re.subn(
        r'^    Set svc = GetObject\([^\n]+\)\n    Set ids = svc.ExecQuery\("select \* from Win32_PnPEntity"\)$',
        '    ids = fixture_inventory(WScript.Arguments(3))', query, flags=re.M)
    assert substitutions == 1
    fixture = Path(HERE, 'query-fixture.vbs').read_text(encoding='ascii')
    first = r'1 | status=8 | problem=0 | USB\VID_0525&PID_A4A2\FIRST | Device (RDC)'
    second = first.replace('FIRST', 'SECOND')
    cases = (('all', second, 0, 2), ('missing', '', 1, 2),
             ('stopped', second.replace('status=8', 'status=0'), 1, 2),
             ('wrong-service', second, 1, 2), ('no-match', second, 1, 0))
    with tempfile.TemporaryDirectory() as d:
        script = Path(d, 'DEVQ.VBS')
        tree = Path(d, 'TREE.TXT')
        script.write_bytes(crlf(query + fixture))
        for mode, row, expected, nodes in cases:
            tree.write_bytes(crlf(first + '\n' + row + '\n'))
            result = subprocess.run(['cscript.exe', '//nologo', str(script), dc.NET_ID, 'nt', str(tree), mode],
                                    capture_output=True, text=True, timeout=30)
            lines = result.stdout.splitlines()
            want(result.returncode == expected and lines[-1:] == ['QUERY|OK']
                 and sum(line.startswith('NODE|') for line in lines) == nodes,
                 'DEVQ.VBS %s: exit %s, output %r, errors %r' %
                 (mode, result.returncode, result.stdout, result.stderr))
    return len(cases)


def hid_query_selftest(query, tree, want):
    """HIDQ.VBS under cscript on a tree file, the registry and the class file's folder given by a table."""
    import subprocess
    import tempfile
    query, n = re.subn(r"shell\.RegRead\(", "fixture_read(", query)
    query, m = re.subn(r'fso\.GetSpecialFolder\(0\) & "[^"]+"', "WScript.Arguments(3)", query)
    assert (n, m) == (2, 1)
    query += r'''Function fixture_read(name)
    fixture_read = ""
    If name = "HKLM\Enum\USB\VID_0627&PID_0001\1\Driver" Then fixture_read = "HID\0001"
    If name = "HKLM\Enum\USB\VID_056A&PID_0000\2\Driver" Then fixture_read = "HID\0002"
    If name = "HKLM\System\CurrentControlSet\Services\Class\HID\0001\NTMPDriver" Then fixture_read = "RDCUHDU.SYS"
    If name = "HKLM\System\CurrentControlSet\Services\Class\HID\0002\NTMPDriver" Then fixture_read = WScript.Arguments(2)
End Function
'''
    lines = tree.splitlines()
    status = "status=00000008 | problem=0 | "

    def off(prefix):
        return tree.replace(status + prefix, status.replace("8", "0") + prefix)
    alone = "\n".join(lines[:3]) + "\n"
    with tempfile.TemporaryDirectory() as d:
        with open(os.path.join(d, "HIDQ.VBS"), "wb") as f:
            f.write(crlf(query))
        with open(os.path.join(d, "CLASS.SYS"), "wb") as f:
            f.write(bytes(23520))

        def run(text, which, driver, image="CLASS.SYS"):
            if text is not None:
                with open(os.path.join(d, "TREE.TXT"), "wb") as f:
                    f.write(crlf(text))
            p = subprocess.run(["cscript.exe", "//nologo", os.path.join(d, "HIDQ.VBS"),
                                os.path.join(d, "NONE.TXT" if text is None else "TREE.TXT"), which, driver,
                                os.path.join(d, image)], capture_output=True, text=True, timeout=60)
            return p.returncode, p.stdout.splitlines()
        for name, text, which, driver, rc in (
                ("ready", tree, "both", "hidusb.sys", 0), ("the wrong driver", tree, "both", "other.sys", 1),
                ("a hex mark in the status", tree.replace("status=0", "status=0x0"), "both", "hidusb.sys", 0),
                ("the first device alone, both wanted", alone, "both", "hidusb.sys", 1),
                ("the first device alone, the first wanted", alone, "first", "hidusb.sys", 0),
                ("the first device with no HID node, the first wanted", "\n".join(lines[:2]) + "\n", "first", "hidusb.sys", 1),
                ("no HID node of the second", "\n".join(lines[:4]) + "\n", "both", "hidusb.sys", 1),
                ("a device not started", off("USB\\VID_056A"), "both", "hidusb.sys", 1),
                ("a HID node not started", off("HID\\VID_056A"), "both", "hidusb.sys", 1),
                ("readiness split over two instances", off("USB\\VID_056A") + "1 | " + status
                 + "USB\\VID_056A&PID_0000\\2 | x\n", "both", "hidusb.sys", 1),
                ("a HID node outside its device", tree.replace("2 | " + status + "HID\\VID_056A",
                                                               "1 | " + status + "HID\\VID_056A"), "both", "hidusb.sys", 1)):
            got, out = run(text, which, driver)
            want(got == rc and out[-2:] == ["CLASS|23520", "QUERY|OK"],
                 "hid-status: the readiness query, %s: exit %s, %s" % (name, got, out[-2:]))
        want(run(None, "both", "x")[0] == 2, "hid-status: the readiness query with no tree")
        got, out = run(tree, "both", "hidusb.sys", "NONE.SYS")
        want(not [l for l in out if l.startswith("CLASS")] and out[-1:] == ["QUERY|OK"],
             "hid-status: the readiness query with no class file")


def hid_status_selftest(check):
    import tempfile
    seen = []

    def want(ok, what):
        seen.append(what)
        check(ok, what)
    files = devnode.guest_files(system="98se", hwid=devnode.HID1_HWID, service="rdcuhdu", hid_status=True)
    bat = files["E0LEG.BAT"]
    order = [bat.find(x) for x in ("E0 WANT plug dev>COM1", "TREE.TXT first ", ":first1\n", "E0 WANT plug dev2>COM1",
                                   "TREE.TXT both ", ":have2\nC:\\DEVPKG\\RDCUHCRD.EXE 5 >%XL%\\HS.TXT\n", "E0SEND.BAT hs ",
                                   ":read2\ncscript //nologo %XC%:\\DEVQ.VBS \"USB\\VID_0627&PID_0001\" 9x %XL%\\TREE.TXT",
                                   "E0SEND.BAT hidq ", "E0SEND.BAT tree ", "E0 WANT unplug dev>COM1")]
    want(-1 not in order and order == sorted(order), "hid-status: the guest's steps in order")
    labels = re.findall(r"^:(\w+)$", bat, re.M)
    # COMMAND.COM reads eight characters of a label.
    want(len(labels) == len({l[:8].lower() for l in labels}) and set(re.findall(r"goto (\w+)", bat)) <= set(labels),
         "hid-status: every label once and every goto to one")
    want("@" not in bat.replace("@echo off", ""), "hid-status: no placeholder left")
    want(bat.count("HIDQ.VBS %XL%\\TREE.TXT first ") == 20 and bat.count("HIDQ.VBS %XL%\\TREE.TXT both ") == 40 and "@" not in files["HIDQ.VBS"],
         "hid-status: the readiness query")
    want("DEVQ.VBS" not in bat.split("E0 WANT plug dev2")[0], "hid-status: no other query before the second plug")
    plain = devnode.guest_files(system="98se")
    want("dev2" not in plain["E0LEG.BAT"] and "RDCUHCRD" not in plain["E0LEG.BAT"] and "HIDQ.VBS" not in plain,
         "hid-status: off by default")
    options = dict(hwid=devnode.HID1_HWID, service="rdcuhdu", expect_binding="(RDC)", system="98se", hid_status=True)

    def result(logs, lines):
        items = checks_of("devnode", logs, lines, options)
        return reading_verdict("devnode", "98se", items, True), {k for k, v, _ in items if v != dc.PASS} - {"service-running"}
    logs, lines = dc.hid_status_sample()
    want(devnode.HID1_HWID in logs["nodes"] and devnode.HID1_HWID not in "HID\\VID_0627&PID_0001\\3",
         "hid-status: the binding query's id leaves the HID node out")
    want(result(logs, lines) == (0, set()), "hid-status: the sample passes")
    tree = logs["tree"]
    usb1, usb2, hid1, hid2 = "USB\\VID_0627", "USB\\VID_056A", "HID\\VID_0627", "HID\\VID_056A"
    moved = [l for l in tree.splitlines() if hid1 in l]
    apart = "\n".join([l for l in tree.splitlines() if hid1 not in l] + [l.replace("2 |", "1 |", 1) for l in moved]) + "\n"
    said = "HS tried direct %d gate %d\nHS absent %d\nHS END\n"
    for name, changed, seen_lines, bad in (
            ("a record answered", dict(logs, hs="HS open direct after=0\nHS answer 1 0 556\nHS END\n"), lines, "no-status-record"),
            ("no reader output", dict(logs, hs=""), lines, "no-status-record"),
            ("a reader cut short", dict(logs, hs="HS tried direct 2 gate 2\n"), lines, "no-status-record"),
            ("absent with no error", dict(logs, hs=said % (0, 0, 0)), lines, "no-status-record"),
            ("access denied on both names", dict(logs, hs=said % (5, 5, 5)), lines, "no-status-record"),
            ("access denied on the link", dict(logs, hs=said % (5, 2, 2)), lines, "no-status-record"),
            ("an absent of another error", dict(logs, hs=said % (2, 2, 5)), lines, "no-status-record"),
            ("a record after an absent", dict(logs, hs=logs["hs"].replace("HS END", "HS answer 1 0 556\nHS END")), lines,
             "no-status-record"),
            ("the second device not started", dict(logs, tree=tree.replace(
                "00000008 | problem=0 | " + usb2, "00000000 | problem=0 | " + usb2)), lines, "two-minidrivers"),
            ("the second device with a problem", dict(logs, tree=tree.replace(
                "problem=0 | " + usb2, "problem=10 | " + usb2)), lines, "two-minidrivers"),
            ("the second device under the first's driver", dict(logs, hidq=logs["hidq"].replace("hidusb", "rdcuhdu")), lines,
             "two-minidrivers"),
            ("the first device under Windows' own driver", dict(logs, hidq=logs["hidq"].replace("rdcuhdu", "hidusb")), lines,
             "two-minidrivers"),
            ("this project's class on the guest", dict(logs, hidq=logs["hidq"].replace("|23520", "|58912")), lines, "system-class"),
            ("a class row with more than the size", dict(logs, hidq=logs["hidq"].replace("|23520", "|23520|0|0|0")), lines,
             "system-class"),
            ("a class row with no size", dict(logs, hidq=logs["hidq"].replace("|23520", "")), lines, "system-class"),
            ("two class files read", dict(logs, hidq="CLASS|23520\n" + logs["hidq"]), lines, "system-class"),
            ("the class file not read", dict(logs, hidq=logs["hidq"].replace("CLASS|23520\n", "")), lines, "system-class"),
            ("two drivers named for one device", dict(logs, hidq="HID|USB\\VID_056A&PID_0000\\2|other.sys\n" + logs["hidq"]), lines,
             "two-minidrivers"),
            ("the second plug not asked for", logs, [l for l in lines if l != "E0 WANT plug dev2"], "two-minidrivers"),
            ("two instances of the first", dict(logs, tree=tree + "1 | status=00000008 | problem=0 | " + usb1 + "&PID_0001\\9 | x\n"),
             lines, "two-minidrivers"),
            ("no driver named", dict(logs, hidq=logs["hidq"].replace("hidusb.sys", "")), lines, "two-minidrivers"),
            ("the second device absent", dict(logs, tree=tree.replace(usb2, "USB\\VID_056B")), lines, "two-minidrivers"),
            ("the query cut short", dict(logs, hidq=logs["hidq"].replace("QUERY|OK\n", "")), lines, "two-minidrivers"),
            ("the second plug not confirmed", logs, [l for l in lines if l != "HOST DEV2 plug OK"], "two-minidrivers"),
            ("no HID node of the first", dict(logs, tree=tree.replace(hid1, "HIX\\VID_0627")), lines, "registered"),
            ("no HID node of the second", dict(logs, tree=tree.replace(hid2, "HIX\\VID_056A")), lines, "registered"),
            ("a HID node outside its device", dict(logs, tree=apart), lines, "registered"),
            ("a HID node not started", dict(logs, tree=tree.replace(
                "00000008 | problem=0 | " + hid1, "00000000 | problem=0 | " + hid1)), lines, "registered")):
        rc, failed = result(changed, seen_lines)
        want(rc != 0 and bad in failed, "hid-status: %s is not a pass" % name)
    rc, failed = result(dict(logs, **{"hs#2": logs["hs"]}), lines)
    want(rc != 0 and "no-status-record" in failed, "hid-status: two readers' outputs are not a pass")
    with tempfile.TemporaryDirectory() as d:
        for names, good in (((), False), (("rdcuhcrd.exe",), False), (("rdcuhcrd.exe", "RDCUHDT.INF"), False),
                            (("rdcuhdu.sys",), True), (("other.inf",), False)):
            for n in names:
                open(os.path.join(d, n), "wb").close()
            try:
                hid_status_package(d)
                got = True
            except ValueError:
                got = False
            want(got == good, "hid-status: a package with %s added" % (names,))
        os.remove(os.path.join(d, "other.inf"))
        open(os.path.join(d, "hidclass.sys"), "wb").close()
        try:
            hid_status_package(d)
            got = True
        except ValueError:
            got = False
        want(not got, "hid-status: a package with hidclass.sys")
    if os.name == "nt":
        hid_query_selftest(files["HIDQ.VBS"], tree, want)
    return len(seen)


def devnode_selftest(want):
    n = 0
    for system in ("me", "2000", "xp"):
        name = "E0LEG.BAT" if system == "me" else "E0LEG.CMD"
        text = devnode.guest_files(system=system, service="USBSTOR", binding="USB Mass Storage Device",
                                   inbox=True)[name]
        want("Using the inbox driver" in text and "xcopy" not in text
             and "pnputil" not in text and " stage >>" not in text
             and (system == "me" or "sc query USBSTOR" in text), system + ": inbox driver path")
        n += 1
    files = devnode.guest_files()
    want(' nt %XL%\\TREE.TXT ' in files["E0LEG.CMD"], "NT passes the tree to the inventory query")
    n += 1
    if sys.platform == "win32":
        n += query_selftest(files["DEVQ.VBS"], want)
    else:
        print("devleg selftest: DEVQ.VBS fixture requires Windows Script Host")
    logs, lines = dc.devnode_sample()
    options = dict(hwid=dc.NET_ID, service="usb_rndisx", expect_binding="(RDC)", system="me")
    items = checks_of("devnode", logs, lines, options)
    want(any(k == "service-running" and v == dc.NOTREAD for k, v, _ in items)
         and reading_verdict("devnode", "me", items, True) == 0
         and reading_verdict("devnode", "xp", items, True) == 2,
         "NT service evidence is inapplicable to the 9x verdict")
    n += 1
    good = devnode.device_args('usb-storage,removable=on,serial=TEST')
    want(good == dict(driver='usb-storage', removable=True, serial='TEST', bus='x1.0', port='1', id='e0dev', drive='devstick'), 'devnode QMP properties')
    want(devnode.device_args('usb-storage,removable=off')['removable'] is False, 'devnode non-removable USB storage')
    n += 2
    for value in ('', 'usb-kbd,bus=x', 'usb-kbd,port=2', 'usb-kbd,id=x', 'usb-kbd,driver=x',
                  'usb-kbd,-device=usb-mouse', 'usb-kbd,x=1,,y=2', 'usb-kbd,x=1 -device usb-mouse',
                  'usb-kbd,x=1,x=2', 'usb-kbd,x=1=2', 'usb-kbd,Bus=x', 'usb-kbd,x="hello"',
                  'usb-storage,removable=maybe'):
        try:
            devnode.device_args(value)
            want(False, 'devnode accepted ' + value)
        except ValueError:
            pass
        n += 1
    for system in CASES['devnode']:
        files = guest_files('devnode', system=system)
        text = ''.join(files.values())
        for value in files.values():
            crlf(value)
        want(('E0 PHASE 0' in text) == (system in SIGN_PROFILES), system + ': devnode phase 0')
        want('E0 WANT plug dev' in text and 'E0 WANT unplug dev' in text, system + ': device cycle')
        want(('pnputil /add-driver' in text) == (system == '1064pc'), system + ': devnode stage syntax')
        want((' stage >>%XL%' in text) == (system in ('2000', 'xp', 'xp64')), system + ': package search path')
        n += 1
        if system in ('98se', 'me'):
            want('E0 PHASE 1 stage' in text and 'E0 PHASE 2 plug' in text, system + ': restart prompt phases')
            want(r'copy /y C:\DEVPKG\rig.inf %windir%\INF\rig.inf' in text, system + ': overwrite existing INF')
            n += 2
        if system in SIGN_PROFILES:
            want(text.index('call :phase0') < text.index('goto off') < text.index('E0 PHASE 1'), system + ': signing cold start')
        n += 3
    from types import SimpleNamespace
    calls = []

    class Base:
        def __init__(self, a):
            self.a, self.p, self.qmp = a, {}, 'socket'
            self.plugged = set()

        def note(self, message):
            pass

    runtime = SimpleNamespace(PROFILES={}, Reading=Base)
    q = SimpleNamespace(qmp=lambda socket, command, args: calls.append((command, args)),
                        hmp=lambda socket, command: 'bus: x1.0')
    reading = make_reading(runtime, q)(SimpleNamespace(case='devnode', device_args='usb-kbd', controller='ohci'))
    reading.plug('dev')
    reading.plug('dev')
    reading.unplug('dev')
    want(calls == [('device_add', dict(driver='usb-kbd', bus='x1.0', port='1', id='e0dev')),
                   ('device_del', {'id': 'e0dev'})] and not reading.plugged
         and reading.device_actions == ['HOST DEV plug OK', 'HOST DEV unplug OK'], 'devnode QMP cycle')
    n += 1
    logs, lines = dc.devnode_sample()
    signing, replies = dc.sign_sample()
    blocks = ('signing-cert', 'signing-bcdedit', 'signing-current')
    logs.update({k: signing[k] for k in blocks})
    lines += ['E0 EXIT signing-cert 0 0']
    options = dict(hwid=dc.NET_ID, service='usb_rndisx', expect_binding='(RDC)', system='764')
    want(all(v == dc.PASS for _, v, _ in checks_of('devnode', logs, lines, options)), 'signed devnode sample')
    n += 1
    for block in blocks:
        changed = dict(logs)
        del changed[block]
        want(any(v != dc.PASS for _, v, _ in checks_of('devnode', changed, lines, options)), 'signed devnode missing ' + block)
        n += 1
    import tempfile
    storage = ("rdcumsc.inf", "RDCUMSC.SYS")
    bridge = ("rdcumsio.inf", "RDCUMSIO.PDR")
    for files, directory, system, ok in ((storage, None, "98se", False),
                                         (storage + bridge[:1], None, "me", False),
                                         (storage + bridge, None, "98se", True),
                                         (storage + bridge[1:], bridge[0], "98se", False),
                                         (storage + bridge[:1], bridge[1], "me", False),
                                         (("rig.inf", "RDCUMSC.SYS"), None, "xp", True),
                                         (("rdcuhid.inf", "rdcuhid.sys"), None, "98se", True)):
        with tempfile.TemporaryDirectory() as d:
            for name in files:
                open(os.path.join(d, name), "w").close()
            if directory:
                os.mkdir(os.path.join(d, directory))
            try:
                storage_bridge(d, system)
                got = True
            except ValueError:
                got = False
        want(got == ok, "%s: storage bridge check of files %s and directory %s" % (system, files, directory))
        n += 1
    # A saved devnode record, as leg() writes it, checks without the signing case's sign_uas.
    for system, expected in (('xp', 0), ('me', 0), ('vista64', 2),
                             ('vista-64', 'devnode reading has an unsupported or missing guest profile: \'vista-64\''),
                             (None, 'devnode reading has an unsupported or missing guest profile: None')):
        logs, lines = dc.devnode_sample()
        with tempfile.TemporaryDirectory() as d:
            os.makedirs(os.path.join(d, 'logs'))
            for k, v in logs.items():
                with open(os.path.join(d, 'logs', k + '.txt'), 'w') as f:
                    f.write(v)
            rec = dict(lines=[l for l in lines if not l.startswith('HOST ')], case='devnode',
                       hwid=dc.NET_ID, service='usb_rndisx', expect_binding='(RDC)', inbox=False,
                       device_actions=[l for l in lines if l.startswith('HOST ')])
            if system is not None:
                rec['guest'] = system
            with open(os.path.join(d, 'result.json'), 'w') as f:
                json.dump(rec, f)
            try:
                got = check(SimpleNamespace(dir=d, case='devnode'))
            except ValueError as e:
                got = str(e)
            if system == 'me':
                # A retry emits only the final tree, so no log gets a variant.
                split_lines = list(rec['lines'])
                split_lines.insert(split_lines.index('E0 EXIT tree-after 0'), 'E0 BOOT 9x')
                for changed in (dict(rec, lines=split_lines), dict(rec, device_cycle_boots=2)):
                    with open(os.path.join(d, 'result.json'), 'w') as f:
                        json.dump(changed, f)
                    retry = check(SimpleNamespace(dir=d, case='devnode'))
                    with open(os.path.join(d, 'check.json')) as f:
                        verdicts = {row['key']: row['verdict'] for row in json.load(f)['items']}
                    want(retry == 2 and all(verdicts[k] == dc.NOTREAD
                                           for k in ('bound', 'started', 'service-running', 'removed')),
                         'saved devnode evidence split across boots is NOT READ')
                    n += 1
                with open(os.path.join(d, 'result.json'), 'w') as f:
                    json.dump(rec, f)
                with open(os.path.join(d, 'logs', 'tree_2.txt'), 'w') as f:
                    f.write(logs['tree'])
                want(check(SimpleNamespace(dir=d, case='devnode')) == 2,
                     'saved devnode evidence with a second tree variant is NOT READ')
                n += 1
        want(got == expected, '%s: saved devnode record checks to %r, expected %r' % (system, got, expected))
        n += 1
    for values in ((None, 'service', '(RDC)'), ('VID_1', None, '(RDC)'), ('VID_1', 'svc&bad', '(RDC)'),
                   ('VID_1', 'service', ''), ('VID_1"', 'service', '(RDC)')):
        try:
            devnode.validate(*values)
            want(False, 'devnode accepted invalid expectations')
        except ValueError:
            pass
        n += 1
    return n


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="cmd", required=True)
    o = sub.add_parser("leg")
    o.add_argument("--case", required=True, choices=sorted(CASES))
    o.add_argument("--system", required=True, choices=sorted({system for systems in CASES.values() for system in systems}))
    o.add_argument("--controller", default="uhci", choices=sorted(CONTROLLERS))
    for n in ("--base", "--pkg", "--e0cm", "--run", "--qemu", "--windows"):
        o.add_argument(n, required=True)
    o.add_argument("--device-args")
    o.add_argument("--hwid")
    o.add_argument("--service")
    o.add_argument("--expect-binding", default="(RDC)")
    o.add_argument("--inbox", action="store_true", help="exercise the system driver without staging INFs")
    o.add_argument("--sign-uas", action="store_true", help="start the signed rdcuas driver through PnP")
    o.add_argument("--hid-status", action="store_true",
                   help="98se devnode: a second HID device under Windows' own minidriver, then the status record's reader")
    o.add_argument("--cdrom")
    o.add_argument("--port", type=int, default=int(os.environ.get("GUESTQ_PORTBASE") or 0) or None)
    c = sub.add_parser("check")
    c.add_argument("dir")
    c.add_argument("--case", choices=sorted(CASES))
    sub.add_parser("selftest")
    a = ap.parse_args()
    if a.cmd == "selftest":
        return selftest(a)
    if a.cmd == "check":
        a.dir = a.dir
        return check(a)
    return leg(a)


if __name__ == "__main__":
    sys.exit(main())
