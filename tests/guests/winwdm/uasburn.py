"""Case uasburn of the native storage rig (record 0083, section 7, task 4.12-R).

The UAS optical writer legs on Windows XP and 7 (2000 for the SPTI legs):
the writer model (QEMU's scsi-mmcw, its own QEMU branch) under usb-uas on the
RDC xHCI controller, its raw disc image, log and state file in the run
folder; the guest's phase 2 batch (rdcubrn.exe, rdcuimv1.exe, rdcubrn.js);
and the verdict, which reads the guest's lines and the writer's log.
Written new.
"""

# Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.

from pathlib import Path
import re
import struct
import subprocess

PROGRAM = "RDCUBRN.EXE"
IMAPI1 = "RDCUIMV1.EXE"
IMAPI2 = "RDCUBRN.JS"
FILES = ("ALPHA.BIN", "BETA.TXT")
BLOCKS = 333000
LEGS = {
    # Guest command, model properties. Delay values are in virtual milliseconds.
    # Record 0083, section 7: a 300 s CLOSE over class SPTI, direct and buffered.
    "spti-close-long": ("close-test 0 480", "close-ms=300000"),
    "spti-close-buffered": ("close-buffered 0 480", "close-ms=300000"),
    "spti-blank-long": ("blank 0 9600 1", "blank-ms=400000", "media=closed", "profile=cdrw"),
    "spti-flush-long": ("flush-test 0 480", "flush-ms=200000"),
    "spti-immed": ("immed 1 480", "flush-ms=150000", "close-ms=150000", "blank-ms=150000", "profile=cdrw"),
    "native-writer-260": (None, "flush-ms=200000"),
    "imapi2-burn": (None,),
    "imapi2-erase": (None, "blank-ms=10000", "media=closed", "profile=cdrw"),
    "imapiv1-burn": (None,),
    "cancel-mid-close": ("cancel 10 480", "close-ms=200000"),
    "unplug-mid-close": ("unplug 0 480", "close-ms=200000"),
    "sibling-lun": ("sibling 0 480", "close-ms=200000"),
    "sibling-blank": ("sibling-blank 0 480", "blank-ms=400000", "media=closed", "profile=cdrw"),
}

HS_LEGS = {"sibling-lun-hs": "sibling-lun", "sibling-blank-hs": "sibling-blank"}
for hs_leg, sibling_leg in HS_LEGS.items():
    # Keep the writer LUN's busy polling in its command FIFO.
    LEGS[hs_leg] = (*LEGS[sibling_leg], "poll-while-busy=off")
SIBLING_LEGS = {"sibling-lun", "sibling-blank", *HS_LEGS}

HS_TRACES = ("usb_port_attach", "usb_ehci_port_attach", "usb_xhci_xfer_start")

# These legs read the application and media results without caller-timeout credit.
WRITE_APP = {"native-writer-260", "imapi2-burn", "imapi2-erase", "imapiv1-burn"}
# The legs with a shipped-driver control (--fail-before), and their CLOSE time.
CLAMP_LEGS = {"spti-close-long": 300000, "spti-close-buffered": 300000}
BLOCKED_SIBLING_LEG = "sibling-blank-hs"
CONTROL_BLANK_MS = 100000
FAIL_BEFORE_LEGS = {*CLAMP_LEGS, BLOCKED_SIBLING_LEG}


def native_spti(system, leg):
    return system == "2000" and leg == "native-writer-260"


def compatible(system, leg):
    if leg.startswith("imapi2-"):
        return system == "7"
    if leg == "imapiv1-burn":
        return system == "xp"
    return leg in LEGS and system in ("2000", "xp", "7")


def needs_v1(system, leg):
    return leg in WRITE_APP and system == "xp"


def stage(medium):
    folder = Path(medium) / "BURNDATA"
    folder.mkdir()
    (folder / FILES[0]).write_bytes(bytes(range(256)) * 32)
    (folder / FILES[1]).write_bytes(b"RDC UAS optical writer fixture\r\n")
    (Path(medium) / IMAPI2).write_bytes(Path(__file__).with_name(IMAPI2.lower()).read_bytes())


# The storage leg's phase 2 on 2000 and later (stowdm.LEGNT with the UAS
# cases' probe call), which this case's batch replaces.
PHASE2 = "call :stick st1 300 RAND1.BIN\nif not defined XS call :probe st1\ncall :snap st1\n"
PROBE_BEGIN = "E0 BEGIN burner"
PROBE_EXIT = "E0 EXIT burner "
SIBLING_FAILURE = "E0 CHECK sibling-ready FAIL RIG - "
DISCOVERY_FAILURE = "IM discovery FAIL RIG - "


def guest_leg(text, system, leg, replace, disk_assign):
    """The storage leg text with phase 2 made this case's; replace is
    stowdm.sub_once, which refuses a pattern that is not there once."""
    text = replace(text, r"echo x>%XL%\P3.ON" + "\n", "")
    return replace(text, PHASE2, batch(system, leg, disk_assign))


def batch(system, leg, disk_assign=""):
    """Phase 2, after the controller and the function image were staged."""
    direct = "flush-test 0 260" if native_spti(system, leg) else LEGS[leg][0]
    # Wait for DN_STARTED (bit 3) and problem zero on both devnodes.
    lines = [r'set "BURN=%XC%:\PKG\RDCUBRN.EXE"',
             'set "BRREADY="', 'set /a BRPNP=0', ':burnwait',
             r'"%XC%:\E0CM.EXE" tree >"%XL%\TREE.TXT" 2>&1',
             r'"%BURN%" binding >"%XL%\BRBIND.TXT" 2>&1',
             r'if errorlevel 1 goto burnretry',
             r'findstr /i /r /c:"status=.......[89a-f] | problem=0 | USB\\VID_46F4&PID_0003" "%XL%\TREE.TXT" >NUL',
             r'if errorlevel 1 goto burnretry',
             r'findstr /i /r /c:"status=.......[89a-f] | problem=0 | RDCUUAS\\CDROM&VEN_QEMU&PROD_MMC_WRITER&" "%XL%\TREE.TXT" >NUL',
             r'if not errorlevel 1 set "BRREADY=1"',
             'if defined BRREADY goto burnevidence',
             ':burnretry',
             'if %BRPNP% GEQ 60 goto burnevidence',
             r'ping -n 6 127.0.0.1 >NUL 2>&1', 'set /a BRPNP+=1', 'goto burnwait',
             ':burnevidence',
             r'call :send tree-beforeburn "%XL%\TREE.TXT"',
             r'call :send writer-binding-before "%XL%\BRBIND.TXT"']
    if system != "2000":
        lines += [r'sc query cdrom >"%XL%\BRCDROM.TXT" 2>&1',
                  r'call :send cdrom-service "%XL%\BRCDROM.TXT"']
    hcd = "usbehci.sys" if leg in HS_LEGS else "rdcuxhci.sys"
    stack = [r'drivers\rdcuas.sys', "drivers\\" + hcd, r'drivers\cdrom.sys', r'drivers\classpnp.sys']
    if needs_v1(system, leg):
        stack += [r'drivers\imapi.sys', 'imapi.exe']
    elif not direct:
        stack += ['imapi2.dll', 'imapi2fs.dll', 'cscript.exe']
    lines += ['"%BURN%" hash ' + " ".join('"%SystemRoot%\\system32\\' + name + '"' for name in stack) +
              r' >"%XL%\BRHASH.TXT" 2>&1', r'call :send writer-hashes "%XL%\BRHASH.TXT"',
              'if not defined BRREADY goto burnnotready', '>COM1 echo ' + PROBE_BEGIN]
    if leg in SIBLING_LEGS:
        lines += sibling_batch(direct, disk_assign)
    elif direct:
        lines += ['"%BURN%" ' + direct + ' >COM1 2>&1',
                  r'>COM1 echo E0 EXIT burner %ERRORLEVEL%']
    else:
        lines += [r'"%BURN%" letter "%XL%\BRLETTER.TXT" >COM1 2>&1',
                  r'if errorlevel 1 goto burnfail',
                  r'set /p BRDRIVE=<"%XL%\BRLETTER.TXT"',
                  r'if not defined BRDRIVE goto burnfail']
        data = r'"%XC%:\BURNDATA"'
        if needs_v1(system, leg):
            lines += [r'net start ImapiService >"%XL%\IMAPI.TXT" 2>&1',
                      r'call :send imapi-service "%XL%\IMAPI.TXT"',
                      r'"%XC%:\PKG\RDCUIMV1.EXE" %BRDRIVE% ' + data + ' >COM1 2>&1']
        else:
            mode = "erase" if leg == "imapi2-erase" else "burn"
            lines += [r'cscript //nologo "%XC%:\RDCUBRN.JS" ' + mode + ' %BRDRIVE% ' + data + ' >COM1 2>&1']
        lines += [r'if errorlevel 1 goto burnfail']
        if leg == "imapi2-erase":
            lines += [r'"%BURN%" probe >COM1 2>&1', r'if errorlevel 1 goto burnfail']
        else:
            lines += [r'set /a BRWAIT=0', ':burnmount',
                      r'if exist %BRDRIVE%\ALPHA.BIN goto burncompare',
                      r'if %BRWAIT% GEQ 30 goto burnfail',
                      r'ping -n 3 127.0.0.1 >NUL', r'set /a BRWAIT+=1', 'goto burnmount',
                      ':burncompare']
            for name in FILES:
                lines += [f'fc /b "%XC%:\\BURNDATA\\{name}" "%BRDRIVE%\\{name}" >"%XL%\\BRFC.TXT" 2>&1',
                          r'if errorlevel 1 goto burnfail',
                          f'>COM1 echo BR file-verify PASS {name}']
        lines += ['>COM1 echo E0 EXIT burner 0', 'goto burndone', ':burnfail',
                  '>COM1 echo E0 EXIT burner 1', ':burndone']
    lines += [r'echo x>%XL%\P3.ON', 'goto burnend', ':burnnotready',
              '>COM1 echo E0 CHECK writer-ready FAIL PnP did not settle in 300 s', ':burnend']
    return "\n".join(lines) + "\n"


def sibling_batch(direct, disk_assign):
    # Wait up to sixty five-second polls. Give DiskPart time to finish mounting
    # the partition before retrying a failed assignment.
    return [
        "set /a BRSIBWAIT=0, BRASSIGNAT=0",
        'set "BRSIBSTART="',
        ":burnsibling",
        r'"%BURN%" sibling-ready %BRSIBSTART% >"%XL%\BRSIB.TXT" 2>&1',
        "if errorlevel 2 goto burnsiblingtimeout",
        "if not errorlevel 1 goto burnsiblingready",
        "if %BRSIBWAIT% GEQ 60 goto burnsiblingtimeout",
        r'''if not defined BRSIBSTART for /f "tokens=2 delims==" %%t in ('findstr /b /c:"BR sibling-start=" "%XL%\BRSIB.TXT"') do set "BRSIBSTART=%%t"''',
        "if %BRSIBWAIT% GEQ %BRASSIGNAT% call :burnassign",
        "ping -n 6 127.0.0.1 >NUL 2>&1",
        "set /a BRSIBWAIT+=1",
        "goto burnsibling",
        ":burnsiblingtimeout",
        r'call :send sibling-readiness "%XL%\BRSIB.TXT"',
        ">COM1 echo " + SIBLING_FAILURE + "readable TESTDATA.BIN on writer LUN 1 unavailable in 300 s",
        ">COM1 echo E0 EXIT burner 1",
        "goto burndone",
        ":burnsiblingready",
        '"%BURN%" ' + direct + " >COM1 2>&1",
        ">COM1 echo E0 EXIT burner %ERRORLEVEL%",
        "goto burndone",
        ":burnassign",
        r'if not exist "%SystemRoot%\system32\diskpart.exe" goto :eof',
        r'if exist S:\NUL goto :eof',
        'set "XDISK="',
        r'''for /f "tokens=2 delims==" %%d in ('findstr /b /c:"BR sibling-disk=" "%XL%\BRSIB.TXT"') do set "XDISK=%%d"''',
        "if not defined XDISK goto :eof",
        "set /a BRASSIGNAT=BRSIBWAIT+4",
        *disk_assign.splitlines(),
        "goto :eof",
        ":burndone",
    ]


def paths(folder):
    return Path(folder) / "writer.log", Path(folder) / "disc.raw", Path(folder) / "disc.state"


def prepare(folder):
    _, disc, _ = paths(folder)
    with disc.open("xb") as image:
        image.truncate(BLOCKS * 2048)


def capture_path(folder, boot):
    return Path(folder) / f"writer-{boot}.pcap"


def devices(folder, leg, sibling, boot, *, fail_before=False):
    log, disc, state = paths(folder)

    def escaped(path):
        return str(path).replace(",", ",,")

    settings = {"profile": "cdr", "media": "blank"}
    settings.update(item.split("=", 1) for item in LEGS[leg][1:])
    if fail_before and leg == BLOCKED_SIBLING_LEG:
        settings["blank-ms"] = CONTROL_BLANK_MS
    opts = ",".join(f"{key}={value}" for key, value in settings.items())
    capture = capture_path(folder, boot)
    args = ["-device", "usb-uas,id=stdev,bus=xh.0,port=1,pcap=" + escaped(capture),
            "-drive", "if=none,id=disc,format=raw,file=" + escaped(disc),
            "-device", "scsi-mmcw,bus=stdev.0,scsi-id=0,lun=0,drive=disc," + opts +
            ",log=" + escaped(log) + ",state-file=" + escaped(state)]
    if leg in SIBLING_LEGS:
        args += ["-drive", "if=none,id=sibling,format=qcow2,file=" + escaped(sibling),
                 "-device", "scsi-hd,bus=stdev.0,scsi-id=0,lun=1,drive=sibling,serial=RDCBURNSIB"]
    return args


def accelerator(system):
    # The native Windows 2000 IDE profile boots under TCG. Its WHPX starts
    # failed in rdc-usb-windows's docs/testing/whpx-boot-times.md.
    return "tcg" if system == "2000" else "whpx"


def firmware(args, bios, system):
    """Use the guest's accelerator without a fallback."""
    args = list(args)
    while "-accel" in args:
        i = args.index("-accel")
        del args[i:i + 2]
    return ["-L", str(bios), "-accel", accelerator(system)] + args


def dry_plan(reading, leg_text):
    """Print the boots' QEMU command lines and the guest's E0LEG.CMD without
    making a file or starting a process (the reading's prepare is not run)."""
    reading.disk = str(Path(reading.dir) / "disk.qcow2")
    reading.medium = str(Path(reading.dir) / "medium")
    setup = (f"installs the RDC xHCI package from {reading.a.winpkg} and"
             if reading.a.winpkg else "uses the inbox EHCI driver and installs")
    control = ""
    if reading.a.fail_before:
        reason = ("the shipped driver blocks LUN 1 during a 100 s BLANK"
                  if reading.a.leg == BLOCKED_SIBLING_LEG else "the shipped driver's 120 s SPTI ceiling")
        control = f", fail-before control ({reason})"
    print(f"Dry run, nothing started. Plan: overlay of {reading.a.base}; setup start; "
          f"phase 1 {setup} rdcuas from "
          f"{reading.a.pkg}; phase 2 is a cold start with the writer on usb-uas; leg {reading.a.leg}{control}")
    for tag in ("setup", "b1", "b2"):
        args = reading.qemu_args(tag)
        if tag == "b2":
            # From b2 on the case's cold devices follow the install.
            args += devices(reading.dir, reading.a.leg, Path(reading.dir) / "stick.qcow2", tag,
                            fail_before=reading.a.fail_before)
        print(tag, subprocess.list2cmdline([reading.qemu] + args))
    print("E0LEG.CMD:")
    print(leg_text, end="")


def guest_hashes(log):
    return {path.rsplit("\\", 1)[-1].lower(): digest for digest, path in
            re.findall(r"(?m)^BR sha256=([0-9a-f]{64}) path=(\S+)", log)}


def read(path):
    try:
        return Path(path).read_text(encoding="ascii", errors="replace")
    except FileNotFoundError:
        return ""


def guest_reading(folder, boots):
    """Select the first boot that ran the probe, or the phase's readiness evidence."""
    phase = (None, [], {})
    for boot in boots:
        com, logs = [], {}
        name, block = None, []
        for line in read(Path(folder) / f"serial-{boot}.log").splitlines():
            line = line.replace("\x00", "")
            if line.startswith("E0 LOG-BEGIN "):
                name, block = line.split(" ", 2)[2].strip(), []
            elif name is not None:
                if line == "E0 LOG-END " + name:
                    logs[name] = "\n".join(block)
                    name = None
                else:
                    block.append(line)
            elif line.startswith(("E0 ", "BR ", "IM ")):
                com.append(line)
        if PROBE_BEGIN in com or any(line.startswith(("BR drive=", "E0 EXIT burner ")) for line in com):
            return boot, com, logs
        if phase[0] is None and "E0 PHASE 2 uasburn" in com:
            phase = boot, com, logs
    return phase


def qemu_crashes(folder, boots):
    folder = Path(folder)
    exits = dict(re.findall(r"(?m)\bboot (\w+) ended \(exit (-?\d+)\)", read(folder / "host.log")))
    crashes = []
    for boot in boots:
        code = exits.get(boot)
        assertion = next((line.strip() for line in read(folder / f"qemu-{boot}.err").splitlines()
                          if "assertion failed" in line.lower()), "")
        if assertion or (code is not None and (int(code) & 0xffffffff) == 3221226505):
            detail = f"QEMU crashed on {boot}"
            if code is not None:
                detail += f" (exit {code})"
            if assertion:
                detail += ": " + assertion
            crashes.append(detail)
    return crashes


def fields(line):
    out = {}
    for key, value in re.findall(r"([a-z_]+)=([^\s]+)", line):
        try:
            out[key] = int(value, 16 if value.startswith("0x") else 10)
        except ValueError:
            out[key] = value
    return out


def model_events(log):
    events = []
    for line in log.splitlines():
        m = re.match(r"ms=\d+ ([a-z-]+) ", line)
        if m:
            events.append(dict(fields(line), event=m[1]))
    return events


def wire_requests(path):
    """Read the command and status pipes from the model's USB capture."""
    requests = []
    pending = {}
    aborts = {}
    try:
        with open(path, "rb") as capture:
            header = capture.read(24)
            order = {b"\xd4\xc3\xb2\xa1": "<", b"\xa1\xb2\xc3\xd4": ">"}.get(header[:4])
            if len(header) != 24 or not order or struct.unpack_from(order + "I", header, 20)[0] != 220:
                raise ValueError("expected a USB Linux mmapped capture")
            while True:
                record = capture.read(16)
                # A crash can leave the last USB record only partly written.
                if len(record) < 16:
                    return requests
                sec, usec, size, _ = struct.unpack(order + "4I", record)
                if not 64 <= size <= 65536:
                    raise ValueError("invalid capture record size")
                packet = capture.read(size)
                if len(packet) != size:
                    return requests
                event, transfer, endpoint, dev = packet[8:12]
                iu = packet[64:]
                if transfer != 3 or len(iu) < 4:
                    continue
                tag = int.from_bytes(iu[2:4], "big")
                key = (dev, tag)
                ms = sec * 1000 + usec // 1000
                # UAS command, task management and sense IUs (sections 7.2-7.4).
                if event == ord("S") and endpoint == 1 and len(iu) >= 16:
                    aborts.pop(key, None)
                    if iu[0] == 1 and len(iu) >= 32 and iu[8] == 0:
                        row = dict(dev=dev, tag=tag, lun=iu[9], start=ms, start_record=capture.tell(), cdb=iu[16:32])
                        if key in pending:
                            pending[key]["superseded"] = True
                        pending[key] = row
                        requests.append(row)
                    elif iu[0] == 5 and iu[4] == 1:
                        target_key = (dev, int.from_bytes(iu[6:8], "big"))
                        target = pending.get(target_key)
                        if target is not None and iu[8:16] == bytes((0, target["lun"])) + bytes(6):
                            target.update(abort=ms, abort_record=capture.tell())
                            aborts[key] = target_key, target
                elif (event == ord("C") and endpoint == 0x82 and
                      struct.unpack_from(order + "i", packet, 28)[0] == 0):
                    if iu[0] == 3 and len(iu) >= 16 and key in pending:
                        pending.pop(key).update(end=ms, end_record=capture.tell(), status=iu[6])
                    elif iu[0] == 4 and len(iu) >= 8 and key in aborts:
                        target_key, target = aborts.pop(key)
                        # A response must not retire a later request with the same tag.
                        if iu[7] in (0x00, 0x08) and pending.get(target_key) is target:
                            pending.pop(target_key)
                            target.update(aborted=ms, aborted_record=capture.tell())
    except (OSError, ValueError, struct.error):
        return []


def operation_pairs(events, opcode, immed, duration):
    """Pair each delayed operation with its own terminal model event."""
    start = None
    pairs = []
    for event in events:
        if event["event"] == "busy-start":
            start = event
        elif event["event"] in ("busy-end", "busy-abort") and start is not None:
            keys = ("opcode", "immed", "duration_ms", "lun", "lba", "len")
            if (all(k in event and event[k] == start.get(k) for k in keys) and
                    (event["opcode"], event["immed"], event["duration_ms"], event["lun"]) ==
                    (opcode, immed, duration, 0)):
                pairs.append((start, event))
            start = None
    return pairs


def cdb_mode(cdb):
    opcode = cdb[0]
    mask = {0x35: 2, 0x5b: 1, 0xa1: 0x10}.get(opcode, 0)
    function = (cdb[2] if opcode == 0x5b else cdb[1] if opcode == 0xa1 else 0) & 7
    return opcode, bool(cdb[1] & mask), function


def scripted_window(commands, positions, wire, matching):
    """Bound the delayed requests by neighboring commands from the burner.

    The serial transcript and PCAP have different clocks. Use a successful
    scripted command on each side when present. In particular, the scripted
    FLUSH precedes the CLOSEs and readback, while the shutdown FLUSH follows.
    """
    def landmark(command):
        return command.get("opcode"), command.get("immed"), command.get("function")

    def good(command):
        return command.get("ioctl") == 1 and command.get("scsi") == 0

    opcode = matching[0]["cdb"][0]
    before = next((landmark(c) for c in reversed(commands[:positions[0]])
                   if good(c) and isinstance(c.get("opcode"), int) and c["opcode"] != opcode), None)
    first = next((r["end"] for r in wire if r.get("status") == 0 and not r.get("superseded") and
                  cdb_mode(r["cdb"]) == before), None)
    begin = sum(first is not None and r["start"] < first for r in matching)
    after = next((landmark(c) for c in reversed(commands[positions[-1] + 1:])
                  if good(c) and isinstance(c.get("opcode"), int) and c["opcode"] != opcode), None)
    last = begin + len(positions) - 1
    if last >= len(matching):
        return begin, len(matching)
    request = matching[last]
    terminal = request.get("end", request.get("aborted", request.get("abort")))
    end = next((r["end"] for r in wire if terminal is not None and r["start"] >= terminal and
                r.get("status") == 0 and not r.get("superseded") and cdb_mode(r["cdb"]) == after), None)
    return begin, sum(end is None or r["start"] <= end for r in matching)


def blank_reset(blank, trace):
    """Look for a USB reset between the matched BLANK dispatch and retirement."""
    dev, tag = blank["dev"], blank["tag"]
    command = f"usb_uas_command dev {dev}, tag 0x{tag:x}, lun 0,"
    parsed = re.compile(rf"scsi_req_parsed target 0 lun 0 tag {tag} command 161\b")
    retired = (f"usb_uas_scsi_complete dev {dev}, tag 0x{tag:x},",
               f"usb_uas_command dev {dev}, tag 0x{tag:x},")
    pending = dispatched = False
    for line in trace.splitlines():
        if dispatched and line.startswith(retired):
            return False
        if dispatched and line == f"usb_uas_reset dev {dev}":
            return True
        if line.startswith(command):
            pending = True
        elif parsed.match(line):
            dispatched = pending
    return False


def sibling_block(samples, optical, wire, held_blank, ev, trace, guest_elapsed):
    """Return the observed writer outcome and whether the sibling proves a block."""
    if (not optical or not isinstance(optical.get("start"), int) or
            not isinstance(optical.get("ms"), int) or optical["ms"] <= 0 or
            any(not isinstance(s.get("start"), int) or not isinstance(s.get("ms"), int) or
                s["ms"] < 0 or s.get("ok") not in (0, 1) for s in samples)):
        return "", False, "missing or malformed guest clock evidence"

    # The loop can enter just before BLANK. GetTickCount wraps at 32 bits.
    starts = [(s["start"] - optical["start"] + (1 << 31)) % (1 << 32) - (1 << 31) for s in samples]
    finishes = [start + s["ms"] for start, s in zip(starts, samples)]
    guest_end = optical["ms"]
    during = [s for s, end in zip(samples, finishes) if 0 <= end <= guest_end]
    guest_good = sum(s["ok"] == 1 for s in during)
    siblings = [r for r in wire if r["lun"] == 1 and "end_record" in r]

    if held_blank:
        blank = held_blank[0]
        inside = [r for r in siblings if r["dev"] == blank["dev"] and
                  blank["start_record"] < r["end_record"] < blank["end_record"]]
        after = [r for r in siblings if r["dev"] == blank["dev"] and r["end_record"] > blank["end_record"]]
        first_after = min(after, key=lambda r: r["end_record"], default={})
        held = (bool(samples) and starts[0] < guest_end < min(finishes) and
                all(s["ok"] == 1 for s in samples))
        return "HELD", held and not inside and first_after.get("status") == 0, (
            "%d guest loops and %d captured LUN 1 completions during BLANK, "
            "guest work held through BLANK: %s, first later wire completion GOOD: %s" %
            (len(during), len(inside), held, first_after.get("status") == 0))

    requests = [r for r in wire if r["lun"] == 0 and cdb_mode(r["cdb"])[:2] == (0xa1, False)]
    model = [e for e in ev if e["event"] in ("busy-start", "busy-end", "busy-abort") and
             (e.get("opcode"), e.get("immed"), e.get("lun")) == (0xa1, 0, 0)]
    if (len(requests) != 1 or cdb_mode(requests[0]["cdb"])[2] != 1 or
            (optical.get("opcode"), optical.get("immed"), optical.get("function"),
             optical.get("timeout"), optical.get("spti")) != (0xa1, 0, 1, 480, "direct") or
            not model or model[0]["event"] != "busy-start" or len(model) > 2 or
            any(e.get("duration_ms") != CONTROL_BLANK_MS for e in model)):
        return "", False, "missing matched 100 s synchronous BLANK"

    blank = requests[0]
    guest_failed = optical.get("ioctl") == 0 or (optical.get("ioctl") == 1 and optical.get("scsi") not in (None, 0))
    pairs = operation_pairs(model, 0xa1, 0, CONTROL_BLANK_MS)
    if len(model) == 2 and not pairs:
        return "", False, "unmatched model terminal event"
    model_abort = bool(pairs and model[1]["event"] == "busy-abort" and model[1].get("status") == -1 and
                       0 < model[1].get("elapsed_ms", -1) < CONTROL_BLANK_MS)
    failed_status = "status" in blank and blank["status"] != 0
    if not (model_abort or failed_status or (guest_failed and "status" not in blank)):
        return "", False, "no evidence that recovery interrupted BLANK"

    # Use a captured terminal where available. A device reset has no PCAP
    # record. Its capture is the ordered QEMU trace, corroborated by the
    # aborted model interval or the failed command's handback.
    wire_start = blank["start"]
    wire_end = blank.get("end", blank.get("aborted"))
    end_record = blank.get("end_record", blank.get("aborted_record"))
    model_ms = model[1]["ms"] - model[0]["ms"] if model_abort else None
    abort = blank.get("abort")
    tagged = (abort is not None and 0 <= abort - wire_start < CONTROL_BLANK_MS and
              (end_record is None or blank["abort_record"] < end_record) and
              (model_ms is None or abs(abort - wire_start - model_ms) <= 5000))
    reset = blank_reset(blank, trace)
    if not model_abort and not failed_status and not (tagged or reset and not pairs):
        return "", False, "missing capture or model evidence of failed handback"
    reference = (model_ms if model_ms is not None else
                 wire_end - wire_start if wire_end is not None else
                 abort - wire_start if tagged else guest_end)
    if not (tagged or reset) or not 0 < reference < CONTROL_BLANK_MS or not guest_elapsed(guest_end, reference):
        return "", False, "no tagged abort or device reset during the matched BLANK"
    if wire_end is None:
        wire_end = wire_start + reference
    wire_good = sum(r["dev"] == blank["dev"] and r.get("status") == 0 and
                    blank["start_record"] < r["end_record"] and
                    (r["end_record"] < end_record if end_record is not None else r["end"] <= wire_end)
                    for r in siblings)
    errors = len(during) - guest_good
    return "DISTURBED", errors > 0 and not guest_good and not wire_good, (
        "%d guest loop errors, %d GOOD guest loops and %d GOOD wire completions during BLANK, "
        "tagged abort: %s, device reset: %s, model abort: %s" %
        (errors, guest_good, wire_good, tagged, reset, model_abort))


def evaluate(leg, baseline, guest, log, state, cut, trace, wire=(), *, system=None):
    """Every result uses independent observations from the guest and writer."""
    blocked_sibling = baseline and leg == BLOCKED_SIBLING_LEG
    high_speed = leg in HS_LEGS
    leg = HS_LEGS.get(leg, leg)
    ev = model_events(log)
    begin = next((i for i, line in enumerate(guest) if line == PROBE_BEGIN), len(guest))
    end = next((i for i in range(begin + 1, len(guest)) if guest[i].startswith(PROBE_EXIT)), len(guest))
    probe = guest[begin + 1:end]
    commands = [fields(x) for x in probe if x.startswith("BR cmd=")]
    checks = []

    def check(name, answer, detail):
        checks.append(("4.12-R", name, bool(answer), detail))

    if high_speed:
        # QEMU traces the device and port capabilities separately.  The
        # only common speed for this UAS HBA on EHCI root port 1 is high.
        port = re.search(r"usb_port_attach bus \d+, port 1, devspeed (?:high|high\+super), portspeed high[ \t]*$",
                         trace, re.M)
        hba = re.search(r"usb_ehci_port_attach attach port #0, owner ehci, device USB Attached SCSI HBA[ \t]*$",
                        trace, re.M)
        streams = re.findall(r"\bstreamid [1-9]\d*\b", trace)
        check("high-speed-streamless", port and hba and not streams,
              "EHCI UAS attach: %s; High Speed port: %s; nonzero stream events: %d" %
              (bool(hba), bool(port), len(streams)))

    def completed(op, immed, duration, count=1):
        pairs = operation_pairs(ev, op, immed, duration)
        return sum(end["event"] == "busy-end" and end.get("status") == 0 and
                   end.get("elapsed_ms", -1) >= duration and end["ms"] - start["ms"] >= duration - 5000
                   for start, end in pairs) >= count

    def guest_elapsed(guest_ms, reference_ms):
        # TCG readings can lag by a third. For short operations allow 5 s
        # of submission/handback overhead. Wire and model bounds are independent.
        return (guest_ms >= 0 and
                abs(guest_ms - reference_ms) <= max(5000, reference_ms * 35 // 100))

    def done(start, end, duration):
        return (end["event"] == "busy-end" and end.get("status") == 0 and
                end.get("elapsed_ms", -1) >= duration and end["ms"] - start["ms"] >= duration - 5000)

    def match(specs, opcode, immed, duration, sec, low, high, form="direct", outcome="good"):
        """Join ordered guest, wire and model rows for one delayed opcode/mode.
        Each scripted opcode/mode has a fixed sequence and one request at a time."""
        names = {name for name, _ in specs}
        positions = [i for i, c in enumerate(commands) if c["cmd"] in names]
        lun = [r for r in wire if r["lun"] == 0]
        matching = [r for r in lun if cdb_mode(r["cdb"])[:2] == (opcode, immed)]
        if len(positions) != len(specs) or not matching:
            return []
        guest_rows = [commands[i] for i in positions]
        first, last = scripted_window(commands, positions, lun, matching)
        wire_rows = matching[first:last]
        events = ev
        if first or last < len(matching):
            # Count busy-starts too, since teardown can end the capture with
            # a FLUSH still pending. Keep the corresponding model interval.
            starts = [i for i, e in enumerate(ev) if e["event"] == "busy-start" and
                      (e.get("opcode"), e.get("immed"), e.get("lun")) == (opcode, immed, 0)]
            if len(starts) != len(matching):
                return []
            events = ev[starts[first] if first < len(starts) else len(ev):
                        starts[last] if last < len(starts) else len(ev)]
        pairs = operation_pairs(events, opcode, immed, duration)
        if not len(specs) == len(guest_rows) == len(wire_rows) == len(pairs):
            return []
        # An abort or a completed operation can appear only once per start.
        terminals = [e for e in events if e["event"] in ("busy-end", "busy-abort") and
                     (e.get("opcode"), e.get("immed"), e.get("duration_ms"), e.get("lun")) ==
                     (opcode, immed, duration, 0)]
        if len(terminals) != len(pairs):
            return []
        good = outcome == "good"
        for (name, function), c, r, (start, end) in zip(specs, guest_rows, wire_rows, pairs):
            cdb = r["cdb"]
            actual = cdb_mode(cdb)[2]
            if (c["cmd"] != name or c.get("opcode") != opcode or c.get("immed") != immed or
                    c.get("function") != function or actual != function or
                    c.get("timeout") != sec or c.get("spti") != form or
                    ((c.get("ioctl") == 1 and c.get("scsi") == 0) != good) or r.get("superseded")):
                return []
            if opcode == 0x5b and int.from_bytes(cdb[4:6], "big") != start["lba"]:
                return []
            if good:
                if r.get("status") != 0 or not done(start, end, duration):
                    return []
                if blocked_sibling and end["elapsed_ms"] > duration + 5000:
                    return []
                wire_ms = r["end"] - r["start"]
                if not low <= wire_ms <= high:
                    return []
                model_ms = end["ms"] - start["ms"]
                if not immed and abs(wire_ms - model_ms) > 5000:
                    return []
                if not guest_elapsed(c.get("ms", -1), wire_ms):
                    return []
            else:
                model_ms = end["ms"] - start["ms"]
                if (end["event"] != "busy-abort" or end.get("status") != -1 or
                        not low - 5000 <= model_ms <= high + 10000 or
                        not low - 5000 <= end.get("elapsed_ms", -6000) <= high + 10000 or
                        not guest_elapsed(c.get("ms", -1), model_ms) or "end" in r):
                    return []
                if outcome == "timeout" and (c.get("ioctl") != 0 or c.get("error") not in (121, 1460)):
                    return []
                if outcome in ("timeout", "cancel") and (
                        abs(r.get("abort", r["start"] - 100000) - r["start"] - model_ms) > 5000):
                    return []
        return wire_rows

    def has(prefix):
        return any(line.startswith(prefix) for line in guest)

    def progressed(name, sense):
        within = False
        progress = set()
        for line in probe:
            if line.startswith("BR cmd="):
                cmd = fields(line)
                if cmd["cmd"] == name:
                    within = True
                elif within and cmd["cmd"] not in ("tur", "request-sense"):
                    break
                elif within and cmd["cmd"] == "tur" and cmd.get("ioctl") == 1 and cmd.get("scsi") == 0:
                    return len(progress) >= 2 and max(progress) > 0
            elif within and line.startswith("BR poll sense=" + sense + " "):
                value = fields(line).get("progress")
                if isinstance(value, int):
                    progress.add(value)
        return False

    last_disc = next((x for x in reversed(guest) if x.startswith("BR disc state=")), "")
    empty = (last_disc.startswith("BR disc state=0 ") and re.search(r"(?m)^nwa=0$", state) and
             re.search(r"(?m)^sessions=0$", state))
    unsupported = [e for e in ev if e["event"] == "command-unsupported"]
    # Record 0083, section 7: an unsupported command on the exercised path is
    # resolved in the model before a leg counts as a writer reading.
    check("writer-log", bool(ev) and not unsupported,
          "%d writer events, unsupported opcodes %s" % (
              len(ev), sorted({"0x%02x" % e.get("opcode", -1) for e in unsupported}) or "none"))
    check("drive-letter", has("BR drive=") and has("BR address ") and has("BR capabilities max=") and
          has("BR adapter max=") and has("BR port-match="), "optical identity, address and property reports")
    readiness_failure = next((line for line in guest
                              if line.startswith(("E0 CHECK writer-ready FAIL ", SIBLING_FAILURE))), "")
    discovery_failure = next((line for line in probe if line.startswith(DISCOVERY_FAILURE)), "")
    if discovery_failure:
        last_attempt = max((i for i, line in enumerate(probe) if line.startswith("IM discovery attempt=")),
                           default=0)
        diagnostics = [line for line in probe[last_attempt:] if line.startswith(
            ("IM service ", "IM discovery attempt=", "IM drive-map ", "IM create ", "IM open ",
             "IM joliet ", "IM enum ", "IM recorder ", "IM recorders ", "IM select "))]
        readiness_failure = " | ".join([discovery_failure] + diagnostics)
    expect_timeout = baseline and not blocked_sibling
    def guest_exit(failed):
        check("guest-exit", ("E0 EXIT burner 1" if failed else "E0 EXIT burner 0") in guest and
              ("BR FAIL" if failed else "BR PASS") in guest, readiness_failure or "guest exit and probe result")

    if not blocked_sibling:
        guest_exit(expect_timeout)
    form = "buffered" if leg == "spti-close-buffered" else "direct"
    closes = (("close-track", 1), ("close-session", 2))
    if expect_timeout:
        delay = CLAMP_LEGS.get(leg)
        terminal = any(e["event"] == "busy-end" and e.get("opcode") == 0x5b for e in ev)
        check("clamp", delay and not terminal and
              match(closes[:1], 0x5b, 0, delay, 480, 105000, 145000, form, "timeout"),
              "480 s caller budget, timeout near 120 s and tagged abort of the pending 300 s CLOSE")
        return checks
    close_wire = []
    if leg in CLAMP_LEGS or leg == "sibling-lun":
        delay = CLAMP_LEGS.get(leg, 200000)
        close_wire = match(closes, 0x5b, 0, delay, 480, delay - 5000, 480000, form)
        check("close", close_wire, "track and session finish after %d s on the wire and model, %s SPTI" %
              (delay // 1000, form))
    raw_260 = native_spti(system, leg)
    if leg == "spti-flush-long" or raw_260:
        sec = 260 if raw_260 else 480
        check("flush", match((("flush", 0),), 0x35, 0, 200000, sec, 195000, sec * 1000),
              "flush finishes on the wire and model with a %d s caller budget" % sec)
    if leg in ("spti-blank-long", "sibling-blank"):
        sec = 480 if leg == "sibling-blank" else 9600
        duration = CONTROL_BLANK_MS if blocked_sibling else 400000
        upper = duration + 5000 if blocked_sibling else sec * 1000
        blank_wire = match((("blank", 1),), 0xa1, 0, duration, sec, duration - 5000, upper)
        if not blocked_sibling:
            check("blank", blank_wire and empty,
                  "400 s minimal blank with empty media in the guest and saved model state")
    if leg == "spti-immed":
        for name, op, specs, sense in (("flush", 0x35, (("flush", 0),), "02/04/08"),
                                       ("close", 0x5b, closes, "02/04/07"),
                                       ("blank", 0xa1, (("blank", 1),), "02/04/07")):
            check("immed-" + name, match(specs, op, 1, 150000, 480, 0, 10000)
                  and all(progressed(n, sense) for n, _ in specs),
                  "prompt GOOD, advancing REQUEST SENSE progress, full model duration")
    if raw_260 or leg in CLAMP_LEGS or leg in ("spti-flush-long", "spti-immed", "sibling-lun"):
        writes = [e for e in ev if e["event"] == "write" and e.get("test") == 0 and e.get("lun") == 0]
        check("content", has("BR verify PASS mib=1 ") and sum(e.get("blocks", 0) for e in writes) == 512 and
              bool(re.search(r"(?m)^sessions=[1-9]\d*$", state)), "512 recorded blocks compare and a saved session")
    if leg == "cancel-mid-close":
        def evidence(label, stage=None):
            prefix = "BR " + label + " "
            rows = [fields(x) for x in probe if x.startswith(prefix)]
            rows = [row for row in rows if row.get("cmd", "close-track") == "close-track" and
                    (stage is None or row.get("stage") == stage)]
            return rows[0] if len(rows) == 1 else {}

        def since(first, last):
            start, end = first.get("tick"), last.get("tick")
            return (end - start) % (1 << 32) if isinstance(start, int) and isinstance(end, int) else -1

        entry = evidence("io-entry")
        wait_start = evidence("io-wait-start", "before-cancel")
        wait = evidence("io-wait", "before-cancel")
        completion = evidence("cancel")
        handback_995 = (completion.get("status") == 995 and
                        0 <= completion.get("completion_ms", -1) < 30000 and
                        any(c.get("cmd") == "close-track" and c.get("ioctl") == 0 and c.get("error") == 995
                            for c in commands))
        deadline = wait_start and wait.get("result") == 258 and wait.get("error") == 0
        setup = evidence("cancel-rig")
        reason = "cancel setup error=%s" % setup.get("setup_error") if setup else ""
        cancel_entry = evidence("cancel-entry")
        cancel_return = evidence("cancel-return")
        class_reading = system == "7" or (system is None and cancel_entry)
        normal = False
        if class_reading:
            io_return = evidence("io-return")
            api = "CancelSynchronousIo"
            offset = since(entry, cancel_entry)
            handback_ms = since(cancel_entry, io_return)
            cancel_ms = since(cancel_entry, cancel_return)
            if not reason:
                if not deadline or not cancel_entry or not cancel_return:
                    reason = "cancel deadline was not delivered"
                elif cancel_entry.get("api") != api or cancel_return.get("api") != api:
                    reason = "unexpected cancel API"
                elif not 9000 <= offset <= 15000:
                    reason = "cancel missed its deadline (call at %d ms from IOCTL entry)" % offset
                elif not io_return:
                    reason = "no synchronous IOCTL return"
                elif (cancel_return.get("ok"), cancel_return.get("error")) != (1, 0):
                    reason = "%s failed with error=%s" % (api, cancel_return.get("error"))
                elif io_return.get("ok") == 1 and io_return.get("error") == 0:
                    normal = True
                    if not (0 <= cancel_ms <= 480000 and 0 <= handback_ms <= 480000 and
                            handback_ms == completion.get("completion_ms") and
                            completion.get("status") == 0 and
                            any(c.get("cmd") == "close-track" and c.get("error") == 0 for c in commands)):
                        reason = "inconsistent successful IOCTL handback"
                elif (io_return.get("ok") != 0 or io_return.get("error") != 995 or
                      not handback_995 or handback_ms != completion.get("completion_ms") or
                      not 0 <= cancel_ms < 30000):
                    reason = "no bounded 995 handback"
            timing = ("IOCTL entry tick=%s return tick=%s ok=%s error=%s, "
                      "cancel entry tick=%s return tick=%s ok=%s error=%s, "
                      "cancel wait result=%s, completion_ms=%s" %
                      (entry.get("tick"), io_return.get("tick"), io_return.get("ok"), io_return.get("error"),
                       cancel_entry.get("tick"), cancel_return.get("tick"), cancel_return.get("ok"),
                       cancel_return.get("error"), wait.get("result"), completion.get("completion_ms")))
        else:
            submit = evidence("io-submit")
            call = evidence("cancel-call")
            handback_start = evidence("io-wait-start", "handback")
            handback = evidence("io-wait", "handback")
            api = call.get("api")
            offset = since(entry, call)
            if not reason:
                if submit.get("result") == "inline":
                    reason = "class SPTI IOCTL completed inline"
                elif not call or not deadline:
                    reason = "cancel deadline was not delivered"
                elif call.get("ok") != 1 or call.get("error") != 0:
                    reason = "%s failed with error=%s" % (api, call.get("error"))
                elif api != "CancelIo":
                    reason = "unexpected cancel API %s" % api
                elif not 9000 <= offset <= 15000:
                    reason = "cancel missed its deadline (call at %d ms from IOCTL entry)" % offset
                elif submit.get("result") != "pending" or submit.get("error") != 997:
                    reason = "IOCTL did not report a pending request"
                elif (not handback_995 or not handback_start or handback.get("result") != 0 or
                      handback.get("error") != 0):
                    reason = "no bounded 995 handback (status=%s, completion_ms=%s)" % (
                        completion.get("status"), completion.get("completion_ms"))
            timing = ("IOCTL entry=%s return=%s after %s ms, "
                      "cancel wait start=%s timeout=%s ms result=%s elapsed=%s ms, handback result=%s" %
                      (entry.get("tick"), submit.get("error"), submit.get("ms"),
                       wait_start.get("tick"), wait_start.get("timeout_ms"), wait.get("result"), wait.get("ms"),
                       handback.get("result")))
        if reason:
            check("cancel", False, "RIG - %s. %s" % (reason, timing))
        elif normal:
            closed = match(closes[:1], 0x5b, 0, 200000, 480, 195000, 210000)
            model_abort = any(e["event"] == "command-abort" and
                              (e.get("opcode"), e.get("lun"), e.get("immed"), e.get("duration_ms")) ==
                              (0x5b, 0, 0, 200000) for e in ev)
            if closed and "abort" not in closed[0] and not model_abort:
                check("cancel", True, "class path withholds user-mode cancel on Windows 7; section 5 cancel proof "
                      "comes from XP and 2000 guest legs and the host tests. " + timing)
            else:
                check("cancel", False, "normal handback requires a full GOOD CLOSE on the wire and model "
                      "with no tagged abort. " + timing)
        else:
            aborted = match(closes[:1], 0x5b, 0, 200000, 480, 9500, 40000, outcome="cancel")
            check("cancel", aborted and 5000 <= aborted[0]["abort"] - aborted[0]["start"] <= 20000,
                  "%s and bounded 995 handback, tagged ABORT TASK at the CLOSE deadline and model abort required%s"
                  % (api, ". Windows 7 class-path reading. " + timing if class_reading else ""))
    if leg == "unplug-mid-close":
        check("unplug", cut and cut.get("pulled") and has("BR unplug alive ") and
              match((("unplug-close", 1),), 0x5b, 0, 200000, 480, 0, 60000, outcome="unplug"),
              "QMP removal during CLOSE, model abort and bounded guest handback")
    if leg in SIBLING_LEGS:
        if leg == "sibling-blank":
            name, opcode, label, optical_wire = "blank", 0xa1, "BLANK", blank_wire
        else:
            name, opcode, label, optical_wire = "close-track", 0x5b, "CLOSE", close_wire
        samples = [fields(x) for x in guest if x.startswith("BR sibling ")]
        writer = next((fields(x) for x in guest if x.startswith("BR address ")), {})
        drive = next((fields(x) for x in guest if x.startswith("BR sibling-drive ")), {})
        # The loop's volume is LUN 1 on the writer's own port (path and target too).
        same = (drive.get("lun") == 1 and isinstance(writer.get("port"), int) and
                all(drive.get(k) == writer.get(k) for k in ("port", "path", "target")))
        optical = next((c for c in commands if c["cmd"] == name), None)
        if blocked_sibling:
            mode, blocked, detail = sibling_block(
                samples, optical, wire, optical_wire if empty else (), ev, trace, guest_elapsed)
            guest_exit(mode == "DISTURBED")
            check("blank", mode, mode or detail)
            check("sibling", same and blocked, "%s, volume %s, %s" %
                  (mode or "block unproven", drive or "not reported", detail))
            return checks
        overlap = [s for s in samples if optical and isinstance(optical.get("start"), int) and
                   isinstance(s.get("start"), int) and isinstance(s.get("ms"), int) and s["ms"] >= 0 and
                   (s["start"] - optical["start"]) % (1 << 32) + s["ms"] <= optical.get("ms", 0)]
        physical = [r for r in wire if optical_wire and r["lun"] == 1 and r["cdb"][0] in (0x2a, 0x8a) and
                    r.get("status") == 0 and
                    optical_wire[0]["start"] <= r["start"] <= r["end"] < optical_wire[0]["end"]]
        # The same device/tag can be reused. A trace command starts a new
        # lifetime; count only GOOD completions for the matching LUN.
        pending, traced, ready = {}, {}, set()
        optical_key = (optical_wire[0]["dev"], optical_wire[0]["tag"]) if optical_wire else None
        tracking = False
        optical_done = False
        for line in trace.splitlines():
            m = re.search(r"usb_uas_command dev (\d+), tag 0x([0-9a-f]+), lun (\d+)\b", line)
            if m:
                dev, tag, lun = m.groups()
                key = int(dev), int(tag, 16)
                pending[key] = int(lun)
                ready.discard(key)
            m = re.search(rf"scsi_req_parsed target 0 lun 0 tag (\d+) command {opcode}\b", line)
            if m and not tracking and optical_key and int(m[1]) == optical_key[1] and pending.get(optical_key) == 0:
                pending.clear()
                tracking = True
            if high_speed and tracking:
                m = re.search(r"usb_uas_write_ready dev (\d+), tag 0x([0-9a-f]+)\b", line)
                if m:
                    ready.add((int(m[1]), int(m[2], 16)))
                if re.search(r"usb_uas_reset dev %d\b" % optical_key[0], line):
                    break
            m = re.search(r"usb_uas_scsi_complete dev (\d+), tag 0x([0-9a-f]+), status 0x([0-9a-f]+)\b", line)
            if m:
                dev, tag, status = m.groups()
                key = int(dev), int(tag, 16)
                good = int(status, 16) == 0
                if tracking and key == optical_key:
                    optical_done = good
                    break
                if (pending.pop(key, None) == 1 and tracking and good and key[0] == optical_key[0] and
                        (not high_speed or key[1] == 3 and key in ready)):
                    traced[key] = traced.get(key, 0) + 1
        corroborated = 0
        for r in physical:
            key = r["dev"], r["tag"]
            if traced.get(key, 0):
                corroborated += 1
                traced[key] -= 1
        check("sibling", same and len(overlap) >= 3 and all(s.get("ok") == 1 for s in samples) and
              optical_done and corroborated >= 3 and (not high_speed or optical_key[1] in (1, 2)),
              "volume %s, %d guest loops and %d traced LUN 1 writes completed during %s" %
              (drive or "not reported", len(overlap), corroborated, label) +
              (" on sibling tag 3 with WRITE READY and no UAS reset" if high_speed else ""))
    if leg == "imapi2-erase":
        check("erase", has("IM erase PASS") and empty and any(completed(0xa1, i, 10000) for i in (0, 1)),
              "IMAPI2 erase and empty media; no caller-timeout credit")
    elif leg in WRITE_APP and not raw_260:
        check("filesystem", not discovery_failure and has("IM burn PASS") and all("BR file-verify PASS " + name in guest for name in FILES) and
              any(e["event"] == "write" and e.get("test") == 0 and e.get("blocks", 0) > 0 for e in ev) and
              bool(re.search(r"(?m)^sessions=[1-9]\d*$", state)),
              readiness_failure if discovery_failure else
              "two drive-letter compares and a recorded session, no caller-timeout credit")
        if leg == "native-writer-260":
            done = [i for i in (0, 1) if completed(0x35, i, 200000)]
            check("model-flush", bool(done),
                  "200 s model flush, IMMED %s; no caller-timeout credit" % (done or "none"))
    return checks
