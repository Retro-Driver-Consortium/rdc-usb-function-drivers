"""Host support for the NT USB system and Setup readings."""
# Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
import importlib
import json
import os
import re
import shutil
import struct
import sys
from types import SimpleNamespace

CHECKS = []
EVENTS = []
OBSERVED = {}


def load_windows(path):
    if not path:
        repo = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", "..", ".."))
        path = os.environ.get("RDCU_WINDOWS") or os.path.join(repo, "..", "rdc-usb-windows")
    folder = os.path.join(os.path.abspath(path), "tests", "guests", "nt")
    for name in ("ntvm", "floppy"):
        if not os.path.isfile(os.path.join(folder, name + ".py")):
            raise FileNotFoundError("no %s.py under --windows tests/guests/nt" % name)
    sys.path.insert(0, folder)
    return importlib.import_module("ntvm"), importlib.import_module("floppy")


def reset():
    CHECKS.clear()
    EVENTS.clear()
    OBSERVED.clear()


def check(name, value, reason=""):
    CHECKS.append({"name": name, "outcome": "not-read" if value is None else "pass" if value else "fail",
                   "reason": reason})


def event(text):
    EVENTS.append(text)
    # These are the scratch flow's explicit failed observations. A timeout or an
    # unanswered screen leaves the reading unfinished, rather than failing a check.
    if "Setup found no hard disk" in text or "loader message:" in text:
        check(text, False)


def observe(name, value):
    OBSERVED[name] = value


def verdict(checks, events, refused=False):
    if refused:
        return 4
    if any(re.search(r"STOP screen|blue screen:", x) for x in events):
        return 3
    if any(c["outcome"] == "fail" for c in checks):
        return 1
    if not checks or any(c["outcome"] == "not-read" for c in checks):
        return 2
    return 0


def finish(folder, refused=False):
    code = verdict(CHECKS, EVENTS, refused)
    with open(os.path.join(folder, "result.json"), "w") as f:
        json.dump({"exit": code, "verdict": ("PASS", "FAIL", "NOT FINISHED", "STOP", "REFUSED")[code],
                   "checks": CHECKS, "observed": OBSERVED, "events": EVENTS}, f, indent=2)
        f.write("\n")
    return code


def execute(a, run, required):
    reset()
    if os.path.exists(a.run) and (not os.path.isdir(a.run) or os.listdir(a.run)):
        print("refused: --run must be an empty folder", file=sys.stderr)
        return 4
    os.makedirs(a.run, exist_ok=True)
    try:
        for path in required:
            if not path or not (os.path.isfile(path) or shutil.which(path)):
                raise FileNotFoundError("missing input: %s" % path)
        load_windows(a.windows)
    except (OSError, ImportError) as e:
        check("inputs", None, str(e))
        return finish(a.run, refused=True)
    try:
        return run(a)
    except (KeyboardInterrupt, Exception) as e:
        check("reading completed", None, "%s: %s" % (type(e).__name__, e))
        return finish(a.run)


def fat12_files(path):
    """Read back through FAT12 chains without the guest floppy helper."""
    with open(path, "rb") as f:
        b = f.read()
    sec, spc, res, fats, entries, total, media, spf = struct.unpack_from("<HBHBHHBH", b, 11)
    assert sec == 512 and total == 5760 and spc == 2 and b[510:512] == b"\x55\xaa"
    fat = b[res * sec:(res + spf) * sec]
    assert fat == b[(res + spf) * sec:(res + 2 * spf) * sec]
    root = (res + fats * spf) * sec
    data = root + ((entries * 32 + sec - 1) // sec) * sec
    out = {}
    for off in range(root, root + entries * 32, 32):
        e = b[off:off + 32]
        if e[0] == 0:
            break
        if e[0] == 0xe5 or e[11] & 0x18:
            continue
        name = e[:8].decode("ascii").rstrip() + ("." + e[8:11].decode("ascii").rstrip() if e[8:11].strip() else "")
        cluster = struct.unpack_from("<H", e, 26)[0]
        size = struct.unpack_from("<I", e, 28)[0]
        chunks, seen = [], set()
        while cluster >= 2 and cluster < 0xff8:
            assert cluster not in seen
            seen.add(cluster)
            start = data + (cluster - 2) * spc * sec
            chunks.append(b[start:start + spc * sec])
            pos = cluster * 3 // 2
            value = struct.unpack_from("<H", fat, pos)[0]
            cluster = value >> 4 if cluster & 1 else value & 0xfff
        out[name] = b"".join(chunks)[:size]
        assert len(out[name]) == size
    return out


class Suite:
    def __init__(self, work):
        os.makedirs(work, exist_ok=True)
        self.work, self.count, self.failed = work, 0, 0

    def ok(self, name, value):
        self.count += 1
        if not value:
            self.failed += 1
        print("%s %s" % ("PASS" if value else "FAIL", name))

    def end(self):
        print("selftest: %d checks, %d failed" % (self.count, self.failed))
        return 1 if self.failed else 0


def common_tests(module, suite, setup=False):
    # A fixture for ntvm's per-system machine options; no checkout or guest is needed.
    systems = {s: dict(cpu="pentium,-apic" if s == "nt351" else "pentium", mem=64,
                       extra=["-icount", "shift=auto,sleep=on"] if s == "nt351" else [])
               for s in ("nt31", "nt35", "nt351", "nt40")}
    expected = {
        "xhci": ["qemu-xhci,id=x1,addr=0x5"],
        "uhci": ["piix3-usb-uhci,id=x1,addr=0x5"],
        "ohci": ["pci-ohci,id=x1,addr=0x5"],
        "ehci": ["ich9-usb-ehci1,id=x1,addr=1d.7,multifunction=on",
                 "ich9-usb-uhci1,masterbus=x1.0,firstport=0,addr=1d.0,multifunction=on",
                 "ich9-usb-uhci2,masterbus=x1.0,firstport=2,addr=1d.1,multifunction=on",
                 "ich9-usb-uhci3,masterbus=x1.0,firstport=4,addr=1d.2,multifunction=on"]}
    for system in systems:
        for ctl, devices in expected.items():
            a = SimpleNamespace(system=system, controller=ctl, run=suite.work, qemu="qemu", port=46100,
                                trace="usb_*", cd="setup.iso", floppies="boot.img,second.img")
            module.configure(a, SimpleNamespace(SYSTEMS=systems), None)
            if setup:
                cmds = [module.qemu_args(1, False, "boot.img"), module.qemu_args(2, True, None)]
            else:
                module.disk = "system.img"
                cmds = [module.qemu_args(1), module.qemu_args(0, True, "install.img")]
            for phase, cmd in enumerate(cmds):
                devs = [cmd[i + 1] for i, x in enumerate(cmd) if x == "-device"]
                suite.ok("%s %s phase %d controllers" % (system, ctl, phase),
                         [d for d in devs if d.startswith(("qemu-xhci,", "piix3-usb-uhci,", "pci-ohci,", "ich9-usb-"))] == devices)
                suite.ok("%s %s phase %d machine" % (system, ctl, phase),
                         cmd[cmd.index("-cpu") + 1] == systems[system]["cpu"] and
                         cmd[cmd.index("-m") + 1] == "64" and (("floppy.drive-type=288" in cmd) == setup) and
                         (("-icount" in cmd) == (system == "nt351")))
                usb = [d for d in devs if d.startswith("usb-storage,")]
                if setup:
                    suite.ok("%s %s phase %d USB boot" % (system, ctl, phase),
                             len(usb) == 1 and ("bootindex=0" in usb[0]) == bool(phase) and
                             not any("if=ide,index=0" in x for x in cmd))
                    suite.ok("%s %s phase %d CD" % (system, ctl, phase),
                             ("lsi53c810,id=scsi0,addr=0x7" in devs) == (system == "nt35") and
                             (any("if=ide,index=2" in x for x in cmd) == (system != "nt35")))
                else:
                    suite.ok("%s %s phase %d disk route" % (system, ctl, phase),
                             (len(usb) == 1 and "bus=x1.0,port=1" in usb[0] and "bootindex=0" in usb[0] and
                              not any("if=ide,index=0" in x for x in cmd)) if phase == 0 else
                             not usb and any("if=ide,index=0" in x for x in cmd))
                    suite.ok("%s %s phase %d trace" % (system, ctl, phase), "-trace" in cmd and "usb_*" in cmd and "-D" in cmd)
                    suite.ok("%s %s phase %d install source" % (system, ctl, phase),
                             ("file=%s,if=ide,index=1,format=raw" % os.path.join(suite.work, "install-source.img") in cmd)
                             == (system == "nt31" and phase == 1))
    if setup:
        files = [("EMPTY.TXT", b""), ("ODD.BIN", bytes(range(256)) * 9),
                 ("LARGE.SYS", b"large\x00" * 300000), ("TAIL.TXT", b"tail")]
        image = os.path.join(suite.work, "fat12.img")
        module.make288(image, files, "RDCUOEM")
        suite.ok("2.88 MB image length", os.path.getsize(image) == 2880 * 1024)
        suite.ok("FAT12 read-back, empty and odd and multi-cluster files", fat12_files(image) == dict(files))
    passed = [{"outcome": "pass"}]
    for checks, logs, refused, want in (
            (passed, [], False, 0), ([{"outcome": "fail"}], [], False, 1),
            ([{"outcome": "not-read"}], ["phase 1: timeout"], False, 2),
            ([], [], False, 2), (passed, ["phase 1: STOP screen"], False, 3),
            (passed, ["start 1: FAILED at boot: blue screen: STOP 0x7b"], False, 3),
            (passed, [], True, 4)):
        suite.ok("verdict %d from made-up logs" % want, verdict(checks, logs, refused) == want)
    reset()
    event("phase 1: Setup found no hard disk")
    suite.ok("no hard disk fails", verdict(CHECKS, EVENTS) == 1)
    reset()
    event("phase 2: loader message: NTLDR is missing")
    suite.ok("loader message fails", verdict(CHECKS, EVENTS) == 1)
    reset()

    resultdir = os.path.join(suite.work, "results")
    os.makedirs(resultdir, exist_ok=True)
    for value, want in ((True, 0), (False, 1), (None, 2)):
        reset()
        check("made-up check", value, "fixture")
        code = finish(resultdir)
        with open(os.path.join(resultdir, "result.json")) as f:
            result = json.load(f)
        suite.ok("result.json outcome %d" % want, code == result["exit"] == want and
                 result["checks"][0] == CHECKS[0])
    reset()
