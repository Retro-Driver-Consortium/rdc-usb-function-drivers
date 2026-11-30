"""The webcam rig: rdcuvdu.sys installed natively on an overlay of an
installed Windows, a real USB Video Class camera passed by QEMU's usb-host
on the guest's EHCI (or UHCI), the guest program vidgd.exe run in phases, and every
check of vidcheck.py read from COM1 and the host's own record (README.md).

  run_vidg.py leg --system 2000|98se|xp --base <image> --pkg <folder>
                  --e0cm <E0CM.EXE> --run <folder> --qemu <exe>
                  --windows <rdc-usb-windows checkout> [--size 160x120]
                  [--frames 3] [--fourcc YUY2] [--device brio] [--controller ehci|uhci] [--port N]
                  [--allow-inbox-uvc]
  run_vidg.py check <run folder>/<system>
  run_vidg.py selftest --windows <rdc-usb-windows checkout>

The boot, the keyboard and screen handling, the E0 poller, the phases and
the overlay are rdc-usb-windows's reading E0 (tests/guests/run_e0.py,
qemuguest.py, screens.py), imported from --windows and only read, as the
MIDI rig at tests/guests/midi does. What is this rig's own: the controller,
the camera's plug, the guest batch file, the libusb watch and the checks.

Design record 0017, section 5.1's rules for a real device: one plug, no
loops, one short capture at the size asked for (the smallest first), and the
host's libusb lines decide: any libusb line other than the exact
IGNORED_LIBUSB line takes the device away, ends QEMU and fails the reading.
"""

import argparse
import json
import os
import re
import sys
import threading
import time

HERE = os.path.dirname(os.path.abspath(__file__))
if HERE not in sys.path:
    sys.path.insert(0, HERE)
import vidcheck as vc  # noqa: E402

# The guest's own EHCI: Windows 2000's usbehci.sys, or on 98 SE (no EHCI
# driver of its own) rdc-usb-windows's rdcuehci.sys from the package. One
# EHCI with no companions by default: the camera is a high speed device.
# --controller uhci puts a full speed UHCI there instead (QEMU rejects the
# high speed camera on it; the leg then reads the rejection). On 98 SE the
# package is unchanged but rdcuehci is not used on UHCI (98 SE's own UHCI driver
# binds it); XP uses its own usbuhci and usbehci.
CONTROLLER = "usb-ehci,id=xh"
CONTROLLERS = {"ehci": CONTROLLER, "uhci": "piix3-usb-uhci,id=xh"}
SYSTEMS = ("98se", "2000", "xp")
REAL_DEVICES = {"brio": (0x046D, 0x094C, "Logitech Brio 100")}
IGNORED_LIBUSB = vc.IGNORED_LIBUSB
QUIET = 900
MAX_FRAMES = 10
# The package: the webcam driver and its INF (rdc-usb-windows's packaging of
# rdc-usb-class-drivers' build), the guest program, and per system its
# installer (2000 and XP: midiinst.exe's SetupCopyOEMInf) or the EHCI driver (98 SE).
PACKAGE = {"2000": ["rdcuvdu.sys", "rdcuvdu.inf", "vidgd.exe", "midiinst.exe"],
           "98se": ["rdcuvdu.sys", "rdcuvdu.inf", "vidgd.exe", "rdcuehci.sys", "rdcuehci.inf"]}
PACKAGE["xp"] = list(PACKAGE["2000"])
CREATE_NO_WINDOW = 0x08000000 if os.name == "nt" else 0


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


CAMERA_BUS = "xh.0"
CAMERA_PORT = "1"
SPEED_MISMATCH = re.compile(
    r'speed mismatch trying to attach usb device ".*" \([^)]* speed\)'
    r' to bus "%s", port "%s" \([^)]* speed\)' % (re.escape(CAMERA_BUS), CAMERA_PORT)
)


def usb_speed_mismatch(directory):
    for name in sorted(os.listdir(directory)):
        if name.startswith("qemu-") and name.endswith(".err"):
            for line in raw_lines(os.path.join(directory, name)):
                if SPEED_MISMATCH.search(line):
                    return "%s: %s" % (name, line)
    return None


def parse_size(text):
    m = re.match(r"^(\d+)x(\d+)$", text or "")
    if not m:
        raise argparse.ArgumentTypeError("WxH, e.g. 160x120")
    return int(m.group(1)), int(m.group(2))


# ---------------------------------------------------------------- the guest's leg

LEG9X = r"""@echo off
rem E0LEG.BAT - the webcam rig's leg on Windows 98 SE, made by
rem tests/guests/video/run_vidg.py and run by rdc-usb-windows's E0POLL.BAT
rem with %1 the medium's drive letter. One phase per start:
rem   1 (no USB controller on the machine) the INFs and images where 98 SE finds them
rem   2 the controller present: on an EHCI its wizard walked from the host and
rem     rdcuehci.sys started (on a UHCI the wait only times out)
rem   3 the camera plugged, rdcuvdu.sys bound, one short capture
set XC=%1
set XL=C:\E0
set MP=%XC%:\PKG
if exist %XL%\P3.ON goto capture
if exist %XL%\P2.ON goto controller
echo E0 PHASE 1>COM1
echo G PHASE 1>COM1
md C:\VIDPKG
copy /y %MP%\*.* C:\VIDPKG>NUL
copy /y C:\VIDPKG\rdcuvdu.sys C:\WINDOWS\SYSTEM32\DRIVERS\rdcuvdu.sys>NUL
copy /y C:\VIDPKG\rdcuehci.sys C:\WINDOWS\SYSTEM32\DRIVERS\rdcuehci.sys>NUL
copy /y C:\VIDPKG\rdcuvdu.inf C:\WINDOWS\INF\rdcuvdu.inf>NUL
copy /y C:\VIDPKG\rdcuehci.inf C:\WINDOWS\INF\rdcuehci.inf>NUL
if not exist C:\WINDOWS\INF\rdcuvdu.inf goto stagefail
if not exist C:\WINDOWS\INF\rdcuehci.inf goto stagefail
echo G STAGE ok=1 err=0 dest=C:\WINDOWS\INF>COM1
echo E0 EXIT install 0>COM1
goto staged
:stagefail
echo G STAGE ok=0 err=1>COM1
echo E0 EXIT install 1>COM1
:staged
echo x>%XL%\P2.ON
goto off

:controller
echo E0 PHASE 2 controller>COM1
echo G PHASE 2>COM1
C:\VIDPKG\vidgd.exe find rdcuehci 420>COM1
if errorlevel 1 goto ehcifail
echo x>%XL%\P3.ON
goto off

:capture
echo E0 PHASE 2 capture>COM1
echo G PHASE 3>COM1
C:\VIDPKG\vidgd.exe find rdcuehci 120>COM1
if errorlevel 1 goto ehcifail
echo G WANT plug>COM1
echo E0 WANT plug brio>COM1
ping -n 11 127.0.0.1>NUL
C:\VIDPKG\vidgd.exe find rdcuvdu 420>COM1
C:\VIDPKG\vidgd.exe show>COM1
C:\VIDPKG\vidgd.exe vfw>COM1
C:\VIDPKG\vidgd.exe ks {w} {h} {frames} >COM1
echo G END>COM1
echo E0 END>COM1
goto off

:ehcifail
echo G EHCI start=failed; Brio plug withheld>COM1
echo E0 END>COM1

:off
echo E0 POWEROFF>COM1
cscript //nologo C:\E0\E0OFF.VBS
"""

LEGNT = r"""@echo off
rem E0LEG.CMD - the webcam rig's leg on Windows 2000 and XP, made by
rem tests/guests/video/run_vidg.py and run by rdc-usb-windows's E0POLL.CMD
rem with %1 the medium's drive letter. One phase per start:
rem   1 rdcuvdu.inf staged (SetupCopyOEMInf by midiinst.exe)
rem   2 the camera plugged, the class match binding rdcuvdu.sys, one short capture
setlocal EnableExtensions
set "XC=%~1"
set "XL=C:\E0"
set "MP=%XC%:\PKG"
if exist %XL%\P2.ON goto capture
echo E0 PHASE 1>COM1
echo G PHASE 1>COM1
{inbox_check}if exist C:\VIDPKG rd /s /q C:\VIDPKG
md C:\VIDPKG
copy /y "%MP%\*.*" C:\VIDPKG>NUL
copy /y C:\VIDPKG\rdcuvdu.sys %SystemRoot%\system32\drivers\rdcuvdu.sys>NUL
"C:\VIDPKG\midiinst.exe" stage C:\VIDPKG\rdcuvdu.inf>COM1
>COM1 echo E0 EXIT install 0
echo x>%XL%\P2.ON
goto off
{inbox_stop}
:capture
echo E0 PHASE 2 capture>COM1
echo G PHASE 2>COM1
echo E0 WANT quiet>COM1
echo G WANT plug>COM1
echo E0 WANT plug brio>COM1
ping -n 11 127.0.0.1>NUL
"C:\VIDPKG\vidgd.exe" find rdcuvdu 420>COM1
"C:\VIDPKG\vidgd.exe" show>COM1
"C:\VIDPKG\vidgd.exe" vfw>COM1
"C:\VIDPKG\vidgd.exe" ks {w} {h} {frames} >COM1
echo G END>COM1
echo E0 END>COM1

:off
echo E0 POWEROFF>COM1
cscript //nologo C:\E0\E0OFF.VBS
"""


XP_INBOX_CHECK = r"""if exist "%SystemRoot%\inf\usbvideo.inf" goto inbox
"""
XP_INBOX_STOP = """
:inbox
>COM1 echo G STAGE ok=0 reason=usbvideo.inf_present
>COM1 echo E0 EXIT install 1
echo E0 END>COM1
goto off
"""


def leg_text(family, size, frames, system=None, allow_inbox_uvc=False, fourcc="YUY2", controller="ehci"):
    w, h = size
    t = LEG9X if family == "9x" else LEGNT
    if family == "9x" and controller == "uhci":
        t = re.sub(r"^.*vidgd.exe find rdcuehci \d+>COM1\nif errorlevel 1 goto ehcifail\n", "", t, flags=re.M)
    if fourcc != "YUY2":
        t = t.replace("ks {w} {h} {frames}", "ks {w} {h} {frames} " + fourcc)
    guard_inbox = system == "xp" and not allow_inbox_uvc
    return (t.replace("{w}", str(w)).replace("{h}", str(h)).replace("{frames}", str(frames))
            .replace("{inbox_check}", XP_INBOX_CHECK if guard_inbox else "")
            .replace("{inbox_stop}", XP_INBOX_STOP if guard_inbox else ""))


# ---------------------------------------------------------------- the reading

def make_reading(run_e0, q):
    class VidReading(run_e0.Reading):
        def __init__(self, a):
            run_e0.Reading.__init__(self, a)
            self.system = a.system
            self.controller = CONTROLLERS[getattr(a, "controller", "ehci")]
            self.size = a.size
            self.frames = a.frames
            self.device = a.device
            self.removed = False
            self.libusb = {"ignored": 0, "other": []}
            self.libusb_stopped = False
            self.usb_speed_mismatch = None
            self.quiet_limit = QUIET
            self.max_boots = 4 if a.system == "98se" else 3

        def prepare(self):
            run_e0.Reading.prepare(self)
            fam = self.p["family"]
            name = "E0LEG.BAT" if fam == "9x" else "E0LEG.CMD"
            with open(os.path.join(self.medium, name), "wb") as f:
                f.write(crlf(leg_text(fam, self.size, self.frames, self.system,
                                      self.a.allow_inbox_uvc, getattr(self.a, "fourcc", "YUY2"),
                                      getattr(self.a, "controller", "ehci"))))
            self.note("leg %s: controller %s, camera %s, size %dx%d, %d frame(s)"
                      % (self.system, self.controller, self.device, self.size[0], self.size[1], self.frames))

        def controller_now(self, tag):
            """On 98 SE the EHCI is left off the machine until the INFs are
            in place (the set-up start and the first phase), so that its
            first Add New Hardware wizard finds rdcuehci.inf; 2000 has its
            own EHCI driver and gets the controller at every start."""
            return not (self.p["family"] == "9x" and tag in ("setup", "b1"))

        def qemu_args(self, tag):
            a = run_e0.Reading.qemu_args(self, tag)
            i = a.index("qemu-xhci,id=xh,p2=4,p3=0")
            if self.controller_now(tag):
                a[i] = self.controller
            else:
                del a[i - 1:i + 1]
            return a

        # -------------------------------------------------- the camera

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

        def libusb_watch(self, tag):
            while self.boots and self.boots[-1] == tag and not self.libusb_stopped:
                c = self.libusb_count()
                if c["other"]:
                    self.libusb_stopped = True
                    self.note("STOP: a libusb line other than the ignored one: %s" % c["other"][0])
                    try:
                        q.qmp(self.qmp, "device_del", {"id": "camera"}, allow_error=True)
                        time.sleep(3)
                        q.qmp(self.qmp, "quit", allow_error=True)
                    except Exception:
                        pass
                    return
                time.sleep(2)

        def plug_args(self, tag):
            vid, pid, _ = REAL_DEVICES[self.device]
            return {"driver": "usb-host", "id": "camera", "bus": CAMERA_BUS, "port": CAMERA_PORT,
                    "vendorid": vid, "productid": pid,
                    "isobufs": 16, "isobsize": 128,
                    "pcap": os.path.join(self.dir, "usbhost-%s.pcap" % tag)}

        def plug(self, what):
            if what != "brio":
                return run_e0.Reading.plug(self, what)
            if what in self.plugged:
                return
            c = self.libusb_count()
            self.note("before the plug: libusb ignored %d, other %d" % (c["ignored"], len(c["other"])))
            if c["other"]:
                raise RuntimeError("libusb lines before the plug: %s" % c["other"][0])
            tag = self.boots[-1] if self.boots else "x"
            args = self.plug_args(tag)
            self.note("Brio usb-host isobufs=%d isobsize=%d" % (args["isobufs"], args["isobsize"]))
            res = q.qmp(self.qmp, "device_add", args, allow_error=True)
            if isinstance(res, dict) and "error" in res:
                desc = res["error"].get("desc") or ""
                if SPEED_MISMATCH.search(desc):
                    self.usb_speed_mismatch = desc
                raise RuntimeError("usb-host device_add refused: %s" % desc)
            self.plugged.add(what)
            threading.Thread(target=self.libusb_watch, args=(tag,), daemon=True).start()
            time.sleep(3)
            self.note("plugged %s by usb-host: %s" % (REAL_DEVICES[self.device][2],
                                                      q.hmp(self.qmp, "info usb").strip().replace("\r\n", " / ")))

        def on_line(self, l, w):
            parts = l.split()
            if l.startswith("E0 WANT plug ") and len(parts) > 3 and parts[3] == "brio":
                self.note("guest: " + l)
                self.plug("brio")
                return
            run_e0.Reading.on_line(self, l, w)

        def start(self, tag):
            if self.libusb_stopped:
                raise RuntimeError("the reading was stopped by the libusb rule; no further start")
            return run_e0.Reading.start(self, tag)

        def copy_dirs_9x(self):
            return [r"C:\VIDPKG"] + run_e0.Reading.copy_dirs_9x(self)

        def texts(self):
            com = []
            for tag in self.boots:
                com += raw_lines(os.path.join(self.dir, "serial-%s.log" % tag))
            c = self.libusb_count()
            host = {"device": self.device, "libusb_ignored": c["ignored"],
                    "libusb_other": c["other"], "libusb_stopped": self.libusb_stopped}
            return {"com": com, "host": host, "ended": any(l.startswith("G END") for l in com)}

    return VidReading


# ---------------------------------------------------------------- commands

def write_pgm(path, pic):
    with open(path, "wb") as f:
        f.write(b"P5\n40 30\n255\n" + pic)


def report(rows, code):
    for r in rows:
        why = r["why"] if r["check"] == "usb-attach" else r["why"][:150]
        print("%-7s %-18s %s" % (r["verdict"], r["check"], why))
    print("exit %d" % code)
    return code


def cmd_leg(a):
    run_e0, q = load_windows(a.windows)
    if a.port is None and os.environ.get("GUESTQ_PORTBASE"):
        a.port = int(os.environ["GUESTQ_PORTBASE"])
    if a.port is None:
        a.port = 49220
    a.guest = a.system
    a.frames = max(1, min(MAX_FRAMES, a.frames))
    need = [a.base, a.package, a.e0cm] + [os.path.join(a.package, f) for f in PACKAGE[a.system]]
    missing = [p for p in need if not os.path.exists(p)]
    if missing:
        print("missing: " + ", ".join(missing))
        return 4
    reading_dir = os.path.join(os.path.abspath(a.run), a.guest)
    if os.path.exists(reading_dir):
        print("--run %s exists already: a reading starts from a new folder" % reading_dir)
        return 4
    os.makedirs(os.path.abspath(a.run), exist_ok=True)
    a.work = a.run
    a.layout = None
    r = make_reading(run_e0, q)(a)
    try:
        r.prepare()
        r.setup_boot()
        r.leg()
    except Exception as e:
        r.note("stopped: %s" % e)
    finally:
        r.finish()
    t = r.texts()
    t["host"]["usb_speed_mismatch"] = r.usb_speed_mismatch or usb_speed_mismatch(r.dir)
    t["host"]["fourcc"] = a.fourcc
    rows = vc.evaluate(a.system, a.size, t, controller=r.controller)
    v = vc.verdict(rows, t["ended"])
    code = 0 if v == "PASS" else (1 if v == "FAIL" else 2)
    pic = vc.luma_picture(vc._lines(t["com"]))
    if pic:
        write_pgm(os.path.join(r.dir, "frame1-luma-40x30.pgm"), pic)
    rec = {"rig": "tests/guests/video/run_vidg.py leg", "system": a.system, "device": a.device,
           "controller": r.controller, "allow_inbox_uvc": a.allow_inbox_uvc,
           "size": "%dx%d" % a.size, "frames": a.frames,
           "checks": rows, "ended": t["ended"], "exit": code, "host": t["host"], "lines": t["com"],
           "package_sha256": {f: sha256(os.path.join(a.package, f)) for f in sorted(os.listdir(a.package))
                              if os.path.isfile(os.path.join(a.package, f))}}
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
    t = {"com": rec.get("lines", []), "host": rec.get("host") or {}, "ended": rec.get("ended", False)}
    if not t["host"].get("usb_speed_mismatch"):
        t["host"]["usb_speed_mismatch"] = usb_speed_mismatch(a.dir)
    rows = vc.evaluate(rec["system"], parse_size(rec["size"]), t,
                       controller=rec.get("controller", CONTROLLER))
    v = vc.verdict(rows, t["ended"])
    return report(rows, 0 if v == "PASS" else (1 if v == "FAIL" else 2))


def cmd_selftest(a):
    fails = 0

    def ok(name, cond):
        nonlocal fails
        print("%s  %s" % ("PASS" if cond else "FAIL", name))
        if not cond:
            fails += 1

    for fam in ("9x", "nt"):
        text = leg_text(fam, (160, 120), 3)
        native = leg_text(fam, (160, 120), 3, fourcc="NV12")
        ok("%s: native format goes before output redirection" % fam,
           native.count("ks 160 120 3 NV12 >COM1") == 1 and
           native.replace("3 NV12 >COM1", "3 >COM1") == text)
        raw = crlf(text)
        ok("%s: ASCII and CRLF" % fam, all(b < 128 for b in raw) and b"\n" not in raw.replace(b"\r\n", b""))
        ok("%s: every goto has its label" % fam,
           set(x.lower() for x in re.findall(r"(?im)^\s*goto (\w+)", text)) <=
           set(x.lower() for x in re.findall(r"(?im)^:(\w+)", text)))
        ok("%s: install, END and POWEROFF" % fam,
           "E0 EXIT install 0" in text and "E0 END" in text and "E0 POWEROFF" in text)
        ok("%s: the capture at the size asked for, once" % fam,
           text.count("vidgd.exe ks 160 120 3 >COM1") +
           text.count('vidgd.exe" ks 160 120 3 >COM1') == 1)
        ok("%s: every host request is one this rig answers" % fam,
           set(re.findall(r"E0 WANT (\w+)", text)) <= {"quiet", "plug"} and "E0 WANT plug brio" in text)
        ok("%s: the camera plugged once" % fam, text.count("E0 WANT plug brio") == 1)
        # run_e0 answers a restart question No only in a start that said
        # E0 PHASE 2: every phase after the install says it.
        later = re.findall(r"(?m)^echo E0 PHASE (\d+)", text)
        ok("%s: the phases after the first say E0 PHASE 2" % fam, later[0] == "1" and all(p == "2" for p in later[1:]))
    ok("9x: the EHCI driver staged and waited for",
       "rdcuehci.inf" in LEG9X and "vidgd.exe find rdcuehci" in LEG9X)
    ok("9x: both EHCI waits stop the leg before it can plug the camera",
       re.findall(r"find rdcuehci (\d+)>COM1\nif errorlevel 1 goto ehcifail", LEG9X) == ["420", "120"]
       and LEG9X.index("find rdcuehci 120") < LEG9X.index("E0 WANT plug")
       and ":ehcifail\necho G EHCI start=failed; Brio plug withheld>COM1\necho E0 END>COM1" in LEG9X)
    uhci = leg_text("9x", (160, 120), 3, controller="uhci")
    ok("9x: the UHCI leg reaches the plug without waiting for the EHCI driver",
       "find rdcuehci" not in uhci and "goto ehcifail" not in uhci and "E0 WANT plug" in uhci)
    ok("nt: the INF staged by SetupCopyOEMInf", "midiinst.exe\" stage C:\\VIDPKG\\rdcuvdu.inf" in LEGNT)
    ok("the 320x240 text differs only in the size",
       leg_text("nt", (320, 240), 3).replace("320 240", "160 120") == leg_text("nt", (160, 120), 3))

    xp = leg_text("nt", (160, 120), 3, "xp")
    ok("XP: inbox UVC stops the leg before staging or plugging",
       0 < xp.find(XP_INBOX_CHECK) < xp.find('midiinst.exe" stage') < xp.find("P2.ON\ngoto")
       and "E0 END" in XP_INBOX_STOP and "goto off" in XP_INBOX_STOP)
    ok("XP: the explicit overlay override bypasses the inbox check",
       leg_text("nt", (160, 120), 3, "xp", True) == leg_text("nt", (160, 120), 3, "2000"))
    warning = ('Warning: speed mismatch trying to attach usb device "USB Camera" (high speed)'
               ' to bus "xh.0", port "1" (full speed)')
    ok("the speed mismatch matches the camera port regardless of product text",
       SPEED_MISMATCH.search(warning)
       and not SPEED_MISMATCH.search(warning.replace('"xh.0"', '"other.0"'))
       and not SPEED_MISMATCH.search(warning.replace('port "1"', 'port "2"')))

    from pathlib import Path
    from tempfile import TemporaryDirectory
    from types import SimpleNamespace
    from unittest.mock import patch

    class HostOnlyReading:
        def __init__(self, options):
            self.a = options
            self.dir = Path(options.run) / options.guest
            self.medium = self.dir
            self.p = {"family": "9x" if options.system == "98se" else "nt"}

        def prepare(self):
            self.dir.mkdir()

        def setup_boot(self):
            pass

        def leg(self):
            pass

        def finish(self):
            pass

        def note(self, text):
            pass

    for system, filename in (("98se", "E0LEG.BAT"), ("2000", "E0LEG.CMD")):
        with TemporaryDirectory() as root:
            package = Path(root, "package")
            package.mkdir()
            for name in PACKAGE[system]:
                (package / name).touch()
            options = argparse.Namespace(system=system, windows=root, port=1, frames=3, size=(160, 120),
                                         base=root, package=package, e0cm=root, run=root, device="brio",
                                         allow_inbox_uvc=False, fourcc="NV12")
            base = SimpleNamespace(Reading=HostOnlyReading)
            reading = Path(root, system)
            with patch(__name__ + ".load_windows", return_value=(base, None)), \
                    patch(__name__ + ".report"), \
                    patch(__name__ + ".vc.evaluate", return_value=[]) as evaluate, \
                    patch(__name__ + ".vc.verdict", return_value="PASS"):
                cls = make_reading(base, None)
                with patch.object(cls, "texts", return_value={"com": [], "host": {}, "ended": False}), \
                        patch(__name__ + ".make_reading", return_value=cls):
                    cmd_leg(options)
                ok("%s: requested FourCC reaches evaluator" % system,
                   evaluate.call_args.args[2]["host"].get("fourcc") == "NV12")
            ok("%s: requested FourCC reaches staged batch and JSON" % system,
               b"ks 160 120 3 NV12 >COM1" in (reading / filename).read_bytes()
               and json.loads((reading / "result.json").read_text())["host"].get("fourcc") == "NV12")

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
                                        e0cm="e", system=system, size=(160, 120), frames=3, device="brio")
                r = make_reading(run_e0, q)(ns)
                r.disk, r.medium = "d.qcow2", "m"
                r.dir = HERE
                notes = []
                r.note = notes.append
                for tag in ("setup", "b1", "b2", "b3"):
                    args = r.qemu_args(tag)
                    has = CONTROLLER in args
                    want = system != "98se" or tag not in ("setup", "b1")
                    ok("%s %s: EHCI %s" % (system, tag, "present" if want else "absent"),
                       has == want and not any("qemu-xhci" in x for x in args) and
                       not any(x.startswith("usb-host") for x in args))
                ru = make_reading(run_e0, q)(argparse.Namespace(**dict(vars(ns), controller="uhci")))
                ru.disk, ru.medium = "d.qcow2", "m"
                uargs = ru.qemu_args("b2")
                ok("%s: --controller uhci puts piix3-usb-uhci,id=xh and no EHCI" % system,
                   CONTROLLERS["uhci"] in uargs and CONTROLLER not in uargs)
                d = r.plug_args("b2")
                ok("%s: the plug is usb-host 046d:094c on the EHCI's port 1 with a pcap" % system,
                   d["driver"] == "usb-host" and d["vendorid"] == 0x046D and d["productid"] == 0x094C
                   and d["bus"] == "xh.0" and d["port"] == "1" and d["pcap"].endswith("usbhost-b2.pcap"))
                calls[:] = []
                r.boots = ["b2"]
                r.libusb_count = lambda: {"ignored": 0, "other": []}
                r.libusb_stopped = True     # the watch thread ends at once
                orig_sleep = time.sleep
                time.sleep = lambda s: None
                try:
                    r.plug("brio")
                finally:
                    time.sleep = orig_sleep
                adds = [c for c in calls if c[0] == "device_add"]
                ok("%s: a plug adds exactly one usb-host device with the Brio buffers" % system,
                   adds == [("device_add", d)] and d["isobufs"] == 16 and d["isobsize"] == 128)
                ok("%s: the plug logs the Brio buffers" % system,
                   "Brio usb-host isobufs=16 isobsize=128" in notes)
                r.plugged.discard("brio")
        finally:
            q.qmp, q.hmp = base_qmp, base_hmp
    import test_vidcheck
    fails += test_vidcheck.main()
    print("selftest: %d failed" % fails)
    return 1 if fails else 0


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    sub = ap.add_subparsers(dest="cmd", required=True)
    leg = sub.add_parser("leg", help="one reading in a guest")
    leg.add_argument("--controller", choices=sorted(CONTROLLERS), default="ehci",
                     help="the guest's controller for the real camera; UHCI is full speed and QEMU rejects the camera on it")
    leg.add_argument("--system", required=True, choices=SYSTEMS)
    leg.add_argument("--allow-inbox-uvc", action="store_true",
                     help="XP only: stage RDC video on the test overlay even if usbvideo.inf is present")
    leg.add_argument("--base", required=True, help="the installed disk image, only read")
    leg.add_argument("--pkg", dest="package", required=True, help="the package folder (README.md)")
    leg.add_argument("--e0cm", required=True, help="E0CM.EXE from an rdc-usb-windows build")
    leg.add_argument("--run", required=True, help="the work folder; <run>/<system> must be new")
    leg.add_argument("--qemu", required=True)
    leg.add_argument("--windows", required=True, help="an rdc-usb-windows checkout")
    leg.add_argument("--size", type=parse_size, default=(160, 120), help="raw frame size, WxH")
    leg.add_argument("--fourcc", choices=sorted(vc.RAW_BITS), default="YUY2")
    leg.add_argument("--frames", type=int, default=3, help="frames read (1 to 10)")
    leg.add_argument("--device", choices=sorted(REAL_DEVICES), default="brio")
    leg.add_argument("--port", type=int, help="QMP's port; VNC's is the next")
    chk = sub.add_parser("check", help="evaluate a finished reading again")
    chk.add_argument("dir", help="<run>/<system>")
    sel = sub.add_parser("selftest", help="host only: legs, QEMU arguments and the checks")
    sel.add_argument("--windows")
    sel.add_argument("--run")
    a = ap.parse_args()
    if a.cmd == "leg":
        if a.allow_inbox_uvc and a.system != "xp":
            leg.error("--allow-inbox-uvc requires --system xp")
        return cmd_leg(a)
    if a.cmd == "check":
        return cmd_check(a)
    return cmd_selftest(a)


if __name__ == "__main__":
    sys.exit(main())
