"""Hosted Windows hub and storage topology reading."""

# Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.

import json
import os
import re
import struct
import subprocess
import time
from pathlib import Path

import stochecks as sc
from stowdm import LUN_SIGNATURE, set_disk_signature

CASE = "hub-topology"
BOT_ID = r"USB\VID_46F4&PID_0001"
UAS_ID = r"USB\VID_174C&PID_5106"
NT4_UAS = {
    "log": "mscuas-r1.mscuas.mscuas-nt40-xhci-rq2",
    "record": "https://github.com/Retro-Driver-Consortium/rdc-usb-function-drivers/blob/"
              "32a046615912e09bf966b93a60302db3986f45c9/docs/testing/storage-uas-path.md#windows-nt",
    "scope": "Root-attached SuperSpeed StoreJet under WDMHOST: UAS binding, alternate 1, nonzero streams, "
             "and guest read and write byte comparisons",
}
HUB_SERIAL = {"hs-hub": "RDCHUB2001", "ss-hub": "RDCHUB3001"}


def layout(controller, with_uas):
    root = "USB\\RDCU" + controller.upper() + "_ROOT_HUB"
    hub = "USB\\RDCU" + controller.upper() + "_HUB"
    # Device IDs include the model's VID/PID. The generic hub ID is
    # also reported among the hardware IDs for INF matching.
    hs = hub + "&VID_0409&PID_55AB"
    hubs = [("hs-hub", hs, "1", 480, root)]
    disks = [("HS", "1.1", 480, hs, BOT_ID)]
    if controller == "xhci":
        ss = hub + "30&VID_0409&PID_55AD"
        hubs += [("ss-hub", ss, "2", 5000, root)]
        disks += [("SS", "2.1", 5000, ss, BOT_ID),
                  ("ROOT", "3", 5000, root, BOT_ID)]
        if with_uas:
            disks += [("UAS", "4", 5000, root, UAS_ID)]
    return root, hubs, disks


def disk_serial(name):
    return "RDCHUB" + name + "0001"


def disk_file(name):
    return name + ".BIN"


def prepare_media(cls, qimg, run, reading):
    q = cls.qemuguest()
    for index, (name, *_rest) in enumerate(reading[2]):
        source = Path(run, "stick-" + name)
        source.mkdir()
        (source / disk_file(name)).write_bytes(cls.data_files(CASE)["TESTDATA.BIN"])
        image = str(Path(run, name + ".qcow2"))
        q.make_fat_image(qimg, str(source), image)
        # NT's disk class identifies a disk by its MBR signature.
        set_disk_signature(qimg, image, LUN_SIGNATURE + index)


def device_args(run, reading):
    _, hubs, disks = reading
    args = []
    for id_, _, port, _, _ in hubs:
        model = "usb-hub,tt=single" if id_ == "hs-hub" else "usb-hub3"
        args += ["-device", "%s,id=%s,bus=x1.0,port=%s,serial=%s" % (model, id_, port, HUB_SERIAL[id_])]
    for name, port, _, _, hwid in disks:
        model = "usb-storage,removable=on" if hwid == BOT_ID else "usb-uas-storejet"
        path = Path(run, name + ".qcow2")
        args += ["-drive", "if=none,id=d%s,format=qcow2,file=%s" % (name, path),
                 "-device", "%s,id=disk-%s,bus=x1.0,port=%s,drive=d%s,serial=%s" %
                 (model, name, port, name, disk_serial(name))]
    if any(disk[-1] == UAS_ID for disk in disks):
        args += ["-trace", "usb_set_interface", "-trace", "usb_uas_*",
                 "-trace", "usb_xhci_xfer_start", "-D", str(Path(run, "uas-trace.log"))]
    return args


def guest_lines(cls, reading, nt):
    """Each disk has its own marker and receives its own checked write."""
    loc = "A:" if nt else r"C:\ST"
    lines = ["@echo off"]
    if not nt:
        lines += [r"if exist C:\ST\DONE.TXT goto end", r"echo x>C:\ST\DONE.TXT"]
    lines += ["echo ST BEGIN >COM1"]
    wait = r"A:\HOSTCTL hold NUL 10 >NUL" if nt else "choice /c:x /t:x,10 /n >NUL"
    for index, (name, *_rest) in enumerate(reading[2]):
        label = name.lower()
        marker = disk_file(name)
        lines += [
            "set S=", "set N=", ":" + label,
            r"for %%%%d in (C D E F G H I J K L M N O P) do if exist %%%%d:\%s set S=%%%%d" % marker,
            'if not "%S%"=="" goto ' + label + "got",
            'if "%N%"=="xxxxxxxxxxxxxxxxxx" goto ' + label + "none",
            "echo ST BEAT %s-%%N%% >COM1" % name, wait, "set N=%N%x", "goto " + label, ":" + label + "none",
            "echo ST %s-DRIVE none >COM1" % name, "goto " + label + "end", ":" + label + "got",
            "echo ST %s-DRIVE %%S%% ok >COM1" % name,
        ]
        for verb, source, dest in (
            ("READ", loc + r"\TESTDATA.BIN", "%S%:\\" + marker),
            ("WRITE", loc + r"\RAND.BIN", r"%S%:\RAND1.BIN"),
        ):
            step = name + "-" + verb
            branch = "%s%d" % (verb[0].lower(), index)
            if verb == "WRITE":
                lines += ["copy %s %s >NUL" % (source, dest), "if errorlevel 1 goto " + branch + "bad"]
            if nt:
                lines += cls.st_compare(step, source, dest, branch)
            else:
                # COMMAND.COM distinguishes labels by their first eight characters.
                lines += [r"fc /b %s %s >C:\ST\FC.TXT" % (source, dest),
                          r'find "no differences" C:\ST\FC.TXT >NUL',
                          "if errorlevel 1 goto " + branch + "bad",
                          "echo ST %s ok >COM1" % step, "goto " + branch + "done",
                          ":" + branch + "bad", "echo ST %s fail >COM1" % step, ":" + branch + "done"]
        lines += [":" + label + "end"]
    if nt:
        lines += [r"A:\HOSTCTL tree > A:\TREE.TXT", r"A:\HOSTCTL log > A:\LOG.TXT"]
    lines += ["echo ST END >COM1"]
    lines += [r"echo DONE > A:\DONE.TXT"] if nt else [":end"]
    return "\n".join(lines) + "\n"


def w95_nodes(cls, reading, node, controller_key, storage_key):
    """Stage the same hosted driver for the external hubs as for the root."""
    out = []
    controller = cls.CONTROLLER[0]
    root_ids = cls.root_hub_ids(controller)
    for id_, hwid, port, _, _parent in reading[1]:
        generic = hwid.split("&", 1)[0]
        index = int(port) + (4 if id_ == "hs-hub" and controller == "xhci" else 0)
        for instance in (HUB_SERIAL[id_], str(index)):
            suffixes = [instance] + ["%08X&%s" % (cls.fnv1a(parent), instance) for parent in root_ids]
            for suffix in suffixes:
                out += node(hwid + "\\" + suffix, id_, hwid + "," + generic, generic, controller_key)
    for name, _, _, _, hwid in reading[2]:
        protocol = "62" if hwid == UAS_ID else "50"
        instance = hwid + "\\" + disk_serial(name)
        out += node(instance, "USB storage", hwid,
                    "USB\\Class_08&SubClass_06&Prot_" + protocol, storage_key)
        if hwid == UAS_ID:
            # Bind the hosted IOS child before the shell looks for its drive letter.
            child = "RDCUMS\\GENDISK\\%08X&0" % cls.fnv1a(instance)
            out += [r"[HKEY_LOCAL_MACHINE\System\CurrentControlSet\Services\Class\Storage]",
                    '@="Storage device"', '"Icon"="-9"', "",
                    r"[HKEY_LOCAL_MACHINE\System\CurrentControlSet\Services\Class\Storage\0000]",
                    '"DevLoader"="*IOS"', '"PortDriver"="RDCUMSIO.PDR"', '"PreloadDrivers"=""', "",
                    "[HKEY_LOCAL_MACHINE\\Enum\\" + child + "]", '"Class"="Storage"',
                    r'"Driver"="Storage\\0000"', r'"HardwareID"="RDCUMS\\GenDisk"',
                    '"DeviceDesc"="USB storage probe disk, test only (RDC)"',
                    '"ConfigFlags"=hex:00,00,00,00', ""]
    return out


def nt_tree(text):
    """HOSTCTL tree prints one row per node with two spaces per level."""
    out, stack = [], []
    for line in text.splitlines():
        match = re.match(r"^( *)\d+ (\S+) (\S+)(?: (?:lower|upper):\S+)*"
                         r"(?: \(removal held\))? (\S+)(?: \[([^]]*)\])?(?: |$)", line)
        if not match:
            continue
        spaces, state, driver, hwid, instance = match.groups()
        depth = len(spaces) // 2
        if len(spaces) % 2 or depth > len(stack):
            return []
        del stack[depth:]
        path = tuple(stack + [hwid.upper()])
        out.append((path, (instance or "").upper(), state == "started", driver.lower()))
        stack.append(hwid.upper())
    return out


def w95_tree(text):
    """WINWDM reports the live child/parent edges and each START_DEVICE status."""
    parents = dict(re.findall(r"^WINWDM PnP: child (\S+) of (\S+): hardware ids", text, re.M))
    starts = dict(re.findall(r"^WINWDM PnP: (\S+): START_DEVICE ([0-9A-F]{8})", text, re.M))
    out = []
    for key in starts:
        path, seen = [], set()
        dev = key
        while dev and dev not in seen:
            seen.add(dev)
            path.append(dev.rsplit("\\", 1)[0].upper())
            dev = parents.get(dev)
        if not dev:
            out.append((tuple(reversed(path)), key.rsplit("\\", 1)[-1].upper(),
                        starts[key] == "00000000", None))
    return out


def usb_speeds(text):
    return {name: (port, int(speed)) for port, speed, name in re.findall(
        r"\bPort ([\d.]+), Speed (\d+) Mb/s, [^\r\n]*, ID: (\S+)", text)}


def verdict(cls, a, kind, reading, rc, hashes, qimg, interruption=None):
    run = Path(a.run)
    root, hubs, disks = reading
    controller = cls.NT_CTL[a.controller]["svc"]
    log = cls.read(str(run / ("debugcon.log" if kind == "nt" else "run-debugcon.log")))
    com = sc.lines_of(cls.read(str(run / ("com1.log" if kind == "nt" else "run-serial.log"))))
    raw_tree = cls.read(str(run / "floppy" / "TREE.TXT")) if kind == "nt" else log
    tree = nt_tree(raw_tree) if kind == "nt" else w95_tree(raw_tree)
    speeds = usb_speeds(cls.read(str(run / "usb-topology.txt")))
    checks = []

    def check(name, cond, why):
        checks.append(sc.yes("18.4-R", name, bool(cond), why))

    pci = cls.W95_PCI[a.controller]["pci"]
    hub_driver_note = (" (Windows 95 reads node start and parentage; per-node driver identity is unread)"
                       if kind == "w95" else "")
    roots = [path for path, _, started, driver in tree
             if started and path[-1] == root and len(path) == 2 and path[0].startswith(pci)
             and (kind == "w95" or driver == controller)]
    check("controller", len(roots) == 1 and any(
        started and path == (roots[0][0],) and (kind == "w95" or driver == controller)
        for path, _, started, driver in tree) and
        (kind == "nt" or re.search(r"^WINWDM PnP: " + controller +
                                  r"\.sys: map status 00000000, .* 0 missing", log, re.M)),
        (controller + " mapped with no missing imports; controller and root hub nodes started" + hub_driver_note
         if kind == "w95" else controller + " started with its own root hub"))
    parent_path = {root: roots[0]} if len(roots) == 1 else {}
    for id_, hwid, port, speed, parent in hubs:
        expected = parent_path.get(parent, ()) + (hwid,)
        matches = [p for p, _, started, driver in tree if p == expected and started
                   and (kind == "w95" or driver == controller)]
        check(id_ + "-node", parent in parent_path and len(matches) == 1, " -> ".join(expected) + hub_driver_note)
        if parent in parent_path and len(matches) == 1:
            parent_path[hwid] = expected
        check(id_ + "-speed", speeds.get(id_) == (port, speed), "%s Mb/s on port %s" % (speed, port))

    readback_failed = False
    for name, port, speed, parent, hwid in disks:
        expected = parent_path.get(parent, ()) + (hwid,)
        check(name + "-node", parent in parent_path and sum(
            p == expected and started and instance == disk_serial(name)
            and (kind == "w95" or driver == "rdcumsc") for p, instance, started, driver in tree) == 1,
              " -> ".join(expected) + " [" + disk_serial(name) + "]")
        check(name + "-speed", speeds.get("disk-" + name) == (port, speed), "%s Mb/s on port %s" % (speed, port))
        check(name + "-io", all(sc.st_ok(com, name + "-" + verb) for verb in ("DRIVE", "READ", "WRITE")),
              "guest found the disk and compared the bytes read and written")
        try:
            got = cls.qemuguest().fat_read_file(qimg, str(run / (name + ".qcow2")), "RAND1.BIN", str(run))
        except (OSError, ValueError, IndexError, struct.error, subprocess.CalledProcessError) as exc:
            readback_failed = True
            checks.append(sc.item("18.4-R", name + "-compare", "not read", "host readback of RAND1.BIN: %s" % exc))
        else:
            check(name + "-compare", got == cls.data_files(CASE)["RAND.BIN"], "host readback of RAND1.BIN")
    if a.with_uas:
        trace = cls.read(str(run / "uas-trace.log"))
        check("uas-binding", re.search(r"^rdcumswd: UAS path bound$", log, re.M),
              "port 0xE9: hosted storage reported UAS path bound")
        check("uas-ios", re.search(r"^rdcumswd: platform facts [0-9a-f]+, upper side ios\b", log, re.M | re.I),
              "port 0xE9: storage reported the I/O Supervisor upper side")
        check("uas-alt", re.search(r"usb_set_interface dev \d+, interface 0, altsetting 1, ret 0\b", trace),
              "SET_INTERFACE 1 succeeded")
        check("uas-command", "usb_uas_command " in trace, "command IU on the StoreJet")
        check("uas-streams", re.search(r"usb_xhci_xfer_start .*epid (?:3|4|7), streamid [1-9]\d*\b", trace),
              "nonzero stream traffic")
    ended = rc == 0 and "ST END" in com
    check("completed", ended, interruption or "guest reached ST END and the run completed")
    code = 2 if not ended or readback_failed else sc.verdict(checks, True)
    reuse = NT4_UAS if a.system == "nt40" and a.controller == "xhci" else None
    result = {"system": a.system, "controller": a.controller, "case": CASE, "checks": checks,
              "package_sha256": hashes, "ended": ended, "exit": code, "reused_uas": reuse}
    (run / "result.json").write_text(json.dumps(result, indent=2) + "\n", encoding="ascii")
    for item in checks:
        print("%s %s: %s" % (item["verdict"].upper(), item["check"], item["why"]))
    if reuse:
        print("Separate NT 4.0 UAS evidence: %s (%s)" % (reuse["scope"], reuse["record"]))
    return code


def controller_devices(devices):
    return [d + ",p2=4,p3=4" if d.startswith("qemu-xhci,") else d for d in devices]


def capture_usb(qmp, run):
    text = qmp.cmd("human-monitor-command", **{"command-line": "info usb"})
    if not isinstance(text, str):
        raise RuntimeError("QMP did not return the info usb text")
    Path(run, "usb-topology.txt").write_text(text, encoding="ascii")


def w95_run(cls, ww, a, run, drive, reading):
    import ntvm

    serial = str(Path(run, "run-serial.log"))
    debug = str(Path(run, "run-debugcon.log"))
    cd = cls.nt_cd_image(ntvm, run)
    args = ww.W95_ARGS + drive + ["-boot", "c", "-serial", "file:" + serial, "-debugcon", "file:" + debug,
                                 "-drive", "file=%s,media=cdrom,if=ide,index=2,readonly=on" % cd]
    for device in controller_devices(cls.w95_devs(CASE)):
        args += ["-device", device]
    args += device_args(run, reading)
    guest = ww.Guest(a.qemu, args, run, a.port, "run")
    try:
        deadline = time.monotonic() + a.seconds
        while guest.p.poll() is None and time.monotonic() < deadline:
            if "ST END" in sc.lines_of(cls.read(serial)):
                capture_usb(guest.q, run)
                time.sleep(10)
                guest.shot(str(Path(run, "run-final.png")))
                return 0
            time.sleep(3)
        if guest.p.poll() is None:
            capture_usb(guest.q, run)
            guest.shot(str(Path(run, "run-final.png")))
        return 2
    finally:
        guest.quit()


def run(cls, a):
    if a.system == "95osr2" and not a.boot:
        print("Supply --boot for Windows 95 OSR2.")
        return 4
    if a.with_uas and (a.system, a.controller) != ("95osr2", "xhci"):
        print("--with-uas is for Windows 95 OSR2 on xHCI.")
        return 4
    if a.with_uas and not a.log_e9:
        print("--with-uas requires --log-e9 and a UAS-capable rdcumsc.sys built with -LogE9.")
        return 4
    kind = "nt" if a.system == "nt40" else "w95"
    a.case = CASE
    a.leg = CASE
    a.port = a.port or int(os.environ.get("GUESTQ_PORTBASE", "47200"))
    a.run = os.path.abspath(a.run)
    cls.CONTROLLER[0] = a.controller
    reading = layout(a.controller, a.with_uas)
    cls.CASES[CASE] = {"kind": "msc", "hwid": BOT_ID, "boot": True, "topology": reading}
    cls.W95[CASE] = dict(cls.W95["msc-stick"], topology=reading)
    hashes, missing = cls.check_package(a.pkg, kind, CASE)
    if missing:
        print("Missing package inputs: " + ", ".join(missing))
        return 4

    if a.with_uas and b"UAS path bound" not in Path(a.pkg, "rdcumsc.sys").read_bytes():
        print("--with-uas requires a newer hosted storage package with UAS in rdcumsc.sys.")
        return 4
    if kind == "nt":
        provider = Path(a.pkg, "rdcuboot.sys").read_bytes()
        for image in (cls.ctl()["image"], "rdcumsc.sys"):
            binary = Path(a.pkg, image).read_bytes()
            if not binary or binary not in provider:
                print("rdcuboot.sys must carry the package copy of " + image)
                return 4
    if os.path.exists(a.run) and os.listdir(a.run):
        print("Run folder is not empty: " + a.run)
        return 4
    fl, ntvm, ww = cls.load_windows(a.windows)
    os.makedirs(a.run, exist_ok=True)
    qimg = ww.qemu_img_for(a.qemu)
    try:
        interruption = None
        try:
            prepare_media(cls, qimg, a.run, reading)
            rc = cls.make_nt_run(ww, fl, ntvm)(a).go() if kind == "nt" else cls.w95_go(ww, fl, a)
        except (OSError, RuntimeError, subprocess.CalledProcessError) as exc:
            rc = 2
            interruption = "topology reading did not finish: %s" % exc
        return verdict(cls, a, kind, reading, rc, hashes, qimg, interruption)
    finally:
        for name, *_rest in reading[2]:
            Path(a.run, name + ".qcow2").unlink(missing_ok=True)
