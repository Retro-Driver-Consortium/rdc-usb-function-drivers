"""WINUSB control for Windows 9x started from a USB disk (lane winusb-ctl, leg 5; the control of lane w9xboot's
record 0049 readings usbboot-base and usbboot-xhci).

WINUSB 1.4-pre's own Windows 9x driver (its bin/WIN9X: WINUSB.VXD, WIN4G.VXD, WINUSB.PDR and the INFs) is put on an
installed Windows 95 disk the way its manual's section 3b says (the files, device=win4g.vxd and device=winusb.vxd
in SYSTEM.INI [386Enh], the controller's devnode given WINUSB as its driver with the /D option so that the VxD
logs to port 0xE9), by the same set-up start of boot floppies as the class rig's (rdc-usb-windows' floppy and
run_wwusbd.py, imported as run_clswdm.py does). Then:

  prime   the disk started from the IDE disk with qemu-xhci present, no stick: the controller's devnode is
          started by WINUSB (a New Hardware wizard would show here), the guest's own batch (C:\\WBOOT.BAT, from
          the Run key) exports Enum\\PCI and Class\\USB to COM1 and beats;
  usbboot the same disk started only as usb-storage on qemu-xhci, bootindex 0, no IDE disk, SeaBIOS booting it
          (as run_clswdm.py's usbboot cases do), the same batch; screens, SeaBIOS's log (0x402), the debug
          console (0xE9) and COM1 are kept.

An observation, not a check (as the usbboot cases): result.json says what was seen; exit 0 the run ended and
result.json is written, 2 the set-up or prime start did not end, 3 the guest stopped, 4 a file missing.

  python winusb9x.py --base disk.img --winusb <bin/WIN9X> --boot BOOT98SE.IMG --windows <rdc-usb-windows> \\
         --qemu qemu-system-i386.exe --run <folder> --port N [--seconds 600] [--no-prime]
"""

import argparse
import json
import os
import re
import shutil
import struct
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import run_clswdm as rc  # noqa: E402

MSBV_INI = "WINDOWS/SYSTEM.INI"
VXD_LINES = ("device=winusb.vxd", "device=win4g.vxd")  # each added first: win4g ends up before winusb
PCI_KEY = "PCI\\VEN_1B36&DEV_000D&SUBSYS_11001AF4&REV_01\\BUS_00&DEV_05&FUNC_00"
CLASS_KEY = "HKEY_LOCAL_MACHINE\\System\\CurrentControlSet\\Services\\Class\\USB"
BEATS = 12
# the VxD and its INFs to the data floppy: (file, where on C:)
FILES = [("WINUSB.VXD", "WINDOWS\\SYSTEM"), ("WIN4G.VXD", "WINDOWS\\SYSTEM"), ("WINUSB.PDR", "WINDOWS\\SYSTEM\\IOSUBSYS"),
         ("WINUSB.INF", "WINDOWS\\INF"), ("WINUSBD.INF", "WINDOWS\\INF"), ("WINUSBH.INF", "WINDOWS\\INF"),
         ("WINUSBA.INF", "WINDOWS\\INF"), ("WINUSBS.INF", "WINDOWS\\INF"), ("WINDRVCI.DLL", "WINDOWS\\SYSTEM")]
BOOT_DROP = ["JO.SYS", "AUTOEXEC.BAT", "CONFIG.SYS"]


def fat_find(f, path):
    """The bytes of path (components joined by "/", 8.3 names) in the first FAT12, FAT16 or FAT32 volume of the
    raw disk image open as f (a partition of the MBR's first entry, else the whole image), or None."""
    f.seek(0)
    mbr = f.read(512)
    start = 0
    if len(mbr) == 512 and mbr[510:512] == b"\x55\xaa" and mbr[0x1c2] in (0x01, 0x04, 0x06, 0x0b, 0x0c, 0x0e):
        start = struct.unpack_from("<I", mbr, 0x1c6)[0] * 512
    f.seek(start)
    bs = f.read(512)
    if len(bs) < 512:
        return None
    bps, spc, rsv, nfat, nroot = struct.unpack_from("<HBHBH", bs, 11)
    tot = struct.unpack_from("<H", bs, 19)[0] or struct.unpack_from("<I", bs, 32)[0]
    spf = struct.unpack_from("<H", bs, 22)[0] or struct.unpack_from("<I", bs, 36)[0]
    if not bps or not spc or not nfat:
        return None
    root_secs = (nroot * 32 + bps - 1) // bps
    data_sec = rsv + nfat * spf + root_secs
    clusters = (tot - data_sec) // spc
    kind = 12 if clusters < 4085 else 16 if clusters < 65525 else 32
    fat_off, data_off, csize = start + rsv * bps, start + data_sec * bps, spc * bps
    end = {12: 0xff8, 16: 0xfff8, 32: 0x0ffffff8}[kind]

    def nxt(c):
        if kind == 12:
            f.seek(fat_off + c + c // 2)
            v = struct.unpack("<H", f.read(2))[0]
            return v >> 4 if c & 1 else v & 0xfff
        f.seek(fat_off + c * (kind // 8))
        return struct.unpack("<H", f.read(2))[0] if kind == 16 else struct.unpack("<I", f.read(4))[0] & 0x0fffffff

    def chain(c, limit):
        out = bytearray()
        seen = 0
        while 2 <= c < end and seen < 65536 and len(out) < limit:
            f.seek(data_off + (c - 2) * csize)
            out += f.read(csize)
            c = nxt(c)
            seen += 1
        return bytes(out)
    if kind == 32:
        here = chain(struct.unpack_from("<I", bs, 44)[0], 1 << 22)
    else:
        f.seek(fat_off + nfat * spf * bps)
        here = f.read(nroot * 32)
    parts = [p.upper() for p in path.split("/") if p]
    for i, want in enumerate(parts):
        found = None
        for k in range(0, len(here) - 31, 32):
            e = here[k:k + 32]
            if e[0] == 0:
                break
            if e[0] == 0xe5 or e[11] == 0x0f or e[11] & 0x08:
                continue
            n = e[0:8].decode("ascii", "replace").rstrip()
            x = e[8:11].decode("ascii", "replace").rstrip()
            if (n + ("." + x if x else "")).upper() == want:
                found = e
                break
        if found is None:
            return None
        clus = struct.unpack_from("<H", found, 26)[0] | ((struct.unpack_from("<H", found, 20)[0] << 16)
                                                        if kind == 32 else 0)
        last = i == len(parts) - 1
        if bool(found[11] & 0x10) == last:
            return None
        if last:
            size = struct.unpack_from("<I", found, 28)[0]
            return chain(clus, size)[:size]
        here = chain(clus, 1 << 22)
    return None


def disk_file(qimg, disk, path, work):
    """A file of the installed system's disk (its qcow2 overlay, only read), through a raw copy made in work and
    removed after; None when it is not there."""
    raw = os.path.join(work, "msbv-disk.raw")
    subprocess.run([qimg, "convert", "-O", "raw", disk, raw], check=True, capture_output=True)
    try:
        with open(raw, "rb") as f:
            return fat_find(f, path)
    finally:
        try:
            os.remove(raw)
        except OSError:
            pass


def ini_add_device(text, line):
    """SYSTEM.INI with line added as the first line of its [386Enh] section (the section added at the end when
    there is none); unchanged when the section already holds it. CRLF line ends."""
    rows = text.replace("\r\n", "\n").split("\n")
    if rows and rows[-1] == "":
        rows.pop()
    want = line.lower().replace(" ", "")
    sec, at = None, None
    for i, r in enumerate(rows):
        s = r.strip()
        if s.startswith("["):
            sec = s.lower()
            if sec == "[386enh]" and at is None:
                at = i + 1
        elif sec == "[386enh]" and s.lower().replace(" ", "") == want:
            return "\r\n".join(rows) + "\r\n"
    if at is None:
        rows += ["[386Enh]", line]
    else:
        rows.insert(at, line)
    return "\r\n".join(rows) + "\r\n"



def ini_with_winusb(text):
    for line in VXD_LINES:
        text = ini_add_device(text, line)
    return text


def wboot_bat():
    """The guest's own batch (the Run key at the shell's start): COM1 lines 'WB ...'."""
    L = ["@ECHO OFF", "ECHO WB START > COM1", "VER > COM1", "ECHO. | TIME > COM1", "DIR C:\\ > COM1",
         "C:\\WINDOWS\\REGEDIT.EXE /E C:\\ENUMPCI.REG \"HKEY_LOCAL_MACHINE\\Enum\\PCI\"",
         "ECHO WB ENUMPCI-BEGIN > COM1", "TYPE C:\\ENUMPCI.REG > COM1", "ECHO WB ENUMPCI-END > COM1",
         "C:\\WINDOWS\\REGEDIT.EXE /E C:\\CLASSUSB.REG \"%s\"" % CLASS_KEY,
         "ECHO WB CLASSUSB-BEGIN > COM1", "TYPE C:\\CLASSUSB.REG > COM1", "ECHO WB CLASSUSB-END > COM1"]
    for i in range(1, BEATS + 1):
        # CHOICE /T never returned in a first reading (its window stayed open with WINUSB's VxD loaded), so a beat is
        # a few directory walks and the guest's own clock lines say how long it took
        L += ["FOR %%A IN (1 2 3) DO DIR C:\\WINDOWS /S > NUL", "ECHO WB BEAT %d > COM1" % i, "ECHO. | TIME > COM1"]
    L += ["DIR C:\\ > COM1", "ECHO WB END > COM1", "C:\\WINDOWS\\RUNDLL.EXE user.exe,exitwindows"]   # a clean shutdown: the next start is not a ScanDisk start
    return "\n".join(L) + "\n"


def setup_reg():
    """The controller's devnode given WINUSB as its driver, as the INF's HC section leaves it (DevLoader, Options,
    DriverDesc and the INF's match), and the Run key of the guest's batch."""
    def esc(s):
        return s.replace("\\", "\\\\")
    return "\n".join([
        "REGEDIT4", "",
        "[%s]" % CLASS_KEY, "@=\"Universal serial bus controller\"", "\"Icon\"=\"-20\"", "",
        "[%s\\0000]" % CLASS_KEY, "\"DriverDesc\"=\"WINDRV WINUSB (set-up start)\"", "\"DevLoader\"=\"WINUSB.VXD\"",
        "\"Options\"=\"/D\"", "\"MatchingDeviceId\"=\"%s\"" % esc("PCI\\CC_0C0330"), "\"InfPath\"=\"WINUSB.INF\"",
        "\"InfSection\"=\"WINUSB.HC\"", "\"ProviderName\"=\"WINDRV\"", "",
        "[HKEY_LOCAL_MACHINE\\Enum\\%s]" % PCI_KEY,
        "\"Class\"=\"USB\"", "\"Driver\"=\"%s\"" % esc("USB\\0000"), "\"DeviceDesc\"=\"WINUSB USB 3.x xHCI Host Controller\"",
        "\"Mfg\"=\"WINDRV\"", "\"HardwareID\"=\"%s\"" % esc("PCI\\VEN_1B36&DEV_000D&SUBSYS_11001AF4&REV_01"),
        "\"CompatibleIDs\"=\"%s\"" % esc("PCI\\CC_0C0330,PCI\\CC_0C03"), "\"ConfigFlags\"=hex:00,00,00,00", "",
        "[HKEY_LOCAL_MACHINE\\Software\\Microsoft\\Windows\\CurrentVersion\\Run]",
        "\"WinusbCtl\"=\"%s\"" % esc("C:\\WINDOWS\\COMMAND.COM /C C:\\WBOOT.BAT"), ""]) + "\n"


EXTRA = []   # the rest of the WINUSB folder, put in C:\WIN95 for the wizard's file copy (set by media)


def autoexec():
    L = ["@ECHO OFF", "C:", "ECHO ##SETUP winusb## > COM1", "IF NOT EXIST C:\\WIN95\\NUL MD C:\\WIN95"]
    for n in EXTRA:
        L.append("COPY B:\\%s C:\\WIN95\\%s" % (n, n))
    for n, _ in FILES:
        L.append("COPY B:\\%s C:\\WIN95\\%s" % (n, n))
    for n, d in FILES:
        L.append("COPY B:\\%s C:\\%s\\%s" % (n, d, n))
    L += ["COPY B:\\SYSTEM.INI C:\\WINDOWS\\SYSTEM.INI", "COPY B:\\WBOOT.BAT C:\\WBOOT.BAT",
          "C:\\WINDOWS\\REGEDIT.EXE /L:C:\\WINDOWS\\SYSTEM.DAT /R:C:\\WINDOWS\\USER.DAT B:\\SETUP.REG > COM1",
          "C:\\WINDOWS\\REGEDIT.EXE /L:C:\\WINDOWS\\SYSTEM.DAT /R:C:\\WINDOWS\\USER.DAT /E C:\\RB.REG \"%s\" > COM1" % CLASS_KEY,
          "IF NOT EXIST C:\\RB.REG ECHO ##REGFAIL## no read-back file > COM1",
          "IF EXIST C:\\RB.REG C:\\WINDOWS\\COMMAND\\FIND.EXE /I \"set-up start\" C:\\RB.REG > NUL",
          "IF EXIST C:\\RB.REG IF ERRORLEVEL 1 ECHO ##REGFAIL## key not read back > COM1",
          "IF EXIST C:\\RB.REG IF NOT ERRORLEVEL 1 ECHO ##REGOK## > COM1",
          "C:\\WINDOWS\\COMMAND\\FIND.EXE /I \"winusb\" C:\\WINDOWS\\SYSTEM.INI > COM1",
          "DIR C:\\WINDOWS\\SYSTEM\\WINUSB.VXD > COM1", "DIR C:\\WINDOWS\\SYSTEM\\IOSUBSYS\\WINUSB.PDR > COM1",
          "ECHO ##DONE## > COM1"]
    return "\n".join(L) + "\n"


def media(ww, fl, a, work, ini):
    known = {n.upper() for n, _ in FILES}
    EXTRA[:] = sorted(n.upper() for n in os.listdir(a.winusb)
                      if os.path.isfile(os.path.join(a.winusb, n)) and n.upper() not in known)
    fs = ww.Fat12(open(a.boot, "rb").read())
    for n in BOOT_DROP:
        fs.delete(n)
    fs.add("AUTOEXEC.BAT", rc.crlf(autoexec()))
    fs.add("CONFIG.SYS", rc.crlf("FILES=30\n"))
    fa = os.path.join(work, "boot-a.img")
    with open(fa, "wb") as f:
        f.write(fs.img)
    stage = os.path.join(work, "floppy-files")
    os.makedirs(stage, exist_ok=True)
    files = []
    for n, _ in FILES:
        shutil.copyfile(os.path.join(a.winusb, n), os.path.join(stage, n))
        files.append(os.path.join(stage, n))
    for n in EXTRA:
        shutil.copyfile(os.path.join(a.winusb, n), os.path.join(stage, n))
        files.append(os.path.join(stage, n))
    for n, data in (("SYSTEM.INI", ini.encode("ascii", "replace")), ("WBOOT.BAT", rc.crlf(wboot_bat())),
                    ("SETUP.REG", rc.crlf(setup_reg()))):
        with open(os.path.join(stage, n), "wb") as f:
            f.write(data)
        files.append(os.path.join(stage, n))
    fb = os.path.join(work, "data-b.img")
    fl.make(fb, files, label="WUCTL")
    return fa, fb


def shot(g, run, label):
    p = os.path.join(run, "%s.png" % label)
    g.shot(p)
    time.sleep(1)
    sz = rc.png_size(p) if os.path.isfile(p) else None
    with open(os.path.join(run, "shots.txt"), "a") as f:
        f.write("%s %s\n" % (label, "%dx%d" % sz if sz else "none"))


def observe_start(ww, a, run, label, args, seconds, wizard=False):
    """One start for up to seconds (ends 75 s after WB END on COM1): screens at 4 and 10 s and every 20 s.
    Returns 4 when the guest stopped (shut down) after WB END, 3 when QEMU ended by itself or the guest stopped
    before it, else 0."""
    names = {k: os.path.join(run, "%s-%s.log" % (label, k)) for k in ("serial", "debugcon", "seabios")}
    for p in names.values():
        open(p, "wb").close()
    full = list(ww.W95_ARGS) + args + [
        "-chardev", "file,id=seabios,path=%s" % names["seabios"], "-device", "isa-debugcon,iobase=0x402,chardev=seabios",
        "-serial", "file:" + names["serial"], "-debugcon", "file:" + names["debugcon"]]
    g = ww.Guest(a.qemu, full, run, a.port, label)
    t0, rc_, status, endseen = time.time(), 0, None, None
    last_key = -1
    ok_sent = False
    due = [4, 10] + list(range(20, seconds, 20))
    try:
        while True:
            el = time.time() - t0
            if endseen is None and b"WB END" in open(names["serial"], "rb").read():
                endseen = el
                ww.say(run, "%s: WB END at %.0f s" % (label, el))
            if g.p.poll() is not None:
                with open(os.path.join(run, "%s-exited.txt" % label), "w") as f:
                    f.write("QEMU ended by itself, exit %s\n" % g.p.returncode)
                status = "exited %s" % g.p.returncode
                # 4: stopped after WB END by the batch's own shutdown (a clean QEMU exit); anything else is 3
                rc_ = 4 if (endseen is not None and g.p.returncode == 0) else 3
                break
            poll_now = bool(due and el >= due[0])
            if poll_now:
                due.pop(0)
                shot(g, run, "%s-%04ds" % (label, int(el)))
            if poll_now or endseen is not None:
                status = g.status()
                if status in ("shutdown", "guest-panicked", "internal-error", "io-error"):
                    ww.say(run, "the guest stopped: %s" % status)
                    rc_ = 4 if (status == "shutdown" and endseen is not None) else 3
                    break
            if wizard and endseen is None and el >= 120 and int(el) % 12 == 0 and int(el) != last_key:
                # the seeded controller devnode raises the Update Device Driver wizard before the shell starts (and
                # so before the Run key's batch): Enter answers it (Next, Finish) until the batch writes WB START
                if b"WB START" not in open(names["serial"], "rb").read():
                    last_key = int(el)
                    try:
                        g.q.cmd("send-key", keys=[{"type": "qcode", "data": "ret"}], **{"hold-time": 80})
                        ww.say(run, "%s: Enter at %.0f s (wizard)" % (label, el))
                    except Exception as e:  # noqa: BLE001
                        ww.say(run, "%s: Enter failed: %s" % (label, e))
            if wizard and endseen is not None and not ok_sent and el >= endseen + 10:
                # the batch's own shutdown asks "You must quit this program before you quit Windows": OK
                ok_sent = True
                try:
                    g.q.cmd("send-key", keys=[{"type": "qcode", "data": "ret"}], **{"hold-time": 80})
                    ww.say(run, "%s: Enter at %.0f s (shutdown prompt)" % (label, el))
                except Exception as e:  # noqa: BLE001
                    ww.say(run, "%s: Enter failed: %s" % (label, e))
            if (endseen is not None and el >= endseen + 75) or (endseen is None and el >= seconds):
                break
            time.sleep(1)
        if g.p.poll() is None:
            shot(g, run, "%s-final" % label)
        if rc_ == 0:
            # classified after the screenshot (it takes a second): QEMU may have ended meanwhile
            if g.p.poll() is not None:
                with open(os.path.join(run, "%s-exited.txt" % label), "w") as f:
                    f.write("QEMU ended by itself, exit %s\n" % g.p.returncode)
                status = "exited %s" % g.p.returncode
                rc_ = 4 if (endseen is not None and g.p.returncode == 0) else 3
            else:
                status = g.status()
                if g.p.poll() is not None:   # it ended while the status was asked
                    status = "exited %s" % g.p.returncode
                    rc_ = 4 if (endseen is not None and g.p.returncode == 0) else 3
                elif status == "shutdown" and endseen is not None:
                    rc_ = 4   # the shutdown came in the last second of the wait
                elif status in ("shutdown", "guest-panicked", "internal-error", "io-error") or str(status).startswith("qmp-error"):
                    rc_ = 3
    finally:
        g.quit()
    with open(os.path.join(run, "%s-status.txt" % label), "w") as f:
        f.write("%s\n" % status)
    ww.say(run, "%s start: %.0f s, QEMU status %s at the end" % (label, time.time() - t0, status))
    return rc_


def text(run, name):
    try:
        return open(os.path.join(run, name), "rb").read().decode("latin-1")
    except OSError:
        return ""


def summarize(run, label):
    ser = text(run, "%s-serial.log" % label).replace("\x00", "")
    dbg = text(run, "%s-debugcon.log" % label).replace("\x00", "")
    bios = text(run, "%s-seabios.log" % label)
    m = re.search(r"WB ENUMPCI-BEGIN(.*?)WB ENUMPCI-END", ser, re.S)
    k = re.search(r"WB CLASSUSB-BEGIN(.*?)WB CLASSUSB-END", ser, re.S)
    o = {"wb_start": "WB START" in ser, "wb_end": "WB END" in ser, "beats": len(re.findall(r"WB BEAT \d+", ser)),
         "dir_c": "Volume in drive C" in ser,
         "times": re.findall(r"Current time is ([\d:.]+ ?[ap]?)", ser)[:20],
         "winusb_debug_bytes": len(dbg), "winusb_debug_head": dbg.splitlines()[:40], "winusb_debug_tail": dbg.splitlines()[-15:],
         "seabios_boot": [l for l in bios.splitlines() if re.search(r"USB MSC|xhci|Booting from|Boot failed|No bootable|"
                                                                    r"drive 0x80|enter handle_19|fail", l, re.I)][:30],
         "enum_pci_has_xhci": bool(m and "VEN_1B36&DEV_000D" in m.group(1)),
         "enum_pci_text": (m.group(1).strip()[:3000] if m else None),
         "class_usb_text": (k.group(1).strip()[:3000] if k else None)}
    return o


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--base", required=True)
    ap.add_argument("--winusb", required=True)
    ap.add_argument("--boot", required=True)
    ap.add_argument("--windows", required=True)
    ap.add_argument("--qemu", required=True)
    ap.add_argument("--run", required=True)
    ap.add_argument("--port", type=int, required=True)
    ap.add_argument("--seconds", type=int, default=600)
    ap.add_argument("--no-prime", action="store_true")
    a = ap.parse_args()
    for f in [a.base, a.boot, a.qemu] + [os.path.join(a.winusb, n) for n, _ in FILES]:
        if not os.path.isfile(f):
            print("missing: %s" % f)
            return 4
    fl, ntvm, ww = rc.load_windows(a.windows)
    run = os.path.abspath(a.run)
    os.makedirs(run, exist_ok=True)
    disk = os.path.join(run, "disk.qcow2")
    ww.overlay(ww.qemu_img_for(a.qemu), a.base, disk)
    ww.say(run, "overlay on %s" % a.base)
    result = {"what": "WINUSB control: Windows 95 started from usb-storage on qemu-xhci (SeaBIOS), winusb9x.py",
              "winusb": os.path.abspath(a.winusb), "base": a.base}
    try:
        raw = disk_file(ww.qemu_img_for(a.qemu), disk, MSBV_INI, run)
        if raw is None:
            ww.say(run, "no SYSTEM.INI on the installed disk")
            return 4
        old = raw.decode("ascii", "replace")
        ini = ini_with_winusb(old)
        for n, t in (("system-ini-found.txt", old), ("system-ini-written.txt", ini)):
            with open(os.path.join(run, n), "wb") as f:
                f.write(t.encode("ascii", "replace"))
        fa, fb = media(ww, fl, a, run, ini)
        if not ww.w95_boot(a, run, "setup", ["-drive", "file=%s,format=qcow2,if=ide,index=0" % disk,
                                              "-drive", "file=%s,format=raw,if=floppy,index=0" % fa,
                                              "-drive", "file=%s,format=raw,if=floppy,index=1" % fb, "-boot", "a"],
                           600, lambda s, d: b"##DONE##" in s):
            ww.say(run, "the set-up start did not end with ##DONE##")
            return 2
        sser = text(run, "setup-serial.log").replace(chr(0), "")
        if "##REGOK##" not in sser or "##REGFAIL##" in sser or "Incorrect MS-DOS version" in sser:
            ww.say(run, "the registry import under the boot floppy's DOS was not read back (no ##REGOK##, or "
                        "##REGFAIL## / Incorrect MS-DOS version): the set-up did not take")
            result["setup_serial_tail"] = sser.splitlines()[-30:]
            return 2
        if not a.no_prime:
            r = observe_start(ww, a, run, "prime", ["-drive", "file=%s,format=qcow2,if=ide,index=0" % disk,
                                                     "-device", "qemu-xhci,id=x1,addr=0x5"], 1500, wizard=True)
            result["prime"] = summarize(run, "prime")
            result["prime"]["exit"] = r
            pst = text(run, "prime-status.txt").strip()
            result["prime"]["status"] = pst
            if not result["prime"]["wb_end"]:
                ww.say(run, "the prime start did not reach WB END (exit %s): the USB boot would run on an unprimed disk" % r)
                return 2
            if r != 4:   # 4: the batch's own shutdown ended the guest after WB END; anything else may have left the disk dirty
                ww.say(run, "the prime start did not end in Windows' own shutdown (exit %s, status %s): "
                            "the USB boot would start from an unclean disk" % (r, pst))
                return 2
        rc_ = observe_start(ww, a, run, "usbboot", [
            "-blockdev", "driver=qcow2,node-name=boot,file.driver=file,file.filename=%s" % disk,
            "-device", "qemu-xhci,id=x1,addr=0x5",
            "-device", "usb-storage,id=dev1,bus=x1.0,port=1,drive=boot,bootindex=0,serial=%s" % rc.STICK_SERIAL], a.seconds)
        result["usbboot"] = summarize(run, "usbboot")
        if rc_ == 4:
            rc_ = 0   # Windows' own shutdown or restart after WB END ended the guest: not a failure of the run
        return rc_
    finally:
        with open(os.path.join(run, "result.json"), "w") as f:
            json.dump(result, f, indent=1)
        try:
            os.remove(disk)
        except OSError:
            pass


if __name__ == "__main__":
    sys.exit(main())
