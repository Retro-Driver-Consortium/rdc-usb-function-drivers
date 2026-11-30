"""Read-only Bulk-Only hardware cases for the WDM storage rig.

Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
"""
import re
import struct

import stochecks as sc

DEVICES = {
    "sdu3": (0x0781, 0x5408, "SanDisk U3 Titanium"),
    "sd32": (0x0781, 0x55AB, "SanDisk 3.2Gen1"),
    "vbd": (0x18A5, 0x0428, "Verbatim 4K BD RW"),
}
UNIT_TYPES = {"sdu3": (0,), "sd32": (0,), "vbd": (5,)}
HCD = {
    "xp": {"ehci": "rdcuehci", "uhci": "usbuhci", "ohci": "usbohci"},
    "2000": {"ehci": "rdcuehci", "uhci": "uhcd", "ohci": "openhci"},
}
PROGRAM = "RDCUMRO.EXE"
GUARD = b"msc: BOT read-only probe refused a command"
SPEED_REFUSAL = "speed mismatch trying to attach"

USBSTOR_VBS = r"""Set sh = CreateObject("WScript.Shell")
key = "HKLM\SYSTEM\CurrentControlSet\Services\USBSTOR\Start"
If WScript.Arguments.Count = 1 Then sh.RegWrite key, 4, "REG_DWORD"
If sh.RegRead(key) <> 4 Then WScript.Quit 1
"""

HCD_VBS = r"""Set sh = CreateObject("WScript.Shell")
name = WScript.Arguments(0)
key = "HKLM\SYSTEM\CurrentControlSet\Services\" & name & "\Enum\Count"
If sh.RegRead(key) < 1 Then WScript.Quit 1
Set wmi = GetObject("winmgmts:\\.\root\cimv2")
For Each drv In wmi.ExecQuery("SELECT Started FROM Win32_SystemDriver WHERE Name='" & name & "'")
    If drv.Started Then WScript.Quit 0
Next
WScript.Quit 1
"""

PROBE_NT = r"""if exist %SystemRoot%\inf\usbstor.inf goto fail
cscript //nologo %XC%:\E0STRO.VBS
if errorlevel 1 goto fail
>COM1 echo E0 CHECK real-usbstor PASS
cscript //nologo %XC%:\E0HCD.VBS {hcd}
if errorlevel 1 goto fail
>COM1 echo E0 CHECK real-hcd PASS {hcd}
echo E0 WANT plug realmsc>COM1
ping -n 61 127.0.0.1 >NUL 2>&1
"%XC%:\RDCUMRO.EXE" >%XL%\REALMSC.TXT 2>&1
call :send realmsc %XL%\REALMSC.TXT
call :snap st1
"""


def hardware_inf(text, devices):
    """Replace the test INF model rows with exact hardware IDs."""
    pattern = r"(?m)^(\[Models\][^\S\r\n]*\r?\n)(?:%Stor%=Stor,[^\r\n]*\r?\n)+"
    newline = "\r\n" if "\r\n" in text else "\n"
    rows = "".join(("%%Stor%%=Stor,USB\\VID_%04X&PID_%04X" % (DEVICES[d][:2])) + newline for d in devices)
    text, count = re.subn(pattern, lambda m: m[1] + rows, text)
    if count != 1:
        raise ValueError("storage test INF has no Models table")
    return text


def descriptor_interfaces(data):
    """Configuration and interface headers (USB 2.0 sections 9.6.3 and 9.6.5)."""
    if len(data) < 9 or data[:2] != b"\x09\x02":
        return None
    end = int.from_bytes(data[2:4], "little")
    if not 9 <= end <= len(data):
        return None
    pos, interfaces = 0, set()
    while pos < end:
        size = data[pos]
        if size < 2 or pos + size > end:
            return None
        if data[pos + 1] == 4:
            if size < 9:
                return None
            interfaces.add(tuple(data[pos + off] for off in (2, 3, 5, 6, 7)))
        pos += size
    return sorted(interfaces)


def capture_interfaces(path):
    """Whole configuration responses in the usb-host USB Linux mmapped capture."""
    found = {}
    with open(path, "rb") as f:
        header = f.read(24)
        if len(header) != 24:
            return None
        order = {b"\xd4\xc3\xb2\xa1": "<", b"\xa1\xb2\xc3\xd4": ">"}.get(header[:4])
        if not order or struct.unpack_from(order + "I", header, 20)[0] != 220:
            return None
        config = None
        while True:
            record = f.read(16)
            if len(record) < 16:
                break
            size = struct.unpack_from(order + "I", record, 8)[0]
            if not 64 <= size <= 65536:
                break
            packet = f.read(size)
            if len(packet) != size:
                break
            if packet[9:11] != b"\x02\x80":
                continue
            if packet[8] == ord("S"):
                setup = packet[40:48]
                config = setup[2] if setup[:2] == b"\x80\x06" and setup[3] == 2 else None
            elif packet[8] == ord("C") and config is not None:
                if struct.unpack_from(order + "i", packet, 28)[0] == 0:
                    interfaces = descriptor_interfaces(packet[64:])
                    if interfaces is not None:
                        found[config] = interfaces
                config = None
    return sorted(set(row for rows in found.values() for row in rows)) if found else None


def checks(system, controller, device, t):
    vid, pid, _ = DEVICES[device]
    want = UNIT_TYPES[device]
    host = t["host"]
    com = t["com"]
    job = "RO"
    rows = [sc.yes(job, name, sc.com_check(com, name), sc.com_line(com, name))
            for name in ("install-sys", "install-inf", "real-usbstor")]
    hcd = sc.com_line(com, "real-hcd")
    rows.append(sc.yes(job, "real-hcd", hcd == "E0 CHECK real-hcd PASS " + HCD[system][controller], hcd))
    refused = host.get("speed_refused")
    attached = host.get("real_attach")
    rows.append(sc.yes(job, "attach", bool(refused or attached),
                       refused or attached or host.get("real_attach_error") or "no device observed on the port"))
    if refused:
        return rows + [sc.item(job, "storage", "not_read", refused)]
    img = sc.image_lines(t["debugcon"])
    matches = [m for m in sc.msc_starts(img) if m.groups()[:2] == ("%04x" % vid, "%04x" % pid)]
    rows.append(sc.yes(job, "bot-luns", len(matches) == 1 and matches[0][5] == "50" and
                       int(matches[0][6]) == len(want), str([m[0] for m in matches])))
    tree = sc.device_rows(t["tree"].get("tree-st1", ""), "USB\\VID_%04X&PID_%04X" % (vid, pid))
    rows.append(sc.yes(job, "device-started", bool(tree) and all(map(sc.started, tree)), str(tree)))
    lines = sc.lines_of(t["logs"].get("realmsc"))
    units = [tuple(int(v, b) for v, b in zip(m.groups(), (10, 16)))
             for line in lines if (m := re.fullmatch(r"RO inquiry (\d+) ([0-9a-f]{2})", line))]
    rows.append(sc.yes(job, "inquiry", units == list(enumerate(want)), str(units)))
    report = "\n".join(lines)
    for lun, ptype in enumerate(want):
        cap = re.search(r"^RO capacity %d ([0-9a-f]{16}) (\d+)$" % lun, report, re.M)
        read = re.search(r"^RO read %d ([12]) (\d+)$" % lun, report, re.M)
        toc = re.search(r"^RO toc %d (\d+) (\d+) (\d+)$" % lun, report, re.M)
        name = "lun%d" % lun
        if ptype == 5 and not (cap or read or toc) and "RO no-medium %d" % lun in lines and (lun, ptype) in units:
            rows.append(sc.yes(job, name + "-no-medium", True, "NOT READY / MEDIUM NOT PRESENT"))
            continue
        last, size = (int(cap[1], 16), int(cap[2])) if cap else (0, 0)
        blocks = 2 if last else 1
        rows.append(sc.yes(job, name + "-capacity", size > 0, cap[0] if cap else "no capacity response"))
        rows.append(sc.yes(job, name + "-read", bool(size and read and
                           (int(read[1]), int(read[2])) == (blocks, blocks * size)),
                           read[0] if read else "no complete block read"))
        if ptype == 5:
            rows.append(sc.yes(job, name + "-toc", bool(toc and 4 <= int(toc[3]) <= 64),
                               toc[0] if toc else "no TOC response"))
    if device == "sd32":
        interfaces = host.get("interfaces")
        uas = [row for row in interfaces or [] if list(row[2:]) == [8, 6, 98]]
        rows.append(sc.yes(job, "uas-descriptor", bool(interfaces),
                           ("UAS interface/alternate %s" % uas if uas else "no UAS interface in captured configuration")
                           if interfaces else "no complete configuration response captured"))
    rows.append(sc.item(job, "drive-letters", "not_read",
                        "NT 5 virtual SCSI port has no Plug and Play disk or CD children"))
    return rows
