"""The storage cases' checks: pure functions over the texts a reading gives.

The class guest rig's storage cases (run_clswdm.py wdm, and its nt and w95
cases msc-*) read the storage image rdcumsc.sys and the UAS image
rdcuas.sys. What each check reads is named in its "why": the image's own
log (port 0xE9: the debug console), QEMU's trace of its USB models (-trace
usb_msd_*, usb_uas_*, usb_set_*, usb_*_port_reset, usb_xhci_ep_*), the
lines the guest writes to COM1, and the device tree the guest sends
(E0CM.EXE tree). Nothing here starts a guest or touches a file: every
function takes texts and returns verdicts, so that the host test
(test_stochecks.py) can hold each check to the outcome it must give.

A check is "pass", "fail" or "not_read". "not_read" is given only for a
reason stated in the check: the image or QEMU writes no line for it, QEMU
has no model that provokes it, or the system has no part for it. A check
that the reading should have met and did not is "fail", never
"not_read". The jobs named are the GUESTJOBS of the lanes the checks serve:
G1-G9 (record 0031, sections 6 and 12), S1-S5 (record 0029, step 3), U1-U4
(record 0012, section 12), N1-N4 (record 0029, section 11) and A1-A5
(record 0034, section 3).
"""

import re

STICK_IDS = ("46f4", "0001")        # QEMU's usb-storage, usb-bot and usb-uas
NATIVE = ("98se", "98fe", "me", "2000", "xp", "xp64", "vista", "7")
# The systems whose NT side gives the units of a native driver a letter and a device each (2000 and later NT).
NT_NATIVE = ("2000", "xp", "xp64", "vista", "7")
NT_HOSTED = ("nt40", "nt351", "nt35", "nt31")
W95 = ("95rtm", "95osr2")
# The side rdcumswd.c chooses (WdSideFor): the I/O Supervisor side under
# VMM in the x86 image, the NT side under NT and not VMM, else the log side.
SIDE = {"98se": "ios", "98fe": "ios", "me": "ios", "95rtm": "ios", "95osr2": "ios",
        "2000": "nt", "xp": "nt", "xp64": "nt", "vista": "nt", "7": "nt", "nt40": "nt", "nt351": "nt", "nt35": "nt", "nt31": "nt"}
LOG_E9 = ("the image's lines reach port 0xE9 on this system only from an image built with RDCUCL_LOG_E9 "
          "(scripts/build-msfe.ps1 -LogE9); this image wrote none")
# QEMU's usb-uas as Plug and Play names it; the units' devices rdcuas.sys
# makes on 2000 and XP (rdcuaswp.c, UAS_ENUMERATOR).
UAS_IDS = "USB\\VID_46F4&PID_0003"
UAS_UNIT_IDS = "RDCUUAS\\"
UAS_IOS_DISK_ID = r"RDCUUAS\IosDisk"
UASBIG_9X_BYTES = 1 << 20
# The tag the firmware's UAS driver gives every command it sends (QEMU's
# trace prints the tag as the device reads it, big-endian), which the UAS
# engine never gives: its tags are 1 to 32 (rdcuasiu.h, UAS_MAX_TAGS).
FIRMWARE_TAG = "0xadde"


def item(job, name, verdict, why):
    return {"job": job, "check": name, "verdict": verdict, "why": why}


def yes(job, name, cond, why):
    return item(job, name, "pass" if cond else "fail", why)


# ---------------------------------------------------------------- parsing

def lines_of(text):
    return [l.strip().replace("\x00", "") for l in (text or "").replace("\r\n", "\n").split("\n") if l.strip()]


def image_lines(debugcon):
    """The lines of the storage and UAS images and of the probe in a debug
    console's text, in order."""
    return [l for l in lines_of(debugcon)
            if re.match(r"(rdcum\w*|rdcuas\w*|rdcucl\w*|msc |slot |msprobe: )", l)]


TRACE = re.compile(r"(usb_[a-z0-9_]+|scsi_req_parsed) (.*)$")


def trace_events(text):
    """QEMU's trace lines (log backend: "pid@time:event args"), as
    (event, args) in order."""
    out = []
    for l in lines_of(text):
        m = TRACE.search(l)
        if m:
            out.append((m.group(1), m.group(2)))
    return out


def ev(events, name):
    return [a for n, a in events if n == name]


def num(pattern, text, base=10):
    m = re.search(pattern, text)
    return int(m.group(1), base) if m else None


def tree_rows(text):
    """E0CM.EXE tree's rows: (depth, status, problem, id, name)."""
    rows = []
    for l in lines_of(text):
        m = re.match(r"(\d+) \| status=([0-9A-Fa-f]{8}) \| problem=(\d+) \| ([^|]*?) \| ?(.*)$", l)
        if m:
            rows.append((int(m.group(1)), int(m.group(2), 16), int(m.group(3)), m.group(4).strip(), m.group(5)))
    return rows


def device_rows(text, prefix):
    return [r for r in tree_rows(text) if r[3].upper().startswith(prefix.upper())]


DN_STARTED = 0x8


def started(row):
    return row[2] == 0 and (row[1] & DN_STARTED) != 0


def com_check(com, name):
    """The guest's verdict line "E0 CHECK <name> PASS|FAIL ...": True,
    False, or None when the guest never wrote it."""
    hits = [l for l in com if l.startswith("E0 CHECK %s " % name)]
    if not hits:
        return None
    return hits[-1].split()[3] == "PASS"


def com_line(com, name):
    hits = [l for l in com if l.startswith("E0 CHECK %s " % name)]
    return hits[-1] if hits else "no line E0 CHECK %s" % name


def ehci_usbd_check(com):
    name = "ehci-usbd"
    return yes("-", name, com_check(com, name), com_line(com, name))


def st_line(com, word):
    """The nt and w95 cases' guest lines "ST <word> ...": the last one."""
    hits = [l for l in com if l.split()[:2] == ["ST", word]]
    return hits[-1] if hits else None


def st_ok(com, word):
    l = st_line(com, word)
    return l is not None and " ok" in (" " + " ".join(l.split()[2:]))


# ---------------------------------------------------------------- the image

def platform(img):
    for l in img:
        m = re.match(r"rdcumswd: platform facts ([0-9a-f]{8}), upper side (\w+)$", l)
        if m:
            return m.group(1), m.group(2)
    return None


MSC = re.compile(r"msc ([0-9a-f]{4}):([0-9a-f]{4}) interface (\d+): mass storage, subclass ([0-9a-f]{2}) "
                 r"protocol ([0-9a-f]{2}), (\d+) LUN\(s\), (\d+) KB per command$")


def msc_starts(img):
    return [m for m in (MSC.match(l) for l in img) if m]


def image_checks(job, system, img, luns=1):
    """The image bound and its side chosen; the storage core's start on the
    stick; no side that failed to begin."""
    out = []
    p = platform(img)
    want = SIDE.get(system, "log")
    out.append(yes(job, "image-bound", p is not None,
                   "rdcumswd: platform facts ..., upper side %s" % (p[1] if p else "(no such line on port 0xE9)")))
    out.append(yes(job, "side-" + want, p is not None and p[1] == want,
                   "the side chosen on %s: %s, wanted %s (rdcumswd.c WdSideFor)" % (system, p[1] if p else None, want)))
    bad = [l for l in img if re.match(r"rdcumswd: the \w+ side did not begin", l)]
    out.append(yes(job, "side-began", not bad, bad[0] if bad else "no 'side did not begin' line"))
    st = msc_starts(img)
    ok = [m for m in st if (m.group(1), m.group(2)) == STICK_IDS and m.group(4) == "06" and m.group(5) == "50"
          and int(m.group(6)) == luns]
    out.append(yes(job, "msc-start", bool(ok),
                   "msc 46f4:0001 interface N: mass storage, subclass 06 protocol 50, %d LUN(s): %s"
                   % (luns, [m.group(0) for m in st][:3] or "none")))
    return out


def unit_served(job, system, img, com, check_name):
    """The unit given upward by the side of this system: the log side's
    'unit 0 arrived', the NT side's slot line, the I/O Supervisor side's
    drive found by the guest (it logs only a failure)."""
    side = SIDE.get(system, "log")
    p = platform(img)
    if p is not None:
        side = p[1]
    if side == "log":
        ok = any(re.match(r"rdcumswd: unit 0 arrived, type 00, ", l) for l in img)
        return yes(job, "unit-served", ok, "rdcumswd: unit 0 arrived, type 00 (the log side)")
    if side == "nt":
        ok = any(re.match(r"msc \d+ lun 0: slot \d+, type 0, ", l) for l in img)
        return yes(job, "unit-served", ok, "msc N lun 0: slot S, type 0 (the NT side's slot layer)")
    bad = [l for l in img if re.match(r"rdcumsis: (unit \d+ not served|unit \d+: no DCB|unit \d+: its DCB not taken|"
                                      r"the I/O Supervisor refused the registration|unit \d+: no memory)", l)]
    if bad:
        return item(job, "unit-served", "fail", bad[0])
    g = com_check(com, check_name)
    return item(job, "unit-served", "pass" if g else "fail",
                "the I/O Supervisor side logs only a failure; the guest's drive: %s" % com_line(com, check_name))


# ---------------------------------------------------------------- native: S and G (rdcumsc.sys)

def wdm_msc_checks(system, controller, case, t):
    """The storage image on 98 SE, ME, 2000 or XP (run_clswdm.py wdm,
    cases msc and msc2): record 0029 step 3's S1-S5 and record 0031's
    G1-G9 from the same reading."""
    img = image_lines(t.get("debugcon", ""))
    com = t.get("com", [])
    evs = trace_events(t.get("trace", ""))
    tree = t.get("tree", {})
    out = []
    for c in ("install-sys", "install-inf"):
        out.append(yes("-", c, com_check(com, c), com_line(com, c)))
    luns = 2 if case == "msc2" else 1
    job = "S4" if case == "msc2" else ("S3" if system == "98se" else "S1")
    logged = bool(img)
    if not logged:
        out.append(item(job, "image-log", "fail", LOG_E9 + "; checks that read the log fail"))
    out += image_checks(job, system, img, luns)
    first = "st1-write"
    out.append(unit_served(job, system, img, com, first))
    if system in NT_NATIVE:
        # Under NT 5 the side is the virtual SCSI port, which no PnP disk
        # class driver enumerates (record 0029, section 11: the image is
        # installed only where no storage driver is found, NT 3.1 to 4.0).
        out.append(item(job, "drive", "not_read", "no drive letter is expected on %s: the NT side's port is not a "
                        "Plug and Play adapter (inferred from record 0029, section 11); the guest's lines: %s, %s"
                        % (system, com_line(com, first), com_line(com, "st1-read"))))
    else:
        out.append(yes(job, "drive-write", com_check(com, first), com_line(com, first)))
        out.append(yes(job, "drive-read", com_check(com, "st1-read"), com_line(com, "st1-read")))
    rows = device_rows(tree.get("tree-st1", ""), "USB\\VID_46F4&PID_0001")
    out.append(yes(job, "device-started", bool(rows) and all(started(r) for r in rows),
                   "E0CM tree after the plug: %s" % ([(r[3], "%08X" % r[1], r[2]) for r in rows] or "no row")))
    out.append(yes(job, "no-fault", not t.get("host", {}).get("silent") and t.get("ended", False),
                   "the reading reached its end with COM1 alive: ended %s, silent %s"
                   % (t.get("ended"), t.get("host", {}).get("silent"))))
    if case == "msc":
        rjob = "S3" if system == "98se" else "S2"
        cut = t.get("host", {}).get("cut")
        out.append(yes(rjob, "pulled", bool(cut and cut.get("pulled")), "the host's unplug: %s" % cut))
        after = msc_starts(img)
        out.append(yes(rjob, "started-again", len([m for m in after if (m.group(1), m.group(2)) == STICK_IDS]) >= 2,
                       "msc 46f4:0001 start lines: %d (one per start of the WDM host; 2 wanted)" % len(after)))
        side = (platform(img) or (None, SIDE.get(system)))[1]
        if side == "log":
            out.append(yes(rjob, "unit-left", any(re.match(r"rdcumswd: unit 0 left, ", l) for l in img),
                           "rdcumswd: unit 0 left (the log side)"))
        elif side == "nt":
            out.append(yes(rjob, "unit-left", any(re.match(r"slot \d+: device removed$", l) for l in img),
                           "slot N: device removed (the NT side)"))
        else:
            out.append(yes(rjob, "unit-left", com_check(com, "st1-gone"), com_line(com, "st1-gone")))
        gone_tree = tree_rows(tree.get("tree-gone", ""))
        rows2 = device_rows(tree.get("tree-gone", ""), "USB\\VID_46F4&PID_0001")
        out.append(yes(rjob, "device-gone", bool(gone_tree) and not rows2, "E0CM tree after the unplug (%d rows "
                       "read): %s" % (len(gone_tree), [(r[3], "%08X" % r[1], r[2]) for r in rows2] or "no stick row")))
        if system in NT_NATIVE:
            out.append(item(rjob, "drive-again", "not_read", "no drive letter is expected on %s (as above)" % system))
        else:
            out.append(yes(rjob, "drive-again", com_check(com, "st2-write"), com_line(com, "st2-write")))
            out.append(yes(rjob, "drive-read-again", com_check(com, "st2-read"), com_line(com, "st2-read")))
        rows3 = device_rows(tree.get("tree-st2", ""), "USB\\VID_46F4&PID_0001")
        out.append(yes(rjob, "device-started-again", bool(rows3) and all(started(r) for r in rows3),
                       "E0CM tree after the second plug: %s" % ([(r[3], "%08X" % r[1], r[2]) for r in rows3]
                                                               or "no row")))
    if case == "msc2":
        ml = [num(r"^(\d+)", a) for a in ev(evs, "usb_msd_maxlun")]
        out.append(yes(job, "max-lun", luns - 1 in ml, "GET MAX LUN answered %s by QEMU's usb-bot, %d wanted"
                       % (ml, luns - 1)))
    out.append(item("S5", "composite", "not_read", "QEMU has no composite device of a HID interface and a mass "
                    "storage interface; question 630's match on a composite is read by the host test only"))
    if case == "msc":
        out += g_checks(system, controller, img, evs, com)
    return out


# ---------------------------------------------------------------- native: Realtek reader (record 0022, section 7)


def rtsx_image_checks(t):
    """The actual module line, carried by RdcuClLogLine in the WDM host.
    The matcher itself logs nothing; the class table's name is card reader.
    """
    text = t.get("debugcon", "")
    img = image_lines(text)
    p = platform(img)
    out = [yes("R1", "image-loaded", p is not None, "rdcumswd: platform facts ..., upper side ..."),
           yes("R1", "reader-bound", bool(re.search(
               r"(?m)^rtsx 0bda:0129: Realtek RTS5129 card reader \([^)]+ package\)\r?$", text)),
               "RdcuRtsxClass (card reader): rtsx 0bda:0129: Realtek RTS5129 card reader (... package); "
               "rdcuclwh.c carries the module's line, rdcuclwm.c logs no match"),
           yes("R1", "no-bind-failure", "no storage core was bound" not in text,
               "no rdcumswd: no storage core was bound line")]
    out.append(item("R1", "unit-log", "not_read",
                    "rdcumswd: unit N arrived/medium changed is WdLogSide only; the ios side logs neither "
                    "successful arrival nor the unit's sense. The drive and card-detect lines are checked separately. "
                    "Observed unit lines: %s" % [l for l in img if l.startswith("rdcumswd: unit ")]))
    out.append(item("R1", "ios-lines", "not_read",
                    "observed only, not a failure condition: %s; %s" %
                    (p, [l for l in img if l.startswith(("rdcumsis:", "rdcumsiv:", "msprobe:"))])))
    return out


def rtsx_file_checks(t):
    """The guest compares both known and written files; the host reads the
    written files from the SD image after Windows and the emulator end."""
    com = t.get("com", [])
    out = []
    for name in ("install-sys", "install-inf", "install-pdr", "install-cinf", "st1-read", "st1-write", "st2-read", "st2-write", "card-absent"):
        out.append(yes("R1", name, com_check(com, name), com_line(com, name)))
    for phase in ("st1", "st2"):
        out.append(yes("R1", phase + "-drive", any(re.match(
            r"E0 NOTE %s drive [D-N]: after " % phase, l) for l in com),
            "the guest found a card drive letter at " + phase))
    back = t.get("host", {}).get("card", {}).get("readback", {})
    for name in ("RAND1.BIN", "RAND2.BIN"):
        got = back.get(name) or {}
        out.append(yes("R1", "host-" + name, got.get("equal") is True,
                       "SD image read byte for byte against E0DATA/RAND.BIN after shutdown: %s %s" % (name, got)))
    return out


def rtsx_medium_checks(t):
    """The card-detect changes belong to the live interval between the two
    medium commands, and after insertion, rather than to earlier boots."""
    card = t.get("host", {}).get("card", {})
    com = t.get("com", [])
    out = [yes("R1", "card-pulled", card.get("removed") is True,
               "QMP blockdev-remove-medium id=card succeeded; the USB reader stays attached"),
           yes("R1", "card-inserted", card.get("inserted") is True,
               "QMP blockdev-insert-medium id=card node-name=sdmedia succeeded")]
    out.append(yes("R1", "card-detected-gone", bool(re.search(
        r"(?m)^Realtek RTS5129: card removed\r?$", card.get("empty_log", ""))),
        "rdcusdcd.c card-detect line after removal and before insertion"))
    out.append(yes("R1", "card-detected-again", bool(re.search(
        r"(?m)^Realtek RTS5129: card inserted\r?$", card.get("after_log", ""))),
        "rdcusdcd.c card-detect line after insertion"))
    stages = ["E0 CHECK st1-read PASS", "E0 WANT cut card", "E0 CHECK card-absent PASS",
              "E0 WANT plug card", "E0 CHECK st2-read PASS", "E0 END"]
    at = -1
    for stage in stages:
        at = next((i for i in range(at + 1, len(com)) if com[i] == stage or com[i].startswith(stage + " ")), -1)
        if at < 0:
            break
    out.append(yes("R1", "card-order", at >= 0,
                   "guest read, pull, absent, insert, read again and END in that order on one running system"))
    for phase in ("st1", "gone", "st2"):
        rows = device_rows(t.get("tree", {}).get("tree-" + phase, ""), "USB\\VID_0BDA&PID_0129")
        out.append(yes("R1", "reader-" + phase, bool(rows) and all(started(r) for r in rows),
                       "the reader remains started (problem 0) in tree-" + phase))
    return out


def rtsx_checks(system, controller, t):
    out = rtsx_image_checks(t) + rtsx_file_checks(t) + rtsx_medium_checks(t)
    text = t.get("debugcon", "") + "\n" + "\n".join(t.get("com", []))
    fault = re.search(r"(?i)bugcheck|blue screen|fatal exception", text)
    out.append(yes("R1", "no-fault", t.get("ended") is True and not t.get("host", {}).get("silent") and not fault,
                   "END with COM1 alive and no logged blue screen; this cannot exclude an unlogged recovered fault"))
    return out


def g_checks(system, controller, img, evs, com):
    """Record 0031's G1-G9: what the URB adapter's work shows in QEMU's
    trace and the image's lines. The adapter (rdcuclaw.c) writes no line of
    its own, so G1, G3, G4, G6 and G9 are not read (what the reading met is
    recorded beside them); G8 needs a composite device QEMU does not have."""
    out = [item("G1", "pipes-order", "not_read", "rdcuclaw.c logs no USBD_INTERFACE_INFORMATION; informative only "
                "since question 612 (the handle taken by EndpointAddress)")]
    cfg = ev(evs, "usb_set_config")
    ok_cfg = [a for a in cfg if re.search(r"config [1-9]\d*, ret 0\b", a)]
    subs = [int(x) for a in ev(evs, "usb_msd_cmd_submit") for x in re.findall(r"data-len (\d+)", a)]
    st = [m for m in msc_starts(img) if (m.group(1), m.group(2)) == STICK_IDS]
    out.append(yes("G2", "select-config-64k", bool(st) and len(ok_cfg) >= len(st),
                   "SET_CONFIGURATION reached the device before each start of the storage core (QEMU usb_set_config "
                   "ret 0: %d; start lines %d; the adapter asks a MaximumTransferSize of 64 KB, record 0031 s3.1); "
                   "largest command %s bytes" % (len(ok_cfg), len(st), max(subs) if subs else None)))
    out.append(item("G3", "cancel-abort-stall-status", "not_read", "the statuses are not logged by rdcuclaw.c, and "
                    "QEMU's usb-storage provokes no cancel, abort or stall on these legs"))
    stalls = ev(evs, "usb_uhci_packet_complete_stall") + [a for a in ev(evs, "usb_xhci_xfer_error")]
    rec = [l for l in img if re.search(r"msc [0-9a-f]{4}:[0-9a-f]{4} interface \d+: reset recovery$", l)]
    # The trace and the image's log carry no common clock, and RESET_PIPE is
    # not logged, so whether it cleared the halt cannot be read from them:
    # what was met is recorded as a fact only.
    out.append(item("G4", "reset-pipe-clears-halt", "not_read", "RELEASE-BLOCKING, still open: neither the image nor "
                    "QEMU logs RESET_PIPE and its effect on the halt; met in this reading: %d stall(s) traced, %d reset "
                    "recovery line(s)" % (len(stalls), len(rec))))
    ml = ev(evs, "usb_msd_maxlun")
    nlun = [int(m.group(6)) for m in st]
    lun_ok = bool(ml) and bool(nlun) and any(int(re.search(r"(\d+)", a).group(1)) + 1 == n for a in ml for n in nlun)
    out.append(yes("G5", "class-request-answered", lun_ok,
                   "GET MAX LUN (a class control request on the default pipe) answered by QEMU (%s) and the LUN count "
                   "the core logged %s; the other forms of record 0031 s3.2 are not each logged" % (ml[:2], nlun)))
    out.append(item("G6", "high-speed-query", "not_read", "rdcuclaw.c logs no answer of IsDeviceHighSpeed"))
    out.append(yes("G7", "start-stop-start", len(st) >= 2, "two starts of the WDM host on the stick around the "
                   "unplug (%d start lines); which thread ran each part is not logged" % len(st)))
    out.append(item("G8", "subset-select", "not_read", "QEMU offers no composite device whose child the adapter "
                    "would select a subset for"))
    resets = ev(evs, "usb_xhci_port_reset") + ev(evs, "usb_ehci_port_reset") + ev(evs, "usb_ohci_port_reset")
    out.append(item("G9", "port-reset", "not_read", "the adapter logs no IOCTL_INTERNAL_USB_RESET_PORT or CYCLE_PORT, "
                    "and the enumeration's own resets cannot be told from them in the trace (traced resets %d, "
                    "SET_CONFIGURATION %d)" % (len(resets), len(cfg))))
    return out


# ---------------------------------------------------------------- native: U (rdcuas.sys)

def firmware_part(evs):
    """The firmware's part of a trace of usb-uas present from power-on: the
    leading commands, every one with the firmware's tag, up to the first
    usb_uas_reset after them (the system taking the controller). Returns
    (the index after that part, its commands); (0, 0) when the first
    command has another tag or there is none. A trace that ends inside the
    part (no reset after it) is the firmware's whole."""
    seen = 0
    for i, (n, a) in enumerate(evs):
        if n == "usb_uas_command":
            if not re.search(r"\btag %s\b" % FIRMWARE_TAG, a):
                return (0, 0) if seen == 0 else (i, seen)
            seen += 1
        elif n == "usb_uas_reset" and seen:
            return i + 1, seen
    return (len(evs), seen) if seen else (0, 0)


# The package installers' exits that mean the package is in place: 0 done, 3 done with a restart needed (both
# rdc-usb-windows's installer, its docs/using/install-unattended.md, "The exit codes", and xHCI98's INSTALL.BAT).
# The rig's next phase starts the guest again, which is the restart; 1, 2, 4 and 5 leave the package not wholly in.
WINPKG_OK = ("0", "3")


def xhci_running(text):
    return (re.search(r"^\s*SERVICE_NAME:\s*rdcuxhci\s*$", text, re.M | re.I) is not None
            and re.search(r"^\s*STATE\s*:\s*4\s+RUNNING\b", text, re.M | re.I) is not None)


def xhci_package(com):
    """The xHCI driver package rdc-usb-windows's installer put on the system before the case's own image (the
    guest's "E0 EXIT winpkg N", written only on the xhci controller): one verdict, the installer's exit 0, or 3,
    installed with a restart needed (WINPKG_OK)."""
    hits = [l.split() for l in com if l.startswith("E0 EXIT winpkg ")]
    ok = bool(hits) and len(hits[-1]) == 4 and hits[-1][3] in WINPKG_OK
    return yes("-", "xhci-package", ok, "E0 EXIT winpkg: %s" % (" ".join(hits[-1]) if hits else
                                                               "no line: the package was not installed"))


def storejet_checks(policy, stage, values, serial, boot, trace, rec, t):
    """Read the live XP devnode, registry and post-attach traffic for one boot."""
    logs = t["logs"]
    tree = tree_rows(logs.get("tree-" + stage, ""))
    uas = policy == "stream"
    own_id = not uas and values["RdcUsbBulkOnlyOwnId"]
    base_id = "USB\\VID_174C&PID_5106\\" + serial
    instance = base_id + ("&BOT" if own_id else "")
    service = "rdcuas" if uas else "usbstor"
    out = []

    def check(name, passed, why):
        out.append(yes("5.3-R", stage + "-" + name, bool(passed), why))

    regs = logs.get("policy-" + stage, "")
    check("policy", all(re.search(r"^\s*" + name + r"\s+REG_DWORD\s+0x0*" + str(value) + r"\s*$",
                                  regs, re.M | re.I) for name, value in values.items()),
          ", ".join("%s=%s" % pair for pair in values.items()))
    hcd = logs.get("hcd-" + stage, "")
    check("controller", xhci_running(hcd), "rdcuxhci service running")
    check("superspeed", any(re.search(r"\bPort 1, Speed 5000 Mb/s,", line) and "ID: stdev" in line
                            for line in lines_of(boot.get("usb", ""))),
          "StoreJet on the root port at 5000 Mb/s")
    active = [row[3].upper() for row in tree if started(row) and row[3].upper().startswith(base_id.upper())]
    check("instance", active == [instance.upper()], "started instance %s, found %s" % (instance, active))
    bindings = logs.get("bind-" + stage, "")
    key = "\\Enum\\" + instance
    keys = re.split(r"(?im)^(?=HKEY_LOCAL_MACHINE\\)", bindings)
    check("service", any(
        section.splitlines()[0].strip().upper().endswith(key.upper()) and
        re.search(r"^\s*Service\s+REG_SZ\s+" + service + r"\s*$", section, re.M | re.I)
        for section in keys if section.splitlines()), "%s service on %s" % (service, instance))

    events = trace_events(trace)
    alt = [num(r"interface 0, altsetting (\d+), ret 0\b", event)
           for event in ev(events, "usb_set_interface")]
    alt = [setting for setting in alt if setting is not None]
    streams = any(re.search(r"\bepid (?:3|4|7), streamid [1-9]\d*\b", event)
                  for event in ev(events, "usb_xhci_xfer_start"))
    commands = ev(events, "usb_uas_command")
    if uas:
        check("alternate", bool(alt) and alt[-1] == 1 and commands, "SET_INTERFACE 1 and UAS command IU")
        check("streams", streams, "nonzero stream on a StoreJet status or data endpoint")
    else:
        configured = any(re.search(r"\bconfig [1-9]\d*, ret 0\b", event)
                         for event in ev(events, "usb_set_config"))
        check("alternate", configured and all(setting == 0 for setting in alt) and not commands,
              "successful configuration selects default alternate 0 unless SET_INTERFACE 0 is explicit")
        cbws = {num(r"tag 0x([0-9a-f]+)\b", event, 16) for event in ev(events, "usb_msd_cmd_submit")}
        csws = {num(r"\bstatus 0, tag 0x([0-9a-f]+), len 13\b", event, 16)
                for event in ev(events, "usb_msd_send_status")}
        check("bot", (cbws & csws) - {None}, "CBW and successful 13-byte CSW with the same tag")
        check("streams", not streams, "no nonzero stream on a StoreJet status or data endpoint")

    for verb in ("read", "write"):
        check(verb, com_check(t["com"], stage + "-" + verb), "guest byte comparison")
    want = rec.get("rand_sha256")
    got = rec.get("stick_readback_sha256", {}).get("RAND%s.BIN" % stage[-1])
    check("host-compare", want and got == want, "written file on the disposable disk matches the payload")
    return out


def uas_checks(system, controller, luns, t):
    """The UAS image on a native system (run_clswdm.py wdm, case uas) with
    QEMU's usb-uas: record 0012's U1-U4 from QEMU's trace, the device and
    its units from the device tree. Commands the firmware sent before the
    system took the controller (firmware_part) are not the image's and are
    not counted."""
    img = image_lines(t.get("debugcon", ""))
    com = t.get("com", [])
    # Each boot's trace on its own (t["traces"]), since the firmware runs
    # again at every boot; one trace when the reading gives no list.
    evs, fw = [], 0
    for text in t.get("traces") or [t.get("trace", "")]:
        boot = trace_events(text)
        fw_end, n = firmware_part(boot)
        evs += boot[fw_end:]
        fw += n
    fw_note = (" (%d command(s) of the firmware, tag %s, before the system took the controller, not counted)"
               % (fw, FIRMWARE_TAG)) if fw else ""
    tree = t.get("tree", {})
    out = []
    if controller == "xhci":
        out.append(xhci_package(com))
    for c in ("install-sys", "install-inf"):
        out.append(yes("-", c, com_check(com, c), com_line(com, c)))
    if system == "7" and t.get("real_device") == "storejet":
        for c in ("uas-stage", "uas-bind"):
            out.append(yes("-", c, com_check(com, c), com_line(com, c)))
    job = "U1" if controller == "xhci" else "U3"
    bound = [l for l in img if re.match(r"rdcuasfd: UAS engine bound, (\d+) units", l)]
    if img or t.get("log_e9"):
        # An image built with the 0xE9 copy (the rig is told so) must log.
        out.append(yes(job, "engine-bound", bool(bound), bound[0] if bound else "no 'UAS engine bound' line"))
        nb = [l for l in img if re.match(r"rdcuasfd: the UAS engine was not bound", l)]
        out.append(yes(job, "no-bind-failure", not nb, nb[0] if nb else "none"))
        if bound:
            n = num(r"bound, (\d+) units", bound[0])
            out.append(yes(job, "units", n == luns, "units %s, wanted %d" % (n, luns)))
    else:
        out.append(item(job, "engine-bound", "not_read",
                    "the UAS image wrote no debug-console lines (scripts/build-uasfe.ps1 -LogE9)"))
    cmds = ev(evs, "usb_uas_command")
    reads, writes = ev(evs, "usb_uas_read_ready"), ev(evs, "usb_uas_write_ready")
    good = [a for a in ev(evs, "usb_uas_scsi_complete") if re.search(r"status 0x0\b", a)]
    # A write is asked of the units only where they have a letter (2000, XP).
    want_w = system in NT_NATIVE
    if controller == "xhci":
        # With streams QEMU moves the data without its READY events (dev-uas.c):
        # commands and good completions are what the trace shows.
        out.append(yes(job, "commands", bool(cmds) and bool(good), "QEMU usb_uas_command %d, completed with "
                       "status 0 %d (streams: no READY events)%s" % (len(cmds), len(good), fw_note)))
    else:
        out.append(yes(job, "commands", bool(cmds) and bool(good) and bool(reads) and (bool(writes) or not want_w),
                       "QEMU usb_uas_command %d, status 0 %d, read_ready %d, write_ready %d (a write wanted: %s)%s"
                       % (len(cmds), len(good), len(reads), len(writes), want_w, fw_note)))
    tagluns = {int(m) for a in cmds for m in re.findall(r"lun (\d+)", a)}
    out.append(yes(job, "each-lun", tagluns >= set(range(luns)), "LUNs commanded %s, wanted 0..%d"
                   % (sorted(tagluns), luns - 1)))
    streams = [a for a in ev(evs, "usb_xhci_ep_kick") + ev(evs, "usb_xhci_ep_set_dequeue")
               if re.search(r"streamid [1-9]", a)]
    if controller == "xhci":
        out.append(yes("U1", "streams", bool(streams), "xHCI endpoint kicks or dequeues on a stream id other than "
                       "0: %d" % len(streams)))
    else:
        out.append(yes("U3", "streamless", not streams, "no stream ids on %s (High Speed, streamless): %d"
                       % (controller, len(streams))))
    depth = outstanding(evs)
    out.append(item(job, "queued", "pass" if depth >= 2 else "not_read", "most commands outstanding at once: %d "
                    "(the guest's own load decides it; 30 queued is the host test's)" % depth))
    if system in NT_NATIVE:
        out.append(yes(job, "drive-write", com_check(com, "st1-write"), com_line(com, "st1-write")))
        out.append(yes(job, "drive-read", com_check(com, "st1-read"), com_line(com, "st1-read")))
        # With no drive found, the leg gives the stick's partition a letter
        # itself and compares TESTDATA.BIN (question 864): the unit's data
        # read whatever kept the letter away. A drive found by the probe
        # is already compared by drive-read above.
        if any(l.startswith("E0 CHECK st1-content ") for l in com):
            out.append(yes(job, "content", com_check(com, "st1-content"), com_line(com, "st1-content")))
        else:
            out.append(item(job, "content", "not_read", "diskpart fallback was not used"))
    else:
        out.append(item(job, "drive", "not_read", "this leg did not probe the IOS disk's drive letter"))
    # The device tree the guest sent after the wait for the drive: the
    # device started with no problem, and on 2000 and XP a started device
    # for each unit (question 697).
    rows = device_rows(tree.get("tree-st1", ""), t.get("uas_ids") or UAS_IDS)
    out.append(yes(job, "device-started", bool(rows) and all(started(r) for r in rows),
                   "E0CM tree after the wait: %s" % ([(r[3], "%08X" % r[1], r[2]) for r in rows] or "no row")))
    if system in NT_NATIVE:
        units = device_rows(tree.get("tree-st1", ""), UAS_UNIT_IDS)
        out.append(yes(job, "units-started", len(units) == luns and all(started(r) for r in units),
                       "E0CM tree: %d unit device(s) %s, wanted %d started"
                       % (len(units), [(r[3], "%08X" % r[1], r[2]) for r in units], luns)))
    at = [i for i, (n, a) in enumerate(evs) if n == "usb_uas_sense" and re.search(r"status 0x2\b", a)]
    if at:
        later = [i for i, (n, _) in enumerate(evs) if n == "usb_uas_command" and i > at[0]]
        out.append(yes("U2", "check-condition", bool(later),
                       "CHECK CONDITION answered %d time(s) (QEMU usb_uas_sense status 0x2), %d command(s) after the "
                       "first: the engine ran on; a cancel of a pending data stream is not shown by the trace"
                       % (len(at), len(later))))
    else:
        out.append(item("U2", "check-condition", "not_read", "no CHECK CONDITION in this reading"))
    ab = ev(evs, "usb_uas_tmf_abort_task")
    out.append(item("U4", "abort-task", "pass" if ab else "not_read",
                    "ABORT TASK sent %d time(s)%s" % (len(ab), "" if ab else ": QEMU's usb-uas completes every "
                                                      "command it is given, so no command times out")))
    out.append(yes(job, "no-fault", not t.get("host", {}).get("silent") and t.get("ended", False),
                   "ended %s, silent %s" % (t.get("ended"), t.get("host", {}).get("silent"))))
    return out


def registry_dwords(text, name):
    values = []
    for line in lines_of(text):
        nt = re.fullmatch(name + r"\s+REG_DWORD\s+(0x[0-9a-f]+|[0-9]+)", line, re.I)
        export = re.fullmatch('"' + name + r'"=(?:"([0-9]+)"|dword:([0-9a-f]{8}))', line, re.I)
        if nt:
            values.append(int(nt[1], 16 if nt[1].lower().startswith("0x") else 10))
        elif export:
            values.append(int(export[1]) if export[1] else int(export[2], 16))
    return values


def uas_command_sizes(traces):
    """Match QEMU's Command IU, parsed CDB, copied USB bytes and completion.
    The rig has one usb-uas device. QEMU parses the CDB synchronously in
    the Command IU handler, then uses its device/tag pair for data/status.
    """
    sizes, block_sizes, complete = [], [], []
    unpaired = 0
    for text in traces:
        boot = trace_events(text)
        fw_end, _ = firmware_part(boot)
        iu = None
        active = {}
        for event, args in boot[fw_end:]:
            tag = re.match(r"dev (\d+), tag 0x([0-9a-f]+),? (.*)", args, re.I)
            key = (int(tag[1]), int(tag[2], 16)) if tag else None
            if event == "usb_uas_command":
                unpaired += int(iu is not None or key is None)
                iu = key
                active.pop(key, None)
            elif event == "scsi_req_parsed":
                cmd = re.search(r"\btag (0x[0-9a-f]+|\d+) command (0x[0-9a-f]+|\d+)"
                                r" dir \d+ length (\d+)\b", args, re.I)
                if not cmd or iu is None or int(cmd[1], 0) != iu[1]:
                    unpaired += 1
                else:
                    op, length = int(cmd[2], 0), int(cmd[3])
                    sizes.append(length)
                    if op in (0x28, 0x2a, 0x88, 0x8a) and length > 0:
                        block_sizes.append(length)
                        active[iu] = [op, length, 0]
                iu = None
            elif event == "usb_uas_xfer_data" and key in active:
                copied = num(r"^copy (\d+),", tag[3])
                if copied is not None:
                    active[key][2] += copied
            elif event == "usb_uas_scsi_complete" and key in active:
                op, length, copied = active.pop(key)
                if copied == length and tag[3] == "status 0x0, residue 0":
                    complete.append((key[1], op, length))
            elif event == "usb_uas_reset":
                unpaired += int(iu is not None)
                iu = None
                active.clear()
        unpaired += int(iu is not None)
    return sizes, block_sizes, complete, unpaired


def uasbig_request_bytes(expected, bus_kb):
    # Issue the full controller-size request even for the device override.
    return bus_kb * 1024 if bus_kb is not None else expected


def uasbig_checks(system, controller, t):
    """Task 4.7-R: take the limit from the guest and command sizes from QEMU."""
    nt = system in NT_NATIVE
    replaced = {"content"} if nt else {"content", "drive"}
    out = [row for row in uas_checks(system, controller, 1, t) if row["check"] not in replaced]
    job = "4.7-R"
    expected = t.get("expect_bytes")
    com = t.get("com", [])
    if not nt:
        for check in ("install-pdr", "install-cinf"):
            out.append(yes("-", check, com_check(com, check), com_line(com, check)))
        tree = t.get("tree", {}).get("tree-st1", "")
        disks = [row for row in device_rows(tree, UAS_IOS_DISK_ID)
                 if row[3].upper().split("\\")[:2] == UAS_IOS_DISK_ID.upper().split("\\")]
        ios_started = len(disks) == 1 and started(disks[0])
        ios_status = "IOS disk: " + (
            ", ".join("%s status=%08X problem=%d" % (r[3], r[1], r[2]) for r in disks)
            if disks else UAS_IOS_DISK_ID + " missing from E0CM tree (problem code unavailable)")
        uas_job = "U1" if controller == "xhci" else "U3"
        out.append(yes(uas_job, "units-started", ios_started, ios_status))
        drive_line = com_line(com, "uasbig-drive")
        letter = re.fullmatch(r"E0 CHECK uasbig-drive PASS ([D-Z]:)", drive_line)
        out.append(yes(uas_job, "drive", ios_started and letter, "%s; %s" % (drive_line, ios_status)))
    logs = t.get("logs", {})
    notes = logs.get("reg-uas-policy", "")
    values = registry_dwords(notes, "RdcUsbUasCommandBytes")
    device = registry_dwords(notes, "RdcUsbUasDeviceLimit")
    device_why = registry_dwords(notes, "RdcUsbUasDeviceLimitWhy")
    source = registry_dwords(notes, "RdcUsbUasCommandSource")
    status = registry_dwords(notes, "RdcUsbUasCommandStatus")
    override = t.get("uas_device_bytes")
    policy_ok = (expected is not None and values == [expected] and device == [override or 0]
                 and device_why == [1 if override else 0] and len(source) == len(status) == 1)
    bus_kb = t.get("uas_bus_kb")
    bus = registry_dwords(logs.get("reg-uas-bus", ""), "RdcUsbMaxTransferKB")
    if bus_kb is not None:
        policy_ok = (policy_ok and bus == [bus_kb] and source == [5 if override else 1] and status == [0]
                     and expected == (override or bus_kb * 1024))
    elif not nt:
        policy_ok = policy_ok and source == [1] and status == [0]
    out.append(yes(job, "command-bytes", policy_ok,
                   "controller policy KiB %s (requested %s), device bytes %s (requested %s), "
                   "device disposition %s, source %s, status %s, effective bytes %s (expected %s)"
                   % (bus, bus_kb, device, override or 0, device_why, source, status, values, expected)))

    sizes, block_sizes, complete, unpaired = uas_command_sizes(t.get("traces") or [t.get("trace", "")])
    largest = max(sizes, default=0)
    largest_block = max(block_sizes, default=0)
    evidence = ["tag 0x%x opcode 0x%02x bytes %d" % row for row in complete if row[2] == largest_block]
    why = ("%d SCSI commands after firmware, largest %d bytes, %d block reads/writes, largest %d bytes, "
           "%d unpaired Command IUs or CDBs. Completed largest Command IU: %s"
           % (len(sizes), largest, len(block_sizes), largest_block, unpaired,
              ", ".join(evidence[:2]) or "missing"))
    if nt:
        good = policy_ok and largest_block == expected and largest <= expected
    else:
        good = policy_ok and expected == 65536 and ios_started and largest <= 65536
        if not ios_started:
            why += ". " + ios_status
    out.append(yes(job, "big-command", good and not unpaired and bool(evidence), why))
    content_line = com_line(com, "uasbig-content")
    if nt:
        request = uasbig_request_bytes(expected, bus_kb)
        io_line = "copied and compared 4194304 bytes, unbuffered request %s bytes" % request
        compared = (content_line == "E0 CHECK uasbig-content PASS 4194304 bytes"
                    and io_line in lines_of(logs.get("uasbig-io", "")))
        out.append(yes(job, "content", compared, "%s. Probe: %s" %
                       (content_line, logs.get("uasbig-io", "").strip() or "missing")))
    else:
        compared = letter and content_line == "E0 CHECK uasbig-content PASS %s %d bytes" % (
            letter[1], UASBIG_9X_BYTES)
        out.append(yes(job, "content", ios_started and compared, "%s; %s" % (content_line, ios_status)))
    return out


def uas2rm_checks(system, controller, t):
    """Record 0037, section 11, U2 on 2000 and XP (run_clswdm.py wdm, case
    uas2rm): everything the uas case reads for two units, then the UAS
    device removed by the host (device_del) with the guest's copy loop
    writing to the last unit's drive: the host's pull, the write begun, no
    drive left, no started unit or device in the tree after it, the service
    stopped (the image unloaded), and the guest alive to its end (no-fault,
    which uas_checks makes)."""
    out = uas_checks(system, controller, 2, t)
    com = t.get("com", [])
    logs = t.get("logs", {})
    cut = (t.get("host", {}) or {}).get("cut") or {}
    out.append(yes("U2", "removal-by-host", bool(cut.get("pulled")) and cut.get("device") == "stdev",
                   "the host's device_del of stdev: %s" % (cut or "never asked")))
    out.append(yes("U2", "write-in-flight", any(l.startswith("E0 NOTE inflight drive ") for l in com),
                   "the copy loop started on the last unit's drive before the removal: %s"
                   % ([l for l in com if l.startswith("E0 NOTE inflight")] or "no E0 NOTE inflight line")))
    out.append(yes("U2", "drives-gone", com_check(com, "uas-gone"), com_line(com, "uas-gone")))
    after = tree_rows(t.get("tree", {}).get("tree-gone", ""))
    live = [r for r in after if (r[3].upper().startswith(UAS_IDS.upper()) or r[3].upper().startswith(UAS_UNIT_IDS.upper()))
            and started(r)]
    out.append(yes("U2", "devices-gone", bool(t.get("tree", {}).get("tree-gone")) and not live,
                   "E0CM tree after the removal: %s" % ([(r[3], "%08X" % r[1], r[2]) for r in live]
                                                         or ("no started UAS device or unit" if after else
                                                             "no tree text from the guest"))))
    sc_text = logs.get("sc-rdcuas", "")
    if re.search(r"STATE\s*:\s*1\s+STOPPED", sc_text):
        out.append(item("U2", "image-unloaded", "pass", "sc query rdcuas: STOPPED"))
    elif re.search(r"1060|does not exist", sc_text):
        out.append(item("U2", "image-unloaded", "not_read", "sc query rdcuas: no such service: %s"
                        % " / ".join(lines_of(sc_text))[:120]))
    elif sc_text:
        out.append(item("U2", "image-unloaded", "fail", "sc query rdcuas: %s" % " / ".join(lines_of(sc_text))[:160]))
    else:
        out.append(item("U2", "image-unloaded", "not_read", "no sc.exe text from the guest"))
    return out


ATA_OPCODES = (0x85, 0xA1)       # ATA PASS-THROUGH (16) and (12): the SCSI commands an ATA command travels in
SMART_NOT_SUPPORTED = 50         # ERROR_NOT_SUPPORTED, from STATUS_NOT_SUPPORTED


def pt_steps(text):
    """rdcuspt.c's lines ("PT <step> ioctl=1 err=0 key=value ..."): {step:
    {key: value}}, the last line of a step; "PT open X: ok" as {"open":
    {"state": "ok"|"fail"}}."""
    out = {}
    for l in lines_of(text):
        m = re.match(r"PT open (\S+) (ok|fail)", l)
        if m:
            out["open"] = {"state": m.group(2), "volume": m.group(1)}
            continue
        m = re.match(r"PT (\S+) (ioctl=.*)$", l)
        if m:
            out[m.group(1)] = dict(kv.split("=", 1) for kv in re.findall(r"\S+=\S*", m.group(2)))
            out[m.group(1)]["_text"] = l
    return out


def scsi_commands(text):
    """The SCSI operation codes in QEMU's trace of scsi_req_parsed ("target N
    lun N tag 0x.. command 0x12 dir N length N"; some builds print the code
    in decimal): a list, in order."""
    out = []
    for l in lines_of(text):
        m = re.search(r"scsi_req_parsed .*?\bcommand (0x[0-9a-fA-F]+|\d+)", l)
        if m:
            out.append(int(m.group(1), 0))
    return out


def uasf2_checks(system, controller, t):
    """Record 0046, section 8, F2 on XP with QEMU's usb-uas and one scsi-hd
    unit (run_clswdm.py wdm, case uasf2): everything the uas case reads, then
    RdcUsbUasNoAtaPassThrough set to 1 in the device's key, a cold start, and
    rdcuspt.c's pass-through readings: the log naming the setting 1, an ATA
    command answered by the driver (error 04h, status 51h), SMART's version
    not supported, no ATA command in QEMU's trace of the SCSI commands."""
    out = uas_checks(system, controller, 1, t)
    img = image_lines(t.get("debugcon", ""))
    com = t.get("com", [])
    logs = t.get("logs", {})
    out.append(yes("F2", "setting-set", com_check(com, "f2-set"), com_line(com, "f2-set")))
    rq = logs.get("reg-device-parameters3", "")
    out.append(yes("F2", "setting-in-key", bool(re.search(r"RdcUsbUasNoAtaPassThrough\s+REG_DWORD\s+0x0*1\b", rq)),
                   "reg query of Device Parameters after the cold start: %s"
                   % (" / ".join(lines_of(rq))[:160] or "no text")))
    seen = [l for l in img if re.match(r"rdcuasfd: setting RdcUsbUasNoAtaPassThrough \d+", l)]
    if seen or t.get("log_e9"):
        last = num(r"NoAtaPassThrough (\d+)", seen[-1]) if seen else None
        out.append(yes("F2", "setting-logged", last == 1, "the log's settings lines for it, in order: %s"
                       % ([num(r"NoAtaPassThrough (\d+)", l) for l in seen] or "none")))
    else:
        out.append(item("F2", "setting-logged", "not_read", LOG_E9))
    pt = pt_steps(logs.get("pt", ""))
    opened = pt.get("open", {}).get("state") == "ok"
    out.append(yes("F2", "probe-open", opened, "rdcuspt: %s" % (pt.get("open") or "no PT lines (the probe did not run)")))
    for step in ("scsi-inquiry-buffered", "scsi-inquiry-direct"):
        p = pt.get(step, {})
        out.append(yes("F2", step, p.get("ioctl") == "1" and p.get("scsi") == "00" and bool((p.get("vendor") or "").strip(".")),
                       p.get("_text", "no line")))
    for step in ("ata-identify", "ata-identify-direct", "smart-status"):
        p = pt.get(step, {})
        out.append(yes("F2", step + "-by-driver", p.get("error") == "04" and p.get("status") == "51" and "id" not in p,
                       "wanted error 04h, status 51h (the driver's answer) and no IDENTIFY data: %s"
                       % p.get("_text", "no line")))
    p = pt.get("smart-version", {})
    if "note" in p:
        out.append(item("F2", "smart-version-refused", "not_read", p.get("_text", "")))
    else:
        out.append(yes("F2", "smart-version-refused", p.get("ioctl") == "0" and p.get("err") == str(SMART_NOT_SUPPORTED),
                       "wanted ioctl=0, err=%d (not supported): %s" % (SMART_NOT_SUPPORTED, p.get("_text", "no line"))))
    traces = t.get("traces") or []
    cmds = scsi_commands(traces[-1]) if traces else []
    if not cmds:
        out.append(item("F2", "no-ata-to-qemu", "not_read",
                        "no scsi_req_parsed line in the last boot's trace (the trace event is named differently or "
                        "the probe ran no command)"))
    else:
        bad = [c for c in cmds if c in ATA_OPCODES]
        out.append(yes("F2", "no-ata-to-qemu", not bad, "last boot: %d SCSI command(s) reached QEMU, ATA PASS-THROUGH "
                       "(85h, A1h) among them: %d" % (len(cmds), len(bad))))
    return out


def outstanding(evs):
    """The most UAS commands outstanding at once: a command counted from
    usb_uas_command to its usb_uas_scsi_complete, by tag."""
    open_, most = set(), 0
    for n, a in evs:
        tag = re.search(r"tag 0x([0-9a-f]+)", a)
        if not tag:
            continue
        if n == "usb_uas_command":
            open_.add(tag.group(1))
            most = max(most, len(open_))
        elif n == "usb_uas_scsi_complete":
            open_.discard(tag.group(1))
    return most


# ---------------------------------------------------------------- NT 3.51 and 4.0 under WDMHOST.SYS: N

def sj_checks(kind, controller, t):
    """Record 0057: the storage image serves the StoreJet through its UAS path.
    Missing image logs and trace evidence fail; a letter alone cannot pass."""
    log, trace, com = t.get("debugcon", ""), t.get("trace", ""), t.get("com", [])
    out = []
    def check(name, good, why):
        out.append(yes("5.7-R", name, bool(good), why))
    check("uas-bound", re.search(r"^rdcumswd: UAS path bound$", log, re.M),
          "port 0xE9: rdcumswd: UAS path bound")
    # QEMU's power-on trace includes firmware BOT probes. Each log has its
    # own boundary; never infer an ordering between two untimestamped logs.
    # Without a trace boundary, only the OS log can establish BOT fallback.
    switch = re.search(r"usb_set_interface dev \d+, interface 0, altsetting 1,", trace)
    driver = re.search(r"^.*(?:rdcumsc|rdcumswd:).*$", log, re.M)
    os_trace = trace[switch.start():] if switch else ""
    os_log = log[driver.start():] if driver else log
    check("no-bulk-only", (switch or driver) and not re.search(
          r"^msc .*protocol 50\b|usb_msd_cmd_submit\b", os_log + "\n" + os_trace, re.M),
          "no Bulk-Only attach or CBW after the guest storage boundary")
    check("alternate-1", re.search(r"usb_set_interface dev \d+, interface 0, altsetting 1, ret 0\b", trace),
          "SET_INTERFACE 1 completed successfully")
    check("command-iu", re.search(r"usb_uas_command dev \d+, tag 0x[1-9a-f][0-9a-f]*, lun 0,", trace),
          "a UAS command IU for LUN 0")
    check("sense-iu", re.search(r"usb_uas_sense dev \d+, tag 0x[1-9a-f][0-9a-f]*, status 0x0\b", trace),
          "a successful UAS sense IU")
    streamed = re.search(r"usb_xhci_xfer_start .*epid (?:3|4|7), streamid [1-9]\d*\b", trace)
    if controller == "xhci":
        check("streams", streamed, "a nonzero stream on a StoreJet status or data endpoint")
    else:
        check("streamless", not streamed, "High Speed has no nonzero streams")
        for direction in ("read", "write"):
            check(direction + "-ready-iu", re.search(r"usb_uas_%s_ready dev \d+, tag 0x[1-9a-f][0-9a-f]*\b" % direction, trace),
                  "High Speed UAS %s ready IU" % direction)
    side = "nt" if kind == "nt" else "ios"
    check("upper-side", re.search(r"^rdcumswd: platform facts [0-9a-f]+, upper side " + side + "$", log, re.M),
          "storage upper side " + side)
    check("imports", not re.search(r"unresolved|missing import", log, re.I), "no import failure")
    if kind == "nt":
        check("started", re.search(r"^host: node \d+ rdcumsc start device -> 0$", log, re.M), "storage device started")
        check("slot", re.search(r"^msc \d+ lun 0: slot 0, type 0,", log, re.M), "LUN 0 is an NT disk slot")
    else:
        check("started", re.search(r"^WINWDM PnP: USB\\VID_174C&PID_5106\\\S+: START_DEVICE 00000000", log, re.M | re.I),
              "StoreJet device started under WINWDM")
        check("host-compare", (t.get("host", {}).get("readback") or {}).get("equal") is True,
              "the file written by the guest reads back equal on the host")
    check("drive", any(re.match(r"^ST DRIVE [D-P] ok$", line.strip()) for line in com), "a disk drive letter")
    for word in ("READ", "WRITE"):
        check(word.lower() + "-compare", st_ok(com, word), "ST %s ok: byte compare" % word)
    check("ended", any(line.strip() == "ST END" for line in com), "guest reached ST END")
    check("no-fault", t.get("rc", 2) == 0, "the run's own exit %s" % t.get("rc"))
    return out


def unit_ready_count(trace):
    """The TEST UNIT READY commands in QEMU's scsi_req_parsed trace: the USB drives' alone, an IDE drive
    being no SCSI device of QEMU's."""
    return len(re.findall(r"scsi_req_parsed .*?\bcommand (?:0x0+|0) ", trace))


def nt_msc_checks(system, case, t, controller="xhci"):
    """rdcumsc.sys's NT side under rdc-winwdm's WDMHOST.SYS (run_clswdm.py
    nt, cases msc-stick, msc-ide-only, msc-replug, msc-pass, msc-boot): record 0029
    section 11's N1-N4, the last case with the host a boot start service
    (section 11.3). COM1 carries the guest's ST lines (RUN.CMD)."""
    log = t.get("debugcon", "")
    img = image_lines(log)
    com = t.get("com", [])
    job = "N3" if system == "nt351" else "N1"
    out = [yes(job, "mapped", re.search(r"^host: mapped rdcumsc\.sys at ", log, re.M | re.I) is not None,
               "host: mapped rdcumsc.sys at"),
           yes(job, "no-unresolved", re.search(r"unresolved", log, re.I) is None, "no import unresolved")]
    p = platform(img)
    out.append(yes(job, "side-nt", p is not None and p[1] == "nt", "rdcumswd: platform facts ..., upper side %s"
                   % (p[1] if p else None)))
    port = [num(r"SCSI port (\d+) created", l) for l in img if l.startswith("rdcumsnp: SCSI port ")]
    out.append(yes(job, "scsi-port", bool(port), "rdcumsnp: SCSI port N created: N = %s (record 0029 s11.3: whether "
                   "disk.sys finds a port past the configuration's count)" % port))
    out.append(yes(job, "msc-start", any((m.group(1), m.group(2)) == STICK_IDS for m in msc_starts(img)),
                   "msc 46f4:0001 interface 0: mass storage, subclass 06 protocol 50"))
    # cases msc-cd*: a USB optical drive (peripheral device type 5), in the first slot past the four disk slots
    # (record 0029, section 11.3)
    optical = case.startswith("msc-cd")
    slot = (4, 5) if optical else (0, 0)
    slots = [i for i, l in enumerate(img) if re.match(r"msc \d+ lun 0: slot %d, type %d, " % slot, l)]
    gone = [i for i, l in enumerate(img) if l == "slot %d: device removed" % slot[0]]
    out.append(yes(job, "slot", any(i < (gone[0] if gone else len(img)) for i in slots),
                   "msc N lun 0: slot %d, type %d (before any removal)" % slot))
    out.append(yes(job, "started", re.search(r"^host: node \d+ rdcumsc start device -> 0$", log, re.M | re.I)
                   is not None, "host: node N rdcumsc start device -> 0"))
    scans = [(i, re.fullmatch(r"rdcumsnp: disk rescan issued for SCSI port (\d+), status ([0-9a-fA-F]{8})", line))
             for i, line in enumerate(img) if line.startswith("rdcumsnp: disk rescan issued")]
    if case == "msc-stick" and system == "nt351":
        first_slot = slots[0] if slots else len(img)
        first_removal = gone[0] if gone else len(img)
        appeared = []
        for i in range(first_slot + 1, first_removal):
            disk = re.fullmatch(r"rdcumsnp: Harddisk\d+ Partition0 appeared after "
                                r"(disk class load|retained disk class lookup|disk rescan)", img[i])
            if disk:
                appeared.append((i, disk.group(1)))
        # Record 0029, section 11.3: Scsidisk returns STATUS_NO_SUCH_DEVICE
        # when its port walk finds no new disk.
        out.append(yes(job, "late-disk-rescan", bool(appeared) and 1 <= len(scans) <= 8 and all(
            scan is not None and int(scan.group(1)) in port and first_slot < i and
            (int(scan.group(2), 16) < 0x80000000 or
             (int(scan.group(2), 16) == 0xc000000e and appeared[0][0] < i))
            for i, scan in scans) and (
                any(reason != "disk rescan" for _, reason in appeared) or
                any(int(scan.group(2), 16) < 0x80000000 for _, scan in scans)),
            "Scsidisk's load or a Disk rescan found the class disk after the slot was ready. "
            "One to eight rescans, each successful or STATUS_NO_SUCH_DEVICE once the disk is found"))
    if case == "msc-stick" and system in ("nt31", "nt35"):
        first_slot = slots[0] if slots else len(img)
        first_removal = gone[0] if gone else len(img)
        late, ours = {}, []
        for i in range(first_slot + 1, min(first_removal, len(img))):
            disk = re.fullmatch(r"rdcumsnp: Harddisk(\d+) Partition0 appeared after "
                                r"(disk class load|retained disk class lookup|disk rescan)", img[i])
            if disk:
                late[disk.group(1)] = i
            address = re.fullmatch(r"rdcumsnp: Harddisk(\d+) is SCSI port (\d+) target 0", img[i])
            if address and address.group(1) in late and int(address.group(2)) in port:
                ours.append(address.group(1))
        # Records 0091 and 0098: Scsidisk loaded directly (NT 3.1) or through
        # the alias (NT 3.50) finds the stick after the slot is ready.
        out.append(yes(job, "late-disk-class", bool(ours),
                       "a Harddisk N Partition0 appeared after Scsidisk's load, a retained lookup or a rescan, "
                       "after the slot was ready, and its SCSI address is this port's target 0"))
    if case == "msc-stick" and system == "nt40":
        out.append(yes(job, "late-disk-rescan", 1 <= len(scans) <= 8 and all(
            scan is not None and int(scan.group(1)) in port and
            int(scan.group(2), 16) < 0x80000000 and any(slot < i for slot in slots)
            for i, scan in scans), "one to eight successful Disk rescans after the slot is ready"))
    d = st_line(com, "DRIVE")
    if case == "msc-ide-only":
        atdisk = [(i, re.fullmatch(r"rdcumsnp: Harddisk(\d+) Partition0 skipped, owner \\Driver\\Atdisk",
                                   line, re.I)) for i, line in enumerate(img)]
        skipped = [i for i, disk in atdisk if disk and disk.group(1) == "0"]
        ide_disks = {disk.group(1) for _, disk in atdisk if disk}
        no_target = [i for i, line in enumerate(img) if line == "rdcumsnp: no SCSI class disk to rescan"]
        out.append(yes(job, "ide-only-baseline", system in ("nt351", "nt40") and "rdcumsnp: host Start 3" in img and
                       bool(slots and no_target) and any(slots[0] < disk < no_target[0] for disk in skipped) and
                       (not scans or no_target[0] < scans[0][0]),
                       "the first on-demand lookup sees Atdisk's boot disk and no SCSI class target"))
        service = "Scsidisk" if system == "nt351" else "Disk"
        loads = [(i, re.fullmatch(r"rdcumsnp: disk class %s load status (00000000|c000010e)" % service, line))
                 for i, line in enumerate(img) if line.startswith("rdcumsnp: disk class ") and "load status" in line]
        aliases = [i for i, line in enumerate(img)
                   if line == "rdcumsnp: disk class alias %s result 00000000" % service]
        new_disks = [(i, re.fullmatch(
            r"rdcumsnp: Harddisk(\d+) Partition0 appeared after (disk class load|disk rescan|retained disk class lookup)",
            line)) for i, line in enumerate(img)]
        retained = [i for i, disk in new_disks if disk and disk.group(1) not in ide_disks and
                    disk.group(2) == "retained disk class lookup" and
                    len(loads) == 1 and any(loads[0][0] < k < i for k in aliases)]
        found = sorted(retained + [i for i, line in enumerate(img)
                                   if line == "rdcumsnp: SCSI class disk found after disk class load"])
        loaded = bool(no_target and len(loads) == 1 and loads[0][1] and found and no_target[0] < loads[0][0] < found[0])
        out.append(yes(job, "ide-only-class-load", loaded, "%s loaded and a class-owned disk found" % service))
        out.append(yes(job, "ide-only-rescan-limit", len(scans) <= 8,
                       "at most eight Disk rescans after the initial class lookup"))
        rescans = [i for i, scan in scans if scan and scan.group(2) == "00000000" and int(scan.group(1)) in port]
        drive = re.fullmatch(r"ST DRIVE ([C-Z]) ok", (d or "").strip())
        letters = [(i, re.fullmatch(r"rdcumsnp: DOS letter ([C-Z]): assigned to Harddisk(\d+) Partition\d+",
                                    line)) for i, line in enumerate(img)]
        out.append(yes(job, "ide-only-letter",
                       bool(drive and loaded and any(link and link.group(1) == drive.group(1) and found[0] < i and
                            link.group(2) not in ide_disks and
                            any(disk and disk.group(1) == link.group(2) and loads[0][0] < j < i and
                                (disk.group(2) == "disk class load" and j < found[0] or
                                 j in retained or
                                 disk.group(2) == "disk rescan" and any(found[0] < k < j for k in rescans))
                                for j, disk in new_disks) for i, link in letters)),
                       "the batch found the letter assigned to a partition discovered by class load or rescan"))
        host = t.get("host-log", "").splitlines()
        out.append(yes(job, "ide-only-hotplug", any(line.rstrip() == "ST IDE-PLUG" for line in com) and
                       any(line.endswith(" IDE-only stick plugged") for line in host),
                       "the stick was plugged after the guest requested insertion"))
    if case == "msc-boot":
        out.append(yes(job, "boot-disk-scan", not scans, "the port leaves discovery to the boot class scan"))
        # the boot case: both images taken from rdcuboot.sys at the boot start, no file read
        # (rdc-winwdm's record 0035, section 2; its hload.c's line)
        for image in (("rdcuxhci" if controller == "xhci" else "rdcuehci"), "rdcumsc"):
            out.append(yes(job, "boot-" + image, re.search(r"^host: %s\.sys from the boot provider \(\d+ bytes\)$"
                                                           % image, log, re.M | re.I) is not None,
                           "host: %s.sys from the boot provider (N bytes)" % image))
    if optical:
        # RUN.CMD names the letter of the volume holding the optical medium's mark file
        drive = re.fullmatch(r"ST DRIVE ([C-Z]) ok", d.strip()) if d else None
        out.append(yes(job, "drive", drive is not None, d or "no ST DRIVE line"))
        # Record 0029, section 11.3 (task 5.11): the CD class of the version loaded for the drive, or its alias
        # when the class's image was there, its device on the slot's address, and that device's letter.
        atapi = case in ("msc-cd", "msc-cd-autorun0", "msc-cd-autorun1")
        service = "Cdrom" if system == "nt40" else "Scsicdrm"
        first_slot = slots[0] if slots else len(img)
        loads = [(i, m.group(1)) for i, m in ((i, re.fullmatch(
            r"rdcumsnp: CD class %s load status (00000000|c000010e)" % service, l)) for i, l in enumerate(img))
            if m and first_slot < i]
        alias = [i for i, l in enumerate(img) if l == "rdcumsnp: CD class alias %s result 00000000" % service]
        made = (loads[0][0] if loads and loads[0][1] == "00000000" else
                alias[0] if loads and alias and loads[0][0] < alias[0] else None)
        out.append(yes(job, "cd-class", len(loads) == 1 and made is not None and
                       (not atapi or loads[0][1] == "c000010e"),
                       "one load of %s, or C000010Eh and its alias; the alias when the class had a CD drive at boot"
                       % service))
        serves = [(i, m) for i, m in ((i, re.fullmatch(
            r"rdcumsnp: CdRom(\d+) serves slot 4 \(SCSI port (\d+) target 4\)", l)) for i, l in enumerate(img)) if m]
        good = [(i, m.group(1)) for i, m in serves if made is not None and made < i and int(m.group(2)) in port and
                (not atapi or int(m.group(1)) > 0)]
        out.append(yes(job, "cd-device", len(serves) == 1 and len(good) == 1,
                       "CdRomN on this port's target 4 after the load, not CdRom0 beside an ATAPI drive"))
        # the recognizers register for CD volumes only when a CD drive was there at their start
        fs = [i for i, l in enumerate(img) if re.fullmatch(
            r"rdcumsnp: CD file system load status (00000000|c000010e)", l)]
        tried = any(l.startswith("rdcumsnp: CD file system ") for l in img)
        out.append(yes(job, "cd-file-system", not tried if atapi else len(fs) == 1 and made is not None and
                       made < fs[0], "Cdfs loaded once after the class when no CD drive was there at boot, else not"))
        letters = [(i, m) for i, m in ((i, re.fullmatch(
            r"rdcumsnp: DOS letter ([C-Z]): assigned to CdRom(\d+)", l)) for i, l in enumerate(img)) if m]
        out.append(yes(job, "cd-letter", len(letters) == 1 and bool(good and drive) and good[0][0] < letters[0][0] and
                       letters[0][1].group(2) == good[0][1] and letters[0][1].group(1) == drive.group(1),
                       "the one CD letter is the device's, and the batch read the medium by it"))
        if case.startswith("msc-cd-autorun"):
            # cdrom.sys polls a drive every fourth tick of its one-second timer when its registry path has
            # Autorun 1 (nine in the wait, as read), else not at all
            seen = dict(re.findall(r"TEST UNIT READY at POLL-(BEGIN|END): (\d+)", t.get("host-log", "")))
            polls = int(seen["END"]) - int(seen["BEGIN"]) if len(seen) == 2 else None
            on = case == "msc-cd-autorun1"
            value = ["rdcumsnp: CD class alias Autorun status 00000000" in img, polls is not None and
                     (polls >= 6 if on else polls == 0)]
            out.append(yes(job, "cd-autorun-value", value[0], "the alias got the service's Autorun"))
            out.append(yes(job, "cd-autorun-polls", value[1], "Autorun %d: %s TEST UNIT READY in the 40 s wait"
                           % (on, polls)))
        if atapi:
            old = re.fullmatch(r"ST ATAPI ([C-Z]) ok", (st_line(com, "ATAPI") or "").strip())
            out.append(yes(job, "atapi-cd-read", bool(old and drive) and old.group(1) != drive.group(1) and
                           any(l.strip() == "RDC class rig CD" for l in com),
                           "the ATAPI CD drive keeps its own letter and its file still reads"))
    else:
        out.append(yes(job, "drive", d is not None and " none" not in d, d or "no ST DRIVE line"))
    out.append(yes(job, "read-known-file", st_ok(com, "READ"), st_line(com, "READ") or "no ST READ line"))
    if optical:
        out.append(item(job, "write-read-back", "not_read", "the optical drive's medium is read-only"))
    else:
        out.append(yes(job, "write-read-back", st_ok(com, "WRITE"), st_line(com, "WRITE") or "no ST WRITE line"))
    out.append(yes(job, "no-fault", t.get("rc", 2) == 0, "the run's own exit %s (3: the guest stopped)" % t.get("rc")))
    if case == "msc-replug":
        out.append(yes("N2", "removed", bool(gone), "slot 0: device removed"))
        out.append(yes("N2", "slot-again", bool(gone) and any(i > gone[0] for i in slots),
                       "msc N lun 0: slot 0 again after the removal"))
        d2 = st_line(com, "DRIVE2")
        out.append(yes("N2", "drive-again", d2 is not None and " none" not in d2, d2 or "no ST DRIVE2 line"))
        mark = [l for l in img if re.match(r"slot 0: medium changed, ([1-9]\d*) mounted volume\(s\) marked", l)]
        out.append(yes("N2", "volume-verified", bool(mark), mark[0] if mark else "no 'medium changed, N mounted "
                       "volume(s) marked for verification' line with N > 0"))
        out.append(yes("N2", "read-again", st_ok(com, "REREAD"), st_line(com, "REREAD") or "no ST REREAD line"))
    if case == "msc-pass":
        out.append(item("N4", "pass-through-inquiry", "not_read", "the rig has no program that sends "
                        "IOCTL_SCSI_PASS_THROUGH; the leg reads N1 only"))
    return out


def nt_winusb_checks(case, t):
    """WINUSB control mode (run_clswdm.py nt, cases winusb-boot and winusb-combo): winusbnt.sys reads the stick,
    so only what the guest saw is judged, the letter, the read of the known file and the write (the ST lines of
    RUN.CMD on COM1); nothing of this project's driver log is expected."""
    com = t.get("com", [])
    d = st_line(com, "DRIVE")
    return [yes("W1", "drive", d is not None and " none" not in d, d or "no ST DRIVE line"),
            yes("W1", "read-known-file", st_ok(com, "READ"), st_line(com, "READ") or "no ST READ line"),
            yes("W1", "write-read-back", st_ok(com, "WRITE"), st_line(com, "WRITE") or "no ST WRITE line"),
            yes("W1", "no-fault", t.get("rc", 2) == 0, "the run's own exit %s (3: the guest stopped)" % t.get("rc"))]


def w95_winusb_checks(t):
    """WINUSB control mode on Windows 95 (run_clswdm.py w95 --winusb): WINUSB.VXD and WINUSB.PDR read the stick;
    only what the guest saw (STRUN.BAT's ST lines on COM1) and the run's exit are judged (the host's read-back of
    the stick's image is not), nothing of this project's driver log is expected."""
    com = t.get("com", [])
    host = t.get("host", {})
    d = st_line(com, "DRIVE")
    return [yes("W2", "drive", d is not None and " none" not in d, d or "no ST DRIVE line"),
            yes("W2", "read-known-file", st_ok(com, "READ"), st_line(com, "READ") or "no ST READ line"),
            yes("W2", "write-read-back", st_ok(com, "WRITE"), st_line(com, "WRITE") or "no ST WRITE line"),
            yes("W2", "letter-gone", st_ok(com, "GONE"), st_line(com, "GONE") or "no ST GONE line"),
            yes("W2", "drive-again", st_ok(com, "DRIVE2"), st_line(com, "DRIVE2") or "no ST DRIVE2 line"),
            yes("W2", "run-ended", any(l.startswith("ST END") for l in com), "ST END"),
            yes("W2", "no-fault", t.get("rc", 2) == 0, "the run's own exit %s (3: the guest stopped)" % t.get("rc"))]


# ---------------------------------------------------------------- Windows 95 under WINWDM.386: A (B on OSR2)

PROBE = re.compile(r"msprobe: (\S+)(.*)$")


def probe(img):
    out = []
    for l in img:
        m = PROBE.match(l)
        if m:
            vals = dict(re.findall(r"(\w+)=(\S+)", m.group(2)))
            words = m.group(2).split()
            if words and "=" not in words[0]:
                vals["what"] = words[0]
            out.append((m.group(1), vals))
    return out


def w95_msc_checks(system, t):
    """rdcumsc.sys's I/O Supervisor side on Windows 95 under rdc-winwdm's
    WINWDM.386 (run_clswdm.py w95, case msc-stick): record 0034's A1-A5
    (B1-B5 on OSR2), through the port driver file and the child devnode
    (section 2.12) as section 2.16 takes them under WINWDM.386 (V8). The
    probe's checks are read from its lines (an image and port driver file
    of scripts/build-msfe.ps1 -Probe), not read from an image without them:
    the side's host (2, WINWDM.386), the port driver file's registration,
    its route and table (the value read under a *WDMKIT parent), the
    AEP_INITIALIZE answered with a DDB, the calldown inserted, the DCB's
    unconfiguration at the pull and no request on that DCB after it, and
    the contexts. COM1 carries the guest's ST lines (STRUN.BAT)."""
    log = t.get("debugcon", "")
    img = image_lines(log)
    com = t.get("com", [])
    host = t.get("host", {})
    b = system == "95osr2"

    def j(n):
        return ("B%d" if b else "A%d") % n
    out = []
    p = platform(img)
    out.append(yes(j(1), "side-ios", p is not None and p[1] == "ios", "rdcumswd: platform facts ..., upper side %s"
                   % (p[1] if p else None)))
    stick_pnp = r"^WINWDM PnP: USB\\VID_46F4&PID_0001\\\S*: "
    started = stick_pnp + r"START_DEVICE 00000000"
    out.append(yes(j(1), "device-started", re.search(started, log, re.M | re.I) is not None,
                   "WINWDM PnP: USB\\VID_46F4&PID_0001\\...: START_DEVICE 00000000"))
    out.append(yes(j(1), "no-missing-import", re.search(r"missing import", log, re.I) is None, "no import missing"))
    pr = probe(img)
    # The image is a probe build when the rig says so (its file holds the
    # probe's words), or when its lines are there: then each line is asked.
    probed = bool(pr) or bool(t.get("probe"))
    isp = {}
    for k, v in pr:
        if k == "isp":
            isp.setdefault(v.get("what"), []).append(v.get("result"))
    if probed:
        side = [v for k, v in pr if k == "side"]
        out.append(yes(j(1), "v8-host", bool(side) and all(v.get("host") == "2" for v in side),
                       "the side's host %s (2 is WINWDM.386, by the image's own DevLoader)"
                       % [v.get("host") for v in side]))
        reg = [v for k, v in pr if k == "pdr-register"]
        out.append(yes(j(1), "v1-register", bool(reg) and all(v.get("a") in ("00000001", "00000002") for v in reg),
                       "the port driver file's IOS_Register results %s (1 DRP_REMAIN_RESIDENT, 2 DRP_MINIMIZE)"
                       % [v.get("a") for v in reg]))
        route = [v for k, v in pr if k == "pdr-init-route"]
        out.append(yes(j(1), "v8-route", bool(route) and route[0].get("a") == "00000002" and
                       route[0].get("b") == "00000002" and all(v.get("b") in ("00000002", "00000003") for v in route),
                       "the port driver file's routes (parent's loader, route) %s: 2, 2 the value under a *WDMKIT "
                       "parent first, then 3, the table kept" % [(v.get("a"), v.get("b")) for v in route]))
        tab = [v for k, v in pr if k == "pdr-side"]
        out.append(yes(j(1), "v8-table", any(v.get("a", "00000000") != "00000000" for v in tab),
                       "the table the port driver file took %s" % [v.get("a") for v in tab]))
        init = [v for k, v in pr if k == "aer-answer" and v.get("func") == "0"]
        out.append(yes(j(1), "v1-aep-initialize", any(v.get("result") == "0" for v in init),
                       "AEP_INITIALIZE answered %s (0 success, a DDB made for the unit)"
                       % [v.get("result") for v in init]))
        need = ("create-ddb", "insert-calldown")
        out.append(yes(j(1), "v2-dcb", all(isp.get(w) and all(r == "0" for r in isp[w] if r is not None)
                                           for w in need),
                       "ISP results %s" % {w: isp.get(w) for w in need}))
    else:
        for n in ("v8-host", "v1-register", "v8-route", "v8-table", "v1-aep-initialize", "v2-dcb"):
            out.append(item(j(1), n, "not_read", "an image without RDCUMS_PROBE writes no line at its crossings "
                            "with the I/O Supervisor (scripts/build-msfe.ps1 -Probe writes them)"))
    bad = [l for l in img if l.startswith("rdcumsis: ") and re.search(r"refused|not served|no DCB|no memory|not "
                                                                       r"taken|could not", l)]
    out.append(yes(j(1), "side-no-failure", not bad, bad[0] if bad else "no failure line of rdcumsis"))
    d = st_line(com, "DRIVE")
    out.append(yes(j(1), "drive", d is not None and " none" not in d, d or "no ST DRIVE line"))
    out.append(yes(j(1), "dir", st_ok(com, "DIR"), st_line(com, "DIR") or "no ST DIR line"))
    out.append(yes(j(1), "read-known-file", st_ok(com, "READ"), st_line(com, "READ") or "no ST READ line"))
    out.append(yes(j(2), "write-read-back", st_ok(com, "WRITE"), st_line(com, "WRITE") or "no ST WRITE line"))
    hc = host.get("readback")
    out.append(yes(j(2), "host-compare", hc is not None and hc.get("equal") is True,
                   "the file written, read on the host from the stick's image: %s" % hc))
    if t.get("native_b3"):
        # COMMAND.COM can echo the space before the COM1 redirection.
        marker = (st_line(com, "B3") or "").rstrip(" \t")
        out.append(yes(j(3), "native-probe", marker == "ST B3 native", marker or "no ST B3 native line"))
    if t.get("copy_only"):
        for word in ("COPY", "READBACK"):
            out.append(yes(j(2), word.lower(), st_ok(com, word), st_line(com, word) or "no ST " + word + " line"))
        out.append(item(j(3), "pull-replug", "not_read", "copy-only leaves the stick in place"))
    else:
        out.extend(w95_msc_removal(j(3), log, com, host.get("cut"), pr, probed, stick_pnp, started))
    out.append(item(j(4), "cd", "not_read", "this case offers no CD model (A4/B4 are skipped, as the job allows)"))
    if probed:
        ctx = sorted({(v.get("what"), v.get("irql"), v.get("if"), v.get("sysvm")) for k, v in pr if k == "ctx"},
                     key=str)
        seen = {c[0] for c in ctx}
        # The rig's bounds: the DPC at DISPATCH_LEVEL (2), the request routine
        # and the callback at PASSIVE_LEVEL or DISPATCH_LEVEL (0 or 2).
        ok = {"req", "dpc", "done"} <= seen and all(
            c[1] == "2" if c[0] == "dpc" else c[1] in ("0", "2") for c in ctx if c[0] in ("req", "dpc", "done"))
        done = {c[1] for c in ctx if c[0] == "done"}
        if ok and not {"0", "2"} <= done:
            # Record 0034 asks the callback from the DPC and from a WINWDM
            # thread; a reading that met only one has not read the other.
            out.append(item(j(5), "v3-contexts", "not_read", "the callback seen only at IRQL %s, not both from the "
                            "DPC (2) and a thread (0); contexts (where, irql, if, sysvm): %s" % (sorted(done), ctx)))
        else:
            out.append(yes(j(5), "v3-contexts", ok, "contexts (where, irql, if, sysvm): %s" % ctx))
    else:
        out.append(item(j(5), "v3-contexts", "not_read", "an image without RDCUMS_PROBE writes no context lines"))
    out.append(yes(j(1), "no-fault", t.get("rc", 2) == 0, "the run's own exit %s" % t.get("rc")))
    return out

def w95_msc_removal(job, log, com, cut, pr, probed, stick_pnp, started):
    out = []
    out.append(yes(job, "pulled", bool(cut and cut.get("pulled")), "the host's unplug: %s" % cut))
    out.append(yes(job, "letter-gone", st_ok(com, "GONE"), st_line(com, "GONE") or "no ST GONE line"))
    if st_line(com, "B3"):
        out.append(yes(job, "replugged", bool(cut and cut.get("replugged") is True), "the host's replug: %s" % cut))
        removed = re.search(stick_pnp + r"REMOVE_DEVICE 00000000", log, re.M | re.I)
        out.append(yes(job, "function-restarted", bool(removed and re.search(started, log[removed.end():], re.M | re.I)),
                       "a successful USB function start after its removal"))
    if probed:
        # The I/O Supervisor ends the DCB with the devnode (section 2.12):
        # AEP_UNCONFIG_DCB (4) of a DCB of the side's, then no request on it
        # until a DCB of that address is configured again (3).
        unc = []
        for i, (k, v) in enumerate(pr):
            if k == "aer" and v.get("func") == "4":
                for k2, v2 in pr[i + 1:i + 3]:
                    if k2 == "aer-dcb" and v2.get("ours") == "1":
                        unc.append((i, v2.get("dcb")))
                        break
        out.append(yes(job, "v4-unconfig", bool(unc), "AEP_UNCONFIG_DCB of the side's DCB: %s"
                       % [d for _, d in unc]))
        late = []
        for i, dcb in unc:
            for n, (k, v) in enumerate(pr[i + 1:]):
                if k == "aer" and v.get("func") == "3" and any(k2 == "aer-dcb" and v2.get("dcb") == dcb
                                                               for k2, v2 in pr[i + 2 + n:i + 4 + n]):
                    break
                if k == "ior-iop" and v.get("dcb") == dcb:
                    late.append(v)
        out.append(yes(job, "v4-no-call-after", bool(unc) and not late,
                       "requests on an unconfigured DCB: %d" % len(late)))
    else:
        out.append(item(job, "v4-unconfig", "not_read", "an image without RDCUMS_PROBE does not log the "
                        "events of the DCB's end"))
    out.append(yes(job, "letter-again", st_ok(com, "DRIVE2"), st_line(com, "DRIVE2") or "no ST DRIVE2 line"))
    return out


# ---------------------------------------------------------------- verdicts

# ---------------------------------------------------------------- native: the serial image (rdcuser.sys)

SER_IDS = "USB\\VID_0403&PID_6001"      # QEMU's usb-serial, as the FTDI FT232 it models
ACM_IDS = "USB\\VID_2E8A&PID_000A"
SER_ESCAPES = ("setdtr", "setrts", "clrdtr", "clrrts", "setdtr2", "setrts2")   # rdcusrss.c's session, in order
SER_LOG = ("the serial image's lines reach port 0xE9 on this system only from an image built to copy its log "
           "there; this image wrote none")


def sr_has(com, pattern):
    """A line of the guest's COM1 that the session program (rdcusrss.exe) wrote: the pattern matches its start."""
    return any(re.match(pattern, l.strip()) for l in com)


def vcomm_gone_read(com):
    # With no read time-outs, an empty VCOMM success ends at removal (record 0038, 10.9).
    return sr_has(com, r"SR GONE-READ (?:ok=0 error=[1-9]\d*|ok=1 error=0) got=0 ")


def ftdi_rate(trace, rate):
    """QEMU's FTDI model writes the rate its divisor gives, not the rate asked (115200 is sent as divisor 26
    and written as 115384): a rate within 3 % of the one asked is taken as that rate."""
    return any(abs(int(v) - rate) <= rate * 3 // 100
               for v in re.findall(r"usb_serial_set_baud\b.*?baud rate (\d+)", trace or "", re.I))


def ftdi_requests(trace):
    """The values of the SET_MODEM_CTRL requests (0x4001) QEMU's FTDI model was sent, in order."""
    return [int(v, 16) for v in re.findall(r"usb_serial_handle_control\b.*?0x4001\b.*?value (0x[0-9a-f]+)",
                                          trace or "", re.I)]


def ftdi_lines(trace):
    """The (line, state) pairs the requests set: value bit 8 says DTR is set by the request and bit 0 its
    state, bit 9 RTS and bit 1 its state."""
    got = set()
    for v in ftdi_requests(trace):
        if v & 0x100:
            got.add(("dtr", v & 1))
        if v & 0x200:
            got.add(("rts", (v >> 1) & 1))
    return got


def ftdi_line_states(trace):
    """The device's (DTR, RTS) after each request as a whole, a state the same as the one before left out."""
    d = r = None
    out = []
    for v in ftdi_requests(trace):
        if v & 0x100:
            d = v & 1
        if v & 0x200:
            r = (v >> 1) & 1
        if not out or out[-1] != (d, r):
            out.append((d, r))
    return out


def run_in(seq, want):
    return any(seq[i:i + len(want)] == want for i in range(len(seq) - len(want) + 1))


def serial_overlapped_sync(lines):
    primary = [line for line in lines if line.startswith("SR OVL read ")]
    payload = [line for line in lines if line.startswith("SR OVL payload ")]
    return (primary == ["SR OVL read ret=1 error=0 got=64 pending=0"] and
            payload == ["SR OVL payload match=1"])


def acm_transfers(com, job):
    out = []
    for label, rate, size, block in (("BURST", 115200, 64, 64), ("BURST", 115200, 128, 128),
                                     ("STREAM", 115200, 65536, 64), ("STREAM", 4294967295, 524288, 64)):
        prefix = "SR %s baud=%d bytes=%d block=%d " % (label, rate, size, block)
        rows = [line for line in com if line.startswith(prefix)]
        suffix = r"sent=%d got=%d sumsent=([0-9a-f]{8}) sumgot=\1 bad=0 ms=(\d+)" % (size, size)
        suffix += r" bps=(\d+) ok" if label == "STREAM" else " ok"
        reading = re.fullmatch(re.escape(prefix) + suffix, rows[0]) if len(rows) == 1 else None
        valid = False
        if reading:
            ms = int(reading[2])
            if label == "BURST":
                valid = ms <= 500
            else:
                valid = ms > 0 and int(reading[3]) == size * 1000 // ms
        out.append(yes(job, "%s-%d" % (label.lower(), size), valid,
                       " | ".join(rows) or "No " + prefix.strip() + " line"))
    return out


def ser_checks(system, controller, t, acm=False):
    """The serial image rdcuser.sys on Windows 98 first edition, 98 SE, ME (the VCOMM side) and on 2000 and
    later NT (the NT side), run_clswdm.py wdm, case ser: QEMU's usb-serial (FTDI 0403:6001) with an echo at
    its far end, the session program rdcusrss.exe run in the guest (its lines on COM1: port found, opened,
    both rates echoed whole, the timed read, the line requests, then the adapter taken away under a pending
    read and given back), QEMU's trace of the device, the echo side's count, the device tree."""
    com = t.get("com", [])
    port = "COM3"
    if acm:
        names = {m[1] for line in com if (m := re.fullmatch(r"SR WAIT (COM[1-9]\d*) ok=1 after=\d+", line))}
        port = next(iter(names)) if len(names) == 1 else "(no VCOMM port)"
    nine = system in ("98se", "98fe", "me")
    side = "vcomm" if nine else "nt"
    job = "S5" if nine else "-"
    img = [l for l in lines_of(t.get("debugcon", "")) if l.startswith(("rdcusr", "rdcuser", "host:"))]
    log = "\n".join(img)
    trace = t.get("trace", "")
    out = []
    if controller == "xhci":
        out.append(xhci_package(com))
    install = ("install-sys", "install-inf")
    if acm:
        install += ("install-port-driver",)
    for c in install:
        out.append(yes("-", c, com_check(com, c), com_line(com, c)))
    plat = [l for l in img if re.match(r"rdcusrwd: platform facts [0-9a-f]+, upper side \w+$", l)]
    if plat or t.get("log_e9"):
        out.append(yes(job, "side-" + side, any(l.endswith("upper side " + side) for l in plat),
                       "rdcusrwd: platform facts ..., upper side %s: %s" % (side, plat[:1] or "no such line")))
        if nine and not acm:
            adds = re.findall(r"^rdcusrvp: COM3 added to VCOMM: (?!00000000)[0-9a-f]{8}$", log, re.M)
            out.append(yes(job, "com3-added", len(adds) == 1 and len(re.findall(r"added to VCOMM", log)) == 1,
                           "rdcusrvp: COM3 added to VCOMM: (not 0) once and no other add: %d" % len(adds)))
        if nine:
            out.append(yes(job, "switch-read", "the VCOMM side stays off" not in log,
                           "no 'RdcUsbSerialVcomm ...: the VCOMM side stays off' line"))
        else:
            out.append(yes(job, "com3-port", len(re.findall(r"^rdcusrnt: COM3 is a serial port$", log, re.M)) >= 1,
                           "rdcusrnt: COM3 is a serial port"))
    else:
        out.append(item(job, "image-log", "not_read", SER_LOG))
    out.append(yes(job, "port-found", sr_has(com, r"SR WAIT %s ok=1 " % re.escape(port)),
                   "SR WAIT %s ok=1 (the port added when the adapter started)" % port))
    out.append(yes(job, "port-open", sr_has(com, r"SR OPEN %s ok=1$" % re.escape(port)),
                   "SR OPEN %s ok=1 (opened by name)" % port))
    for r in (9600, 115200):
        out.append(yes(job, "echo-%d" % r, sr_has(com, r"SR ECHO baud=%d sent=4096 got=4096 sumsent=([0-9a-f]+) sumgot=\1 bad=0 .* ok$" % r),
                       "%d 8N1: 4,096 bytes echoed, both sums equal" % r))
    out.append(yes(job, "timed-read", sr_has(com, r"SR TIMEOUT ok=1 got=0 ms=(1[5-9]\d\d|[2-9]\d\d\d)$"),
                   "the timed read ended with no bytes after about 2,000 ms"))
    out.append(yes(job, "close", sr_has(com, r"SR CLOSE ok=1$"), "the port closed"))
    out.append(yes(job, "escapes", all(sr_has(com, r"SR ESCAPE %s ok=1$" % op) for op in SER_ESCAPES),
                   "the six line requests answered (SR ESCAPE ok=1 each)"))
    out.append(yes(job, "modem-status", all(sr_has(com, r"SR MODEM after=%s read=1 " % op)
                                            for op in ("open",) + SER_ESCAPES),
                   "the modem status read after the open and each line request"))
    expected_echo = 8192
    if acm:
        model = t.get("acm", [])
        rates = (9600, 115200, 4294967295)
        out.append(yes(job, "device-rates", all("userial: line %d 8N1" % rate in model for rate in rates),
                       "CDC line coding at 9600, 115200 and 4294967295"))
        pairs = [m.groups() for line in model if (m := re.fullmatch(r"userial: dtr=([01]) rts=([01])", line))]
        states = [p for i, p in enumerate(pairs) if i == 0 or p != pairs[i - 1]]
        out.append(yes(job, "device-lines", run_in(states, [("1", "1"), ("0", "1"), ("0", "0"), ("1", "0"), ("1", "1")]),
                       "CDC control-line states: %s" % states))
        out += acm_transfers(com, job)
        expected_echo += 64 + 128 + 65536 + 524288
    else:
        out.append(yes(job, "device-rates", all(ftdi_rate(trace, r) for r in (9600, 115200)),
                       "QEMU usb_serial_set_baud near 9600 and near 115200 (within the divisor's 3 %)"))
        if nine:
            out.append(yes(job, "device-lines", run_in(ftdi_line_states(trace), [(1, 1), (0, 1), (0, 0), (1, 0), (1, 1)]),
                           "QEMU usb_serial_handle_control: both on, DTR off, both off, DTR on, both on, in that "
                           "order; seen %s" % ftdi_line_states(trace)))
        else:
            out.append(yes(job, "device-lines", ftdi_lines(trace) >= {("dtr", 1), ("dtr", 0), ("rts", 1), ("rts", 0)},
                           "QEMU usb_serial_handle_control: DTR and RTS each raised and dropped; seen %s"
                           % sorted(ftdi_lines(trace))))
    out.append(yes(job, "echo-side", any(int(m) >= expected_echo for m in re.findall(r"echoed (\d+) bytes", t.get("echo", ""))),
                   "the far end echoed at least %d bytes" % expected_echo))
    if not nine:
        out.append(yes(job, "serialcomm", sr_has(com, r"SR SERIALCOMM \\Device\\RdcuSerial0=COM3$"),
                       "SERIALCOMM holds \\Device\\RdcuSerial0 = COM3"))
    if nine:
        out.append(yes(job, "gone-read", vcomm_gone_read(com),
                       "the pending read ended (VCOMM: with an error or with nothing read)"))
    else:
        out.append(yes(job, "gone-read", sr_has(com, r"SR GONE-READ ok=0 error=[1-9]\d* got=0 "),
                       "the adapter taken away: the pending read ended with an error"))
    if nine:
        # An FTDI port's name stays while the adapter is away (VCOMM answers 31); a CDC port is a child
        # of the function, which leaves with the adapter, so its name is gone (2, file not found).
        gone = 2 if acm else 31
        out.append(yes(job, "gone-refused", sr_has(com, r"SR GONE-REFUSED error=%d$" % gone),
                       "the name refused while the adapter was away: error %d" % gone))
    else:
        out.append(yes(job, "gone-link", sr_has(com, r"SR GONE-LINK COM3 absent\b"),
                       "the COM3 link gone after the removal"))
    out.append(yes(job, "gone-close", sr_has(com, r"SR GONE-CLOSE ok=1$"), "the close then succeeded"))
    out.append(yes(job, "reopen", sr_has(com, r"SR GONE-REOPEN ok=1 after=\d+$"),
                   "adapter given back: %s opened again" % port))
    if not nine:
        out.append(yes(job, "reopen-serialcomm", sr_has(com, r"SR REOPEN-SERIALCOMM \\Device\\RdcuSerial0=COM3$"),
                       "adapter given back: \\Device\\RdcuSerial0 = COM3 again"))
    if plat or t.get("log_e9"):
        if nine and not acm:
            out.append(yes(job, "served-again", re.search(r"^rdcusrvp: COM3 served again$", log, re.M) is not None,
                           "rdcusrvp: COM3 served again (no second add)"))
        elif not nine:
            out.append(yes(job, "served-again", len(re.findall(r"^rdcusrnt: COM3 is a serial port$", log, re.M)) >= 2,
                           "rdcusrnt: COM3 is a serial port a second time"))
    out.append(yes(job, "run-end", sr_has(com, r"SR RUN-END$"), "the session ran to its end: SR RUN-END"))
    rows = device_rows(t.get("tree", {}).get("tree-ser", ""), ACM_IDS if acm else SER_IDS)
    out.append(yes(job, "device-started", bool(rows) and all(started(r) for r in rows),
                   "E0CM tree after the session: %s" % ([(r[3], "%08X" % r[1], r[2]) for r in rows] or "no row")))
    if acm:
        markers = ("SR GONE-OPEN %s ok=1" % port, "SR GONE-WAIT", "SR GONE-READ ",
                   "SR GONE-CLOSE ok=1", "SR GONE-REOPEN-WAIT",
                   "SR GONE-REFUSED error=2", "SR GONE-REOPEN ok=1 after=", "SR RUN-END")
        positions = [[i for i, line in enumerate(com)
                      if (line.startswith(marker) if marker.endswith((" ", "=")) else line == marker)]
                     for marker in markers]
        ordered = all(len(p) == 1 for p in positions) and all(a < b for a, b in zip(positions, positions[1:]))
        out.append(yes(job, "removal-sequence", ordered, "CDC removal and reopen markers in order for %s" % port))
        children = device_rows(t.get("tree", {}).get("tree-ser", ""), "RDCUSER\\PORT\\")
        out.append(yes(job, "port-child-started", len(children) == 1 and started(children[0]),
                       "VCOMM child in the post-replug tree: %s" % children))
    out.append(yes(job, "no-fault", not t.get("host", {}).get("silent") and t.get("ended", False),
                   "ended %s, silent %s" % (t.get("ended"), t.get("host", {}).get("silent"))))
    return out


def verdict(checks, ended):
    """0 every check read passed and the run reached its end; 1 a check
    failed; 2 the run did not reach its end. A check not read neither
    passes nor fails: its reason stands in result.json."""
    if any(c["verdict"] == "fail" for c in checks):
        return 1
    if not ended:
        return 2
    return 0
