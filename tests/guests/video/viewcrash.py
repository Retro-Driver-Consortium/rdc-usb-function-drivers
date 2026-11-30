# Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
"""Collect viewer shutdown and NT crash evidence on a dedicated QMP connection."""

import json
from pathlib import Path
import re
import socket
import subprocess
import threading
import time


SETUP = r'''Set sh = CreateObject("WScript.Shell")
key = "HKLM\SYSTEM\CurrentControlSet\Control\CrashControl\"
dir = sh.ExpandEnvironmentStrings("%SystemRoot%") & "\Minidump"
sh.RegWrite key & "AutoReboot", 0, "REG_DWORD"
sh.RegWrite key & "CrashDumpEnabled", 3, "REG_DWORD"
sh.RegWrite key & "MinidumpDir", dir, "REG_EXPAND_SZ"
If sh.RegRead(key & "AutoReboot") <> 0 Then WScript.Quit 1
If sh.RegRead(key & "CrashDumpEnabled") <> 3 Then WScript.Quit 1
If sh.RegRead(key & "MinidumpDir") <> dir Then WScript.Quit 1
Set fs = CreateObject("Scripting.FileSystemObject")
If Not fs.FolderExists(dir) Then fs.CreateFolder dir
'''

SAMPLE_SECONDS = 5
DUMP_SECONDS = 90
POWEROFF_SECONDS = 30


def has_blue_screen(screen):
    blue = samples = white_rows = 0
    for y in range(0, screen.h, 3):
        white = False
        for x in range(0, screen.w, 5):
            r, g, b = screen.px(x, y)
            blue += r <= 24 and g <= 30 and b >= 95
            white |= min(r, g, b) >= 180
            samples += 1
        white_rows += white
    return blue * 10 >= samples * 8 and white_rows >= 4


def stop_text(text):
    for line in text.splitlines():
        if re.search(r"\bSTOP(?:\s*[:;]\s*|\s+)0\s*x\s*[\da-f]+", line, re.I):
            return " ".join(line.split()).encode("ascii", "replace").decode("ascii")
    return None


def unexpected_exit(code, reason, poweroff, safe_screen=False):
    return code != 0 or not poweroff or not (
        reason == "guest-shutdown" or (reason == "host-qmp-quit" and safe_screen))


class Monitor:
    def __init__(self, port, root, tag, q, ocr, note, *, poweroff_process=None):
        self.port, self.tag, self.q = port, tag, q
        self.ocr, self.note = ocr, note
        self.ppm = Path(root, f"{tag}-crash.ppm").resolve()
        self.png = Path(root, "screens", f"{tag}-bugcheck.png")
        self.blue_png = Path(root, "screens", f"{tag}-blue-screen.png")
        self.ready = False
        self.error = None
        self.shutdown = None
        self.camera_attach = threading.Event()
        self.expect_warm_reset = threading.Event()
        self.guest_reset = threading.Event()
        self.unexpected_reset = None
        self.bugcheck = None
        self.deadline = None
        self.blue_sample = None
        self.poweroff_process = poweroff_process
        self.serial = Path(root, f"serial-{tag}.log")
        self.last_without_request = None
        self.requested_at = None
        self.shutdown_at = None
        self.exit_at = None
        self.exit_code = None

    def read_poweroff(self):
        if self.poweroff_process is None or self.tag == "setup" or self.requested_at is not None:
            return
        checked_at = time.monotonic()
        if "E0 POWEROFF" in self.q.serial_lines(str(self.serial)):
            # Using the last check without the marker keeps the deadline
            # from slipping while the host is busy with the dialog watcher.
            self.requested_at = checked_at if self.last_without_request is None else self.last_without_request
        else:
            self.last_without_request = checked_at

    def screen(self):
        screen = self.q.read_ppm(self.ppm)
        if not has_blue_screen(screen):
            self.blue_sample = None
            return
        self.q.write_png(str(self.blue_png), screen)
        try:
            text = self.ocr("-Image", self.blue_png.resolve())
        except (OSError, subprocess.SubprocessError) as exc:
            self.note(f"{self.tag}: bugcheck OCR failed: {exc}")
            text = ""
        stop = stop_text(text)
        text = " ".join(text.lower().split())
        if stop is None and "physical memory dump" in text:
            stop = "STOP code unreadable (Windows dump text)"
        if stop is None and self.camera_attach.is_set() and (screen.w, screen.h) != (720, 400):
            # A single blue frame or a VGA text-mode message is insufficient.
            sample = (screen.w, screen.h, screen.digest())
            if sample == self.blue_sample:
                stop = "STOP code unreadable (suspected bugcheck)"
            self.blue_sample = sample
        if stop is None:
            return
        if self.bugcheck is None:
            self.deadline = time.monotonic() + DUMP_SECONDS
        self.bugcheck = dict(boot=self.tag, screenshot=f"screens/{self.png.name}", stop=stop)
        self.q.write_png(str(self.png), screen)
        self.note(f"{self.tag}: guest bugcheck: {self.bugcheck['stop']}")

    def run(self):
        try:
            with socket.create_connection(("127.0.0.1", self.port), timeout=2) as conn:
                conn.settimeout(0.5)
                self.listen(conn)
            if self.poweroff_process is not None and self.shutdown_at is not None and self.requested_at is not None:
                remaining = max(0, self.requested_at + POWEROFF_SECONDS - time.monotonic())
                try:
                    self.exit_code = self.poweroff_process.wait(timeout=remaining)
                    self.exit_at = time.monotonic()
                except subprocess.TimeoutExpired:
                    pass
        except (OSError, KeyError, TypeError, ValueError) as exc:
            self.error = str(exc)
            self.note(f"{self.tag}: crash monitor: {exc}")
        finally:
            self.ppm.unlink(missing_ok=True)

    def listen(self, conn):
        def send(command, **fields):
            conn.sendall(json.dumps(dict(execute=command, **fields)).encode("ascii") + b"\r\n")

        pending = b""
        next_sample = None
        on_screen = False
        quit_sent = False
        while True:
            self.read_poweroff()
            try:
                data = conn.recv(65536)
            except socket.timeout:
                data = None
            if data == b"":
                return
            if data:
                lines = (pending + data).split(b"\n")
                pending = lines.pop()
                for line in lines:
                    msg = json.loads(line)
                    if not isinstance(msg, dict):
                        raise ValueError("invalid QMP message")
                    if "QMP" in msg:
                        send("qmp_capabilities", id="ready")
                    elif msg.get("id") == "ready":
                        if "return" not in msg:
                            raise ValueError("QMP capabilities refused")
                        self.ready = True
                        if self.poweroff_process is None:
                            next_sample = time.monotonic()
                    elif msg.get("event") == "SHUTDOWN":
                        self.shutdown = msg["data"]
                        if not isinstance(self.shutdown, dict):
                            raise ValueError("invalid QMP SHUTDOWN data")
                        self.read_poweroff()
                        self.shutdown_at = time.monotonic()
                        self.note(f"{self.tag}: QMP SHUTDOWN {json.dumps(self.shutdown, sort_keys=True)}")
                        return
                    elif msg.get("event") == "RESET":
                        reset = msg["data"]
                        if not isinstance(reset, dict):
                            raise ValueError("invalid QMP RESET data")
                        if (self.expect_warm_reset.is_set() and not self.camera_attach.is_set()
                                and reset.get("guest") is True and reset.get("reason") == "guest-reset"):
                            self.expect_warm_reset.clear()
                            self.guest_reset.set()
                        else:
                            self.unexpected_reset = reset
                            if self.poweroff_process is not None:
                                self.note(f"{self.tag}: QMP RESET {json.dumps(reset, sort_keys=True)}")
                                return
                    elif msg.get("id") == "screen":
                        on_screen = False
                        if "return" in msg:
                            try:
                                self.screen()
                            except (OSError, ValueError, IndexError) as exc:
                                self.note(f"{self.tag}: crash screen could not be read: {exc}")
            now = time.monotonic()
            if self.deadline is not None and now >= self.deadline and not quit_sent:
                self.note(f"{self.tag}: ending QEMU after allowing time for the guest dump")
                send("quit")
                quit_sent = True
            if (next_sample is not None and now >= next_sample and not on_screen
                    and not quit_sent and self.bugcheck is None):
                self.ppm.unlink(missing_ok=True)
                send("screendump", id="screen", arguments={"filename": str(self.ppm)})
                on_screen = True
                next_sample = now + SAMPLE_SECONDS
