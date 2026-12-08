"""UAS readings of rdcumsc.sys on Windows 95 and NT 3.1 to 4.0, installed by the
package's own Setup (task 18.7).

  uassetup.py nt  --system nt40|nt351|nt35|nt31 --base IMG --pkg KIT
                  --wwdm-setup FILE --wwdm-host DIR --run DIR --qemu EXE
                  [--windows DIR] [--port N] [--timeout S] [--bulk-only]
                  [--keys N --keys-at S --keys-gap S] [--popup-keys N]
  uassetup.py w95 ...   the Windows 95 starts (its options: w95 --help)
  uassetup.py check nt|w95 DIR
                  the checks again over a run folder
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


def bulk_only_checks(deb, trace, com, rb, rc):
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
        lines += [] if PROBE.get("nodrive") else ["call C:\\RDC\\STRUN.BAT"]
        lines += ["echo ST PULL-WAIT>COM1"]
        if PROBE["mode"] == "beat":
            # a timed wait (CHOICE /t): the first reading's way; its timer may not depend on the guest's work
            for i in range(1, 7):
                lines += ["C:\\WINDOWS\\COMMAND\\CHOICE.COM /c:x /t:x,10 /n >NUL", "echo ST BEAT pull-%d>COM1" % i]
        else:
            # work, no timer: directory scans in place of the wait, then file operations on C: and a look at D:
            for i in range(1, 9):
                lines += ["dir C:\\WINDOWS /s >NUL", "dir C:\\WINDOWS /s >NUL", "echo ST BEAT pull-%d>COM1" % i]
            lines += ["echo ST PROBE begin>COM1",
                      "if exist C:\\ST\\AFTER.BIN del C:\\ST\\AFTER.BIN",
                      "copy C:\\ST\\TESTDATA.BIN C:\\ST\\AFTER.BIN >NUL",
                      "if errorlevel 1 echo ST PROBE copy-failed>COM1",
                      "if not errorlevel 1 echo ST PROBE copy-ok>COM1",
                      "fc /b C:\\ST\\TESTDATA.BIN C:\\ST\\AFTER.BIN >NUL",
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


def wait_other_dialog(I, g, run, first):
    """True once the active dialog is another than the box first found ((row, x0, length) of its title bar): the
    Install From Disk box opened over the New Hardware Found box; False after PATH_WAIT seconds."""
    ppm = os.path.join(run, "path-look.ppm")
    end = time.time() + PATH_WAIT
    while time.time() < end:
        time.sleep(3)
        try:
            g.q.cmd("screendump", filename=ppm)
            time.sleep(0.5)
            found = dialog_run(I, *I.read_ppm(ppm))
        except Exception:
            found = None
        finally:
            try:
                os.remove(ppm)
            except OSError:
                pass
        # another place, not only another length: the pointer crossing the first box's title bar shortens its run
        if found is not None and found[:2] != first[:2] and 150 <= found[2] <= 470:
            return True
    return False


def answer_any(I, g, run, label, serial, mode="cancel"):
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
    if not box and not wiz:
        return False
    if mode != "cancel" and I.region_hash(screen[0], screen[2], (55, 85), (170, 455)) == SEARCH_PAGE:
        return False
    shot = os.path.join(run, "%s-look-%d.png" % (label, int(time.time())))
    g.shot(shot)
    # The first release's New Hardware Found box (a title bar run of 384 px, above row 100; OSR2's informational box
    # sits lower and gets Enter alone) for a device it found no driver for:
    # its default, "Driver from disk provided by hardware manufacturer", OK, then the path of the folder Setup put
    # the INFs in, as a user answers it.
    nhf = mode != "cancel" and found is not None and 380 <= found[2] <= 390 and found[0] < 100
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
    for k in keys:
        try:
            if k == "PATH":
                # typed only into the Install From Disk box: a slow guest may not have it up yet, and the path's
                # letters typed into the New Hardware Found box act as access keys of its choices
                if not wait_other_dialog(I, g, run, found):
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
    next_try = t0 + 60
    last_answer, enters, last_enter, shut = 0, 0, 0, None
    last_scr = time.time()
    gui_done, pulled_at = 0, 0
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
            hot = PROBE.get("hotplug") and re.search(rb"RD STEP \d+ uas", text) and \
                re.search(rb"RDCUXHCI_ROOT_HUB\\[^:]*: START_DEVICE 00000000", open(debug, "rb").read())
            if hot_dev and not plugged and not ended and (late or hot):
                plugged = True
                try:
                    g.q.cmd("device_add", **hot_dev)
                    ww.say(run, "%s: device_add of the drive done (%s, %.0f s after the power-on)" %
                           (label, "late plug" if late else "hot plug", time.time() - t0))
                except Exception as e:
                    ww.say(run, "%s: device_add of the drive FAILED: %s" % (label, e))
            if not pulled and b"ST PULL-WAIT" in text and not ended and not PROBE["pull"]:
                ww.say(run, "NO device_del (control): the drive stays attached")
                pulled, pulled_at = True, time.time()
            if not pulled and b"ST PULL-WAIT" in text and not ended:
                pulled_at = time.time()
                try:
                    g.q.cmd("device_del", id=pull_id)
                    time.sleep(5)
                    info = g.q.cmd("human-monitor-command", **{"command-line": "info usb"})
                    ww.say(run, "QMP device_del %s: done; %s still on the bus: %s" % (pull_id, pull_id, pull_id in info))
                except Exception as e:
                    ww.say(run, "QMP device_del %s: %s" % (pull_id, e))
                pulled = True
            if ended:
                state, self_ended = ("done" if seen else "stopped"), True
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
                            ww.say(run, "GUI probe %d, %.0f s after the unplug: start menu changed the screen: %s; "
                                        "Esc changed it back: %s (%s)" % (k + 1, time.time() - pulled_at,
                                                                           h[0] != h[1], h[1] != h[2], " ".join(h)))
                        except Exception as e:
                            ww.say(run, "GUI probe %d failed: %s" % (k + 1, e))
            if label == "setup" and time.time() - t0 > 20 and int(time.time() - t0) % 15 < 3:
                try:
                    g.q.key("ret")       # a DOS prompt such as "press any key" (the first release's compression driver)
                except Exception:
                    pass
            if answer and time.time() >= next_try:
                next_try = time.time() + (30 if answer == "cancel" else 15)
                if answer_any(I, g, run, label, serial, answer):
                    last_answer = time.time()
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
            if label != "setup" and seen is not None and time.time() - seen > 15 and enters < 6 and time.time() - last_enter > 20:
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
        if g.p.poll() is None:
            g.shot(os.path.join(run, "%s-final.png" % label))
            try:
                rows = g.q.text(os.path.join(run, "vram.bin"))
                shut = "safe to turn off" in " ".join(rows).lower()
            except Exception:
                shut = None
    finally:
        g.quit()
    ww.say(run, "%s shutdown: %s" % (label, "clean (the guest powered itself off)" if self_ended else
                                      "clean (the screen says it is safe to turn off the computer)" if shut else
                                      "not requested" if seen is None else
                                      "NOT reached (no power-off, no 'safe to turn off' screen)"))
    ww.say(run, "%s start: %.0f s, %s%s, QEMU %s" % (label, time.time() - t0, state,
                                                     ", end line seen" if seen else ", no end line",
                                                     "ended by the guest's own power-off" if self_ended else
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
            if r != "done":
                ww.say(run, "the set-up start did not end with ##DONE##")
                return 2
        ctl = ["-device", XHCI_DEV]
        for n, (_, with_drive, how) in enumerate(plan_of(a.system), 1):
            if a.resume and n < first_drive:
                continue
            if a.keep and n == first_drive:
                os.makedirs(a.keep, exist_ok=True)
                shutil.copyfile(disk, os.path.join(a.keep, "disk-before-drive.qcow2"))
                ww.say(run, "kept the disk before start %d in %s" % (n, a.keep))
            mark = ("RD START %d end" % n).encode()
            # --no-drive: a control of the controller alone, its driver started and no drive on it
            devs = ctl + (C.uas_args(stick) if with_drive and not a.no_drive else [])
            r, _ = w95_boot(I, a, run, "start%d" % n, drive + ["-boot", "c"] + devs, a.seconds,
                            lambda s, mark=mark: mark in s, answer=how)
            if r == "stopped":
                ww.say(run, "start %d: QEMU ended before the end line" % n)
                return 3
            if r != "done":
                ww.say(run, "start %d: no end line within %d s" % (n, a.seconds))
                return 2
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
    inst_n = install_start(system)
    deb = "\n".join(rd(os.path.join(run, "start%d-debugcon.log" % n)) for n in un)
    trace = "\n".join(rd(os.path.join(run, "qtrace%d.log" % n)) for n in un)
    com = [l.rstrip() for n in un for l in ser[n].replace("\x00", "").splitlines() if l.strip()]
    rb = {}
    try:
        rb = json.load(open(os.path.join(run, "readback.json")))["readback"]
    except (OSError, ValueError, KeyError):
        pass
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
        out += bulk_only_checks(deb, trace, com, rb, rc)
        out = [(w.replace("NT disk slot", "slot"), p, y) for w, p, y in out]
    else:
        for it in stochecks.sj_checks("w95", "xhci", {"debugcon": deb, "trace": trace, "com": com,
                                                      "host": {"readback": rb}, "rc": rc}):
            out.append(("b-d: " + it["check"], it["verdict"] == "pass", it["why"]))
    runlog = rd(os.path.join(run, "host.log")) if os.path.exists(os.path.join(run, "host.log")) else ""
    check("d: QMP device_del of the drive done", "QMP device_del dev1: done" in runlog, "harness log")
    check("d: the drive's removal reached the driver (PnP REMOVE or unconfigure on the bus)",
          re.search(r"REMOVE_DEVICE|device removed|slot 0: device removed|STOP_DEVICE", deb) is not None, "port 0xE9")
    check("d: the system answered after the unplug (ST UNPLUGGED, then RD START end)",
          any(l.strip() == "ST UNPLUGGED" for l in com) and
          re.search(r"RD START %d end" % last, ser.get(last, "")) is not None, "COM1")
    probes = [l.strip() for l in com if l.strip().startswith("ST PROBE")]
    # the work wait's probes are checked whenever that wait was asked for: absent, they fail
    if PROBE["mode"] == "work":
        for what, word in (("a file copy on C: after the unplug worked", "copy-ok"),
                           ("the copy compares equal", "compare-equal"),
                           ("'dir D:' returned (an error is fine, a hang is not)", "dir-d-returned"),
                           ("the probe batch ended", "end")):
            check("d: probe: " + what, "ST PROBE " + word in probes, "COM1: " + " / ".join(probes))
        check("d: probe: D: is gone after the unplug", "ST PROBE d-absent" in probes, "COM1")
        gui = re.findall(r"GUI probe \d.*", runlog)
        check("d: the GUI answered keys after the unplug (the screen changed on Ctrl+Esc and again on Esc)",
              any("changed the screen: True" in l and "changed it back: True" in l for l in gui), "; ".join(gui)[:300])
    check("d: a clean shutdown after the unplug (power-off, or the 'safe to turn off' screen)",
          re.search(r"start%d shutdown: clean" % last, runlog) is not None, "harness log")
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
    PROBE["hotplug"] = a.hotplug
    PROBE["late"] = a.late_plug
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
    finally:
        I.step_lines = orig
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
    s.add_argument("--qemu-dos")
    s.add_argument("--keep")
    s.add_argument("--swap-storage")
    s.add_argument("--no-pull", action="store_true", help="control: no device_del")
    s.add_argument("--probe", choices=("work", "beat"), default="work",
                   help="the wait after the pull: work (directory scans, file operations, GUI keys) or beat (CHOICE /t)")
    s.add_argument("--no-drive", action="store_true", help="control: the StoreJet model is not attached")
    s.add_argument("--regs", action="store_true", help="log the processor's CS:EIP with each periodic screen")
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
    s = sub.add_parser("selftest")
    s.add_argument("--windows", default=os.environ.get("RDCU_WINDOWS"))
    s.add_argument("--work")
    a = ap.parse_args()
    if a.cmd == "selftest":
        return selftest(a)
    if a.cmd == "w95":
        if not a.install_bat:
            a.install_bat = os.path.join(os.path.abspath(a.windows), "src", "installer", "INSTALL.BAT")
        a.leg = "u"
        return w95_main(a)
    return nt_main(a)


if __name__ == "__main__":
    sys.exit(main())
