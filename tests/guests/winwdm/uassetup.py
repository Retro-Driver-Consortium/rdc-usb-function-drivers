"""UAS readings of rdcumsc.sys on Windows 95 and NT 3.1 to 4.0, installed by the
package's own Setup (task 18.7).

  uassetup.py nt  --system nt40|nt351|nt35|nt31 --base IMG --pkg KIT
                  --wwdm-setup FILE --wwdm-host DIR --run DIR --qemu EXE
                  [--windows DIR] [--port N] [--timeout S] [--bulk-only]
                  [--keys N --keys-at S --keys-gap S] [--popup-keys N]
  uassetup.py w95 ...   the Windows 95 starts (its options: w95 --help)
  uassetup.py check nt|w95 DIR [--system 95rtm|95osr2] [--bulk-only] [--probe work|beat]
                  [--no-pull] [--before-marker] [--windows DIR]
                  the checks again over a run folder (w95: --system names the edition)
  uassetup.py selftest --work DIR

The class rig (run_clswdm.py, case uas-sj) puts the drivers on the guest by its
own copy steps. These readings put them there by the package's Setup, the
console route (tools\\rdcuinst\\RDCUINST.EXE /yes) that INSTALL.BAT runs, after
rdc-winwdm's own setup, with the storage set read from the package's 95\\ and
nt3-4\\ folders (rdc-usb-windows design record 0072, section 2.5). The machine
and the media are rdc-usb-windows's installer rig (--windows: a checkout whose
tests/guests/installer holds inst_ntw.py, inst_ntwin.py and inst_ntwin31.py,
only read); the device, the guest's ST lines, the QMP unplug and the checks
(stochecks.sj_checks) are this repository's.

NT: one start on one overlay. RUN.CMD runs rdc-winwdm's setup, RDCUINST /yes,
HOSTCTL start, then the storage case's lines (ST DRIVE, READ, WRITE) on the
StoreJet UAS model (usb-uas-storejet on qemu-xhci with SuperSpeed ports and
streams), writes a file and compares it, waits at ST PULL-WAIT while this
script unplugs the drive (QMP device_del), and says ST UNPLUGGED when the system
still answers. The file the guest wrote is read back from the drive's image on
the host. --bulk-only sets RdcUsbForceBulkOnly to 1 in the medium's copy of the
controller INF (test media only), so the engine refuses and the drive is run
through Bulk-Only.

The exit code: 0 every check passed, 1 a check failed, 2 the run did not
finish, 3 the guest stopped (a blue screen), 4 a file or a system missing.
"""
import argparse
import hashlib
import json
import os
import re
import shutil
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import run_clswdm as C  # noqa: E402
import stochecks  # noqa: E402

CASE = "uas-sj"                       # the class rig's case: its data files, its StoreJet device
XHCI_DEV = "qemu-xhci,id=x1,addr=0x5,p2=0,p3=4"
SYSTEMS = {
    # system: (rdc-winwdm kit, window keys, window keys-at, keys-gap, popup keys)
    "nt40": ("desktop", 0, 90, 15, 0),
    "nt351": ("nt3", 10, 90, 15, 0),
    "nt35": ("nt3", 0, 90, 15, 2),
    "nt31": ("nt3", 0, 90, 15, 0),
}


def sha256(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for b in iter(lambda: f.read(1 << 20), b""):
            h.update(b)
    return h.hexdigest()


def forcebulk(text):
    """The controller INF with RdcUsbForceBulkOnly 1 in both of its sections (the
    binary form of Windows 95 and the DWORD form of NT); refused unless both are
    there and are 0."""
    a = "HKR,,RdcUsbForceBulkOnly,3,00,00,00,00"
    b = "HKR,,RdcUsbForceBulkOnly,0x00010003,0"
    if text.count(a) != 1 or text.count(b) != 1:
        raise ValueError("controller INF lacks its two ForceBulkOnly lines")
    return text.replace(a, "HKR,,RdcUsbForceBulkOnly,3,01,00,00,00").replace(
        b, "HKR,,RdcUsbForceBulkOnly,0x00010003,1")


# ---------------------------------------------------------------- the guest's side (NT)

def nt_run_cmd(system, nt3):
    """RUN.CMD: rdc-winwdm's setup, the package's Setup, the host started, the storage case."""
    import inst_ntw as N
    H = "%SystemRoot%\\winwdm\\HOST\\HOSTCTL.EXE"
    lines = ["@echo off", "echo start > a:\\STARTED.TXT", "set M="]
    lines += ["if \"%%M%%\"==\"\" if exist %s:\\RDCMED.TAG set M=%s:" % (d, d) for d in "DEFGHIJC"]
    lines += ["echo %M%> a:\\MEDIUM.TXT", "if \"%M%\"==\"\" goto end",
              "echo %SystemRoot%> a:\\SYSROOT.TXT",
              "start /w %M%\\WWDM\\SETUP.EXE /S"] + N.exit_lines("WWSET")
    # the 1.2 kit's setup registers WDMHOST itself; the files on the medium below are the newer ones copied over it
    if nt3:
        lines += ["if not exist %SystemRoot%\\winwdm\\nul md %SystemRoot%\\winwdm"]
    lines += ["if not exist %SystemRoot%\\winwdm\\HOST\\nul md %SystemRoot%\\winwdm\\HOST",
              "copy %M%\\WWDM\\HOST\\HOSTCTL.EXE %SystemRoot%\\winwdm\\HOST\\ > nul",
              "copy %M%\\WWDM\\HOST\\WDMHOST.SYS %SystemRoot%\\winwdm\\HOST\\ > nul",
              "%s host register > a:\\HREG.TXT 2>&1" % H] + N.exit_lines("HREG")
    lines += ["dir %SystemRoot%\\winwdm > a:\\WWDIR.TXT", "dir %SystemRoot%\\winwdm\\HOST >> a:\\WWDIR.TXT"]
    lines += N.tool_lines("INST", "/yes")
    lines += ["dir %SystemRoot%\\system32\\drivers > a:\\D2.TXT"] + N.folders("I2")
    lines += ["echo FC> a:\\FC2.TXT"]
    for image in ("rdcuxhci.sys", "rdcumsc.sys", "rdcuusbd.sys"):
        target = "usbd.sys" if image == "rdcuusbd.sys" else image
        lines.append("fc /b %%SystemRoot%%\\system32\\drivers\\%s %%M%%\\PKG\\NT3-4\\%s >> a:\\FC2.TXT"
                     % (target, image.upper()))
    lines += ["%s start > a:\\START.TXT" % H, "%s hold NUL 20 > nul" % H, "echo ST BEGIN >COM1"]
    body = C.st_find("DRIVE", "f1", 18) + ["dir %S%:\\ > a:\\DIR.TXT"]
    body += C.st_compare("READ", "a:\\TESTDATA.BIN", "%S%:\\TESTDATA.BIN", "r1")
    body += ["copy a:\\RAND.BIN %S%:\\RAND1.BIN > nul"]
    body += C.st_compare("WRITE", "a:\\RAND.BIN", "%S%:\\RAND1.BIN", "w1")
    lines += [x.replace("a:\\hostctl", H) for x in body]
    # the lazy writer's time, then the host takes the drive away
    lines += ["%s hold NUL 15 > nul" % H, "echo ST PULL-WAIT >COM1", "%s hold NUL 40 > nul" % H,
              "echo ST UNPLUGGED >COM1",
              "%s tree > a:\\TREE.TXT" % H, "%s log > a:\\HLOG.TXT" % H,
              ":f1end", "echo ST END >COM1", ":end", "echo DONE > a:\\DONE.TXT"]
    return "\n".join(lines) + "\n"


def media(a, run):
    """inst_ntw's medium (the package's tools\\rdcuinst, nt3-4 and USBDRV, rdc-winwdm's setup and host files);
    --bulk-only puts the controller INF's refusing copy in it."""
    import inst_ntw as N
    m, hashes = N.media(a, "u", run)
    if a.bulk_only:
        p = os.path.join(m, "PKG", "NT3-4", "RDCUXHCW.INF")
        with open(p, "rb") as f:
            text = f.read().decode("latin-1")
        with open(p, "wb") as f:
            f.write(forcebulk(text).encode("latin-1"))
        hashes["nt3-4\\rdcuxhcw.inf (test copy, ForceBulkOnly 1)"] = sha256(p)
    return m, hashes


def make_floppy(system, nt3, run):
    import inst_ntw as N
    stage = os.path.join(run, "floppy-files")
    os.makedirs(stage, exist_ok=True)
    files = []
    p = os.path.join(stage, "RUN.CMD")
    with open(p, "wb") as f:
        f.write(C.crlf(nt_run_cmd(system, nt3)))
    files.append(p)
    for n, b in C.data_files(CASE).items():
        q = os.path.join(stage, n)
        with open(q, "wb") as f:
            f.write(b)
        files.append(q)
    fl = os.path.join(run, "floppy.img")
    N.floppy.make(fl, files, label="UASSET")
    return fl


def nt_qemu_args(a, disk, fl, medium, stick):
    """inst_ntw's machine (the system's own, the vvfat medium on IDE 1, the floppy) with the xHCI of SuperSpeed
    ports, the StoreJet model on port 3 and QEMU's trace; the harness gives QMP."""
    import ntvm
    import oldinf as O
    run = a.run
    extra = ["-debugcon", "file:%s" % os.path.join(run, "debugcon1.log"), "-global", "isa-debugcon.iobase=0xe9",
             "-device", XHCI_DEV] + C.uas_args(stick) + C.uas_trace(run)
    args = ntvm.qemu_command(a.system, disk, 0, floppy=fl, boot="c", srcdir=medium, srcindex=1, extra=extra,
                             log=os.path.join(run, "com1-1.log"))
    args = O.with_rdvga(args[1:])
    i = args.index("-qmp")
    del args[i:i + 2]
    return args


# ---------------------------------------------------------------- the run

def make_run_class():
    import inst_ntw as N
    import inst_ntwin31 as N31
    W = N.W

    class Run(N31.Win31Run):
        def during(self):
            com = C.read(os.path.join(self.run, "com1-1.log"))
            since = time.time() - self.t_state
            if self.state == 0 and "ST PULL-WAIT" in com:
                time.sleep(3)
                try:
                    self.g.q.cmd("device_del", id="dev1")
                    W.say(self.run, "QMP device_del dev1: done")
                    self.pulled = True
                except Exception as e:
                    W.say(self.run, "QMP device_del dev1: %s" % e)
                self.state, self.t_state = 1, time.time()
            return since

        def steps(self):
            a, q = self.a, self.g.q
            self.settle("boot", 60, 420)
            r = self.dead("boot")
            if r:
                W.say(self.run, "FAILED at boot: " + r)
                return 3
            q.key("ctrl-alt-delete", 3)
            q.key("alt-u", 1)
            q.type("Administrator")
            q.key("ret")
            self.settle("logon", 30, 300)
            if self.shell == "explorer":
                q.key("ret", 3)
                q.key("ctrl-esc", 2)
                q.key("r", 2)
            else:
                q.key("alt-f", 1)
                q.key("r", 2)
            q.type("cmd\n")
            self.settle("cmd", 5, 60, 3)
            r = self.dead("cmd")
            if r:
                W.say(self.run, "FAILED before the command: " + r)
                return 3
            q.type("a:\\run\n")
            self.shot("typed")
            self.state, self.t_state, self.pulled = 0, time.time(), False
            t0 = time.time()
            fl = os.path.join(self.run, "floppy.img")
            pressed = 0
            while time.time() - t0 < a.timeout * self.scale:
                try:
                    N.floppy.get(fl, "DONE.TXT")
                    break
                except (KeyError, OSError, ValueError):
                    pass
                r = self.dead("wait")
                if r:
                    W.say(self.run, "GUEST STOPPED during the command: " + r)
                    return 3
                self.during()
                due = a.keys_at + pressed * a.keys_gap
                if pressed < a.keys and time.time() - t0 >= due * self.scale:
                    self.shot("before-key%d" % (pressed + 1))
                    q.key("ret", 1)
                    pressed += 1
                    W.say(self.run, "key %d (ret) at %d s" % (pressed, int(time.time() - t0)))
                    continue
                time.sleep(2)
            else:
                W.say(self.run, "TIMEOUT: no DONE.TXT after %d s" % a.timeout)
                self.shot("timeout")
                return 2
            W.say(self.run, "DONE.TXT arrived after %d key(s)" % pressed)
            time.sleep(5)
            r = self.dead("after")
            if r:
                W.say(self.run, "GUEST STOPPED after DONE: " + r)
                return 3
            self.shot("after-unplug")
            q.key("ctrl-alt-delete", 3)
            q.key("alt-s", 3)
            q.key("ret", 2)
            self.settle("shutdown-end", 30, 240, 10)
            r = self.dead("shutdown-end")
            if r and not r.startswith("guest status shutdown"):
                W.say(self.run, "GUEST STOPPED in shutdown: " + r)
                return 3
            W.say(self.run, "shutdown: no stop screen within 240 s (%s)" % (r or "guest still running at its shutdown screen"))
            return 0

        def go(self):
            a = self.a
            os.makedirs(self.run, exist_ok=True)
            disk = os.path.join(self.run, "disk.qcow2")
            qimg = W.qemu_img_for(a.qemu)
            medium, self.hashes = media(a, self.run)
            W.overlay(qimg, a.base, disk)
            W.say(self.run, "leg uas-%s%s: overlay on %s" % (a.system, " bulk-only" if a.bulk_only else "", a.base))
            stick = C.stick_image(qimg, CASE, self.run)
            W.say(self.run, "drive %s (FAT16, TESTDATA.BIN)" % stick)
            nt3 = SYSTEMS[a.system][0] == "nt3"
            fl = make_floppy(a.system, nt3, self.run)
            args = nt_qemu_args(a, disk, fl, medium, stick)
            self.g = W.Guest(a.qemu, args, self.run, a.port, "nt1")
            rc = 2
            try:
                rc = self.steps()
            finally:
                self.g.quit()
                W.say(self.run, "QEMU ended, exit %d" % rc)
                self.collect_to(fl, "floppy1")
                self.readback(qimg, stick)
                for f in (disk, stick, os.path.join(self.run, "vram.bin"), os.path.join(self.run, "settle.ppm"),
                          os.path.join(self.run, "floppy.img")):
                    try:
                        os.remove(f)
                    except OSError:
                        pass
            return rc

        def readback(self, qimg, stick):
            want = C.data_files(CASE)["RAND.BIN"]
            try:
                got = C.qemuguest().fat_read_file(qimg, stick, "RAND1.BIN", self.run)
                rb = {"equal": got == want, "bytes": None if got is None else len(got)}
            except Exception as e:
                rb = {"equal": None, "error": str(e)}
            with open(os.path.join(self.run, "readback.json"), "w") as f:
                json.dump({"readback": rb}, f, indent=1)
            W.say(self.run, "host readback of RAND1.BIN: %s" % rb)

    return Run


# ---------------------------------------------------------------- reading the run

def floppy_texts(run):
    d = os.path.join(run, "floppy1")
    out = {}
    if os.path.isdir(d):
        for n in os.listdir(d):
            with open(os.path.join(d, n), "rb") as f:
                out[n.upper()[:-4]] = f.read().decode("latin-1").replace("\r\n", "\n")
    return out


def exit_code(t, name):
    mo = re.match(r"\s*(\d)\s*$", t.get(name + "X") or "")
    return int(mo.group(1)) if mo else None


def nt_checks(run, bulk_only, rc):
    """[(name, passed, why)] over a run folder."""
    t = floppy_texts(run)
    rd = C.read
    com = [l.rstrip() for l in rd(os.path.join(run, "com1-1.log")).splitlines() if l.strip()]
    deb = rd(os.path.join(run, "debugcon1.log"))
    trace = rd(os.path.join(run, "qtrace.log"))
    rb = {}
    try:
        rb = json.load(open(os.path.join(run, "readback.json")))["readback"]
    except (OSError, ValueError, KeyError):
        pass
    out = []

    def check(name, good, why):
        out.append((name, bool(good), why))
    inst = t.get("INST", "") + "\n" + t.get("INSTLOG", "")
    # (a) the package's Setup installed it
    ww = t.get("WWDIR", "")
    # the 1.2 release setup registers the WDMHOST service itself: 'host register' then says it is "already there"
    check("a: rdc-winwdm is installed: its HOSTCTL.EXE is in the host folder and the WDMHOST service is registered",
          re.search(r"HOSTCTL\.EXE", ww, re.I) is not None and
          (exit_code(t, "HREG") == 0 or "already there" in t.get("HREG", "")),
          "A:\\WWDIR.TXT, HREGX.TXT; the kit's setup exit was %s" % exit_code(t, "WWSET"))
    check("a: RDCUINST /yes exit 0", exit_code(t, "INST") == 0, "A:\\INSTX.TXT")
    check("a: Setup's text names rdcumsc.sys (copied, hosted by rdc-winwdm)",
          re.search(r"rdcumsc", inst, re.I) is not None, "RDCUINST text and log")
    fc = t.get("FC2", "")
    check("a: the installed rdcumsc.sys, rdcuxhci.sys and usbd.sys are the package's bytes (FC)",
          len(re.findall(r"FC: no differences encountered", fc, re.I)) == 3, "FC2.TXT")
    # (b) the path chosen, (c) the data, (d) the unplug
    if bulk_only:
        out += bulk_only_checks(deb, trace, com, rb, rc)
    else:
        for it in stochecks.sj_checks("nt", "xhci", {"debugcon": deb, "trace": trace, "com": com,
                                                    "host": {"readback": rb}, "rc": rc}):
            out.append(("b-d: " + it["check"], it["verdict"] == "pass", it["why"]))
        check("c: host readback of the file the guest wrote is equal", rb.get("equal") is True, json.dumps(rb))
    out += unplug_checks(deb, trace, com, t, run)
    return out


def bulk_only_checks(deb, trace, com, rb, rc, w95=False):
    out = []

    def check(name, good, why):
        out.append((name, bool(good), why))
    check("b: no UAS path bound (the engine refused)", not re.search(r"^rdcumswd: UAS path bound$", deb, re.M),
          "port 0xE9 has no 'UAS path bound'")
    check("b: Bulk-Only attach (protocol 50)", re.search(r"^msc [0-9a-f]{4}:[0-9a-f]{4} interface \d+: mass storage, subclass 06 protocol 50",
                                                         deb, re.M) is not None, "msc VID:PID interface 0 ... protocol 50")
    check("b: CBW traffic after the guest storage boundary", re.search(r"usb_msd_cmd_submit\b", trace) is not None,
          "usb_msd_cmd_submit in QEMU's trace")
    check("b: no UAS command IU", not re.search(r"usb_uas_command dev \d+, tag 0x[1-9a-f][0-9a-f]*,", trace),
          "no usb_uas_command with an engine tag")
    check("b: no nonzero stream", not re.search(r"usb_xhci_xfer_start .*epid (?:3|4|7), streamid [1-9]\d*\b", trace),
          "no stream transfer")
    if w95:
        # Windows 95 has no NT host lines and no disk slots: WINWDM's own start line and the I/O Supervisor side
        check("b: storage device started", re.search(r"^WINWDM PnP: USB\\VID_174C&PID_5106\\\S+&BOT: START_DEVICE 00000000\s*$",
                                                     deb, re.M | re.I) is not None,
              "WINWDM PnP: the drive's Bulk-Only node: START_DEVICE 00000000")
        check("b: the storage upper side is the I/O Supervisor's",
              re.search(r"^rdcumswd: platform facts [0-9a-f]+, upper side ios\s*$", deb, re.M) is not None, "upper side ios")
    else:
        check("b: storage device started", re.search(r"^host: node \d+ rdcumsc start device -> 0$", deb, re.M) is not None,
              "host: node N rdcumsc start device -> 0")
        check("b: LUN 0 is an NT disk slot", re.search(r"^msc \d+ lun 0: slot 0, type 0,", deb, re.M) is not None, "slot 0")
    check("b: drive letter", any(re.match(r"^ST DRIVE [D-Z] ok$", l.strip()) for l in com), "ST DRIVE X ok")
    check("c: guest READ compare", stochecks.st_ok(com, "READ"), "ST READ ok")
    check("c: guest WRITE compare", stochecks.st_ok(com, "WRITE"), "ST WRITE ok")
    check("c: host readback equal", rb.get("equal") is True, json.dumps(rb))
    return out


def unplug_checks(deb, trace, com, t, run):
    out = []

    def check(name, good, why):
        out.append((name, bool(good), why))
    log = C.read(os.path.join(run, "host.log")) if os.path.exists(os.path.join(run, "host.log")) else ""
    runlog = C.read(os.path.join(run, "run.log")) if os.path.exists(os.path.join(run, "run.log")) else ""
    said = runlog + log
    check("d: QMP device_del of the drive done", "QMP device_del dev1: done" in said, "harness log")
    check("d: the driver saw the removal (slot 0: device removed)",
          re.search(r"^slot 0: device removed$", deb, re.M) is not None, "port 0xE9")
    check("d: the system answered after the unplug (ST UNPLUGGED, ST END)",
          any(l.strip() == "ST UNPLUGGED" for l in com) and any(l.strip() == "ST END" for l in com), "COM1")
    check("d: HOSTCTL tree answered after the unplug", "node" in t.get("TREE", "").lower() or len(t.get("TREE", "")) > 40,
          "A:\\TREE.TXT")
    check("d: no blue screen, and no stop screen within 240 s of the shutdown keys", "shutdown: no stop screen within 240 s" in said and
          "GUEST STOPPED" not in said and not any(n.startswith("text-") for n in os.listdir(run)),
          "harness log: 'shutdown: no stop screen within 240 s'; no stop screen text kept")
    return out


def hashes_of(run):
    """The installed files' hashes as the run folder holds them: the medium's hash table."""
    p = os.path.join(run, "result.json")
    try:
        return json.load(open(p)).get("package", {})
    except (OSError, ValueError):
        return {}


def diagnostics(run):
    """What the run leaves, printed so that the queue's log carries it (a box's run folder is not read back): the
    console route's text, the installed-file compares, the harness log and the driver's own lines."""
    t = floppy_texts(run)
    for name in ("WWSETX", "HREG", "WWDIR", "INST", "INSTLOG", "FC2", "I21", "TREE", "START"):
        if t.get(name):
            print("---- %s.TXT" % name)
            print("\n".join(t[name].splitlines()[:70]))
    for fn in ("host.log",):
        p = os.path.join(run, fn)
        if os.path.exists(p):
            print("---- " + fn)
            print("\n".join(C.read(p).splitlines()[-60:]))
    for fn in sorted(n for n in os.listdir(run) if n == "debugcon1.log" or n.endswith("-debugcon.log")):
        p = os.path.join(run, fn)
        if os.path.exists(p):
            lines = [l for l in C.read(p).splitlines() if re.search(r"rdcumsc|rdcumswd|rdcumsnp|slot \d|^msc |UAS|"
                                                                     r"WINWDM PnP: USB|remov|missing import|"
                                                                     r"map status|not started|START_DEVICE", l, re.I)]
            print("---- %s (%d lines)" % (fn, len(lines)))
            print("\n".join(lines[:120]))


def finish_checks(a, rc, hashes, c, keys):
    run = os.path.abspath(a.run)
    diagnostics(run)
    passed = all(p for _, p, _ in c)
    result = {"leg": "uas-" + a.system + ("-bulk-only" if a.bulk_only else ""), "base": a.base,
              "base_sha256": sha256(a.base) if a.hash_base else "not read", "package": hashes, "harness_exit": rc,
              "checks": [{"what": w, "passed": bool(p), "why": y} for w, p, y in c], "passed": passed}
    if rc == 0 and not passed:
        rc = 1
    result["exit"] = rc
    with open(os.path.join(run, "result.json"), "w") as f:
        json.dump(result, f, indent=1)
    for w, p, y in c:
        print("%s  %s  [%s]" % ("PASS" if p else "FAIL", w, y))
    for k in keys:
        print("sha256 %s %s" % (hashes.get(k, "?"), k))
    print("base sha256 %s" % result["base_sha256"])
    print("exit %d" % rc)
    return rc


def finish(a, rc, hashes):
    run = os.path.abspath(a.run)
    return finish_checks(a, rc, hashes, nt_checks(run, a.bulk_only, rc),
                         ("nt3-4\\rdcumsc.sys", "nt3-4\\rdcumscw.inf", "tools\\rdcuinst\\RDCUINST.EXE"))


def nt_main(a):
    if a.system not in SYSTEMS:
        print("no such system %s" % a.system)
        return 4
    a.leg = "u"
    kit, keys, at, gap, popup = SYSTEMS[a.system]
    if a.keys is None:
        a.keys = keys
    if a.keys_at is None:
        a.keys_at = at
    if a.keys_gap is None:
        a.keys_gap = gap
    if a.popup_keys is None:
        a.popup_keys = popup
    C.load_windows(a.windows)
    inst = os.path.join(os.path.abspath(a.windows), "tests", "guests", "installer")
    sys.path.insert(0, inst)
    import inst_ntw as N
    import inst_ntwin31 as N31
    for f in (a.base, a.qemu, a.wwdm_setup):
        if not os.path.isfile(f):
            print("missing %s" % f)
            return 4
    run = os.path.abspath(a.run)
    if os.path.exists(run) and os.listdir(run):
        raise SystemExit("%s is not empty: a reading starts from a new folder" % run)
    N.HOST_OVERLAY = True
    N.LEGS["u"] = {"system": a.system, "devices": []}
    Run = make_run_class()
    r = Run(a)
    r.popup_keys = a.popup_keys
    r.front_wizard = False
    rc = 2
    try:
        rc = r.go()
    except Exception as e:
        N.W.say(run, "harness error: %r" % e)
        rc = 2
    return finish(a, rc, getattr(r, "hashes", {}))



# ---------------------------------------------------------------- Windows 95

PROBE = {"mode": "work", "pull": True, "shut": 120}


def w95_step_lines(orig):
    r"""inst_w95's step_lines with the step "uas": the data files to C:\ST, the package's files compared with the
    installed ones (FC, sent on COM1 as RD LOG blocks), STRUN.BAT (RST95.EXE: the drive found, a file read, written
    and compared), then the pull, a wait and a marker the system still answers with."""
    def step_lines(n, k, step):
        if step != "uas":
            return orig(n, k, step)
        lines = ["echo RD STEP %d uas>COM1" % n,
                 "if not exist C:\\ST\\NUL md C:\\ST",
                 "copy C:\\RDC\\TESTDATA.BIN C:\\ST\\TESTDATA.BIN >NUL",
                 "copy C:\\RDC\\RAND.BIN C:\\ST\\RAND.BIN >NUL",
                 "if exist C:\\RDC\\OUT\\FCS.TXT del C:\\RDC\\OUT\\FCS.TXT"]
        for tag, a, b in (("msc", "C:\\WINDOWS\\SYSTEM32\\DRIVERS\\RDCUMSC.SYS", "C:\\RDC\\PKG\\95\\RDCUMSC.SYS"),
                          ("xhci", "C:\\WINDOWS\\SYSTEM32\\DRIVERS\\RDCUXHCI.SYS", "C:\\RDC\\PKG\\95\\RDCUXHCI.SYS"),
                          ("inf", "C:\\WINDOWS\\INF\\OTHER\\RDCUMSCW.INF", "C:\\RDC\\PKG\\95\\RDCUMSCW.INF"),
                          ("pdr", "C:\\WINDOWS\\SYSTEM\\IOSUBSYS\\RDCUMSIO.PDR", "C:\\RDC\\PKG\\95\\RDCUMSIO.PDR")):
            lines += ["echo FC %s %s >> C:\\RDC\\OUT\\FCS.TXT" % (tag, a),
                      "fc /b %s %s >> C:\\RDC\\OUT\\FCS.TXT" % (a, b)]
        lines += ["dir C:\\WINDOWS\\SYSTEM\\IOSUBSYS >> C:\\RDC\\OUT\\FCS.TXT",
                  "call C:\\RDC\\SEND.BAT %d-fcs C:\\RDC\\OUT\\FCS.TXT" % n]
        # --no-drive, --no-helper: no STRUN.BAT (its helper would wait for a drive that never comes)
        # --cold: the new device's boxes first; RST95.EXE beside an open one stopped the first release for good
        # (u95-man-95rtm-m3, -m7). No time in the guest ends this wait (CHOICE /t:x,90 under -icount advanced two
        # guest minutes in an hour, and a count of directory scans can end with a box still open): the batch waits
        # for a key, and the host sends it once it has seen no dialog for SETTLE_QUIET seconds.
        # --no-helper waits too: VOL beside an open box stopped the guest (u95-95rtm-a)
        if PROBE.get("settle") and (PROBE.get("nohelper") or not PROBE.get("nodrive")):
            lines += ["echo ST SETTLE-WAIT>COM1", "C:\\WINDOWS\\COMMAND\\CHOICE.COM /c:x /n >NUL",
                      "if errorlevel 1 if not errorlevel 2 echo ST SETTLE-DONE>COM1",
                      "if errorlevel 2 echo ST SETTLE-FAILED>COM1",
                      "if not errorlevel 1 echo ST SETTLE-FAILED>COM1"]
        run = "call C:\\RDC\\STRUN.BAT"
        if PROBE.get("settle"):
            run = "if errorlevel 1 if not errorlevel 2 " + run
        lines += [] if PROBE.get("nodrive") else [run]
        if PROBE.get("nohelper"):
            # no program waits beside the New Hardware Found boxes: each letter is only asked for its label, late;
            # the ST LOOK line names the letter a DOS question left standing is about
            lines += ["dir C:\\WINDOWS /s >NUL"] * 40
            # a failed settle leaves a box open: no drive is asked then (the dir and echo lines between are
            # COMMAND.COM's own and leave CHOICE's errorlevel as it was)
            asked = "if errorlevel 1 if not errorlevel 2 " if PROBE.get("settle") else ""
            for d in "DEFG":
                lines += ["echo ST LOOK %s>COM1" % d, "%svol %s:>COM1" % (asked, d)]
            lines += ["echo ST LOOK end>COM1"]
        lines += ["echo ST PULL-WAIT>COM1"]
        if PROBE["mode"] == "beat":
            # a timed wait (CHOICE /t): the first reading's way; its timer may not depend on the guest's work
            for i in range(1, 7):
                lines += ["C:\\WINDOWS\\COMMAND\\CHOICE.COM /c:x /t:x,10 /n >NUL", "echo ST BEAT pull-%d>COM1" % i]
        else:
            # work, no timer: directory scans in place of the wait, then file operations on C: and a look at D:
            for i in range(1, 9):
                lines += ["dir C:\\WINDOWS /s >NUL", "dir C:\\WINDOWS /s >NUL", "echo ST BEAT pull-%d>COM1" % i]
            # a file of this start's own: one an earlier start left cannot pass for a copy made now
            after = "C:\\ST\\AFTER%d.BIN" % n
            lines += ["echo ST PROBE begin>COM1",
                      "if exist %s del %s" % (after, after),
                      "copy C:\\ST\\TESTDATA.BIN %s >NUL" % after,
                      # COMMAND.COM's copy sets no errorlevel (CHOICE's 1 would still stand): the file is looked for
                      "if not exist %s echo ST PROBE copy-failed>COM1" % after,
                      "if exist %s echo ST PROBE copy-ok>COM1" % after,
                      "fc /b C:\\ST\\TESTDATA.BIN %s >NUL" % after,
                      "if errorlevel 1 echo ST PROBE compare-differs>COM1",
                      "if not errorlevel 1 echo ST PROBE compare-equal>COM1",
                      "dir D:\\ >C:\\ST\\DIRD.TXT",
                      "echo ST PROBE dir-d-returned>COM1",
                      "if exist D:\\NUL echo ST PROBE d-present>COM1",
                      "if not exist D:\\NUL echo ST PROBE d-absent>COM1",
                      "echo ST PROBE end>COM1"]
            if PROBE.get("nodrive"):
                # with --no-drive D: is the CD drive, whose empty tray asks Abort, Retry, Fail: not looked at
                lines = [x for x in lines if "D:\\" not in x]
        lines += ["echo ST UNPLUGGED>COM1"]
        return lines
    return step_lines


SETTLE_QUIET = 180      # seconds without a dialog before the settle wait is ended
SETTLE_AGAIN = 60       # seconds before the key is sent again (the DOS window may not have had the keyboard)


def settle_key_due(now, serial, waiting_since, last_dialog, last_sent):
    """Whether the key that ends the batch's settle wait is due: the batch is in the wait, and neither a dialog nor
    the key itself is recent."""
    return b"ST SETTLE-WAIT" in serial and b"ST SETTLE-DONE" not in serial and \
        b"ST SETTLE-FAILED" not in serial and waiting_since is not None and \
        now - max(waiting_since, last_dialog) >= SETTLE_QUIET and now - last_sent >= SETTLE_AGAIN


def settle_look(found, behind):
    """A box wholly behind the DOS window, shorter than the four-choice box, cannot be seen from outside the guest:
    the helper then starts beside it, and the reading's screens are where that shows.

    What a fresh look allows at the end of the settle wait, FOUND as dialog_run's and BEHIND as box_behind's:
    "key" only with the DOS window's own title bar active and no box seen behind it, "tab" with no active title bar
    at all, "wait" with a dialog in front or a box behind."""
    if found is None:
        return "tab"
    return "key" if found[2] > 470 and behind is None else "wait"


def w95_strun():
    """The class rig's STRUN.BAT of the UAS case, RST95.EXE taken from C:\\RDC."""
    return C.w95_strun(uas=True).replace("C:\\WINDOWS\\WINWDM\\RST95.EXE", "C:\\RDC\\RST95.EXE")


def wizard_frame(I, w, h, rgb):
    """The Update Device Driver Wizard's window as inst_w95.is_wizard has it, its title bar and the desktop beside
    it, without the fingerprint of the first page: any page of the wizard."""
    if (w, h) != (640, 480) or len(rgb) != w * h * 3:
        return False
    px = lambda x, y: tuple(rgb[(y * w + x) * 3:(y * w + x) * 3 + 3])
    for y in I.WIZ_ROWS:
        if px(I.WIZ_SPAN[0], y) != I.BOX_BAR or px(I.WIZ_SPAN[1], y) != I.BOX_BAR or \
                px(I.WIZ_SPAN[0] - 3, y) == I.BOX_BAR or px(I.WIZ_SPAN[1] + 3, y) == I.BOX_BAR:
            return False
    return px(10, 400) == I.DESKTOP and px(600, 400) == I.DESKTOP


# The Update Device Driver Wizard's "Please wait while Windows searches for an updated driver" page, its text rows
# (55 to 85, columns 170 to 455) as OSR2 draws them: a key there starts the search again, so none is sent.
SEARCH_PAGE = "85e3e86b3bd4e6cf8e659bbadf5eb0b70f98eb4d280b739bc9eaf9a5ff1f1cec"


def dialog_run(I, w, h, rgb):
    """(row, x0, length) of the widest run of the active title bar's colour in the top 300 rows, or None. A dialog
    of Windows 95 (the New Hardware Found box, a wizard, Install From Disk) has its title bar in (0, 0, 168); the
    DOS window's is wider than any of them (about 490 px) and is left alone."""
    if (w, h) != (640, 480) or len(rgb) != w * h * 3:
        return None
    bar = bytes(I.BOX_BAR)
    best = None
    for y in range(20, 300):
        row = rgb[y * w * 3:(y + 1) * w * 3]
        x = 0
        while x < w:
            if row[x * 3:x * 3 + 3] == bar:
                x0 = x
                while x < w and row[x * 3:x * 3 + 3] == bar:
                    x += 1
                if best is None or x - x0 > best[2]:
                    best = (y, x0, x - x0)
            else:
                x += 1
    return best


PATH_WAIT = 180
LATE_PLUG = 25


def disk_box(found, w, h, rgb):
    """The Install From Disk box, by its title bar's run (375 px beside the title and the close button; the New
    Hardware Found box has 384, the shutdown box 389) and the white of its path field 132 rows below it, as
    u95-man-95rtm-m2 shows it. The path is typed into nothing else."""
    if found is None or (w, h) != (640, 480) or len(rgb) != w * h * 3 or not 370 <= found[2] <= 380:
        return False
    y, x0 = found[0] + 132, found[1]
    if y >= h or x0 + 200 > w:
        return False
    return sum(1 for x in range(x0 + 100, x0 + 200) if rgb[(y * w + x) * 3:(y * w + x) * 3 + 3] == b"\xff\xff\xff") > 90


def wait_other_dialog(I, g, run, first, tick=None):
    """True once the Install From Disk box (disk_box) is open over the box first found ((row, x0, length) of its title
    bar); any other dialog is only written down. False after PATH_WAIT seconds. tick() is called
    every pass: the boot loop's pull, so that a drive due to go goes while this wait holds the loop."""
    ppm = os.path.join(run, "path-look.ppm")
    end = time.time() + PATH_WAIT
    while time.time() < end:
        time.sleep(3)
        if tick is not None and tick():
            return None       # the guest has ended: no box is left to wait for
        try:
            g.q.cmd("screendump", filename=ppm)
            screen = I.read_ppm(ppm)
            found = dialog_run(I, *screen)
            if not disk_box(found, *screen):
                # no other box takes the path; the picture is of a box passed over, never between a look and the path
                if found is not None and found[:2] != first[:2] and found[2] <= 470:
                    g.shot(os.path.join(run, "path-box-%d.png" % int(time.time())))
                    I.ww.say(run, "another dialog, not Install From Disk: title bar at row %d from x %d, run %d" % found)
                found = None
        except Exception:
            found = None
        finally:
            try:
                os.remove(ppm)
            except OSError:
                pass
        if found is not None and found[:2] != first[:2]:
            return True
    # the guest may have ended during the last look: say so, not a timeout
    return None if tick is not None and tick() else False


def info_box(found, w, h, rgb):
    """The informational New Hardware Found box ("is installing the software for it"), by its bottom edge: a dark line
    109 rows below the title bar found ((row, x0, length)). The four-choice box has the same title bar and is 265 rows
    high. It takes no key and closes, or grows into the four-choice box, by itself: an Enter sent to it is kept for
    the next box (u95-uas-95rtm-a1: the four-choice box and the disk box after it answered unseen)."""
    if found is None or (w, h) != (640, 480) or len(rgb) != w * h * 3 or not 380 <= found[2] <= 390:
        return False
    y = found[0] + 109
    if y >= h:
        return False
    row = rgb[y * w * 3:(y + 1) * w * 3]
    x0 = found[1]
    return sum(1 for x in range(x0, min(w, x0 + 384)) if sum(row[x * 3:x * 3 + 3]) < 60) > 330


def box_behind(I, w, h, rgb):
    """The first release's four-choice box behind the DOS window, its title bar covered: the row of its bottom edge (a
    dark line over the box's own columns, dialog grey right above it), or None."""
    if (w, h) != (640, 480) or len(rgb) != w * h * 3:
        return None
    found = dialog_run(I, w, h, rgb)
    if found is None or found[2] <= 470:
        return None         # a dialog, or no window, is in front: only the DOS window's active title bar is this wide
    for y in range(340, 420):
        row = rgb[y * w * 3:(y + 1) * w * 3]
        if sum(1 for x in range(131, 515) if sum(row[x * 3:x * 3 + 3]) < 60) <= 330:
            continue
        above = rgb[(y - 6) * w * 3:(y - 5) * w * 3]
        if sum(1 for x in range(131, 515) if above[x * 3:x * 3 + 3] == bytes((192, 199, 200))) > 330:
            return y
    return None


def quit_box(found, w, h, rgb):
    """The box "You must quit this program before you quit Windows", by its title bar's run (389 px) and the yellow
    of its warning sign (105 pixels in both releases' saved screens); no New Hardware or Install From Disk box has it."""
    if found is None or (w, h) != (640, 480) or len(rgb) != w * h * 3 or not 386 <= found[2] <= 392:
        return False
    y0, x0 = found[0], found[1]
    sign = sum(rgb[(y * w + x) * 3:(y * w + x) * 3 + 3] == b"\xff\xff\x00"
               for y in range(y0 + 20, min(h, y0 + 70)) for x in range(x0 + 30, min(w, x0 + 90)))
    return 60 <= sign <= 160


def alt_tab(g, steps):
    """Alt held over STEPS presses of Tab. Both keys are let go whatever fails, each by itself and tried twice."""
    def ev(key, down):
        g.q.cmd("input-send-event", events=[{"type": "key", "data": {
            "down": down, "key": {"type": "qcode", "data": key}}}])
        time.sleep(0.2)
    failed = None
    try:
        ev("alt", True)
        for _ in range(steps):
            ev("tab", True)
            ev("tab", False)
    except Exception as e:
        failed = e
    for key in ("tab", "alt"):
        for _ in range(2):
            try:
                ev(key, False)
                break
            except Exception as e:
                failed = e
    if failed is not None:
        raise failed


def key_ok(I, g, run, label, target=None):
    """On the first release, a fresh look right before a key: True when the screen was read at 640x480, does not show
    the informational New Hardware Found box and, with a target ((row, x0, length) of a title bar), still has that
    dialog's title bar in its place; without one (the shutdown box's Enter) the "You must quit this
    program" box (quit_box) is up. Without a usable frame no key goes; the caller looks again at its next pass. The
    screendump is on disk when its command returns, so the key follows the look with no wait between; a box that opens
    in the few milliseconds left cannot be excluded from outside the guest, and the next looks in host.log show it.
    True without a look on the other systems."""
    if not PROBE.get("rtmbox"):
        return True
    ppm = os.path.join(run, "%s-enter.ppm" % label)
    try:
        g.q.cmd("screendump", filename=ppm)
        w, h, rgb = I.read_ppm(ppm)
        found = dialog_run(I, w, h, rgb)
        return (w, h) == (640, 480) and not info_box(found, w, h, rgb) and \
            (quit_box(found, w, h, rgb) if target is None else
                                                     found is not None and found[:2] == target[:2])
    except Exception:
        return False
    finally:
        try:
            os.remove(ppm)
        except OSError:
            pass


def nhf_box(found, mode):
    """The first release's four-choice New Hardware Found box, by its title bar ((row, x0, length)): 380 to 390 px
    wide above row 120, in a next-mode start, and only on the first release (its informational box, info_box, is told
    apart before). OSR2's informational box has the same
    width and, above a DOS window, sits as high (uwr-uas-95osr2-r3: "Unknown Device", locating the software, which
    closes by itself); taken for the first release's box it held the boot loop in the path wait past the pull."""
    return bool(PROBE.get("rtmbox")) and mode != "cancel" and found is not None and 380 <= found[2] <= 390 and \
        found[0] < 120


def answer_any(I, g, run, label, serial, mode="cancel", tick=None):
    """inst_w95.answer_box without its refusal once GO.BAT has begun: in the discovery start the controller's
    wizard comes while GO.BAT runs and holds the shutdown, so it is cancelled all the same (Esc, or Alt+D and Enter
    for the older box); the look, the keys and any failure are in host.log, the screen kept."""
    ppm = os.path.join(run, "%s-look.ppm" % label)
    try:
        g.q.cmd("screendump", filename=ppm)
        time.sleep(0.5)
        screen = I.read_ppm(ppm)
        box = I.is_box(*screen)
        # mode next: any dialog of the system (a wizard page, the New Hardware Found box, Install From Disk)
        found = dialog_run(I, *screen) if mode != "cancel" else None
        dialog = found is not None and 250 <= found[2] <= 470
        wiz = not box and (I.is_wizard(*screen) if mode == "cancel" else dialog)
    except Exception as e:
        I.ww.say(run, "%s: the screen could not be read: %s" % (label, e))
        return False
    finally:
        try:
            os.remove(ppm)
        except OSError:
            pass
    if mode != "cancel" and PROBE.get("rtmbox") and not box and not wiz and box_behind(I, *screen) is not None:
        # GO.BAT's window opened over the box: Alt+Tab goes back to the box (after Alt+Esc the
        # released Alt left the box in its system menu, which took the Enter meant for OK: u95-man-95rtm-m1)
        shot = os.path.join(run, "%s-look-%d.png" % (label, int(time.time())))
        g.shot(shot)
        # one, two or three steps back in turn: other windows (RST95's) may have been used since the box
        PROBE["tabs"] = PROBE.get("tabs", 0) % 3 + 1
        try:
            g.q.cmd("screendump", filename=ppm)
            again = I.read_ppm(ppm)
            os.remove(ppm)
            if box_behind(I, *again) is None:
                I.ww.say(run, "%s: the screen changed since that look: no key" % label)
                return True
            alt_tab(g, PROBE["tabs"])
            I.ww.say(run, "%s: a New Hardware Found box behind the DOS window (%s): alt-tab sent, %d step(s)" %
                     (label, os.path.basename(shot), PROBE["tabs"]))
        except Exception as e:
            I.ww.say(run, "%s: key alt-tab NOT sent: %s" % (label, e))
        return True
    if not box and not wiz:
        return False
    if mode != "cancel" and I.region_hash(screen[0], screen[2], (55, 85), (170, 455)) == SEARCH_PAGE:
        return False
    shot = os.path.join(run, "%s-look-%d.png" % (label, int(time.time())))
    g.shot(shot)
    if mode != "cancel" and PROBE.get("rtmbox") and info_box(found, *screen):
        I.ww.say(run, "%s: the informational New Hardware Found box on the screen (%s): no key" %
                 (label, os.path.basename(shot)))
        return True
    # The first release's New Hardware Found box (a title bar run of 384 px, above row 120; OSR2's informational box
    # sits lower and gets Enter alone) for a device it found no driver for:
    # its default, "Driver from disk provided by hardware manufacturer", OK, then the path of the folder Setup put
    # the INFs in, as a user answers it.
    nhf = nhf_box(found, mode)
    if mode == "cancel":
        keys = ("alt-d", "ret") if box else ("esc",)
    elif nhf:
        keys = ("ret", "PATH")
    else:
        keys = ("ret",)
    I.ww.say(run, "%s: %s on the screen (%s%s): keys %s" % (label, "the New Hardware Found box" if box else
             "the Update Device Driver Wizard" if mode == "cancel" else "a dialog",
             os.path.basename(shot), "" if found is None else ", title bar run %d at row %d from x %d" %
             (found[2], found[0], found[1]), "+".join(keys)))
    if mode != "cancel" and not key_ok(I, g, run, label, found):
        I.ww.say(run, "%s: the screen changed since that look: no key" % label)
        return True
    for k in keys:
        try:
            if k == "PATH":
                # typed only into the Install From Disk box: a slow guest may not have it up yet, and the path's
                # letters typed into the New Hardware Found box act as access keys of its choices
                other = wait_other_dialog(I, g, run, found, tick)
                if other is None:
                    I.ww.say(run, "%s: the guest ended during the wait for the Install From Disk box" % label)
                    return True
                if not other:
                    I.ww.say(run, "%s: no Install From Disk box within %d s; the path is not typed" % (label, PATH_WAIT))
                    return True
                g.q.type("C:\\WINDOWS\\INF\\OTHER\n")
                I.ww.say(run, "%s: typed C:\\WINDOWS\\INF\\OTHER and Enter" % label)
                continue
            g.q.key(k, 1)
            I.ww.say(run, "%s: key %s sent" % (label, k))
        except Exception as e:
            I.ww.say(run, "%s: key %s NOT sent: %s" % (label, k, e))
            return False
    return True


def w95_boot(I, a, run, label, args, limit, done, answer, pull_id="dev1"):
    """inst_w95.boot, with the pull: at ST PULL-WAIT on COM1 the drive is taken away (QMP device_del)."""
    ww = I.ww
    serial = os.path.join(run, "%s-serial.log" % label)
    debug = os.path.join(run, "%s-debugcon.log" % label)
    for f in (serial, debug):
        open(f, "wb").close()
    # The set-up start is MS-DOS copying files: no USB, no trace, and --qemu-dos may name another QEMU for it
    qemu = a.qemu
    trace = ["-trace", "usb_set_interface", "-trace", "usb_uas_*", "-trace", "usb_msd_*",
             "-trace", "usb_xhci_xfer_start", "-D", os.path.join(run, "qtrace%s.log" % label[-1])]
    if label == "setup":
        qemu, trace = a.qemu_dos or a.qemu, []
    hot_dev, plugged = None, False
    if (PROBE.get("hotplug") or PROBE.get("late")) and label != "setup":
        # the drive's block node stays on the command line; its device is taken off it and added later by QMP
        for i in range(len(args) - 1):
            if args[i] == "-device" and args[i + 1].startswith("usb-uas-storejet,"):
                kv = args[i + 1].split(",")
                hot_dev = dict([("driver", kv[0])] + [tuple(p.split("=", 1)) for p in kv[1:]])
                args = args[:i] + args[i + 2:]
                ww.say(run, "%s: the drive held back from the command line for a later device_add" % label)
                break
    g = ww.Guest(qemu, I.W95_ARGS + args + ["-serial", "file:" + serial, "-debugcon", "file:" + debug] + trace,
                 run, a.port, label)
    t0 = time.time()
    seen, state, n, pulled, self_ended = None, "limit", 0, False, False
    hub_at, fail_at = None, 0       # the root hub's start seen (--hotplug); the last F at a DOS "Not ready" question
    next_try = t0 + 60
    last_answer, enters, last_enter, shut = 0, 0, 0, None
    settle_at, settle_sent = None, 0
    last_scr = time.time()
    gui_done = 0
    pull = {"done": False, "at": 0, "gone": False}

    def pull_due(ended=False):
        """The pull at ST PULL-WAIT on COM1, from the loop or from a dialog wait: device_del, then what the batch had
        written by the time QEMU had taken the drive away (a probe begun by then is no reading of the unplug)."""
        if ended:
            return True
        if pull["done"] or b"ST PULL-WAIT" not in open(serial, "rb").read():
            return False
        pull["done"], pull["at"] = True, time.time()
        if not PROBE["pull"]:
            ww.say(run, "NO device_del (control): the drive stays attached")
            return False
        if PROBE.get("nodev"):
            pull["gone"] = True
            ww.say(run, "NO device_del (control): no drive attached")
            return False
        gone = False
        try:
            g.q.cmd("device_del", id=pull_id)
            time.sleep(5)
            info = g.q.cmd("human-monitor-command", **{"command-line": "info usb"})
            gone = pull["gone"] = pull_id not in info
            ww.say(run, "QMP device_del %s: done; %s still on the bus: %s" % (pull_id, pull_id, not gone))
        except Exception as e:
            ww.say(run, "QMP device_del %s: %s" % (pull_id, e))
        now = open(serial, "rb").read()
        ww.say(run, "%s: the pull: drive gone: %s; ST PROBE begin before it: %s; RD START end before it: %s; "
                    "ST UNPLUGGED before it: %s" % (label, gone, b"ST PROBE begin" in now,
                                                    re.search(rb"RD START \d+ end", now) is not None,
                                                    b"ST UNPLUGGED" in now))
        return False
    quit_by_us = True
    try:
        while time.time() - t0 < limit:
            time.sleep(3)
            ended = g.p.poll() is not None
            text = open(serial, "rb").read()
            if seen is None and done(text):
                seen = time.time()
            # --hotplug: the drive plugged in once Windows runs the uas step, as a user plugs it, so the firmware
            # never met it at the power-on (no firmware disk behind INT 13h, nothing of it left to the firmware)
            # and once the root hub has started: on the first release the root hub's own driver is installed in this
            # start, and a drive plugged in before it starts was not reported by it (rtm-h1)
            # --late-plug: plugged in LATE_PLUG seconds after the power-on, past the firmware's USB scan and before
            # Windows loads the controller's driver, which then finds it present at its start
            late = PROBE.get("late") and time.time() - t0 >= LATE_PLUG
            if PROBE.get("hotplug") and hub_at is None and \
                    re.search(rb"RDCUXHCI_ROOT_HUB\\[^:]*: START_DEVICE 00000000", open(debug, "rb").read()):
                hub_at = time.time()
            hot = hub_at is not None and re.search(rb"RD STEP \d+ uas", text) and \
                time.time() - hub_at >= PROBE.get("plugwait", 0)
            if hot_dev and not plugged and not ended and (late or hot):
                plugged = True
                try:
                    g.q.cmd("device_add", **hot_dev)
                    ww.say(run, "%s: device_add of the drive done (%s, %.0f s after the power-on)" %
                           (label, "late plug" if late else "hot plug", time.time() - t0))
                except Exception as e:
                    ww.say(run, "%s: device_add of the drive FAILED: %s" % (label, e))
            pull_due(ended)
            pulled, pulled_at = pull["done"], pull["at"]
            if ended:
                # only a QEMU that ended with 0 is the guest's own power-off; any other end is QEMU's failure
                self_ended = g.p.returncode == 0
                state = ("done" if seen else "stopped") if self_ended else "qemu-failed"
                break
            if label != "setup" and time.time() - last_scr > 15:
                # a Windows 95 blue screen: "A fatal exception 0D has occurred at ..." or a Windows protection error
                last_scr = time.time()
                try:
                    rows = g.q.text(os.path.join(run, "vram.bin"))
                    low = " ".join(rows).lower()
                    if "fatal exception" in low or "windows protection error" in low or "a fatal error" in low:
                        g.shot(os.path.join(run, "%s-bluescreen.png" % label))
                        ww.say(run, "GUEST STOPPED (blue screen) in %s after %.0f s, pulled %s: %s" % (
                            label, time.time() - t0, pulled, " | ".join(r.strip() for r in rows if r.strip())[:600]))
                        state = "stopped"
                        break
                except Exception:
                    pass
            if label != "setup" and pulled and not ended and PROBE["mode"] == "work":
                # the GUI answers after the unplug: Ctrl+Esc opens the Start menu, Esc closes it (screens before, with, after)
                for k, delay in enumerate((20, 50, 80)):
                    if k == gui_done and time.time() - pulled_at > delay:
                        gui_done += 1
                        try:
                            before = os.path.join(run, "%s-gui%d-a.png" % (label, k))
                            menu = os.path.join(run, "%s-gui%d-b.png" % (label, k))
                            after = os.path.join(run, "%s-gui%d-c.png" % (label, k))
                            g.shot(before)
                            g.q.cmd("send-key", keys=[{"type": "qcode", "data": "ctrl"}, {"type": "qcode", "data": "esc"}])
                            time.sleep(6)
                            g.shot(menu)
                            g.q.cmd("send-key", keys=[{"type": "qcode", "data": "esc"}])
                            time.sleep(6)
                            g.shot(after)
                            h = [hashlib.sha256(open(p, "rb").read()).hexdigest()[:12] for p in (before, menu, after)]
                            ww.say(run, "%s: GUI probe %d, %.0f s after the unplug: start menu changed the screen: "
                                        "%s; Esc changed it back: %s (%s)" % (label, k + 1, time.time() - pulled_at,
                                                                              h[0] != h[1], h[1] != h[2], " ".join(h)))
                        except Exception as e:
                            ww.say(run, "%s: GUI probe %d failed: %s" % (label, k + 1, e))
            if label == "setup" and time.time() - t0 > 20 and int(time.time() - t0) % 15 < 3:
                try:
                    g.q.key("ret")       # a DOS prompt such as "press any key" (the first release's compression driver)
                except Exception:
                    pass
            if PROBE.get("rtmbox") and pull["gone"] and b"ST PROBE begin" in text and b"ST PROBE end" not in text and \
                    pulled and time.time() - max(pulled_at + 120, fail_at) > 30 and gui_done >= 3:
                # with no USB drive D: is the empty CD drive, and DOS asks "Not ready reading drive D / Abort, Retry,
                # Fail?" in its window: F, as a user answers it. The GUI probes leave no window active, so the DOS
                # window is brought forward first.
                fail_at = time.time()
                try:
                    alt_tab(g, 1)
                    time.sleep(1)
                    g.q.key("f", 1)
                    ww.say(run, "%s: key f sent (the probe waits 120 s or more after the pull; DOS asks about "
                                "an empty drive D: there)" % label)
                except Exception as e:
                    ww.say(run, "%s: key f NOT sent: %s" % (label, e))
            if answer and time.time() >= next_try:
                next_try = time.time() + (30 if answer == "cancel" else 15)
                if answer_any(I, g, run, label, serial, answer, lambda: pull_due(g.p.poll() is not None)):
                    last_answer = time.time()
            if settle_at is None and b"ST SETTLE-WAIT" in text:
                settle_at = time.time()
            if label != "setup" and not ended and settle_key_due(time.time(), text, settle_at, last_answer, settle_sent):
                ppm = os.path.join(run, "%s-settle-look.ppm" % label)
                try:
                    g.q.cmd("screendump", filename=ppm)
                    screen = I.read_ppm(ppm)
                    os.remove(ppm)
                    what = settle_look(dialog_run(I, *screen), box_behind(I, *screen))
                    settle_sent = time.time()
                    if what == "key":
                        g.q.key("x", 1)
                        ww.say(run, "%s: key x sent (the settle wait; the DOS window in front, no dialog for %d s)" %
                               (label, SETTLE_QUIET))
                    elif what == "tab":
                        alt_tab(g, 1)       # no window is active: brought forward, and looked at again later
                        ww.say(run, "%s: the settle wait: no window active, alt-tab sent, no key" % label)
                    else:
                        last_answer = time.time()
                        ww.say(run, "%s: the settle wait: a dialog is up or behind, no key" % label)
                except Exception as e:
                    ww.say(run, "%s: the settle wait: the screen could not be read or the key not sent: %s" %
                           (label, e))
            if int(time.time() - t0) // 30 > n:
                n += 1
                g.shot(os.path.join(run, "%s-%03d.png" % (label, n)))
                if PROBE.get("regs"):
                    # where the processor is, to tell a guest that waits from one that spins (a stall's diagnosis)
                    try:
                        for _ in range(3):
                            regs = g.q.cmd("human-monitor-command", **{"command-line": "info registers"})
                            regs = regs if isinstance(regs, str) else str(regs)
                            ww.say(run, "%s regs %03d: %s" % (label, n, " ".join(
                                w for w in regs.split() if w.startswith(("EIP=", "EFL=")) or w == "HLT=1")
                                + " CS=" + (regs.split("CS =")[1].split()[0] if "CS =" in regs else "?")))
                            time.sleep(0.2)
                    except Exception as e:
                        ww.say(run, "%s regs: not read: %s" % (label, e))
            if seen is not None and not os.path.exists(os.path.join(run, "%s-end.png" % label)):
                g.shot(os.path.join(run, "%s-end.png" % label))
            # GO.BAT's own DOS box is still open when it asks for the shutdown: Windows 95 asks "You must quit this
            # program before you quit Windows" with OK as the default button
            # (looked at right before the key: the informational New Hardware Found box would keep the Enter)
            if label != "setup" and seen is not None and time.time() - seen > 15 and enters < 6 and \
                    time.time() - last_enter > 20 and key_ok(I, g, run, label):
                enters, last_enter = enters + 1, time.time()
                try:
                    g.q.key("ret", 1)
                    ww.say(run, "%s: key ret (OK of the shutdown box) %d" % (label, enters))
                    last_answer = max(last_answer, time.time() - 60)
                except Exception as e:
                    ww.say(run, "%s: key ret NOT sent: %s" % (label, e))
            # the set-up start never powers off (its DOS prompt stays): the longer wait is for Windows' own starts
            if seen is not None and time.time() - seen > (120 if label == "setup" else PROBE["shut"]) and \
                    time.time() - last_answer > 90:
                state = "done"
                break
        else:
            # the limit passed inside a dialog wait: a guest that has ended meanwhile ended by itself
            if g.p.poll() is not None:
                if seen is None and done(open(serial, "rb").read()):
                    seen = time.time()
                # only a QEMU that ended with 0 is the guest's own power-off; any other end is QEMU's failure
                self_ended = g.p.returncode == 0
                state = ("done" if seen else "stopped") if self_ended else "qemu-failed"
        quit_by_us = g.p.poll() is None
        if not quit_by_us and g.p.returncode != 0:
            # QEMU ended with an error while the loop waited (a dialog wait or the shutdown grace)
            state, self_ended = "qemu-failed", False
        elif not quit_by_us and not self_ended:
            self_ended = True
            state = "done" if seen else "stopped"
        if quit_by_us:
            g.shot(os.path.join(run, "%s-final.png" % label))
            try:
                rows = g.q.text(os.path.join(run, "vram.bin"))
                shut = "safe to turn off" in " ".join(rows).lower()
            except Exception:
                shut = None
    finally:
        g.quit()
    # QEMU's own end, said with its code, apart from the harness's stop
    qrc = g.p.returncode if g.p.poll() is not None and not quit_by_us else None
    ww.say(run, "%s shutdown: %s" % (label, "clean (the guest powered itself off)" if self_ended else
                                      "NOT reached (QEMU ended by itself with code %s)" % qrc if qrc else
                                      "clean (the screen says it is safe to turn off the computer)" if shut else
                                      "not requested" if seen is None else
                                      "NOT reached (no power-off, no 'safe to turn off' screen)"))
    ww.say(run, "%s start: %.0f s, %s%s, QEMU %s" % (label, time.time() - t0, state,
                                                     ", end line seen" if seen else ", no end line",
                                                     "ended by the guest's own power-off" if self_ended else
                                                     "ended by itself with code %s" % qrc if qrc else
                                                     "stopped by the harness"))
    return state, self_ended


# The starts of each system: (steps, drive attached, how a new-hardware prompt is answered). On the first release
# Windows' New Hardware Found box, answered Alt+D, leaves the controller's devnode ("PCI Card", no driver) that
# Setup lists and installs through its helper, so a discovery start precedes the install. OSR2 keeps no devnode when
# its Update Device Driver Wizard is cancelled (Setup says "none found", and the wizard's own search of INF\\OTHER
# found no driver for the controller), so the devnode the first release leaves is written by the rig into
# SETUP.REG (PCI_DEVNODE) before the first start and Setup installs the controller from it.
PLANS = {
    "95rtm": [([], False, "cancel"), (["install"], False, "cancel"), (["uas"], True, "next"), (["uas"], True, "next")],
    "95osr2": [(["install"], False, "cancel"), (["uas"], True, "next"), (["uas"], True, "next")],
}

# The first release's devnode after the box is answered Alt+D, as its start 1 exported it (Enum\PCI).
PCI_DEVNODE = """
[HKEY_LOCAL_MACHINE\\Enum\\PCI\\VEN_1B36&DEV_000D\\BUS_00&DEV_05&FUNC_00]
"DeviceDesc"="PCI Card"
"HWRevision"="001"
"CompatibleIDs"="PCI\\\\CC_0C03"
"HardwareID"="PCI\\\\VEN_1B36&DEV_000D&SUBSYS_11001AF4&REV_01,PCI\\\\VEN_1B36&DEV_000D&SUBSYS_11001AF4,PCI\\\\VEN_1B36&DEV_000D&REV_01,PCI\\\\VEN_1B36&DEV_000D"
"Class"="Unknown"
"ConfigFlags"=hex:40,00,00,00
"""


def plan_of(system):
    return PLANS[system]


def install_start(system):
    return [i for i, (st, _, _) in enumerate(plan_of(system), 1) if "install" in st][0]


def uas_starts(system):
    return [i for i, (st, _, _) in enumerate(plan_of(system), 1) if "uas" in st]


def w95_go(I, a, hashes_out):
    ww = I.ww
    leg = "u"
    run = os.path.abspath(a.run)
    os.makedirs(run, exist_ok=True)
    m, fl, hashes = I.media(a, leg, run)
    hashes_out.update(hashes)
    rdc = os.path.join(m, "RDC")
    for n, b in C.data_files(CASE).items():
        with open(os.path.join(rdc, n), "wb") as f:
            f.write(b)
    with open(os.path.join(rdc, "STRUN.BAT"), "wb") as f:
        f.write(C.crlf(w95_strun()))
    rst = a.rst95 or os.path.join(os.path.dirname(os.path.abspath(a.pkg)), "RST95.EXE")
    shutil.copyfile(rst, os.path.join(rdc, "RST95.EXE"))
    hashes_out["RST95.EXE (rig tool)"] = sha256(rst)
    if a.swap_storage:
        # a control, not a reading of the kit: the files of --swap-storage (an earlier package's, the 5.7-R reading's)
        # in place of the kit's, to tell the kit's image from the rig when the kit's image does not start
        for n in sorted(os.listdir(a.swap_storage)):
            dst = os.path.join(rdc, "PKG", "95", n.upper())
            shutil.copyfile(os.path.join(a.swap_storage, n), dst)
            hashes_out["95\\%s (swapped control copy)" % n] = sha256(dst)
    if a.bulk_only:
        p = os.path.join(rdc, "PKG", "95", "RDCUXHCW.INF")
        with open(p, "rb") as f:
            text = f.read().decode("latin-1")
        with open(p, "wb") as f:
            f.write(forcebulk(text).encode("latin-1"))
        hashes_out["95\\rdcuxhcw.inf (test copy, ForceBulkOnly 1)"] = sha256(p)
    qimg = ww.qemu_img_for(a.qemu)
    stick = C.stick_image(qimg, CASE, run)
    disk = os.path.join(run, "disk.qcow2")
    # --keep DIR keeps the disk as it is before the first start with the drive; --resume DIR starts from that disk
    # (a rig development aid: the starts before it are not run again, and a reading made so says so in its log)
    first_drive = [i for i, (_, d, _) in enumerate(plan_of(a.system), 1) if d][0]
    if a.resume:
        shutil.copyfile(os.path.join(a.resume, "disk-before-drive.qcow2"), disk)
    else:
        ww.overlay(qimg, a.base, disk)
    ww.say(run, "leg uas-%s%s: overlay on %s; drive %s%s" % (a.system, " bulk-only" if a.bulk_only else "", a.base,
                                                           stick, "; RESUMED from " + a.resume if a.resume else ""))
    drive = ["-drive", "file=%s,format=qcow2,if=ide,index=0" % disk]
    rc = 2
    try:
        if not a.resume:
            r, _ = w95_boot(I, a, run, "setup", drive + [
                "-drive", "if=none,id=md0,format=raw,snapshot=on,file=fat:16:" + m,
                "-device", "ide-hd,drive=md0,bus=ide.0,unit=1",
                "-drive", "file=%s,format=raw,if=floppy,index=0" % fl, "-boot", "a"],
                600, lambda s: b"##DONE##" in s, False)
            if r == "qemu-failed":
                ww.say(run, "the set-up start: QEMU ended with an error (its code in the start's lines)")
                return 3
            if r != "done":
                ww.say(run, "the set-up start did not end with ##DONE##")
                return 2
        ctl = ["-device", XHCI_DEV]
        # --cd: a disc in the CD drive of every Windows start, so its letter is told from the USB disk's by label
        if a.cd:
            drive = drive + ["-drive", "file=%s,format=raw,if=ide,index=2,media=cdrom,readonly=on" % a.cd]
        for n, (_, with_drive, how) in enumerate(plan_of(a.system), 1):
            if a.resume and n < first_drive:
                continue
            if a.keep and n == first_drive:
                os.makedirs(a.keep, exist_ok=True)
                shutil.copyfile(disk, os.path.join(a.keep, "disk-before-drive.qcow2"))
                ww.say(run, "kept the disk before start %d in %s" % (n, a.keep))
            mark = ("RD START %d end" % n).encode()
            # --no-drive: a control of the controller alone, its driver started and no drive on it
            # --hub-first --cold: no drive in the root hub's own start, then one there from the power-on
            none = a.no_drive or (a.cold and n == uas_starts(a.system)[0])
            PROBE["nodev"] = none
            devs = ctl + (C.uas_args(stick) if with_drive and not none else [])
            r, _ = w95_boot(I, a, run, "start%d" % n, drive + ["-boot", "c"] + devs, a.seconds,
                            lambda s, mark=mark: mark in s, answer=how)
            if r == "stopped":
                ww.say(run, "start %d: QEMU ended before the end line" % n)
                return 3
            if r == "qemu-failed":
                ww.say(run, "start %d: QEMU ended with an error (its code in the start's lines)" % n)
                return 3
            if r != "done":
                ww.say(run, "start %d: no end line within %d s" % (n, a.seconds))
                return 2
            if a.hub_first and n == uas_starts(a.system)[0]:
                stick = C.stick_image(qimg, CASE, run)      # a new drive: nothing the hub's start wrote is read back
                continue        # the root hub's own start; the drive is read in the next one
            if n in uas_starts(a.system) and b"ST END" in open(os.path.join(run, "start%d-serial.log" % n), "rb").read():
                rc = 0
                break
        else:
            ww.say(run, "no start reached ST END")
            rc = 2
        return rc
    finally:
        want = C.data_files(CASE)["RAND.BIN"]
        try:
            got = C.qemuguest().fat_read_file(qimg, stick, "RAND1.BIN", run)
            rb = {"equal": got == want, "bytes": None if got is None else len(got)}
        except Exception as e:
            rb = {"equal": None, "error": str(e)}
        with open(os.path.join(run, "readback.json"), "w") as f:
            json.dump({"readback": rb}, f, indent=1)
        ww.say(run, "host readback of RAND1.BIN: %s" % rb)
        for f in (disk, stick):
            try:
                os.remove(f)
            except OSError:
                pass


def w95_checks(run, bulk_only, rc, starts, system):
    """[(name, passed, why)] over a run folder; STARTS the numbers of the starts that ran."""
    rd = C.read
    last = max(starts) if starts else 1
    ser = {n: rd(os.path.join(run, "start%d-serial.log" % n)) for n in starts}
    un = [n for n in starts if n in uas_starts(system)]
    hub_first = bool(PROBE.get("plugwait"))
    if hub_first:
        un = un[1:]             # the hub's own start is no reading of the drive
    inst_n = install_start(system)
    deb = "\n".join(rd(os.path.join(run, "start%d-debugcon.log" % n)) for n in un)
    trace = "\n".join(rd(os.path.join(run, "qtrace%d.log" % n)) for n in un)
    com = [l.rstrip() for n in un for l in ser[n].replace("\x00", "").splitlines() if l.strip()]
    rb = {}
    try:
        rb = json.load(open(os.path.join(run, "readback.json")))["readback"]
    except (OSError, ValueError, KeyError):
        pass
    if hub_first and not un:
        rb = {}                 # the image read back is the hub's own start's
    out = []

    def check(name, good, why):
        out.append((name, bool(good), why))
    import inst_w95 as I
    b1 = I.blocks(ser.get(inst_n, ""))
    inst = I.text_of(b1, inst_n, "install") if b1 else ""
    check("a: RDCUINST /yes ended done (start %d)" % inst_n,
          I.exit_of(ser.get(inst_n, ""), inst_n, "install") in (0, 2, 3),
          "RD EXIT %d install (0 done; 2 a step is left; 3 done, restart Windows)" % inst_n)
    check("a: Setup reports the controller installed", re.search(I.RESULT_INSTALLED, inst, re.I | re.M) is not None,
          "RESULT installed")
    fcs = ""
    for n in un:
        fcs += I.blocks(ser[n]).get("%d-fcs" % n) or ""
    for tag in ("msc", "xhci", "inf", "pdr"):
        mo = re.search(r"^FC %s .*?$(.*?)(?=^FC |\Z)" % tag, fcs, re.M | re.S)
        check("a: installed %s is the package's bytes (FC)" % tag,
              mo is not None and re.search(r"no differences encountered", mo.group(1), re.I) is not None, "FCS block")
    if bulk_only:
        out += bulk_only_checks(deb, trace, com, rb, rc, w95=True)
    else:
        for it in stochecks.sj_checks("w95", "xhci", {"debugcon": deb, "trace": trace, "com": com,
                                                      "host": {"readback": rb}, "rc": rc}):
            out.append(("b-d: " + it["check"], it["verdict"] == "pass", it["why"]))
    # every start, the root hub's own too (un leaves it out under --hub-first)
    waited = [n for n in starts if "ST SETTLE-WAIT" in ser.get(n, "")]
    if waited:
        # whatever the batch did after a failed wait, a drive test or an unplug, was done beside an open box
        check("a: --cold: every settle wait was ended by the host's key",
              all("ST SETTLE-DONE" in ser[n] for n in waited), "COM1")
    runlog = rd(os.path.join(run, "host.log")) if os.path.exists(os.path.join(run, "host.log")) else ""
    # Every d row reads one start: the uas start that unplugged (the last whose batch wrote ST UNPLUGGED, else the
    # last that reached ST PULL-WAIT), its own pull marker, debug output, batch lines, GUI probes and shutdown.
    # A run from before the per-start markers (--before-marker) is read from its unlabelled harness lines.
    pulling = [n for n in un if "ST PULL-WAIT" in ser.get(n, "")]
    unplugged = [n for n in pulling if "ST UNPLUGGED" in ser.get(n, "")]
    if hub_first:
        check("a: --hub-first: the start after the root hub's ran", un, "starts %s" % (starts,))
        if not un:
            return out          # no start read the drive
    p = (unplugged or pulling or [last])[-1]
    pcom = [l.rstrip() for l in ser.get(p, "").replace("\x00", "").splitlines() if l.strip()]
    pdeb = rd(os.path.join(run, "start%d-debugcon.log" % p))
    legacy = not PROBE.get("timing", True)
    mark = re.search(r"start%d: the pull: drive gone: (True|False); ST PROBE begin before it: (True|False); "
                     r"RD START end before it: (True|False); ST UNPLUGGED before it: (True|False)" % p, runlog)
    if legacy:
        # unlabelled lines cannot be told apart by start: one pull in the run, the drive gone, or no pass
        qmp = re.findall(r"QMP device_del dev1: [^\n]*", runlog)
        check("d: QMP device_del of the drive done", len(qmp) == 1 and qmp[0].endswith("still on the bus: False") and
              len(pulling) == 1, "harness log (a run from before the per-start marker): " + "; ".join(qmp))
    else:
        # the drive gone, and gone before the batch ended: a pull after the end reads nothing of the unplug
        check("d: QMP device_del of the drive done (start %d, the drive gone from the bus before the batch ended)" % p,
              mark is not None and mark.group(1) == "True" and mark.group(3) == "False" and mark.group(4) == "False",
              "harness log: " + (mark.group(0) if mark else "no marker"))
    if PROBE["mode"] == "work" and PROBE["pull"] and not legacy:
        # the probe reads the unplug only when the drive had gone before the batch began it, in the same start
        check("d: the drive was pulled before the probe began (start %d)" % p,
              mark is not None and mark.group(1) == "True" and mark.group(2) == "False",
              "harness log: " + (mark.group(0) if mark else "no marker"))
    check("d: the drive's removal reached the driver (PnP REMOVE or unconfigure on the bus)",
          re.search(r"REMOVE_DEVICE|device removed|slot 0: device removed|STOP_DEVICE", pdeb) is not None,
          "port 0xE9, start %d" % p)
    check("d: the system answered after the unplug (ST UNPLUGGED, then RD START end)",
          any(l.strip() == "ST UNPLUGGED" for l in pcom) and
          re.search(r"RD START %d end" % p, ser.get(p, "")) is not None, "COM1, start %d" % p)
    probes = [l.strip() for l in pcom if l.strip().startswith("ST PROBE")]
    # the work wait's probes are checked whenever that wait was asked for: absent, they fail
    if PROBE["mode"] == "work":
        for what, word in (("a file copy on C: after the unplug worked", "copy-ok"),
                           ("the copy compares equal", "compare-equal"),
                           ("'dir D:' returned (an error is fine, a hang is not)", "dir-d-returned"),
                           ("the probe batch ended", "end")):
            check("d: probe: " + what, "ST PROBE " + word in probes, "COM1: " + " / ".join(probes))
        check("d: probe: D: is gone after the unplug", "ST PROBE d-absent" in probes, "COM1")
        gui = re.findall((r"^.*?GUI probe \d.*" if legacy and len(pulling) == 1 else
                          r"^.*?start%d: GUI probe \d.*" % p), runlog, re.M)
        check("d: the GUI answered keys after the unplug (the screen changed on Ctrl+Esc and again on Esc)",
              any("changed the screen: True" in l and "changed it back: True" in l for l in gui), "; ".join(gui)[:300])
    check("d: a clean shutdown after the unplug (power-off, or the 'safe to turn off' screen)",
          re.search(r"start%d shutdown: clean" % p, runlog) is not None, "harness log")
    return out


def w95_main(a):
    C.load_windows(a.windows)
    inst = os.path.join(os.path.abspath(a.windows), "tests", "guests", "installer")
    sys.path.insert(0, inst)
    import inst_w95 as I
    for f in (a.base, a.qemu, a.boot, a.winwdm, a.install_bat):
        if not os.path.isfile(f):
            print("missing %s" % f)
            return 4
    run = os.path.abspath(a.run)
    if os.path.exists(run) and os.listdir(run):
        raise SystemExit("%s is not empty: a reading starts from a new folder" % run)
    PROBE["mode"], PROBE["pull"], PROBE["shut"] = a.probe, not a.no_pull, a.shut_wait
    PROBE["regs"] = a.regs
    PROBE["nodrive"] = a.no_drive or a.no_helper
    PROBE["nohelper"] = a.no_helper
    PROBE["hotplug"] = a.hotplug or (a.hub_first and not a.cold)
    PROBE["settle"] = 5 if a.cold else 0
    if a.cd and not a.no_helper:
        # the unplug rows read D: as gone with the drive; a disc that stays in the CD drive would fail them
        raise SystemExit("--cd is for the letter listing of --no-helper")
    if a.cold and not a.hub_first:
        raise SystemExit("--cold is a form of --hub-first")
    PROBE["plugwait"] = 90 if a.hub_first else 0
    PROBE["late"] = a.late_plug
    if a.hub_first and a.late_plug:
        raise SystemExit("--hub-first and --late-plug name two different times for the plug")
    PROBE["rtmbox"] = a.system == "95rtm"
    PROBE["nodev"] = a.no_drive
    I.LEGS["u"] = {"base": a.system, "winwdm": True, "hc": "xhci", "starts": [st for st, _, _ in plan_of(a.system)]}
    I.step_lines = w95_step_lines(I.step_lines)
    if a.system == "95osr2":
        orig_reg = I.setup_reg
        I.setup_reg = lambda winwdm, mode4=False: orig_reg(winwdm, mode4) + PCI_DEVNODE
    hashes = {}
    rc = 2
    try:
        rc = w95_go(I, a, hashes)
    except Exception as e:
        I.ww.say(run, "harness error: %r" % e)
        rc = 2
    starts = [n for n in (1, 2, 3, 4) if os.path.exists(os.path.join(run, "start%d-serial.log" % n))]
    return finish_checks(a, rc, hashes, w95_checks(run, a.bulk_only, rc, starts, a.system),
                         ("95\\rdcumsc.sys", "95\\rdcumscw.inf", "tools\\rdcuinst\\RDCUINST.EXE"))


def check_main(a):
    """The checks again over a run folder, printed as the run prints them; exit 1 when one fails."""
    run = os.path.abspath(a.dir)
    rc = None
    try:
        rc = json.load(open(os.path.join(run, "result.json"))).get("harness_exit")
    except (OSError, ValueError, AttributeError):
        pass
    PROBE["mode"], PROBE["pull"], PROBE["timing"] = a.probe, not a.no_pull, not a.before_marker
    PROBE["plugwait"] = 90 if a.hub_first else 0
    if a.kind == "nt":
        rows = nt_checks(run, a.bulk_only, rc)
    else:
        C.load_windows(a.windows)
        sys.path.insert(0, os.path.join(os.path.abspath(a.windows), "tests", "guests", "installer"))
        starts = [n for n in (1, 2, 3, 4) if os.path.exists(os.path.join(run, "start%d-serial.log" % n))]
        rows = w95_checks(run, a.bulk_only, rc, starts, a.system)
    for name, good, why in rows:
        print("%s  %s  [%s]" % ("PASS" if good else "FAIL", name, why))
    print("harness exit of the run: %s" % ("not saved" if rc is None else rc))
    # the run's own harness exit counts as it did in the run: a saved nonzero exit is no pass
    return 0 if all(good for _, good, _ in rows) and rc in (None, 0) else 1


def selftest(a):
    fails = 0

    def ok(what, cond):
        nonlocal fails
        print("%s  %s" % ("PASS" if cond else "FAIL", what))
        fails += not cond
    inf = ("[Xhci.AddReg]\nHKR,,RdcUsbForceBulkOnly,3,00,00,00,00\n[Xhci.AddReg.NT]\n"
           "HKR,,RdcUsbForceBulkOnly,0x00010003,0\n")
    new = forcebulk(inf)
    ok("forcebulk sets both values", "3,01,00,00,00" in new and "0x00010003,1" in new)
    try:
        forcebulk("nothing")
        ok("forcebulk refuses an INF without the lines", False)
    except ValueError:
        ok("forcebulk refuses an INF without the lines", True)
    C.load_windows(a.windows)
    sys.path.insert(0, os.path.join(os.path.abspath(a.windows), "tests", "guests", "installer"))
    for s in SYSTEMS:
        t = nt_run_cmd(s, SYSTEMS[s][0] == "nt3")
        ok("%s: RUN.CMD runs setup, /yes, the host and the pull in order" % s,
           t.index("SETUP.EXE /S") < t.index("/yes") < t.index("HOSTCTL.EXE start") < t.index("ST PULL-WAIT")
           < t.index("ST UNPLUGGED") < t.index("ST END") < t.index("DONE.TXT"))
        ok("%s: no a:\\hostctl left (the floppy has none)" % s, "a:\\hostctl" not in t)
    import inst_w95 as I
    I.LEGS["u"] = {"base": "95osr2", "winwdm": True, "hc": "xhci", "starts": [st for st, _, _ in plan_of("95rtm")]}
    orig = I.step_lines
    I.step_lines = w95_step_lines(orig)
    try:
        go = I.go_bat("u")
        ok("95: GO.BAT's discovery start 1 has no step, start 2 installs, starts 3 and 4 run the uas step",
           go.count("RD STEP 3 uas") == 1 and go.count("RD STEP 4 uas") == 1 and "RD STEP 2 install" in go)
        ok("95: the uas step runs STRUN.BAT between the file compares and the pull",
           go.index("FCS.TXT") < go.index("call C:\\RDC\\STRUN.BAT") < go.index("ST PULL-WAIT") < go.index("ST UNPLUGGED"))
        before = dict(PROBE)
        PROBE.update({"settle": 5, "nodrive": False, "nohelper": False})
        cold = I.go_bat("u")
        PROBE.update({"nodrive": True, "nohelper": True})
        listed = I.go_bat("u")
        PROBE.clear()
        PROBE.update(before)
        ok("95: with --cold the helper starts only after the host's key has ended the settle wait",
           cold.index("ST SETTLE-WAIT") < cold.index("CHOICE.COM /c:x /n") < cold.index("ST SETTLE-DONE") <
           cold.index("if errorlevel 1 if not errorlevel 2 call C:\\RDC\\STRUN.BAT"))
        ok("95: a CHOICE status below or above the key's own is said as a failed wait",
           "if not errorlevel 1 echo ST SETTLE-FAILED>COM1" in cold and "if errorlevel 2 echo ST SETTLE-FAILED>COM1" in cold)
        ok("95: with --no-helper each letter is named on COM1 before its label is asked for, after the settle wait",
           listed.count("if errorlevel 1 if not errorlevel 2 vol ") == listed.count("vol ") > 0 and
           listed.index("ST SETTLE-DONE") < listed.index("ST LOOK D>") < listed.index("vol D:>") <
           listed.index("ST LOOK E>") < listed.index("vol E:>"))
    finally:
        I.step_lines = orig
    saved = dict(PROBE)
    try:
        box = (94, 131, 384)
        PROBE["rtmbox"] = True
        w = b"ST SETTLE-WAIT"
        ok("95: the settle key waits for %d s without a dialog, is not sent again at once, and stops at the batch's "
           "word that the wait ended" % SETTLE_QUIET,
           not settle_key_due(1000, w, 900, 0, 0) and settle_key_due(1100, w, 900, 0, 0)
           and not settle_key_due(1100, w, 900, 1000, 0) and not settle_key_due(1100, w, 900, 0, 1080)
           and settle_key_due(1200, w, 900, 0, 1080) and not settle_key_due(2000, w + b" ST SETTLE-DONE", 900, 0, 0)
           and not settle_key_due(2000, w + b" ST SETTLE-FAILED", 900, 0, 0)
           and not settle_key_due(2000, b"", 900, 0, 0) and not settle_key_due(2000, w, None, 0, 0))
        ok("95: the settle wait's key goes only to the DOS window with no box seen, a window is brought forward when "
           "none is active, and a dialog is waited out",
           settle_look((100, 70, 490), None) == "key" and settle_look(None, None) == "tab" and
           settle_look((94, 131, 384), None) == "wait" and settle_look((100, 70, 490), 360) == "wait")
        ok("95: the first release's four-choice box is taken as such in a next-mode start",
           nhf_box(box, "next") and not nhf_box(box, "cancel") and not nhf_box((300, 131, 384), "next") and
           nhf_box((108, 131, 384), "next"))

        def boxed(edge):
            """A 640x480 screen of box grey with one dark line, edge rows below row 108, as a dialog's bottom edge."""
            rgb = bytearray(b"\xc0\xc7\xc8" * (640 * 480))
            at = ((108 + edge) * 640 + 128) * 3
            rgb[at:at + 390 * 3] = bytes(390 * 3)
            return 640, 480, bytes(rgb)
        low = (108, 131, 384)
        ok("95: the informational New Hardware Found box is told from the four-choice box by its height",
           info_box(low, *boxed(109)) and not info_box(low, *boxed(265)) and not info_box(None, *boxed(109)) and
           not info_box((108, 131, 255), *boxed(109)) and not info_box((400, 131, 384), *boxed(109)))
        PROBE["rtmbox"] = False
        ok("95: on OSR2 a box of the same width and place is not the first release's box", not nhf_box(box, "next"))

        lines = ("WINWDM PnP: USB\\VID_174C&PID_5106\\RDCSTOR0001&BOT: START_DEVICE 00000000\n"
                 "rdcumswd: platform facts 00280101, upper side ios\n")
        row = "b: storage device started"
        ok("95: the Bulk-Only start is read from WINWDM's line, a failed start is not one, and NT's rows stay NT's",
           dict((n, g) for n, g, _ in bulk_only_checks(lines, "", [], {}, 0, w95=True))[row] and
           not dict((n, g) for n, g, _ in bulk_only_checks(lines.replace("00000000", "c0000001"), "", [], {}, 0,
                                                           w95=True))[row] and
           not dict((n, g) for n, g, _ in bulk_only_checks(lines, "", [], {}, 0))[row])

        class LookI:
            BOX_BAR = I.BOX_BAR
            read_ppm = staticmethod(lambda _p: LookI.screen)

        class LookG:
            class q:
                cmd = staticmethod(lambda *_a, **_k: None)

        def titled(edge, row=108, px=384):
            w, h, rgb = boxed(edge)
            rgb = bytearray(rgb)
            rgb[(row * w + 131) * 3:(row * w + 131 + px) * 3] = bytes(I.BOX_BAR) * px
            return w, h, bytes(rgb)

        def warned(scr):
            """SCR with the warning sign of the box that asks to quit the program."""
            rgb = bytearray(scr[2])
            for y in range(215, 225):
                rgb[(y * 640 + 180) * 3:(y * 640 + 190) * 3] = b"\xff\xff\x00" * 10
            return scr[0], scr[1], bytes(rgb)
        PROBE["rtmbox"] = True
        got = []
        for LookI.screen in (titled(265), titled(109), titled(265, 140), warned(titled(135, 182, 389)), titled(135, 182, 389),
                            titled(265, 163, 375),
                            (720, 400, b"")):
            got.append((key_ok(LookI, LookG, a.work or ".", "x", low), key_ok(LookI, LookG, a.work or ".", "x")))

        def behind(edge, bar):
            """The DOS window's title bar of BAR pixels over a box whose bottom edge is at row EDGE."""
            rgb = bytearray(b"\xc0\xc7\xc8" * (640 * 480))
            rgb[(48 * 640 + 46) * 3:(48 * 640 + 46 + bar) * 3] = bytes(I.BOX_BAR) * bar
            rgb[(edge * 640 + 128) * 3:(edge * 640 + 518) * 3] = bytes(390 * 3)
            return 640, 480, bytes(rgb)
        ok("95: a New Hardware Found box behind the DOS window is seen by its bottom edge, one in front is not",
           box_behind(LookI, *behind(373, 484)) == 373 and box_behind(LookI, *behind(200, 484)) is None and
           box_behind(LookI, *behind(373, 384)) is None and box_behind(LookI, 720, 400, b"") is None)
        PROBE["rtmbox"] = False
        ok("95: a key goes only to the dialog looked at, never to the informational box or an unread screen",
           got == [(True, False), (False, False), (False, False), (False, True), (False, False), (False, False),
                   (False, False)])

        def disk(run_px, field):
            rgb = bytearray(titled(265)[2])
            for y in range(163, 163 + 140):
                rgb[(y * 640 + 160) * 3:(y * 640 + 540) * 3] = b"\xc0\xc7\xc8" * 380
            rgb[(163 * 640 + 163) * 3:(163 * 640 + 163 + run_px) * 3] = bytes(I.BOX_BAR) * run_px
            if field:
                rgb[(295 * 640 + 225) * 3:(295 * 640 + 415) * 3] = b"\xff" * (190 * 3)
            return (163, 163, run_px), (640, 480, bytes(rgb))
        ok("95: the path is typed only into the Install From Disk box",
           [disk_box(f, *scr) for f, scr in (disk(375, True), disk(375, False), disk(389, True), disk(384, True))] ==
           [True, False, False, False])

        class FakeQ:
            def __init__(self):
                self.dumps = 0

            def cmd(self, *_a, **_k):
                self.dumps += 1
                raise OSError("no screen in the selftest")

        class FakeG:
            q = FakeQ()
        global PATH_WAIT
        wait, PATH_WAIT = PATH_WAIT, 9
        try:
            g = FakeG()
            ticks = []
            ok("95: the path wait calls the pull at every pass and still runs to its end",
               wait_other_dialog(None, g, a.work, box, lambda: ticks.append(1)) is False and
               len(ticks) >= 2 and len(ticks) == g.q.dumps + 1)
            g = FakeG()
            g.q = FakeQ()
            ok("95: the path wait ends when the guest has ended",
               wait_other_dialog(None, g, a.work, box, lambda: True) is None and g.q.dumps == 0)
        finally:
            PATH_WAIT = wait
    finally:
        PROBE.clear()
        PROBE.update(saved)
    # the d rows read the unplugging start alone: its marker, its batch lines, its GUI probes
    fake = os.path.join(os.path.abspath(a.work), "dcheck")
    os.makedirs(fake, exist_ok=True)
    batch = "RD START 2 begin u\nST PULL-WAIT\nST PROBE begin\nST PROBE d-absent\nST PROBE end\nST UNPLUGGED\nRD START 2 end u\n"
    for name, text in (("start2-serial.log", batch), ("start2-debugcon.log", "x: REMOVE_DEVICE 00000000\n"),
                       ("start1-serial.log", "RD START 1 end u\n")):
        with open(os.path.join(fake, name), "w") as f:
            f.write(text)
    gui = "start2: GUI probe 1, 30 s after the unplug: start menu changed the screen: True; Esc changed it back: True\n"

    def drows(host):
        with open(os.path.join(fake, "host.log"), "w") as f:
            f.write(host)
        saved_probe = dict(PROBE)
        PROBE.update({"mode": "work", "pull": True, "timing": True})
        try:
            return dict((n, g) for n, g, _ in w95_checks(fake, True, 0, [1, 2], "95osr2") if n.startswith("d: "))
        finally:
            PROBE.clear()
            PROBE.update(saved_probe)
    good = drows("start2: the pull: drive gone: True; ST PROBE begin before it: False; RD START end before it: False; ST UNPLUGGED before it: False\n" + gui)
    ok("95: the unplugging start's own marker and GUI probe pass the d rows",
       good.get("d: the drive was pulled before the probe began (start 2)") is True and
       good.get("d: QMP device_del of the drive done (start 2, the drive gone from the bus before the batch ended)") is True and
       good.get("d: the GUI answered keys after the unplug (the screen changed on Ctrl+Esc and again on Esc)") is True)
    other = drows("start3: the pull: drive gone: True; ST PROBE begin before it: False; RD START end before it: False\n" +
                  gui.replace("start2", "start3"))
    ok("95: another start's marker and GUI probe do not pass the unplugging start's rows",
       other.get("d: the drive was pulled before the probe began (start 2)") is False and
       other.get("d: the GUI answered keys after the unplug (the screen changed on Ctrl+Esc and again on Esc)") is False)
    late = drows("start2: the pull: drive gone: False; ST PROBE begin before it: False; RD START end before it: False; ST UNPLUGGED before it: False\n" + gui)
    ok("95: a drive still on the bus fails the pull rows",
       late.get("d: QMP device_del of the drive done (start 2, the drive gone from the bus before the batch ended)") is False and
       late.get("d: the drive was pulled before the probe began (start 2)") is False)
    ended = drows("start2: the pull: drive gone: True; ST PROBE begin before it: True; RD START end before it: True; ST UNPLUGGED before it: True\n" + gui)
    ok("95: a pull after the batch ended fails the pull row",
       ended.get("d: QMP device_del of the drive done (start 2, the drive gone from the bus before the batch ended)")
       is False)
    shutil.rmtree(fake, ignore_errors=True)
    st = w95_strun()
    ok("95: STRUN.BAT starts RST95.EXE from C:\\RDC", "C:\\RDC\\RST95.EXE" in st and "WINWDM\\RST95" not in st)
    print("selftest: %d failure(s)" % fails)
    return 1 if fails else 0


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="cmd", required=True)
    s = sub.add_parser("nt")
    s.add_argument("--system", required=True)
    s.add_argument("--base", required=True)
    s.add_argument("--pkg", required=True)
    s.add_argument("--wwdm-setup", required=True)
    s.add_argument("--wwdm-host", required=True)
    s.add_argument("--run", required=True)
    s.add_argument("--qemu", required=True)
    s.add_argument("--windows", default=os.environ.get("RDCU_WINDOWS"))
    s.add_argument("--port", type=int, default=int(os.environ.get("GUESTQ_PORTBASE") or 4570))
    s.add_argument("--timeout", type=int, default=1500)
    s.add_argument("--bulk-only", action="store_true")
    s.add_argument("--keys", type=int)
    s.add_argument("--keys-at", type=int)
    s.add_argument("--keys-gap", type=int)
    s.add_argument("--popup-keys", type=int)
    s.add_argument("--hash-base", action="store_true")
    s = sub.add_parser("w95")
    s.add_argument("--system", required=True)
    s.add_argument("--base", required=True)
    s.add_argument("--boot", required=True)
    s.add_argument("--pkg", required=True)
    s.add_argument("--winwdm", required=True)
    s.add_argument("--install-bat")
    s.add_argument("--rst95")
    s.add_argument("--cd", help="Windows 95: an ISO image in the CD drive during the Windows starts")
    s.add_argument("--qemu-dos")
    s.add_argument("--keep")
    s.add_argument("--swap-storage")
    s.add_argument("--no-pull", action="store_true", help="control: no device_del")
    s.add_argument("--probe", choices=("work", "beat"), default="work",
                   help="the wait after the pull: work (directory scans, file operations, GUI keys) or beat (CHOICE /t)")
    s.add_argument("--no-drive", action="store_true", help="control: the StoreJet model is not attached")
    s.add_argument("--regs", action="store_true", help="log the processor's CS:EIP with each periodic screen")
    s.add_argument("--hub-first", action="store_true",
                   help="first release, the install guide's order: --hotplug 90 s or more after the root hub started, in the "
                        "start that installs the root hub and again in the next one, which is always run")
    s.add_argument("--cold", action="store_true",
                   help="with --hub-first: no drive while the root hub is installed, then one connected before the "
                        "next start's power-on instead of a hot plug (usb-windows issue 0090)")
    s.add_argument("--hotplug", action="store_true", help="the drive added by QMP at the uas step, not at power-on")
    s.add_argument("--late-plug", action="store_true",
                   help="the drive added by QMP after the firmware's scan, before Windows starts")
    s.add_argument("--no-helper", action="store_true",
                   help="control: the drive attached, but the batch neither runs RST95.EXE nor looks at D:")
    s.add_argument("--shut-wait", type=int, default=120,
                   help="seconds after the end line before a start that has not powered off is ended")
    s.add_argument("--resume")
    s.add_argument("--run", required=True)
    s.add_argument("--qemu", required=True)
    s.add_argument("--windows", default=os.environ.get("RDCU_WINDOWS"))
    s.add_argument("--port", type=int, default=int(os.environ.get("GUESTQ_PORTBASE") or 4570))
    s.add_argument("--seconds", type=int, default=2400)
    s.add_argument("--bulk-only", action="store_true")
    s.add_argument("--hash-base", action="store_true")
    s = sub.add_parser("check")
    s.add_argument("kind", choices=("nt", "w95"))
    s.add_argument("dir")
    s.add_argument("--system", default="95osr2", choices=tuple(PLANS))
    s.add_argument("--bulk-only", action="store_true")
    s.add_argument("--probe", choices=("work", "beat"), default="work", help="as the run had it")
    s.add_argument("--hub-first", action="store_true", help="as the run had it")
    s.add_argument("--no-pull", action="store_true", help="as the run had it")
    s.add_argument("--before-marker", action="store_true",
                   help="a run from before the pull marker: the pull-before-probe check is left out")
    s.add_argument("--windows", default=os.environ.get("RDCU_WINDOWS"))
    s = sub.add_parser("selftest")
    s.add_argument("--windows", default=os.environ.get("RDCU_WINDOWS"))
    s.add_argument("--work")
    a = ap.parse_args()
    if a.cmd == "selftest":
        return selftest(a)
    if a.cmd == "check":
        return check_main(a)
    if a.cmd == "w95":
        if not a.install_bat:
            a.install_bat = os.path.join(os.path.abspath(a.windows), "src", "installer", "INSTALL.BAT")
        a.leg = "u"
        return w95_main(a)
    return nt_main(a)


if __name__ == "__main__":
    sys.exit(main())
