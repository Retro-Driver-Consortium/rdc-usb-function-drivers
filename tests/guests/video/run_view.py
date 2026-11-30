# Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
"""Read the RDC camera viewer on an E0 guest or check its recorded evidence."""

import argparse
from datetime import datetime, timezone
import hashlib
import inspect
import json
import os
from pathlib import Path
import re
import shutil
import struct
import subprocess
import sys
import tempfile
import threading
import time
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parent))
from camsim_path import candidate_path
import run_vidg as video
import viewcheck
import viewcrash

SPIN_CAPTURE_SECONDS = 27


def capture_shutdown_spin(q, port, run, boot, note):
    """Capture CPU 0 at +60 s and return control to the host cutoff."""
    deadline = time.monotonic() + SPIN_CAPTURE_SECONDS
    stamp = datetime.now(timezone.utc).strftime("%Y%m%dT%H%M%S%fZ")
    prefix = f"spin-{boot}-t60-{stamp}"

    def log(result):
        note(f"{prefix}: {result}")

    def attempt(label, work):
        try:
            if time.monotonic() >= deadline:
                raise TimeoutError("capture deadline expired")
            return work()
        except Exception as exc:
            log(f"{label} failed: {type(exc).__name__}: {exc}")
            return None

    def command(name, arguments=None, limit=4):
        remaining = deadline - time.monotonic()
        if remaining <= 0:
            raise TimeoutError("capture deadline expired")
        return q.qmp(port, name, arguments, timeout=min(limit, remaining))

    def path(suffix):
        return Path(run, f"{prefix}-{suffix}").resolve()

    def dump(suffix, command_name, address=None, size=None):
        destination = path(suffix)
        arguments = {"filename": str(destination)}
        if address is not None:
            arguments.update(val=address, size=size)
        if command_name == "memsave":
            arguments["cpu-index"] = 0
        command(command_name, arguments, limit=12 if command_name == "pmemsave" else 4)
        length = destination.stat().st_size
        if not length or (size is not None and length != size):
            raise ValueError(f"{destination.name} has {length} bytes, expected {size or 'a nonempty file'}")
        location = "" if address is None else f" at 0x{address:08x}"
        log(f"saved {destination.name}{location} ({length} bytes)")

    def registers():
        raw = command("human-monitor-command", {"command-line": "info registers", "cpu-index": 0})
        if not raw or not isinstance(raw, str):
            raise ValueError("empty or invalid info registers response")
        path("regs.txt").write_text(raw, encoding="ascii", errors="replace")
        if not re.search(r"\bCR3=[0-9a-f]+", raw, re.I):
            raise ValueError("info registers response lacks x86 CR3")
        log("saved registers: " + q.cpu_summary(raw))
        return raw

    def fields(pattern, raw):
        match = re.search(pattern, raw, re.I | re.M)
        if match is None:
            raise ValueError(f"register fields absent: {pattern}")
        return [int(value, 16) for value in match.groups()]

    def save_range(raw, name):
        if name == "gdt":
            address, limit = fields(r"^GDT\s*=[ \t]*([0-9a-f]+)[ \t]+([0-9a-f]+)", raw)
            size = limit + 1
        elif name == "ldt":
            selector, address, limit = fields(
                r"^LDT\s*=[ \t]*([0-9a-f]+)[ \t]+([0-9a-f]+)[ \t]+([0-9a-f]+)", raw)
            if not selector & 0xfff8:
                log("ldt skipped: LDTR is null")
                return
            size = limit + 1
        else:
            seg, pointer = ("CS", "EIP") if name == "code" else ("SS", "ESP")
            base, flags = fields(
                rf"^{seg}\s*=[ \t]*[0-9a-f]+[ \t]+([0-9a-f]+)[ \t]+[0-9a-f]+[ \t]+([0-9a-f]+)", raw)
            offset, = fields(rf"\b{pointer}=([0-9a-f]+)", raw)
            if name == "stack" and not flags & (1 << 22):
                offset &= 0xffff  # The SS descriptor D/B bit selects SP or ESP.
            linear = (base + offset) & 0xffffffff
            size = 4096
            address = min(max(0, linear - size // 2), 0x100000000 - size)
        dump(name + ".bin", "memsave", address, size)

    def collect():
        # The caller is about to stop QEMU. Freeze this sample across the dumps.
        attempt("QMP stop", lambda: command("stop"))
        raw = attempt("info registers", registers)
        if raw is not None:
            for name in ("gdt", "ldt", "code", "stack"):
                attempt(name, lambda: save_range(raw, name))
        attempt("screen", lambda: dump("screen.ppm", "screendump"))
        attempt("physical memory", lambda: dump("phys-low16m.bin", "pmemsave", 0, 16 * 1024 * 1024))

    worker = threading.Thread(target=collect, daemon=True)
    try:
        worker.start()
        worker.join(max(0, deadline - time.monotonic()))
        if worker.is_alive():
            log(f"capture timed out after {SPIN_CAPTURE_SECONDS:g} s; in-flight file may be incomplete")
    except RuntimeError as exc:
        log(f"capture worker failed: {exc}")


OLD = ("98se", "me")
SYSTEMS = (*OLD, "2000", "xp", "95")
MODE_2000 = ("rdc", "inbox")
SP3_CONTROLLER = "usb-ehci,id=xh,addr=0xa"
SP3_HW = ["-machine", "pc,acpi=off", "-cpu", "pentium3,-apic", "-m", "512",
          "-rtc", "base=localtime"]
SP3_STARTS = 16
SETUP_POWEROFF_RESET = "setup power-off reset"
COLD_START_HOST_QUIT = "cold-start host quit"
SAFE_POWEROFF_SCREEN_KEY = "safe_poweroff_screen"
SP3_PHASE1_BOOT = re.compile(r"b1(?:-start[0-9]+)?")
# First hardware ID of the standalone QEMU EHCI function.
SP3_EHCI_ID = r"PCI\VEN_8086&DEV_24CD&SUBSYS_11001AF4&REV_10"
RIG = Path(__file__).resolve().parent
BIG_MODEL = RIG / "camsim_big.py"
CANDIDATE_MODEL = candidate_path(__file__)
DEFAULT_MODEL = CANDIDATE_MODEL if CANDIDATE_MODEL.is_file() else RIG.parent / "UVCSIM.PY"
PICTURES = ("REF.BMP", "REF.JPG")
APP = ("RDCUCAM.EXE", *PICTURES)
DRIVER = ("rdcuvdu.sys", "rdcuvdu.inf", "vidgd.exe")
EHCI = ("rdcuehci.sys", "rdcuehci.inf")
USB2_FILES = ("usbd.sys", "usbehci.sys", "usbport.sys", "usbhub20.sys")
CAMERA_VID, CAMERA_PID, _ = video.REAL_DEVICES["brio"]
CAMERA_ID = fr"USB\VID_{CAMERA_VID:04X}&PID_{CAMERA_PID:04X}"
KS98 = ("ks.sys", "ksuser.dll", "ksproxy.ax", "ksinterf.ax", "ksdata.ax", "ksvpintf.ax",
        "ksclockf.ax", "kstvtune.ax", "ksxbar.ax", "kswdmcap.ax", "vfwwdm32.dll", "vfwwdm.drv",
        "stream.sys", "ks.cat", "kscaptur.cat")
KSME = ("ks.sys", "ksuser.dll", "ksproxy.ax", "kstvtune.ax", "ksxbar.ax", "kswdmcap.ax",
        "vfwwdm32.dll", "vfwwdm.drv", "stream.sys")
SETUP_MEDIA = {
    "98se": ("KS98", KS98, "WIN98", "DRIVER20.CAB",
             "c048c31e414e3fe4fec1cdbba42c62452f7df5e9f3afd62464823de4def7f584"),
    "me": ("KSME", KSME, "WIN9X", "DRIVER7.CAB",
           "aa7b36e0249e3fe4f100a976a98d2e06f94635cbd6b247610001a4f37ccb67c4"),
}
OCR = Path(__file__).with_name("read-copy-prompt.ps1")
SETUP_LOGS = {
    "setupapi": r"C:\WINDOWS\SETUPAPI.LOG",
    "setupx": r"C:\WINDOWS\SETUPX.LOG",
    "setuplog": r"C:\SETUPLOG.TXT",
    "windows-setuplog": r"C:\WINDOWS\SETUPLOG.TXT",
}
RETURNED = ("LIST.TXT", "VIEW.TXT", "BMP.TXT", "JPG.TXT", "SNAP.BMP", "SNAP.JPG")
TEST_BEGIN, TEST_END = "G VIEW BEGIN test", "G VIEW EXIT test "
EXCHANGE_MARK = "VIDOUT.ID"
DRIVE_LETTERS = "D E F G H I J K L M"
PNG_MAGIC = b"\x89PNG\r\n\x1a\n"
PNG_END = b"\0\0\0\0IEND\xaeB`\x82"


def package_files(system, mode_2000="rdc"):
    if system == "95":
        return APP
    files = APP + DRIVER
    if system in (*OLD, "xp") or (system == "2000" and mode_2000 == "rdc"):
        files += EHCI
    if system in ("2000", "xp"):
        files += ("midiinst.exe", "RDCUDEV.EXE")
    return files


def package_inputs(a):
    return {name: Path(
        a.camera_inf if name == "rdcuvdu.inf" and a.camera_inf else
        Path(a.ehci_package, name) if name in EHCI and a.ehci_package else
        Path(a.package, name))
        for name in package_files(a.system, a.mode_2000)}


def install_evidence(stage):
    return [f"echo E0 LOG-BEGIN install-{stage}>COM1",
            r"C:\VIDPKG\vidgd.exe install>COM1",
            f"echo E0 LOG-END install-{stage}>COM1"] + [
                fr"call %XC%:\E0SEND.BAT {name}-{stage} {path}" for name, path in SETUP_LOGS.items()]


def simulator_files(path):
    model = Path(path)
    inputs = [model]
    if model.resolve().name.lower() == BIG_MODEL.name:
        inputs.append(candidate_path(model))
    elif model.name.lower() == "vector-camera.py":
        inputs.append(model.resolve().parents[1] / "UVCSIM.PY")
    return inputs


def model_trace_rows(path):
    trace = path.read_text(encoding="utf-8")
    complete = trace[:trace.rfind("\n") + 1]
    return [json.loads(line) for line in complete.splitlines()]


def model_events(path):
    events = {row["event"] for row in model_trace_rows(path)}
    if any(not isinstance(event, str) for event in events):
        raise ValueError("camera model event name is not text")
    return sorted(events)


def copy_prompt_file(text):
    ext = r"sys|dll|drv|ax|cat|cab|inf|vxd|exe|ocx|acm|hlp|chm|bin|pdr|tlb"
    # OCR sometimes drops the quotes or reads a tiny dot as a dash.
    match = re.search(rf"\b(?:the )?file\s+[^\w]*([\w-]{{1,32}})\s*[._-]\s*({ext})\b", text, re.I)
    return ".".join(match.groups()).lower() if match else None


def prompt_ocr(*args):
    return subprocess.run(
        ["powershell.exe", "-NoProfile", "-NonInteractive", "-File", str(OCR), *map(str, args)],
        check=True, capture_output=True, text=True, errors="replace", timeout=15,
        creationflags=video.CREATE_NO_WINDOW).stdout


def xp_restart_prompt(text):
    text = " ".join(text.lower().split())
    return "system settings change" in text and "restart your computer now" in text


def sp3_desktop(text):
    return any(label in text for label in ("recycle bin", "my computer", "my network places")) or \
        any(line.strip() == "start" for line in text.splitlines())


def sp3_logon_failure(screen):
    # The installer identifies this text band without the cursor over Restart.
    if screen is None or (screen.w, screen.h) != (800, 600):
        return False
    band = b"".join(screen.rgb[y * 2400 + 434 * 3:y * 2400 + 521 * 3]
                    for y in range(175, 190))
    return hashlib.sha256(band).hexdigest() == "3e0b64806052f176fe400488cf2de9a7c95aa39bdddf8864afefff7bfeffddc8"


def nt_ehci_copies_usbd(inf):
    sections = {}
    section = None
    for line in inf.lower().splitlines():
        line = line.partition(";")[0].strip()
        if line.startswith("[") and line.endswith("]"):
            section = sections.setdefault(line[1:-1].strip(), [])
        elif line and section is not None:
            section.append(line)
    for line in sections.get("ehci.dev.ntx86", ()):
        key, _, value = line.partition("=")
        if key.strip() == "copyfiles" and any(part.strip().strip('"') == "ehci.copyos"
                                                for part in value.split(",")):
            return any(entry.split(",", 1)[0].strip().strip('"') == "usbd.sys"
                       for entry in sections.get("ehci.copyos", ()))
    return False


def copy_watcher(screens, q, port, layout, mode, shots, log, read_prompt):
    watcher = screens.Watcher
    if "copy_prompt" in inspect.signature(watcher).parameters:
        return watcher(port, layout, mode, shots, log, copy_prompt=read_prompt)

    class CopyWatcher(watcher):
        copy_file = None

        def look9x(self, screen):
            dialog = screens.dialog98(screen, recognize_restart=True, recognize_insert_disk=True)
            if dialog not in ("copy-files", "insert-disk-copy"):
                self.copy_file = None
                self.copy_typed = 0
                return super().look9x(screen)
            digest = screen.digest()
            if self.last != digest:
                self.last = digest
                return
            shot = self.keep(screen, dialog)
            filename = read_prompt(shot)
            if filename and filename != self.copy_file:
                self.copy_file = filename
                self.copy_typed = 0
            dirs = self.copy_dirs or [r"C:\WINDOWS\OPTIONS\CABS"]
            label = filename or self.copy_file or "unread filename"
            if self.copy_typed >= len(dirs):
                raise RuntimeError(f"{self.prefix}9x Setup copy source exhausted for {label} ({shot}); "
                                   f"tried {', '.join(dirs)}")
            source = dirs[self.copy_typed]
            self.copy_typed += 1
            q.send_chord(self.port, "home")
            q.send_chord(self.port, "shift-end")
            q.send_text(self.port, source, self.layout)
            q.send_chord(self.port, "ret")
            self.log(f"9x {dialog} file={label}: typed {source} ({shot})")
            self.last = None
            self.same = 0

    return CopyWatcher(port, layout, mode, shots, log)


def commands(system, camera, frames, mode_2000="rdc"):
    nine = system in (*OLD, "95")
    inbox_2000 = system == "2000" and mode_2000 == "inbox"
    rdc_2000 = system == "2000" and mode_2000 == "rdc"
    start = "start /w " if nine else 'start "" /wait '
    root = r"C:\VIDPKG"
    viewer = start + root + r"\RDCUCAM.EXE "
    cmd = ["@echo off"]
    if not nine:
        cmd += ["setlocal EnableExtensions"]
    cmd += ["set XC=%1", r"set XL=C:\E0"]
    if system == "95":
        cmd += ["echo E0 PHASE 2 viewer>COM1", "md " + root,
                r"copy %XC%:\PKG\*.* C:\VIDPKG>NUL", "goto viewer"]
    else:
        if nine:
            cmd += [r"if exist %XL%\P3.ON goto capture"]
        if inbox_2000:
            cmd += [fr'if not exist "%SystemRoot%\system32\drivers\{name}" goto usb2fail' for name in USB2_FILES]
            cmd += ["echo G USB2 poller=ok>COM1"]
        cmd += [r"if exist %XL%\P2.ON goto " + ("controller" if nine else "capture"),
                "echo E0 PHASE 1>COM1", "md " + root, r"copy /y %XC%:\PKG\*.* C:\VIDPKG>NUL"]
        if nine:
            source, names, _, _, _ = SETUP_MEDIA[system]
            cmd += [fr"md {root}\{source}",
                    fr"copy /y %XC%:\{source}\*.* {root}>NUL",
                    fr"copy /y %XC%:\{source}\*.* {root}\{source}>NUL"]
            cmd += [fr"if not exist {root}\{source}\{name} goto stagefail" for name in names]
        if system == "xp":
            cmd += [r'if exist "%SystemRoot%\inf\usbvideo.inf" goto inbox',
                    r'if exist "%SystemRoot%\system32\drivers\usbehci.sys" goto videoinf']
        if rdc_2000:
            cmd += [r'if exist "%SystemRoot%\system32\drivers\usbehci.sys" goto inbox']
        if rdc_2000 or system == "xp":
            cmd += [r'C:\VIDPKG\midiinst.exe stage C:\VIDPKG\rdcuehci.inf >%XL%\EHCINF.TXT 2>&1',
                    "set STAGE=%ERRORLEVEL%",
                    r"call %XC%:\E0SEND.BAT controller-inf %XL%\EHCINF.TXT",
                    'if not "%STAGE%"=="0" goto stagefail', ":videoinf"]
        if rdc_2000:
            cmd += ["echo E0 WANT quiet>COM1",
                    fr'C:\VIDPKG\RDCUDEV.EXE update C:\VIDPKG\rdcuehci.inf "{SP3_EHCI_ID}" >%XL%\EHCBIND.TXT 2>&1',
                    "set BIND=%ERRORLEVEL%",
                    r"call %XC%:\E0SEND.BAT controller-bind %XL%\EHCBIND.TXT",
                    'if not "%BIND%"=="0" if not "%BIND%"=="3" goto stagefail']
        if nine:
            for name in ("rdcuvdu", "rdcuehci"):
                for ext, dest in (("sys", r"C:\WINDOWS\SYSTEM32\DRIVERS"), ("inf", r"C:\WINDOWS\INF")):
                    file = name + "." + ext
                    cmd += [fr"copy /y {root}\{file} {dest}\{file}>NUL",
                            fr"if not exist {dest}\{file} goto stagefail"]
        else:
            cmd += [r'copy /y C:\VIDPKG\rdcuvdu.sys "%SystemRoot%\system32\drivers\rdcuvdu.sys">NUL',
                    "if errorlevel 1 goto stagefail",
                    r'C:\VIDPKG\midiinst.exe stage C:\VIDPKG\rdcuvdu.inf >%XL%\CAMINF.TXT 2>&1',
                    "set STAGE=%ERRORLEVEL%",
                    r"call %XC%:\E0SEND.BAT camera-inf %XL%\CAMINF.TXT",
                    'if not "%STAGE%"=="0" goto stagefail']
        cmd += ["echo E0 EXIT install 0>COM1", r"echo x>%XL%\P2.ON", "goto off",
                ":stagefail", "echo E0 EXIT install 1>COM1", "goto failed"]
        if system == "xp":
            cmd += [":inbox", "echo G STAGE ok=0 reason=usbvideo.inf_present>COM1", "goto stagefail"]
        if rdc_2000:
            cmd += [":inbox", "echo G STAGE ok=0 reason=usbehci.sys_present>COM1", "goto stagefail"]
        if inbox_2000:
            cmd += [":usb2fail", "echo G USB2 poller=failed>COM1", "goto failed"]
        if nine:
            cmd += [":controller", "echo E0 PHASE 2 controller>COM1",
                    r"C:\VIDPKG\vidgd.exe find rdcuehci 420>COM1",
                    "if errorlevel 1 goto failed", r"echo x>%XL%\P3.ON", "goto off"]
        cmd += [":capture", "echo E0 PHASE 2 capture>COM1"]
        if nine:
            _, _, folder, cab, _ = SETUP_MEDIA[system]
            cmd += [r"C:\VIDPKG\vidgd.exe find rdcuehci 120>COM1", "if errorlevel 1 goto failed",
                    "set CD=", fr"for %%d in ({DRIVE_LETTERS}) do if exist %%d:\{folder}\{cab} set CD=%%d",
                    fr'if not "%CD%"=="" echo G MEDIA source=%CD%:\{folder} cabinet={cab}>COM1',
                    'if "%CD%"=="" echo G MEDIA source=missing>COM1']
            cmd += install_evidence("pre")
        else:
            if system == "xp":
                cmd += [r'if exist "%SystemRoot%\system32\drivers\usbehci.sys" goto inboxehci']
            if rdc_2000:
                cmd += [r"C:\VIDPKG\vidgd.exe find rdcuehci 420>COM1",
                        "if errorlevel 1 goto ehcifail"]
            if system == "xp":
                cmd += [fr"C:\VIDPKG\vidgd.exe find-id rdcuehci 420 {viewcheck.XP_PCI_PREFIX}>COM1",
                        "if errorlevel 1 goto ehcifail",
                        fr"C:\VIDPKG\vidgd.exe find-id rdcuehci 420 {viewcheck.XP_ROOT_HUB_PREFIX}>COM1",
                        "if errorlevel 1 goto hubfail", "goto quiet", ":inboxehci"]
            if inbox_2000 or system == "xp":
                cmd += [r"C:\VIDPKG\vidgd.exe find usbehci 420>COM1", "if errorlevel 1 goto ehcifail"]
            if system == "xp":
                cmd += [":quiet"]
            cmd += ["echo E0 WANT quiet>COM1"]
        cmd += ["echo E0 WANT plug %s>COM1" % camera, "ping -n 11 127.0.0.1>NUL"]
        if nine:
            cmd += install_evidence("plug")
        wait = 520 if nine else 420
        cmd += ["set CAMSTART=ok", fr"C:\VIDPKG\vidgd.exe find rdcuvdu {wait}>COM1",
                "if errorlevel 1 set CAMSTART=failed"]
        if nine:
            cmd += install_evidence("post")
            cmd += [r"C:\VIDPKG\vidgd.exe ksprobe>COM1"]
        else:
            # Include the parent and any split interfaces in the same receipt.
            cmd += [fr'C:\VIDPKG\RDCUDEV.EXE show "{CAMERA_ID}" >%XL%\CAMID.TXT 2>&1',
                    r"call %XC%:\E0SEND.BAT camera-id %XL%\CAMID.TXT",
                    "echo E0 LOG-BEGIN install-post>COM1", r"C:\VIDPKG\vidgd.exe show>COM1",
                    "echo E0 LOG-END install-post>COM1"]

    def run(key, args, file):
        cmd.extend([viewer + args, "echo G VIEW EXIT %s %%ERRORLEVEL%%>COM1" % key if not nine
                    else "if errorlevel 1 goto " + key + "_bad"])
        if nine:
            cmd.extend(["echo G VIEW EXIT %s 0>COM1" % key, "goto " + key + "_log",
                        ":" + key + "_bad", "echo G VIEW EXIT %s 1>COM1" % key, ":" + key + "_log"])
        cmd.append(fr"call %XC%:\E0SEND.BAT viewer-{key} {root}\{file}")

    cmd += [":viewer"]
    for f in RETURNED:
        cmd.append(fr"if exist {root}\{f} del {root}\{f}")
    run("list", fr"/list {root}\LIST.TXT", "LIST.TXT")
    if system != "95":
        cmd += ['if "%CAMSTART%"=="failed" goto pictures']
        if system == "xp":
            cmd += [fr"{root}\vidgd.exe finish-fnh>COM1", "if errorlevel 1 goto wizardfail"]
        cmd += ["echo " + TEST_BEGIN + ">COM1"]
        run("test", fr"/test 0 {frames} {root}\SNAP.BMP {root}\VIEW.TXT", "VIEW.TXT")
    cmd += [":pictures"]
    run("bmp", fr"/view {root}\REF.BMP {root}\BMP.TXT", "BMP.TXT")
    run("jpg", fr"/view {root}\REF.JPG {root}\JPG.TXT", "JPG.TXT")
    cmd += ["set XD=", fr"for %%d in ({DRIVE_LETTERS}) do if exist %%d:\{EXCHANGE_MARK} set XD=%%d",
            'if "%XD%"=="" goto noexchange', "echo G VIEW exchange=found drive=%XD%>COM1"]
    for f in RETURNED:
        cmd.append(fr"if exist {root}\{f} copy /b {root}\{f} %XD%:\{f}>NUL")
    cmd += ["goto finished", ":noexchange", "echo G VIEW exchange=missing>COM1", ":finished"]
    if system != "95":
        cmd += ['if "%CAMSTART%"=="failed" goto failed']
    cmd += ["echo G VIEW END>COM1", "goto ended"]
    if system == "xp":
        cmd += [":wizardfail", "echo G VIEW wizard-clear=failed>COM1", "goto failed",
                ":hubfail", "echo G VIEW root-hub-start=failed>COM1", "goto failed"]
    if system in ("2000", "xp"):
        cmd += [":ehcifail", "echo G VIEW ehci-start=failed>COM1"]
    cmd += [":failed", "echo G VIEW prerequisite=failed>COM1"]
    if system in OLD:
        cmd += install_evidence("failure")
    cmd += [":ended", "echo E0 END>COM1", ":off"]
    if not nine:
        cmd += [r'call %XC%:\E0SEND.BAT setupapi "%SystemRoot%\setupapi.log"']
    shutdown = {"95": r"start C:\WINDOWS\RUNDLL.EXE USER.EXE,ExitWindows",
                "2000": r"cscript //nologo C:\E0\E0OFF.VBS", "xp": r"cscript //nologo C:\E0\E0OFF.VBS"}
    cmd += ["echo E0 POWEROFF>COM1", shutdown.get(system, "rundll32.exe shell32.dll,SHExitWindowsEx 5")]
    if not nine:
        # CMD reads a single digit next to '>' as a file descriptor.
        cmd = [">COM1 " + l[:-5] if l.endswith(">COM1") else l for l in cmd]
    return "\n".join(cmd) + "\n"


def make_reading(run_e0, q):
    class ViewReading(video.make_reading(run_e0, q)):
        def __init__(self, args):
            if args.system == "95":
                run_e0.PROFILES["95"] = dict(
                    name="Windows 95 OSR2", family="9x", layout="qwerty", vga="VGA",
                    hw=["-machine", "pc,usb=off", "-cpu", "pentium", "-m", "64",
                        "-rtc", "base=localtime", "-icount", "shift=2"])
            super().__init__(args)
            self.inbox_2000 = self.system == "2000" and args.mode_2000 == "inbox"
            self.rdc_2000 = self.system == "2000" and args.mode_2000 == "rdc"
            if self.system == "2000":
                # Let the E0 watcher answer the Windows 2000 signing dialog.
                self.p = dict(self.p, signing_ignore=False)
            if self.rdc_2000 or self.system == "xp":
                self.layout = "qwerty"
            if self.rdc_2000:
                self.p = dict(self.p, hw=SP3_HW, vga="cirrus-vga", host_poweroff=True)
            if self.system == "xp":
                hw = list(self.p["hw"])
                hw[hw.index("-smp") + 1] = "1"
                self.p = dict(self.p, hw=hw, host_poweroff=True)
            self.max_boots = len(viewcheck.BOOTS_9X[self.system]) - 1 if self.system in viewcheck.BOOTS_9X else 2
            self.viewer_boot = "b%d" % self.max_boots
            self.model = self.model_trace = None
            self.guest_proc = None
            self.preview_sha256 = None
            self.screen_stop = threading.Event()
            self.screen_thread = None
            self.crash_monitor = self.crash_thread = None
            self.boot_exits = []
            self.bugchecks = []
            self.keep_disk = False
            self.camera_attach_started = False
            self.poweroff_requested = self.sp3_logon_restart = False
            self.safe_poweroff_screen = False
            self.waiting_for_poweroff = False
            self.poweroff_screenshot = None

        def prepare(self):
            run_e0.Reading.prepare(self)
            medium = Path(self.medium)
            inputs = package_inputs(self.a)
            required = {f.upper() for f in inputs}
            for file in (medium / "PKG").iterdir():
                if file.name.upper() not in required:
                    if file.is_dir():
                        shutil.rmtree(file)
                    else:
                        file.unlink()
            for name, path in inputs.items():
                if path != Path(self.a.package, name):
                    shutil.copyfile(path, medium / "PKG" / name)
            filename = "E0LEG.BAT" if self.p["family"] == "9x" else "E0LEG.CMD"
            (medium / filename).write_bytes(video.crlf(
                commands(self.system, self.a.camera, self.frames, self.a.mode_2000)))
            if self.system in ("2000", "xp"):
                (medium / "CRASHCTL.VBS").write_bytes(video.crlf(viewcrash.SETUP))
                setup = medium / "E0SETUP.CMD"
                text = setup.read_text(encoding="ascii")
                marker = ":said\necho E0 SETUP OK"
                if marker not in text:
                    raise RuntimeError("E0SETUP.CMD has no completion marker")
                steps = []
                if self.inbox_2000:
                    shutil.copyfile(self.a.restore_usb2, medium / "USB2FIX.CMD")
                    steps += [r"call %1:\USB2FIX.CMD", "if errorlevel 1 goto fail"]
                steps += [r"cscript //nologo %1:\CRASHCTL.VBS", "if errorlevel 1 goto fail",
                          r"echo G CRASHCONTROL AutoReboot=0 CrashDumpEnabled=3 MinidumpDir=%SystemRoot%\Minidump>COM1"]
                setup.write_bytes(video.crlf(text.replace(marker, "\n".join(
                    [":said", *steps, "echo E0 SETUP OK"]), 1)))
            if self.system in OLD:
                source, names, _, _, _ = SETUP_MEDIA[self.system]
                (medium / source).mkdir()
                for name in names:
                    shutil.copyfile(Path(self.a.ks_source, name), medium / source / name)
            exchange = Path(self.dir, "exchange")
            exchange.mkdir()
            (exchange / EXCHANGE_MARK).write_bytes(b"RDC viewer\r\n")
            self.exchange = str(Path(self.dir, "viewer.qcow2"))
            q.make_fat_image(self.qimg, str(exchange), self.exchange)

        def run_box(self, text):
            if self.system == "xp" and self.boots[-1:] == ["setup"]:
                self.dismiss_xp_restart()
            return super().run_box(text)

        def controller_now(self, tag):
            if self.system == "95":
                return False
            if self.inbox_2000 and tag == "setup":
                return False
            if self.system == "xp":
                return tag == self.viewer_boot
            return super().controller_now(tag)

        def qemu_args(self, tag):
            args = super().qemu_args(tag)
            if getattr(self.a, "qemu_firmware", None):
                args += ["-L", self.a.qemu_firmware]
            if self.rdc_2000:
                args[args.index(video.CONTROLLER)] = SP3_CONTROLLER
                audio = args.index("-audiodev")
                del args[audio:audio + 2]
            if self.a.cdrom:
                args += ["-drive", "if=none,id=cd0,media=cdrom,readonly=on,file=" + self.a.cdrom,
                         "-device", "ide-cd,drive=cd0,bus=ide.1,unit=1"]
            if tag.split("-start", 1)[0] == self.viewer_boot:
                args += ["-drive", "if=none,id=out0,format=qcow2,file=" + self.exchange,
                         "-device", "ide-hd,drive=out0,bus=ide.1,unit=0"]
            args += ["-qmp", f"tcp:127.0.0.1:{self.qmp + 3},server=on,wait=off"]
            return args

        def leg(self):
            if self.system in viewcheck.BOOTS_9X:
                for tag in viewcheck.BOOTS_9X[self.system][1:]:
                    self.poller_boot_9x(tag)
                return self.ended()
            return super().leg(make_watcher=self.setup_watcher)

        def poller_boot_9x(self, tag):
            self.serial = str(Path(self.dir, f"serial-{tag}.log"))
            proc = self.start(tag)
            watcher = self.watcher = self.setup_watcher("9x")
            watcher.prefix = tag + "-"
            watcher.copy_dirs = self.copy_dirs_9x()
            monitor = self.crash_monitor
            seen = 0
            start = time.monotonic()
            last_look = start - 8
            try:
                while proc.poll() is None and self.crash_thread.is_alive() and monitor.requested_at is None:
                    lines = q.serial_lines(self.serial)
                    for line in lines[seen:]:
                        self.on_line(line, watcher)
                    seen = len(lines)
                    if "E0 POWEROFF" in lines:
                        break
                    booted = any(line.startswith("E0 BOOT") for line in lines)
                    phase2 = any(line.startswith("E0 PHASE 2") for line in lines)
                    watcher.restart_key = watcher.question_key = "alt-n" if phase2 else "ret"
                    now = time.monotonic()
                    if now - last_look >= 8:
                        if not booted and not self.install_seen():
                            if now - start > 30:
                                watcher.escape98()
                        else:
                            watcher.look()
                        last_look = time.monotonic()
                    if (not booted and now - start > 1500) or now - start > 4 * 3600:
                        break
                    time.sleep(2)
            except (OSError, q.QmpError) as exc:
                # QMP can close during an otherwise valid guest power-off.
                self.note(f"{tag}: poller QMP connection closed: {exc}")
            if not self.wait_off(proc):
                raise RuntimeError("guest-exit: prompt guest power-off was not observed")

        def wait_off_9x(self, proc):
            monitor = self.crash_monitor
            thread = self.crash_thread
            # Give the listener time to read the serial marker or drain SHUTDOWN.
            thread.join(timeout=1)
            request = monitor.requested_at
            if request is not None:
                thread.join(timeout=max(0, request + viewcrash.POWEROFF_SECONDS - time.monotonic()))
            # Process exit and the final QMP read can be observed in either order.
            if proc.poll() is not None:
                thread.join(timeout=2)
            receipt = self.poweroff_receipt_9x()
            if not receipt["unexpected"]:
                return True
            if proc.poll() is None:
                if request is None and "E0 POWEROFF" in q.serial_lines(str(monitor.serial)):
                    # A failed listener cannot timestamp the receipt. The
                    # marker still gives us a point to schedule diagnostics.
                    request = time.monotonic()
                self.poweroff_shot_9x()
                if request is not None:
                    try:
                        proc.wait(timeout=max(0, request + 60 - time.monotonic()))
                    except subprocess.TimeoutExpired:
                        if proc.poll() is None:
                            capture_shutdown_spin(
                                q, self.qmp, self.dir, self.active_boot, self.note)
            return False

        def poweroff_shot_9x(self):
            scratch = Path(self.dir, f"{self.active_boot}-poweroff.ppm").resolve()
            try:
                q.qmp(self.qmp, "screendump", {"filename": str(scratch)}, timeout=2)
                q.write_png(str(Path(self.shots, f"{self.active_boot}-poweroff-failed.png")), q.read_ppm(scratch))
            except (OSError, ValueError, IndexError, q.QmpError) as exc:
                self.note(f"{self.active_boot}: power-off screen could not be saved: {exc}")
            finally:
                scratch.unlink(missing_ok=True)

        def poweroff_receipt_9x(self, checked=True):
            monitor = self.crash_monitor
            request = monitor.requested_at
            event = monitor.shutdown_at
            exit_at = monitor.exit_at
            receipt = dict(boot=monitor.tag, code=monitor.exit_code,
                           poweroff_requested=request is not None, shutdown=monitor.shutdown,
                           shutdown_seconds=event - request if event is not None and request is not None else None,
                           exit_seconds=exit_at - request if exit_at is not None and request is not None else None,
                           monitor_ready=monitor.ready, monitor_finished=not self.crash_thread.is_alive(),
                           monitor_error=monitor.error, unexpected_reset=monitor.unexpected_reset)
            receipt["unexpected"] = not (checked and viewcheck.prompt_poweroff(receipt))
            self.keep_disk |= receipt["unexpected"]
            self.boot_exits.append(receipt)
            self.note(f"{monitor.tag}: power-off receipt {json.dumps(receipt, sort_keys=True)}")
            return receipt

        def setup_boot(self):
            if self.system in viewcheck.BOOTS_9X:
                return self.setup_boot_9x()
            if not self.rdc_2000:
                return super().setup_boot()
            for attempt in range(1, SP3_STARTS + 1):
                tag = "setup" if attempt == 1 else f"setup-{attempt}"
                proc = self.start(tag)
                complete = retry = False
                try:
                    complete = self.setup_sp3_start(proc, tag)
                    retry = not complete and proc.poll() is None
                except (OSError, q.QmpError) as exc:
                    try:
                        proc.wait(timeout=30)
                    except subprocess.TimeoutExpired:
                        raise exc
                finally:
                    q.stop_qemu(proc, self.qmp)
                    self.finish_crash_monitor(retry=retry, sp3_startup="setup")
                if self.keep_disk:
                    raise RuntimeError("SP3 setup stopped after an unexpected exit or bugcheck")
                if complete:
                    return
                if attempt < SP3_STARTS:
                    self.note(f"{tag}: setup did not complete; trying another cold start")
            raise RuntimeError(f"Windows 2000 SP3 setup exhausted {SP3_STARTS} cold starts")

        def setup_boot_9x(self):
            # Own the shutdown dispatch so its request is stamped at Enter.
            proc = self.start("setup")
            watcher = self.setup_watcher("9x")
            watcher.prefix = "setup-"
            scratch = str(Path(self.dir, "g.ppm"))
            serial = str(Path(self.dir, "serial-setup.log"))
            started = time.monotonic()
            while proc.poll() is None and time.monotonic() - started < 300:
                time.sleep(10)
                elapsed = time.monotonic() - started
                if elapsed > 40 and watcher.escape98():
                    continue
                if elapsed > 120 and q.settled(self.qmp, scratch):
                    break
            layouts = [self.layout] + [layout for layout in ("qwerty", "dvorak") if layout != self.layout]
            self.shot("setup-desktop")
            for layout in layouts:
                self.layout = layout
                for letter in ("D", "E"):
                    if proc.poll() is not None:
                        raise RuntimeError("guest exited before poller setup completed")
                    self.run_box(f"{letter}:\\E0SETUP.BAT {letter}")
                    deadline = time.monotonic() + 90
                    while proc.poll() is None and time.monotonic() < deadline:
                        lines = q.serial_lines(serial, "E0 SETUP")
                        if any(line.startswith("E0 SETUP OK") for line in lines):
                            self.shot("setup-done")
                            self.note(f"setup: poller set up (layout {layout})")
                            self.request_setup_poweroff_9x()
                            if not self.wait_off(proc):
                                raise RuntimeError("guest-exit: prompt setup power-off was not observed")
                            self.note("setup: switched off")
                            return
                        if lines:
                            break
                        time.sleep(3)
                    self.shot(f"setup-try-{layout}-{letter}")
            self.shot("setup-done")
            raise RuntimeError("E0SETUP did not say OK on COM1")

        def request_setup_poweroff_9x(self):
            if self.system == "95":
                command = r"C:\WINDOWS\RUNDLL.EXE USER.EXE,ExitWindows"
            else:
                command = "rundll32.exe shell32.dll,SHExitWindowsEx 5"
            q.send_chord(self.qmp, "esc")
            time.sleep(2)
            q.send_chord(self.qmp, "meta_l-r", self.layout)
            time.sleep(5)
            q.send_text(self.qmp, command, self.layout)
            time.sleep(1)
            self.crash_monitor.requested_at = time.monotonic()
            try:
                q.send_chord(self.qmp, "ret")
            except (OSError, q.QmpError):
                # The independent monitor can prove an exit after the command.
                pass

        def setup_sp3_start(self, proc, tag):
            if not self.enter_sp3_logon(proc, tag):
                return False
            watcher = self.setup_watcher("xp")
            watcher.prefix = tag + "-"
            self.note(f"{tag}: {watcher.cancel_fnh()}")
            self.shot(tag + "-desktop")
            serial = str(Path(self.dir, f"serial-{tag}.log"))
            for layout in ("qwerty", "dvorak"):
                self.layout = layout
                for letter in ("D", "E", "F"):
                    if proc.poll() is not None:
                        return False
                    self.note(f"{tag}: trying E0SETUP on {letter}: (layout {layout})")
                    self.run_box(f"{letter}:\\E0SETUP.CMD {letter}")
                    deadline = time.monotonic() + 120
                    while proc.poll() is None and time.monotonic() < deadline:
                        lines = q.serial_lines(serial, "E0 SETUP")
                        if any(line.startswith("E0 SETUP FAIL") for line in lines):
                            raise RuntimeError("E0SETUP reported FAIL on COM1")
                        if any(line.startswith("E0 SETUP OK") for line in lines):
                            self.note(f"{tag}: poller set up on {letter}: (layout {layout})")
                            self.run_box(r"cscript //nologo C:\E0\E0OFF.VBS")
                            if not self.wait_off(proc):
                                raise RuntimeError("the guest did not switch off after setup")
                            return True
                        time.sleep(3)
                    if proc.poll() is None:
                        self.shot(f"{tag}-try-{layout}-{letter}")
            return False

        def wait_desktop(self, proc, minimum, maximum):
            if not super().wait_desktop(proc, minimum, maximum):
                raise RuntimeError("guest exited before the setup desktop")
            return True

        def shot(self, name):
            screen = super().shot(name)
            if self.waiting_for_poweroff:
                # The base wait may stop QEMU immediately after taking this shot.
                self.poweroff_screenshot = Path(self.shots, name + ".png") if screen is not None else None
            return screen

        def wait_off(self, proc, seconds=420):
            if self.system in viewcheck.BOOTS_9X:
                return self.wait_off_9x(proc)
            self.poweroff_requested = True
            self.safe_poweroff_screen = False
            self.poweroff_screenshot = None
            self.waiting_for_poweroff = self.crash_monitor is not None
            try:
                done = super().wait_off(proc, seconds)
            finally:
                self.waiting_for_poweroff = False
            screenshot = self.poweroff_screenshot
            if done and screenshot is not None and screenshot.is_file():
                try:
                    text = prompt_ocr("-Image", screenshot.resolve())
                    self.safe_poweroff_screen = "safe to turn off your computer" in " ".join(text.lower().split())
                except (OSError, subprocess.SubprocessError) as exc:
                    self.note(f"power-off screen could not be read: {exc}")
            return done

        def read_screen(self, name):
            self.shot(name)
            return prompt_ocr("-Image", Path(self.shots, name + ".png").resolve()).lower()

        def dismiss_xp_restart(self):
            if xp_restart_prompt(self.read_screen("setup-before-run")):
                q.send_chord(self.qmp, "alt-n")
                self.note("setup: declined XP System Settings Change restart")
                self.wait_for_dialog_close(self.guest_proc, xp_restart_prompt)

        def wait_for_dialog_close(self, proc, matches):
            name = self.boots[-1] + "-dialog"
            for _ in range(5):
                if proc.poll() is not None:
                    raise RuntimeError("guest exited while closing the startup dialog")
                time.sleep(2)
                if not matches(self.read_screen(name)):
                    return
            raise RuntimeError(f"startup dialog did not close ({name}.png)")

        def restart_sp3_warm(self, proc, tag):
            monitor = self.crash_monitor
            if self.camera_attach_started or monitor.bugcheck or monitor.unexpected_reset:
                return False
            self.note(f"{tag}: trying a warm Restart after the SP3 logon DLL failure")
            try:
                q.qmp(self.qmp, "set-action", {"reboot": "reset"})
                monitor.guest_reset.clear()
                monitor.expect_warm_reset.set()
                q.send_chord(self.qmp, "ret")
                observed = monitor.guest_reset.wait(timeout=30)
            finally:
                monitor.expect_warm_reset.clear()
                if proc.poll() is None:
                    q.qmp(self.qmp, "set-action", {"reboot": "shutdown"})
            self.note(f"{tag}: " + ("SP3 warm Restart observed (QMP guest-reset)" if observed
                                    else "SP3 warm Restart did not report a guest reset within 30 seconds"))
            return observed and proc.poll() is None

        def enter_sp3_logon(self, proc, tag, poller_serial=None):
            warm = getattr(self.a, "sp3_warm_restart", False)
            for screen_tag in ((tag, tag + "-warm") if warm else (tag,)):
                if not self.wait_sp3_screen(proc, minimum=120, maximum=1200):
                    if proc.poll() is None:
                        self.shot(screen_tag + "-noscreen")
                    return False
                if poller_serial and q.serial_lines(poller_serial, "E0 BOOT"):
                    return True
                name = screen_tag + "-logon"
                if not sp3_logon_failure(self.shot(name)):
                    break
                if warm and screen_tag == tag:
                    if self.restart_sp3_warm(proc, tag):
                        continue
                    return False
                self.note(f"{screen_tag}: restarting after the SP3 logon DLL failure")
                self.sp3_logon_restart = True
                q.send_chord(self.qmp, "ret")
                try:
                    proc.wait(timeout=30)
                except subprocess.TimeoutExpired:
                    self.note(f"{screen_tag}: SP3 restart did not end QEMU within 30 seconds")
                return False
            text = prompt_ocr("-Image", Path(self.shots, name + ".png").resolve()).lower()
            if "log on to windows" not in text and "welcome to windows" not in text:
                if sp3_desktop(text):
                    return True
                self.note(f"{screen_tag}: SP3 logon screen not recognised")
                return False
            q.send_chord(self.qmp, "ret")
            if not self.wait_sp3_screen(proc, minimum=0, maximum=240):
                return False
            if poller_serial and q.serial_lines(poller_serial, "E0 BOOT"):
                return True
            text = self.read_screen(screen_tag + "-after-logon")
            return sp3_desktop(text) or "found new hardware wizard" in text

        def wait_sp3_poller(self, proc, tag, serial):
            if q.serial_lines(serial, "E0 BOOT"):
                return True
            watcher = self.setup_watcher("xp")
            watcher.prefix = tag + "-"
            self.note(f"{tag}: {watcher.cancel_fnh()}")
            deadline = time.monotonic() + 240
            while proc.poll() is None and time.monotonic() < deadline:
                if q.serial_lines(serial, "E0 BOOT"):
                    return True
                time.sleep(2)
            if proc.poll() is None:
                self.shot(tag + "-no-poller")
            return False

        def wait_sp3_screen(self, proc, minimum, maximum):
            started = time.monotonic()
            scratch = str(Path(self.dir, "g.ppm"))
            while proc.poll() is None and time.monotonic() - started < maximum:
                if time.monotonic() - started >= minimum and q.settled(self.qmp, scratch, 8):
                    return proc.poll() is None
                time.sleep(2)
            return False

        def setup_watcher(self, mode):
            if mode == "9x" and self.system in OLD:
                return copy_watcher(run_e0.screens, q, self.qmp, self.layout, mode,
                                    self.shots, self.note, self.read_copy_prompt)
            watcher = run_e0.screens.Watcher
            options = {}
            if self.system == "xp" and "any_size_logo" in inspect.signature(watcher).parameters:
                options["any_size_logo"] = True
            return watcher(self.qmp, self.layout, mode, self.shots, self.note, **options)

        def read_copy_prompt(self, screenshot):
            try:
                text = prompt_ocr("-Image", Path(self.shots, screenshot).resolve())
            except (OSError, subprocess.SubprocessError) as exc:
                self.note("copy prompt OCR failed (%s): %s" % (screenshot, exc))
                return None
            name = copy_prompt_file(text)
            if name is None:
                detail = " / ".join(text.splitlines()).encode("ascii", "backslashreplace").decode("ascii")
                self.note("copy prompt OCR (%s): %s" % (screenshot, detail))
            return name

        def copy_dirs_9x(self):
            if self.system not in OLD:
                return super().copy_dirs_9x()
            source, _, folder, _, _ = SETUP_MEDIA[self.system]
            media = [fr"{drive}:\{folder}" for drive in DRIVE_LETTERS.split()]
            cached = r"C:\WINDOWS\OPTIONS\INSTALL" if self.system == "me" else r"C:\WINDOWS\OPTIONS\CABS"
            return list(dict.fromkeys([r"C:\VIDPKG", fr"C:\VIDPKG\{source}", *media,
                                       self.source_path(), cached]))

        def plug(self, what):
            if what != "uvcsim":
                if what == self.a.camera and what not in self.plugged:
                    self.arm_camera_attach()
                return super().plug(what)
            if self.model is not None:
                return
            port = self.qmp + 2
            if not q.port_free(port):
                raise RuntimeError("camera model port %d is in use" % port)
            root = Path(self.dir)
            self.model_trace = root / "uvcsim.jsonl"
            model_log = root / "uvcsim.log"
            with model_log.open("wb") as output:
                self.model = subprocess.Popen(
                    [sys.executable, "-I", "-B", "-u", self.a.model, "--port", str(port),
                     "--log", str(self.model_trace), "--h264", "none", "--speed", "high",
                     "--uvc", "1.1", "--vid", f"{CAMERA_VID:04x}", "--pid", f"{CAMERA_PID:04x}"]
                    + model_options(self.a),
                    stdin=subprocess.DEVNULL, stdout=output, stderr=subprocess.STDOUT,
                    env=dict(os.environ, SWEEPFIX_UVC_FOURCC="YUY2", SWEEPFIX_UVC_INVALID_FRAME="0"))
            deadline = time.monotonic() + 10
            while "SIMULATED UVC camera listening" not in model_log.read_text(errors="replace"):
                if self.model.poll() is not None or time.monotonic() >= deadline:
                    raise RuntimeError("camera model did not listen")
                time.sleep(0.1)
            q.qmp(self.qmp, "chardev-add", {"id": "viewuvc", "backend": {"type": "socket", "data": {
                "addr": {"type": "inet", "data": {"host": "127.0.0.1", "port": str(port)}}, "server": False}}})
            self.arm_camera_attach()
            q.qmp(self.qmp, "device_add", {"driver": "usb-redir", "id": "camera",
                                          "bus": "xh.0", "port": "1", "chardev": "viewuvc"})
            self.plugged.add(what)
            self.note("camera model connected on queue port %d" % port)

        def arm_camera_attach(self):
            # Record the attempt before device_add, whose reply can be lost in a crash.
            self.camera_attach_started = True
            if self.crash_monitor:
                self.crash_monitor.camera_attach.set()
                if self.crash_monitor.bugcheck or self.crash_monitor.unexpected_reset:
                    raise RuntimeError("camera attach withheld after a guest crash or reset")

        def on_line(self, line, watcher):
            first_plug = line == "E0 WANT plug " + self.a.camera and self.a.camera not in self.plugged
            super().on_line(line, watcher)
            if self.system in OLD and first_plug:
                watcher.last = None
                watcher.copy_typed = 0
                watcher.copy_file = None

        def start(self, tag):
            self.finish_crash_monitor()
            if self.keep_disk or self.camera_attach_started:
                raise RuntimeError("further boots withheld after an unexpected exit or camera attach")
            self.active_boot = tag
            self.guest_proc = None
            if tag == self.viewer_boot and (self.rdc_2000 or self.system == "xp"):
                staging = getattr(self, "staging_serial", str(Path(self.dir, "serial-b1.log")))
                if "E0 EXIT install 0" not in q.serial_lines(staging):
                    raise RuntimeError("controller boot withheld: INF staging did not complete on b1")
            sp3_poller = self.rdc_2000 and tag in ("b1", "b2")
            for attempt in range(1, (SP3_STARTS if sp3_poller else 1) + 1):
                self.active_boot = tag if attempt == 1 else f"{tag}-start{attempt}"
                self.guest_proc = None
                self.poweroff_requested = self.sp3_logon_restart = False
                self.safe_poweroff_screen = False
                try:
                    if not q.port_free(self.qmp + 3):
                        raise RuntimeError(f"crash monitor port {self.qmp + 3} is in use")
                    proc = super().start(self.active_boot)
                except Exception:
                    self.keep_disk = True
                    self.note(f"{self.active_boot}: QEMU start failed before SHUTDOWN could be read")
                    raise
                self.guest_proc = proc
                self.start_crash_monitor()
                if not sp3_poller:
                    break
                self.serial = str(Path(self.dir, f"serial-{self.active_boot}.log"))
                try:
                    if (self.enter_sp3_logon(proc, self.active_boot, self.serial)
                            and self.wait_sp3_poller(proc, self.active_boot, self.serial)):
                        break
                except (OSError, q.QmpError):
                    try:
                        proc.wait(timeout=30)
                    except subprocess.TimeoutExpired:
                        raise
                retry = proc.poll() is None
                q.stop_qemu(proc, self.qmp)
                startup_stop = self.finish_crash_monitor(retry=retry, sp3_startup=tag)
                if self.keep_disk:
                    raise RuntimeError("SP3 startup stopped after an unexpected exit or bugcheck")
                if startup_stop == "phase 1 power-off reset":
                    break
                if q.serial_lines(self.serial, "E0 BOOT"):
                    raise RuntimeError("SP3 poller started during the failed logon attempt")
                if attempt < SP3_STARTS:
                    self.note(f"{self.active_boot}: no poller receipt; trying another cold start")
            else:
                raise RuntimeError(f"{tag}: SP3 logon exhausted {SP3_STARTS} cold starts")
            if tag == "b1":
                self.staging_serial = str(Path(self.dir, f"serial-{self.active_boot}.log"))
            if tag == self.viewer_boot and self.system != "95":
                self.screen_thread = threading.Thread(
                    target=self.preview_screen, args=(self.active_boot,), daemon=True)
                self.screen_thread.start()
            return proc

        def preview_screen(self, tag):
            serial = str(Path(self.dir, "serial-%s.log" % tag))
            scratch = str(Path(self.dir, "viewer-ui.ppm"))
            # E0's dialog loop polls every two seconds. A 30-frame preview
            # may be shorter, so read these markers on their own cadence.
            while not self.screen_stop.wait(0.05):
                lines = q.serial_lines(serial, "G VIEW ")
                if any(l.startswith(TEST_END) for l in lines):
                    return
                if TEST_BEGIN in lines:
                    break
            # BEGIN precedes launch. The XP settle is a timing heuristic.
            # A sample can still show the desktop or console.
            if self.system == "xp" and self.screen_stop.wait(0.5):
                return
            sample = None
            try:
                while not self.screen_stop.is_set():
                    lines = q.serial_lines(serial, "G VIEW ")
                    if any(l.startswith(TEST_END) for l in lines):
                        break
                    try:
                        screen = q.grab(self.qmp, scratch)
                    except (OSError, q.QmpError, ValueError, IndexError):
                        self.screen_stop.wait(0.1)
                        continue
                    if not any(l.startswith(TEST_END) for l in q.serial_lines(serial, "G VIEW ")):
                        sample = screen
                        # The window can close before CMD emits EXIT.
                        if self.system == "xp":
                            break
                    self.screen_stop.wait(0.15)
                if sample is not None:
                    self.save_preview(sample)
            finally:
                Path(scratch).unlink(missing_ok=True)

        def save_preview(self, screen):
            path = Path(self.shots, "viewer-ui.png")
            try:
                q.write_png(str(path), screen)
                self.preview_sha256 = video.sha256(path)
            except OSError as exc:
                self.note(f"viewer screenshot could not be saved: {exc}")

        def boot_error(self, exc):
            tag = getattr(self, "active_boot", None)
            if tag is None:
                return str(exc)
            if self.guest_proc is None:
                return f"{tag}: {exc}"
            code = self.guest_proc.poll()
            stderr = Path(self.dir, f"qemu-{tag}.err")
            tail = stderr.read_text(errors="replace").splitlines()[-3:] if stderr.is_file() else []
            return f"{tag}: {exc} (QEMU exit={code}, stderr: {' / '.join(tail) or 'empty'})"

        def start_crash_monitor(self):
            proc = self.guest_proc if self.system in viewcheck.BOOTS_9X else None
            self.crash_monitor = viewcrash.Monitor(
                self.qmp + 3, self.dir, self.active_boot, q, prompt_ocr, self.note, poweroff_process=proc)
            self.crash_thread = threading.Thread(target=self.crash_monitor.run, daemon=True)
            self.crash_thread.start()

        def finish_crash_monitor(self, retry=False, sp3_startup=None):
            monitor = self.crash_monitor
            if monitor is None:
                return
            self.crash_thread.join(timeout=20)
            if self.system in viewcheck.BOOTS_9X:
                if not self.boot_exits or self.boot_exits[-1]["boot"] != monitor.tag:
                    self.poweroff_receipt_9x(checked=False)
                self.crash_monitor = self.crash_thread = None
                return
            monitor_finished = not self.crash_thread.is_alive()
            self.crash_monitor = self.crash_thread = None
            code = self.guest_proc.poll()
            shutdown = monitor.shutdown or {}
            reason = shutdown.get("reason")
            tag = monitor.tag
            lines = q.serial_lines(str(Path(self.dir, f"serial-{tag}.log")))
            requested = self.poweroff_requested or "E0 POWEROFF" in lines
            monitor_ok = monitor.ready and not monitor.error and monitor_finished
            reason_valid = ((reason == "host-qmp-quit" and shutdown.get("guest") is False)
                            or (reason in ("guest-reset", "guest-shutdown") and shutdown.get("guest") is True))
            unexpected = viewcrash.unexpected_exit(code, reason, requested, self.safe_poweroff_screen)
            cold_reset = startup_stop = None
            before_camera = not self.camera_attach_started and self.a.camera not in self.plugged
            if (self.rdc_2000 and code == 0 and monitor_ok and reason_valid and not monitor.bugcheck
                    and monitor.unexpected_reset is None and before_camera):
                if reason == "guest-reset":
                    if (sp3_startup == "setup" and self.poweroff_requested
                            and any(line.startswith("E0 SETUP OK") for line in lines)):
                        unexpected = False
                        startup_stop = SETUP_POWEROFF_RESET
                        self.note(f"{tag}: SP3 setup completed with a reset during requested power-off")
                    elif SP3_PHASE1_BOOT.fullmatch(tag) and phase1_poweroff_receipt(lines):
                        unexpected = False
                        startup_stop = "phase 1 power-off reset"
                        self.note(f"{tag}: SP3 phase 1 completed with a reset during requested power-off")
                    elif sp3_startup and not requested and (self.sp3_logon_restart or not lines):
                        cold_reset = ("recognised logon DLL failure" if self.sp3_logon_restart
                                      else "before the first E0 line")
                        unexpected = False
                        startup_stop = "cold-start reset"
                        self.note(f"{tag}: SP3 cold-start retry eligible: guest-reset {cold_reset}")
                elif sp3_startup and retry and reason == "host-qmp-quit":
                    unexpected = False
                    startup_stop = COLD_START_HOST_QUIT
            unexpected |= not monitor_ok or not reason_valid or monitor.unexpected_reset is not None
            if monitor.bugcheck:
                self.bugchecks.append(monitor.bugcheck)
            self.keep_disk |= unexpected or monitor.bugcheck is not None
            boot_exit = dict(boot=tag, code=code, shutdown=shutdown, unexpected=unexpected,
                             monitor_ready=monitor.ready, monitor_error=monitor.error,
                             monitor_finished=monitor_finished, unexpected_reset=monitor.unexpected_reset,
                             poweroff_requested=requested, before_camera=before_camera)
            boot_exit[SAFE_POWEROFF_SCREEN_KEY] = self.safe_poweroff_screen
            if cold_reset:
                boot_exit["cold_start_reset"] = cold_reset
            if startup_stop:
                boot_exit["startup_stop"] = startup_stop
            self.boot_exits.append(boot_exit)
            self.note(f"{tag}: QEMU exit={code}, reason={reason or 'SHUTDOWN not observed'}, "
                      f"power-off requested={requested}, unexpected={unexpected}")
            return startup_stop

        def cleanup_children(self):
            self.screen_stop.set()
            try:
                if self.guest_proc and self.guest_proc.poll() is None:
                    if (self.system in viewcheck.BOOTS_9X and
                            (not self.boot_exits or self.boot_exits[-1]["boot"] != self.active_boot)):
                        self.poweroff_shot_9x()
                    q.stop_qemu(self.guest_proc, self.qmp)
            finally:
                self.finish_crash_monitor()
                if self.screen_thread and self.screen_thread.ident is not None:
                    self.screen_thread.join()
                if self.model:
                    try:
                        self.model.wait(timeout=3)
                    except subprocess.TimeoutExpired:
                        self.model.terminate()
                        try:
                            self.model.wait(timeout=5)
                        except subprocess.TimeoutExpired:
                            self.model.kill()
                            self.model.wait(timeout=5)

        def collect(self):
            root = Path(self.dir)
            logs = self.logs()
            log_dir = root / "logs"
            log_dir.mkdir(exist_ok=True)
            for key, value in logs.items():
                if re.fullmatch(r"[a-z0-9-]+(?:#\d+)?", key):
                    (log_dir / (key.replace("#", "_") + ".txt")).write_bytes(value.encode("latin-1"))
            files = {}
            if Path(self.exchange).is_file() and (self.guest_proc is None or self.guest_proc.poll() is not None):
                for name in RETURNED:
                    try:
                        data = q.fat_read_file(self.qimg, self.exchange, name, self.dir, strict=True)
                        if data is not None:
                            (root / name).write_bytes(data)
                            files[name] = video.sha256(root / name)
                    except (OSError, ValueError, subprocess.SubprocessError) as exc:
                        self.note("exchange read-back %s: %s" % (name, exc))
            host = self.texts()["host"]
            host.update(device=self.a.camera, viewer_ui_sha256=self.preview_sha256)
            if self.model_trace and self.model_trace.is_file():
                try:
                    host["model_events"] = model_events(self.model_trace)
                except (OSError, KeyError, TypeError, ValueError) as exc:
                    self.note("cannot read simulator trace: %s" % exc)
                    host["model_trace_error"] = str(exc)
            return logs, files, host

    return ViewReading


def configure(a):
    a.guest = a.system
    a.layout = None
    a.size = (160, 120)  # Only used by the inherited webcam rig.
    a.device = "brio"     # The inherited usb-host configuration.
    if (a.system == "95") != (a.camera == "none"):
        raise ValueError("only Windows 95 uses --camera none")
    if a.camera != "uvcsim" and model_options(a):
        raise ValueError("configuration descriptor options require --camera uvcsim")
    if a.mode_2000 and a.system != "2000":
        raise ValueError("--controller-2000 applies only to Windows 2000")
    a.mode_2000 = a.mode_2000 or "rdc"
    inbox_2000 = a.system == "2000" and a.mode_2000 == "inbox"
    if getattr(a, "sp3_warm_restart", False) and (a.system != "2000" or inbox_2000):
        raise ValueError("--sp3-warm-restart requires Windows 2000 SP3 RDC EHCI")
    if not inbox_2000 and a.restore_usb2:
        raise ValueError("--restore-usb2 applies only to Windows 2000 inbox EHCI")
    if a.system == "95" and a.camera_inf:
        raise ValueError("--camera-inf requires a camera leg")
    if not 1 <= a.frames <= 300:
        raise ValueError("--frames must be between 1 and 300")
    if not 5899 <= a.port <= 65516:
        raise ValueError("expected a queue port block starting between 5899 and 65516")
    required = [a.base, a.qemu, str(Path(a.qemu).with_name("qemu-img.exe")), a.e0cm]
    if a.qemu_firmware:
        a.qemu_firmware = str(Path(a.qemu_firmware).resolve())
        required += [str(Path(a.qemu_firmware, name)) for name in (
            "bios-256k.bin", "keymaps/en-us",
            "vgabios-cirrus.bin" if a.system == "2000" else "vgabios-stdvga.bin")]
    viewer = Path(a.package, "RDCUCAM.EXE")
    a.viewer_pending = a.cmd == "host-preflight" and not viewer.is_file()
    inputs = package_inputs(a)
    if a.ehci_package and "rdcuehci.inf" not in inputs:
        raise ValueError("--ehci-package requires an RDC EHCI package in this leg")
    required += [str(path) for name, path in inputs.items()
                 if not (name == viewer.name and a.viewer_pending)]
    if a.camera == "uvcsim":
        a.model = a.model or str(BIG_MODEL if model_options(a) else DEFAULT_MODEL)
        required.extend(map(str, simulator_files(a.model)))
    if inbox_2000:
        required.append(a.restore_usb2)
    if a.system in OLD:
        _, names, _, _, _ = SETUP_MEDIA[a.system]
        required.append(a.cdrom)
        required.extend([str(Path(a.ks_source, n)) for n in names] if a.ks_source else [None])
    elif a.cdrom:
        required.append(a.cdrom)
    needs_ocr = a.system in (*OLD, "xp", "2000")
    if needs_ocr:
        required.append(str(OCR))
    missing = [p or "(missing argument)" for p in required if not p or not Path(p).is_file()]
    if missing:
        raise ValueError("missing inputs: " + ", ".join(missing))
    if a.cmd == "leg" and model_options(a):
        _, _, desc = probe_model(a.model, a.config_total, a.audio_stub, a.yuy2_only)
        if a.config_total is not None and (len(desc) < 9
                or len(desc) != a.config_total or int.from_bytes(desc[2:4], "little") != a.config_total):
            raise ValueError(f"camera model must provide a {a.config_total}-byte configuration")
    if a.system in OLD:
        if video.sha256(a.cdrom) != SETUP_MEDIA[a.system][4]:
            raise ValueError("unexpected %s setup ISO" % a.system)
    if needs_ocr:
        try:
            prompt_ocr("-Probe")
        except subprocess.CalledProcessError as exc:
            raise ValueError("Windows OCR preflight: " + exc.stderr.strip()) from exc
    if "rdcuehci.inf" in inputs and a.system not in OLD:
        inf = inputs["rdcuehci.inf"].read_text(encoding="ascii")
        if not nt_ehci_copies_usbd(inf):
            raise ValueError("NT EHCI INF must include the Windows-source USBD.SYS copy")
    if not a.viewer_pending:
        image = viewer.read_bytes()
        pe = struct.unpack_from("<I", image, 60)[0] if len(image) >= 64 else 0
        if not (image.startswith(b"MZ") and image[pe:pe + 6] == b"PE\0\0\x4c\x01"):
            raise ValueError("RDCUCAM.EXE is not an x86 Windows executable")
    bmp, _, _ = viewcheck.picture(Path(a.package, "REF.BMP").read_bytes())
    if bmp != (*viewcheck.REFERENCES["bmp"], 24):
        raise ValueError("unexpected REF.BMP size or bit depth")
    jpeg = Path(a.package, "REF.JPG").read_bytes()
    if not (jpeg.startswith(b"\xff\xd8") and jpeg.endswith(b"\xff\xd9")):
        raise ValueError("REF.JPG is not a JPEG")
    return video.load_windows(a.windows)


def preview_evidence(path, lines, digest):
    try:
        data = path.read_bytes()
    except FileNotFoundError:
        return "no /test screenshot saved"
    except OSError:
        return "screens/viewer-ui.png could not be read"
    if (len(data) < 45 or not data.startswith(PNG_MAGIC + b"\0\0\0\rIHDR")
            or not data.endswith(PNG_END)):
        return "screens/viewer-ui.png is incomplete or invalid"
    if not digest or hashlib.sha256(data).hexdigest() != digest:
        return "screens/viewer-ui.png has no matching recorded SHA-256"
    if TEST_BEGIN not in lines or not any(
            line.startswith(TEST_END) for line in lines[lines.index(TEST_BEGIN) + 1:]):
        return "screens/viewer-ui.png saved without both ordered /test markers"
    width, height = struct.unpack_from(">II", data, 16)
    return (f"screens/viewer-ui.png ({width}x{height}) available for visual inspection. "
            "The /test markers and matching SHA-256 do not verify that the viewer window is visible.")


def phase1_poweroff_receipt(lines):
    return ("E0 POWEROFF" in lines
            and "E0 EXIT install 0" in lines[:lines.index("E0 POWEROFF")]
            and not any(line == "E0 WANT plug" or line.startswith("E0 WANT plug ") for line in lines))


def saved_phase1_poweroff(root, rec, boot):
    tag = boot["boot"]
    if (rec["system"] != "2000" or rec.get("mode_2000") != "rdc" or not SP3_PHASE1_BOOT.fullmatch(tag)
            or boot.get("before_camera") is not True or boot.get("poweroff_requested") is not True
            or any(crash["boot"] == tag for crash in rec.get("bugchecks", []))):
        return False
    try:
        serial = (root / f"serial-{tag}.log").read_bytes().decode("ascii", "replace")
    except OSError:
        return False
    return phase1_poweroff_receipt([line.rstrip() for line in serial.split("\n")[:-1]])


def evaluate(root, rec):
    snapshot = root / "SNAP.BMP"
    jpeg = root / "SNAP.JPG"
    host = dict(rec["host"], exchange_files=[])
    if rec["system"] != "95":
        host["viewer_ui_evidence"] = preview_evidence(root / "screens" / "viewer-ui.png", rec["lines"],
                                                      host.get("viewer_ui_sha256"))
    for name in RETURNED:
        file = root / name
        expected = rec.get("evidence_sha256", {}).get(name)
        if expected and file.is_file() and video.sha256(file) == expected:
            host["exchange_files"].append(name)
    host["mode_2000"] = rec.get("mode_2000")
    rows = viewcheck.evaluate(rec["system"], rec["frames"], rec["logs"],
                              snapshot.read_bytes() if snapshot.is_file() else b"", rec["lines"], host,
                              jpeg.read_bytes() if jpeg.is_file() else b"")
    if rec.get("model_config_total") is not None:
        total = rec["model_config_total"]
        try:
            transfers = [(row.get("requested"), row.get("actual")) for row in model_trace_rows(root / "uvcsim.jsonl")
                         if row.get("event") == "control" and row.get("request_type") == 0x80
                         and row.get("request") == 6 and row.get("value") == 0x0200
                         and row.get("index") == 0 and type(row.get("status")) is int and row["status"] == 0]
            read = any(type(request) is int and type(actual) is int and request >= total and actual == total
                       for request, actual in transfers)
            detail = f"Expected {total} bytes; successful configuration reads (requested, actual): {transfers}"
        except (OSError, ValueError, TypeError, AttributeError) as exc:
            read, detail = False, f"Cannot read configuration transfers from simulator trace: {exc}"
        rows.append(viewcheck.row("model-configuration-read", "PASS" if read else "FAIL", detail))
    if rec.get("error"):
        rows.append(viewcheck.row("host-run", "FAIL", rec["error"]))
    for crash in rec.get("bugchecks", []):
        rows.append(viewcheck.row("guest bugcheck", "FAIL",
                                  f"{crash['boot']}: {crash['stop']} ({crash['screenshot']})"))
    boot_exits = rec.get("boot_exits", [])
    if rec["system"] in viewcheck.BOOTS_9X:
        rows.extend(viewcheck.poweroff_checks(rec["system"], boot_exits))
        return rows, int(any(r["verdict"] == "FAIL" for r in rows))
    if rec["system"] in ("2000", "xp") and not boot_exits:
        rows.append(viewcheck.row("guest-exit", "FAIL", "no NT boot shutdown receipts"))
    for boot in boot_exits:
        shutdown = boot.get("shutdown") or {}
        reason = shutdown.get("reason")
        guest = shutdown.get("guest")
        startup_stop = boot.get("startup_stop")
        phase1_reset = reason == "guest-reset" and startup_stop == "phase 1 power-off reset"
        if reason == "guest-shutdown":
            shutdown_read = guest is True and boot.get("poweroff_requested", True)
        elif reason == "guest-reset":
            if phase1_reset:
                shutdown_read = guest is True and saved_phase1_poweroff(root, rec, boot)
            else:
                shutdown_read = guest is True and (boot.get("before_camera", True)
                                and (startup_stop == SETUP_POWEROFF_RESET
                                     or (boot.get("cold_start_reset") and not boot.get("poweroff_requested"))))
        else:
            shutdown_read = (guest is False and reason == "host-qmp-quit"
                             and ((boot.get("poweroff_requested") and boot.get(SAFE_POWEROFF_SCREEN_KEY))
                                  or startup_stop == COLD_START_HOST_QUIT))
        monitor_failed = (boot.get("monitor_ready", not phase1_reset) is not True
                          or boot.get("monitor_finished", not phase1_reset) is not True
                          or boot.get("monitor_error") or boot.get("unexpected_reset") is not None)
        if boot["unexpected"] or boot["code"] != 0 or not shutdown_read or monitor_failed:
            reason = reason or "SHUTDOWN not observed"
            reset = ", unexpected QMP RESET observed" if boot.get("unexpected_reset") is not None else ""
            rows.append(viewcheck.row("guest-exit", "FAIL",
                                      f"{boot['boot']}: QEMU exit={boot['code']}, reason={reason}{reset}"))
    return rows, int(any(r["verdict"] == "FAIL" for r in rows))


def print_evidence(root, logs, lines):
    def emit(name, body, limit=None):
        print(f"--- {name} ---")
        if not body or not body.strip():
            print("(empty)" if body is not None else "(unavailable)")
            return
        body = body.splitlines()
        if limit and len(body) > limit:
            print(f"(last {limit} of {len(body)} lines)")
            body = body[-limit:]
        for line in body:
            print("".join(c if c == "\t" or " " <= c <= "~" else f"\\x{ord(c):02x}" for c in line))

    for name in ("controller-inf", "controller-bind", "camera-id", "camera-inf", *SETUP_LOGS):
        blocks = [(key, value) for key, value in logs.items()
                  if key == name or key.startswith((name + "#", name + "-"))]
        for key, value in blocks or [(name, None)]:
            emit(key, value, limit=80)
    for key, name in (("list", "LIST.TXT"), ("test", "VIEW.TXT"), ("bmp", "BMP.TXT"), ("jpg", "JPG.TXT")):
        file = root / name
        body = file.read_bytes().decode("latin-1") if file.is_file() else logs.get("viewer-" + key)
        emit(f"{name} (viewer-{key})", body)
    for key in ("install-pre", "install-plug", "install-post", "install-failure"):
        if key in logs:
            emit(key, logs[key])
    emit("guest diagnostics", "\n".join(line for line in lines if line.startswith((
        "G USB2 ", "G STAGE ", "G FIND ", "G DRIVER ", "G KS ", "G MEDIA ", "G VIEW ", "G CRASHCONTROL ",
        "E0 EXIT ", "E0 LOG-MISSING "))) or None)


def report(rows, code):
    for row in rows:
        print("%-7s %-18s %s" % (row["verdict"], row["check"], row["why"]))
    print(f"exit {code}")
    return code


def leg(a, reading):
    if a.system == "xp":
        os.environ["RDCU_QEMU_ACCEL"] = "tcg"
    a.work = a.run
    r = reading(a)
    if Path(r.dir).exists():
        raise ValueError("reading directory already exists: " + r.dir)
    root = Path(r.dir)
    error = None
    model_hashes = {}
    if a.camera == "uvcsim":
        model_hashes = {path.name: video.sha256(path) for path in simulator_files(a.model)}
    try:
        r.prepare()
        for name, digest in model_hashes.items():
            r.note(f"camera model SHA-256 {digest}  {name}")
        r.setup_boot()
        r.leg()
    except Exception as exc:
        error = r.boot_error(exc)
        r.note("stopped: " + error)
    finally:
        try:
            r.cleanup_children()
        except (OSError, RuntimeError, subprocess.SubprocessError) as exc:
            detail = "child cleanup failed: " + str(exc)
            r.note(detail)
            error = f"{error}; {detail}" if error else detail
    logs, files, host = r.collect() if hasattr(r, "exchange") else ({}, {}, {})
    rec = dict(system=a.system, camera=a.camera, frames=a.frames, base=Path(a.base).name,
               logs=logs, evidence_sha256=files, host=host, lines=r.texts()["com"], error=error,
               package_sha256={name: video.sha256(path) for name, path in package_inputs(a).items()})
    if r.boot_exits:
        rec["boot_exits"] = r.boot_exits
    if r.bugchecks:
        rec["bugchecks"] = r.bugchecks
    if r.keep_disk and (root / "disk.qcow2").is_file():
        rec["retained_overlay"] = str((root / "disk.qcow2").resolve())
        r.note("retained overlay: " + rec["retained_overlay"])
    if a.system == "2000":
        rec["mode_2000"] = a.mode_2000
    if a.restore_usb2:
        rec["usb2_restore_sha256"] = video.sha256(a.restore_usb2)
    if a.camera == "uvcsim":
        rec["model_sha256"] = model_hashes
        if model_options(a):
            rec["model_options"] = model_options(a)
            rec["model_config_total"] = a.config_total
    if a.system in OLD:
        _, names, _, _, media_hash = SETUP_MEDIA[a.system]
        rec.update(media_sha256=media_hash, ks_source_sha256={
            name: video.sha256(Path(a.ks_source, name)) for name in names})
    rows, code = evaluate(root, rec)
    rec.update(checks=rows, exit=code)
    (root / "result.json").write_text(json.dumps(rec, indent=2) + "\n", encoding="ascii")
    print_evidence(root, logs, rec["lines"])
    if r.guest_proc is None or r.guest_proc.poll() is not None:
        for name in ("disk.qcow2", "stick.qcow2", "viewer.qcow2", "seed.raw", "g.ppm"):
            if name == "disk.qcow2" and r.keep_disk:
                continue
            try:
                (root / name).unlink(missing_ok=True)
            except OSError as exc:
                r.note(f"could not remove {name}: {exc}")
    return report(rows, code)


def model_options(a):
    options = []
    if getattr(a, "config_total", None) is not None:
        options += ["--config-total", str(a.config_total)]
    if getattr(a, "audio_stub", False):
        options += ["--audio-stub"]
    if getattr(a, "yuy2_only", False):
        options += ["--yuy2-only"]
    return options


def probe_model(path, config_total=None, audio_stub=False, yuy2_only=False):
    import runpy

    try:
        model = runpy.run_path(path)
        if "camera_for" in model:
            camera_type = model["camera_for"]("YUY2")
            frame = model["vector"]("YUY2", 160, 120, 1)
        else:
            camera_type = model["Camera"]
            frame = model["yuy2_frame"](160, 120, 1)
        options = {}
        if config_total is not None:
            options["config_total"] = config_total
        if audio_stub:
            options["audio_stub"] = audio_stub
        if yuy2_only:
            options["yuy2_only"] = yuy2_only
        camera = camera_type(vid=CAMERA_VID, pid=CAMERA_PID, h264="none", **options)
        return len(frame), camera.device[8:12], bytes(camera.configuration("high"))
    except (Exception, SystemExit) as exc:
        raise ValueError(f"cannot probe camera model {Path(path).name}: {exc}") from exc


def preflight(a, reading, q):
    def require(condition, detail):
        if not condition:
            raise ValueError("host preflight: " + detail)

    # Exercise the real overlay and FAT16 exchange without starting QEMU.
    with tempfile.TemporaryDirectory(dir=a.run, prefix="view-preflight-") as work:
        a.work = work
        r = reading(a)
        r.prepare()
        args = r.qemu_args(r.viewer_boot)
        setup_args = r.qemu_args("setup")
        controller = SP3_CONTROLLER if r.rdc_2000 else video.CONTROLLER
        require((controller in args) == (a.system != "95"), "unexpected viewer boot controller")
        require((controller in setup_args) == r.rdc_2000, "unexpected setup boot controller")
        if a.camera == "brio":
            plug = r.plug_args(r.viewer_boot)
            require(plug.get("driver") == "usb-host" and plug.get("isobufs") == 16
                    and plug.get("isobsize") == 128, "unexpected Brio usb-host settings")
        require("ide-hd,drive=out0,bus=ide.1,unit=0" in args, "viewer boot lacks the exchange disk")
        require(r.exchange not in " ".join(setup_args), "exchange disk attached during setup")
        marker = q.fat_read_file(r.qimg, r.exchange, EXCHANGE_MARK, r.dir, strict=True)
        require(marker == b"RDC viewer\r\n", "exchange disk marker did not read back")
        medium = Path(r.medium)
        monitor = f"tcp:127.0.0.1:{r.qmp + 3},server=on,wait=off"
        for tag in viewcheck.BOOTS_9X.get(a.system, ("setup", r.viewer_boot)):
            require(monitor in r.qemu_args(tag), f"shutdown QMP monitor missing from {tag}")
        if a.system in ("2000", "xp"):
            setup = (medium / "E0SETUP.CMD").read_text(encoding="ascii")
            configure_crash = r"cscript //nologo %1:\CRASHCTL.VBS" + "\nif errorlevel 1 goto fail\n"
            require(0 <= setup.find(configure_crash) < setup.find("echo E0 SETUP OK"),
                    "CrashControl must be verified before setup completes")
        if a.system in OLD:
            source, names, _, _, _ = SETUP_MEDIA[a.system]
            r.setup_watcher("9x")
            require({f.name for f in (medium / source).iterdir()} == set(names), "unexpected loose KS files")
            cd = "if=none,id=cd0,media=cdrom,readonly=on,file=" + a.cdrom
            for tag in ("setup", "b1", "b2", "b3"):
                args_for_boot = r.qemu_args(tag)
                require(cd in args_for_boot and "ide-cd,drive=cd0,bus=ide.1,unit=1" in args_for_boot,
                        f"setup CD missing from {tag}")
        if r.inbox_2000:
            require(video.CONTROLLER in r.qemu_args("b1"), "EHCI missing from the first poller boot")
            require((medium / "USB2FIX.CMD").read_bytes() == Path(a.restore_usb2).read_bytes(), "wrong USB2 restore input")
            setup = (medium / "E0SETUP.CMD").read_text(encoding="ascii")
            restore = setup.find(r"call %1:\USB2FIX.CMD")
            require(0 <= restore < setup.find("echo E0 SETUP OK"), "USB2 restore must run before setup completes")
            batch = (medium / "E0LEG.CMD").read_text(encoding="ascii")
            require(0 <= batch.find("G USB2 poller=ok") < batch.find("midiinst.exe stage")
                    < batch.find("find usbehci 420") < batch.find("E0 WANT plug"),
                    "unexpected USB2, staging and plug order")
            require("find rdcuvdu 420" in batch and "havedisk" not in batch, "unexpected Windows 2000 camera bind sequence")
        if r.rdc_2000:
            for tag in ("setup", "setup-2", "b1", "b1-start2", "b2", "b2-start2"):
                launch = r.qemu_args(tag)
                require((r.exchange in " ".join(launch)) == tag.startswith("b2"),
                        f"unexpected SP3 exchange disk placement on {tag}")
                require(launch[:len(SP3_HW)] == SP3_HW and SP3_CONTROLLER in launch
                        and "ide-hd,drive=hd0,bus=ide.0,unit=0" in launch
                        and "ide-hd,drive=md0,bus=ide.0,unit=1" in launch
                        and "cirrus-vga,id=e0vga,addr=0x2" in launch
                        and "-audiodev" not in launch, f"unexpected SP3 machine profile on {tag}")
            batch = (medium / "E0LEG.CMD").read_text(encoding="ascii")
            require(0 <= batch.find(r"stage C:\VIDPKG\rdcuehci.inf")
                    < batch.find(r"RDCUDEV.EXE update C:\VIDPKG\rdcuehci.inf")
                    < batch.find(r"stage C:\VIDPKG\rdcuvdu.inf"), "unexpected SP3 controller bind order")
            require(f'"{SP3_EHCI_ID}"' in batch
                    and 'if not "%BIND%"=="0" if not "%BIND%"=="3" goto stagefail' in batch,
                    "unexpected SP3 forced update hardware ID or status gate")
        if a.system == "xp":
            require(video.CONTROLLER not in r.qemu_args("b1"), "EHCI attached before INF staging")
            require(r.p.get("signing_ignore"), "XP setup must enable system-default driver-signing Ignore")
        if r.rdc_2000 or a.system == "xp":
            require(not (medium / "USB2FIX.CMD").exists(), "unexpected inbox USB 2 restore")
            batch = (medium / "E0LEG.CMD").read_text(encoding="ascii")
            require(0 <= batch.find(r"stage C:\VIDPKG\rdcuehci.inf") < batch.find(r"stage C:\VIDPKG\rdcuvdu.inf"),
                    "EHCI INF must be staged before the camera INF")
            controller = "find rdcuehci 420" if r.rdc_2000 else "find-id rdcuehci 420 " + viewcheck.XP_PCI_PREFIX
            plug = batch.find("E0 WANT plug")
            require(0 <= batch.find(controller) < plug < batch.find("find rdcuvdu 420"),
                    "unexpected controller and camera start order")
            if a.system == "xp":
                root_hub = "find-id rdcuehci 420 " + viewcheck.XP_ROOT_HUB_PREFIX
                require(batch.find(controller) < batch.find(root_hub) < batch.find("E0 WANT quiet") < plug,
                        "XP RDC root hub must start before quiet and plug")
                require(batch.find("find rdcuvdu 420") < batch.find("vidgd.exe finish-fnh")
                        < batch.find(TEST_BEGIN) < batch.find("/test "),
                        "XP must finish the hardware wizard before launching the viewer test")
        if a.camera_inf:
            require((medium / "PKG" / "rdcuvdu.inf").read_bytes() == Path(a.camera_inf).read_bytes(), "wrong camera INF")
        inputs = package_inputs(a)
        expected = set(inputs)
        if a.viewer_pending:
            expected.remove("RDCUCAM.EXE")
        require({f.name.upper() for f in (medium / "PKG").iterdir()} == {f.upper() for f in expected}, "wrong guest package files")
        for name in expected:
            require((medium / "PKG" / name).read_bytes() == inputs[name].read_bytes(),
                    f"wrong staged bytes for {name}")
        if a.system == "xp":
            launch, _ = q.accel_args(a.qemu, args, env={"RDCU_QEMU_ACCEL": "tcg"}, guest=a.system)
            require(launch[launch.index("-smp") + 1] == "1"
                    and launch[launch.index("-accel") + 1].startswith("tcg"), "unexpected XP RTM machine profile")
        if a.camera == "uvcsim":
            frame_size, ids, desc = probe_model(a.model, a.config_total, a.audio_stub, a.yuy2_only)
            require(frame_size == 160 * 120 * 2, "unexpected YUY2 frame size")
            require(ids == struct.pack("<HH", CAMERA_VID, CAMERA_PID), "unexpected camera VID/PID")
            require(bytes((9, 4, 0, 0, 1, 14, 1, 0, 0)) in desc, "missing VideoControl interface 0")
            require(bytes((9, 4, 1, 0, 0, 14, 2, 0, 0)) in desc, "missing VideoStreaming interface 1")
            if a.config_total is not None:
                require(len(desc) == struct.unpack_from("<H", desc, 2)[0] == a.config_total,
                        "unexpected configuration descriptor length")
    if a.viewer_pending:
        print("PARTIAL %s %s: overlay, controller and FAT16 exchange pass; RDCUCAM.EXE missing"
              % (a.camera, a.system))
        return 4
    mode = f" ({a.mode_2000})" if a.system == "2000" else ""
    config = f" ({a.config_total}-byte configuration)" if a.config_total is not None else ""
    print(f"PASS {a.camera} {a.system}{mode}{config}: viewer package, overlay, controller and FAT16 exchange")
    if a.sp3_warm_restart:
        print("SP3 logon recovery: one warm Restart per cold start")
    return 0


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    sub = parser.add_subparsers(dest="cmd", required=True)
    sub.add_parser("selftest")
    check = sub.add_parser("check")
    check.add_argument("directory", type=Path)
    for name in ("leg", "host-preflight"):
        p = sub.add_parser(name)
        p.add_argument("--system", choices=SYSTEMS, required=True)
        p.add_argument("--camera", choices=("brio", "uvcsim", "none"), required=True)
        p.add_argument("--config-total", type=int)
        p.add_argument("--audio-stub", action="store_true")
        p.add_argument("--yuy2-only", action="store_true")
        p.add_argument("--qemu-firmware")
        p.add_argument("--sp3-warm-restart", action="store_true")
        for arg in ("base", "windows", "qemu", "run", "e0cm"):
            p.add_argument("--" + arg, required=True)
        p.add_argument("--pkg", dest="package", required=True)
        p.add_argument("--frames", type=int, default=30)
        p.add_argument("--port", type=int, required=True)
        p.add_argument("--controller-2000", dest="mode_2000", choices=MODE_2000)
        for arg in ("cdrom", "ks-source", "restore-usb2", "model", "camera-inf", "ehci-package"):
            p.add_argument("--" + arg)
    a = parser.parse_args()
    if a.cmd == "selftest":
        suite = unittest.defaultTestLoader.loadTestsFromNames(("test_viewcheck", "test_camsim_big", "test_resolve_sel"))
        return int(not unittest.TextTestRunner(stream=sys.stdout).run(suite).wasSuccessful())
    if a.cmd == "check":
        rec = json.loads((a.directory / "result.json").read_text(encoding="ascii"))
        return report(*evaluate(a.directory, rec))
    if a.cmd == "leg" and (os.environ.get("GUESTQ_OWNER") != "viewer"
                           or not re.fullmatch(r"viewer-[a-z0-9-]+", os.environ.get("GUESTQ_ID", ""))
                           or str(a.port) != os.environ.get("GUESTQ_PORTBASE")):
        parser.error("run the leg through guestq as viewer")
    try:
        run_e0, q = configure(a)
        reading = make_reading(run_e0, q)
        return leg(a, reading) if a.cmd == "leg" else preflight(a, reading, q)
    except (ValueError, OSError, RuntimeError, subprocess.SubprocessError) as exc:
        print(str(exc), file=sys.stderr)
        return 4


if __name__ == "__main__":
    sys.exit(main())
