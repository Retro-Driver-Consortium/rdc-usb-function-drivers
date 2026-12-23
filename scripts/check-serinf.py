# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
#
# check-serinf.py - the serial installation files against their sources:
# src/class/serial/rdcuser9.inf (Windows 98 first edition, Second Edition and
# ME), rdcuser2.inf (Windows 2000 and XP x86 bridges, and XP x64 and 7 x64
# amd64 ones) and rdcuserc.inf (the NT Ports child), design records 0013
# and 0038. The 9x models come from boardids.txt, the Uno and Pico, and
# the module tables. The NT sections, undecorated, NTx86 and NTamd64
# (record 0038, section 13), hold the manual and MosChip-family bridge
# models in the MultiPortSerial INF and the child model in the Ports INF,
# and both name the 64-bit catalog rdcuser.cat alone.
# rdcucdc.inf's [Models] holds the single-function
# boards whole and a composite board's CDC function by &MI_00 where its
# descriptors fix that function at interface 0; the arduino-esp32 composite
# boards, whose descriptors compose the interfaces at run time, are listed
# by neither. rdcucdcm.inf holds the composite boards whole in the
# undecorated [Models] its [Manufacturer] line names first, Windows 2000's
# alone, the NTx86.5.1 and NTamd64 decorations that follow naming empty
# sections (record 0011, section 1.1; task 0.11). Every section each INF
# names exists, no id repeats, every %key% is in [Strings], the settings'
# lines carry the defaults the sources give, and both files are ASCII with
# CRLF.
#
#   python scripts/check-serinf.py [--root <tree>] [--selftest]
#
# --root reads a copy of the tree (the altered copies' runs), including its
# board list if supplied. Otherwise the board list comes from Git history.
# --selftest runs the %key% reading and the split's cases and stops.
#
# Exit 0 when all three files pass; 1 otherwise.
import argparse
import os
import re
import sys

sys.dont_write_bytecode = True
from arrival.candidate_history import candidate_bytes

CLASS_GUID = "{4D36E978-E325-11CE-BFC1-08002BE10318}"
MULTIPORT_GUID = "{50906CB8-BA12-11D1-BF5D-0000F805F530}"
PORT_ID = r"RDCUSER\PORT"
MODULES = ("ftdi/rdcusrft.c", "pl2303/rdcusrpl.c", "cp210x/rdcusrcp.c", "ch34x/rdcusrcx.c",
           "mct_u232/rdcusrmt.c", "belkin_sa/rdcusrbs.c", "ark3116/rdcusrar.c", "oti6858/rdcusrot.c",
           "f81232/rdcusrfn.c", "moschip/rdcusrmc.c", "xr_serial/rdcusrxr.c")
# The accepted device IDs from design record 0013. The INF and module
# tables can both be edited, so compare them to an independent list.
BRIDGE_IDS = frozenset("USB\\VID_%s&PID_%s" % tuple(pair.split(":")) for pair in """
0403:6001 0403:6006 0403:6010 0403:6011 0403:6014 0403:6015 0403:6040
0403:6041 0403:6042 0403:6043 0403:6044 0403:6045 0403:6048 0403:8372
04BB:0A03 04E2:1400 04E2:1401 04E2:1402 04E2:1403 04E2:1410 04E2:1411
04E2:1412 04E2:1414 04E2:1420 04E2:1422 04E2:1424 050D:0103 050D:0109
050D:1203 0557:2008 0565:0001 056C:8007 05AD:0FBA 067B:2303 067B:2304
067B:23A3 067B:23B3 067B:23C3 067B:23D3 067B:23E3 067B:23F3 067B:AAA0
0711:0200 0711:0210 0711:0230 0731:0528 0921:1000 0921:1200 0EA0:6858
10C4:EA60 10C4:EA61 10C4:EA63 10C4:EA70 10C4:EA71 10C4:EA7A 10C4:EA7B
18EC:3118 1934:0706 6547:0232 9710:7715 9710:7720 9710:7820 9710:7840
9710:7843 0557:2011 0557:7820 110A:2210 1A86:5523 1A86:7522 1A86:7523
1A86:E523 2184:0057 4348:5523 9986:7523
""".split())
NT_BRIDGE_IDS = frozenset("USB\\VID_%s&PID_%s" % tuple(pair.split(":"))
                          for pair in "9710:7843 0557:2011 0557:7820 110A:2210".split())
MANUAL_ID = "RDCUSER\\MANUAL_SERIAL"
# The ACM subclass with each protocol an ACM port uses (00, 01 to 06, FE);
# no line without a protocol, which would reach RNDIS (02/02/FF).
CDC_CLASS = frozenset("USB\\CLASS_02&SUBCLASS_02&PROT_%02X" % p
                      for p in list(range(7)) + [0xFE])
UNO = ("USB\\VID_2341&PID_0043", "USB\\VID_2A03&PID_0043")
PICO = "USB\\VID_2E8A&PID_000A"
SETTINGS = (  # name, 9x bytes, NT dword
    ("rdcusbserialminport", "RdcUsbSerialMinPort", "03,00,00,00", "3"),
    ("rdcusbserialrxtransfers", "RdcUsbSerialRxTransfers", "08,00,00,00", "8"),
    ("rdcusbserialrxsize", "RdcUsbSerialRxSize", "00,10,00,00", "4096"),
)

fails = []


def check(cond, msg):
    if not cond:
        fails.append(msg)


def read(path):
    with open(path, "rb") as f:
        return f.read()


def sections(path):
    """[section] -> its stripped, non-comment, non-blank lines."""
    data = read(path)
    check(data.count(b"\r\n") == data.count(b"\n") == data.count(b"\r"),
          "%s: not CRLF" % path)
    check(all(b < 0x80 for b in data), "%s: not ASCII" % path)
    check(all(0x20 <= b < 0x7F or b in (9, 10, 13) for b in data),
          "%s: a control byte" % path)
    out, cur = {}, None
    for raw in data.decode("ascii", "replace").split("\r\n"):
        t = raw.strip()
        if not t or t.startswith(";"):
            continue
        m = re.match(r"^\[(.+)\]$", t)
        if m:
            cur = m.group(1)
            check(cur not in out, "%s: section [%s] twice" % (path, cur))
            out[cur] = []
        elif cur is not None:
            out[cur].append(t)
    return out


def value(sec, prefix):
    hit = [x for x in sec if x.upper().startswith(prefix.upper())]
    return hit[0] if len(hit) == 1 else None


def model_ids(sec, path, name, driver):
    """(key, id) of each model line, which must all use one driver key."""
    out = []
    for line in sec:
        m = re.match(r"^%(\w+)%\s*=\s*" + driver + r"\s*,\s*(.+)$", line)
        check(m is not None, "%s [%s]: unexpected line %s" % (path, name, line))
        if m:
            out.append((m.group(1), m.group(2).upper()))
    seen = set()
    for key, i in out:
        check(i not in seen, "%s [%s]: %s repeats" % (path, name, i))
        seen.add(i)
    return out


def strings_of(sec):
    out = {}
    for line in sec:
        k, sep, v = line.partition("=")
        check(sep == "=", "[Strings]: unexpected line %s" % line)
        check(k not in out, "[Strings]: %s twice" % k)
        out[k] = v
    return out


def classify_boards(lines):
    """boardids.txt's lines -> (single, composite, esp32) whole-id sets.

    single: a single-function CDC device. composite: an Arduino-sketch PID
    (CDC plus other functions). esp32: the composite boards whose source is
    arduino-esp32; their TinyUSB descriptors compose the interfaces at run
    time and do not fix the CDC function at interface 0, so this
    repository's INFs do not bind them by &MI_00.
    """
    single, composite, esp32 = set(), set(), set()
    for line in lines:
        m = re.match(r"^([0-9A-Fa-f]{4}):([0-9A-Fa-f]{4})\s+"
                     r"(single|composite)\s+(\S+)", line)
        if not m:
            continue
        i = "USB\\VID_%s&PID_%s" % (m.group(1).upper(), m.group(2).upper())
        if m.group(3) == "single":
            single.add(i)
        else:
            composite.add(i)
            if m.group(4) == "arduino-esp32":
                esp32.add(i)
    return single, composite, esp32


def class_board_ids(single, composite, esp32):
    """rdcucdc.inf's [Models] board ids: the single boards whole, and a
    composite board's CDC function by &MI_00 where its descriptors fix that
    function at interface 0 (the arduino-esp32 boards are listed by
    neither)."""
    return single | set(c + "&MI_00" for c in composite - esp32)


def check_cdcm(man, man_path, composite):
    """rdcucdcm.inf: the composite boards whole in the undecorated [Models],
    and the empty sections its [Manufacturer] line's target-version
    decorations name, so no other system or architecture binds them.

    The line holds the base section name first and one TargetOSVersion
    decoration per later entry (Windows' INF format); a complete section
    name in a later place names no section Windows looks for.
    """
    lines = man.get("Manufacturer", [])
    check(len(lines) == 1, "%s: %d [Manufacturer] lines" % (man_path, len(lines)))
    parts, key = [], None
    if len(lines) == 1:
        key, sep, rest = lines[0].partition("=")
        check(sep == "=" and key.strip() == "%Provider%",
              "%s: Manufacturer key" % man_path)
        parts = rest.split(",") if sep == "=" else []
    base = parts[0] if parts else None
    decos = parts[1:]
    check(base == "Models", "%s: Manufacturer base %s" % (man_path, base))
    check(decos == ["NTx86.5.1", "NTamd64"],
          "%s: Manufacturer decorations [%s]" % (man_path, ", ".join(decos)))
    if base:
        check(base in man, "%s: no [%s]" % (man_path, base))
        for d in decos:
            name = "%s.%s" % (base, d)
            check(name in man, "%s: no [%s]" % (man_path, name))
            check(man.get(name) == [], "%s: [%s] not empty" % (man_path, name))
        for name, sec in man.items():
            if name == base:
                continue
            for line in sec:
                check("USB\\VID_" not in line.upper(),
                      "%s: [%s] binds a device outside [%s]"
                      % (man_path, name, base))
    man_ids = set(i for k, i in model_ids(man.get(base, []) if base else [],
                                          man_path, base or "Models", "ACM")
                  if i.startswith("USB\\VID_"))
    check(man_ids == composite, "%s: [%s] ids; missing [%s] extra [%s]"
          % (man_path, base, " ".join(sorted(composite - man_ids)),
             " ".join(sorted(man_ids - composite))))


def bridge_ids(sources):
    inf_ids, manual_ids, claimed = set(), set(), {}
    for p, text in sources:
        m = re.findall(r"static const AC_ID g_Ids\d*\[\] = \{(.*?)\};", text, re.S)
        check(bool(m), "%s: no module table" % p)
        if not m:
            continue
        for line in "\n".join(m).splitlines():
            r = re.search(r"\{\s*0x([0-9A-Fa-f]{4}),\s*0x([0-9A-Fa-f]{4})\s*,", line)
            if not r:
                continue
            i = "USB\\VID_%s&PID_%s" % (r.group(1).upper(), r.group(2).upper())
            check(i not in claimed, "%s: %s also claimed by %s" % (p, i, claimed.get(i)))
            claimed[i] = p
            (manual_ids if "manual only" in line else inf_ids).add(i)
    check(inf_ids == BRIDGE_IDS, "bridge IDs missing [%s] extra [%s]"
          % (" ".join(sorted(BRIDGE_IDS - inf_ids)), " ".join(sorted(inf_ids - BRIDGE_IDS))))
    check(not manual_ids, "%d manual-only bridge ids, expected none" % len(manual_ids))
    check(not (inf_ids & manual_ids), "an id is both INF and manual only")
    return inf_ids, manual_ids


def common(root, boards):
    """The source lists both files are held to, and the split of rdcucdc.inf."""
    mod = os.path.join(root, "src", "manufacturer", "serial")
    paths = [os.path.join(mod, rel.replace("/", os.sep)) for rel in MODULES]
    inf_ids, manual_ids = bridge_ids((p, read(p).decode("ascii", "replace")) for p in paths)

    single, composite, esp32 = classify_boards(
        boards.decode("ascii", "replace").splitlines())
    check(len(single) + len(composite) > 100,
          "boardids.txt: %d rows" % (len(single) + len(composite)))
    check(len(esp32) == 80, "arduino-esp32 boards: %d, not 80" % len(esp32))
    single.update(UNO)
    composite.add(PICO)
    cdc_ids = single | composite  # the whole board ids rdcuser9.inf lists
    check(len(cdc_ids) == 173, "board ids: %d, not 173" % len(cdc_ids))

    cdc_path = os.path.join(root, "src", "class", "inf", "rdcucdc.inf")
    cdc = sections(cdc_path)
    check("Models" in cdc, "%s: no [Models]" % cdc_path)
    cdc_board = set(i for k, i in model_ids(cdc.get("Models", []), cdc_path, "Models", "ACM")
                    if i.startswith("USB\\VID_"))
    want_class = class_board_ids(single, composite, esp32)
    check(cdc_board == want_class, "%s: [Models] board ids; missing [%s] extra [%s]"
          % (cdc_path, " ".join(sorted(want_class - cdc_board)),
             " ".join(sorted(cdc_board - want_class))))

    man_path = os.path.join(root, "src", "manufacturer", "inf", "rdcucdcm.inf")
    man = sections(man_path)
    check_cdcm(man, man_path, composite)

    return inf_ids, manual_ids, cdc_ids


def strings_defined(s, path):
    # every %key% a section uses (not a number, as %12%) is a [Strings] entry
    st = strings_of(s["Strings"]) if "Strings" in s else {}
    for name, lines in s.items():
        if name == "Strings":
            continue
        for t in lines:
            # an escaped percent sign is not a reference; a key is any run of visible characters but a percent sign
            for match in re.finditer(r"%%|%([^%\s\"]+)%", t):
                key = match.group(1)
                if key is None or key.isdigit():
                    continue
                check(key in st, "%s: [%s] uses %%%s%% with no [Strings] entry" % (path, name, key))


def documents_child(text, child_id):
    header = text.split("[Version]", 1)[0]
    return any(child_id in line for line in header.splitlines() if line.startswith(";"))


def inf9(path, inf_ids, manual_ids, cdc_ids):
    s = sections(path)
    for name in ("Version", "Manufacturer", "Models", "SourceDisksNames",
                 "SourceDisksFiles", "DestinationDirs", "RDCUSER",
                 "RDCUSER.Copy", "RDCUSER.AddReg", "Strings"):
        check(name in s, "%s: no [%s]" % (path, name))
    if "Version" in s:
        check(value(s["Version"], "Signature=") == 'Signature="$CHICAGO$"',
              "%s: Signature" % path)
        check((value(s["Version"], "Class=") or "").upper() == "CLASS=PORTS",
              "%s: Class" % path)
        check(value(s["Version"], "ClassGuid=" + CLASS_GUID) is not None,
              "%s: ClassGuid" % path)
    check(s.get("Manufacturer") == ["%Provider%=Models"], "%s: Manufacturer" % path)
    child_model = r"%Port%=RDCUSER.Port,RDCUSER\PORT"
    child_id = child_model.split(",")[1]
    check(documents_child(read(path).decode("ascii"), child_id),
          "%s: header must identify the child model" % path)
    usb_models = [line for line in s.get("Models", []) if line != child_model]
    check(s.get("Models", []).count(child_model) == 1, "%s: child model" % path)
    if "Models" in s:
        m = model_ids(usb_models, path, "Models", "RDCUSER")
        ids = set(i for k, i in m)
        want = cdc_ids | inf_ids | CDC_CLASS | {MANUAL_ID}
        check(ids == want, "%s: model ids; missing [%s] extra [%s]"
              % (path, " ".join(sorted(want - ids)), " ".join(sorted(ids - want))))
        check(len(m) == len(ids), "%s: %d model lines for %d ids" % (path, len(m), len(ids)))
        check(not (ids & manual_ids),
              "%s: a manual-only id listed automatically: %s"
              % (path, ", ".join(sorted(ids & manual_ids))))
        check(CDC_CLASS <= ids and MANUAL_ID in ids, "%s: class or manual model" % path)
        check("USB\\VID_2E8A&PID_000A" in ids, "%s: the Pico's whole id" % path)
    check(s.get("SourceDisksFiles") == ["rdcuser.sys=1", "rdcusrpd.vxd=1"], "%s: SourceDisksFiles" % path)
    check(s.get("DestinationDirs") == [r"RDCUSER.Copy=10,system32\drivers", "RDCUSER.Port.Copy=11"],
          "%s: DestinationDirs" % path)
    check(s.get("RDCUSER") == ["CopyFiles=RDCUSER.Copy", "AddReg=RDCUSER.AddReg"],
          "%s: install section" % path)
    check(s.get("RDCUSER.Copy") == ["rdcuser.sys"], "%s: Copy" % path)
    check(s.get("RDCUSER.Port") ==
          ["CopyFiles=RDCUSER.Port.Copy", "AddReg=RDCUSER.Port.AddReg"],
          "%s: child install section" % path)
    check(s.get("RDCUSER.Port.Copy") == ["rdcusrpd.vxd"], "%s: child Copy" % path)
    check(s.get("RDCUSER.Port.AddReg") == [
        "HKR,,DevLoader,,*vcomm",
        "HKR,,PortDriver,,rdcusrpd.vxd",
        "HKR,,PortSubClass,1,01",
        "HKR,,ConfigDialog,,serialui.dll",
        'HKR,,EnumPropPages,,"serialui.dll,EnumPropPages"',
        "HKR,,Contention,,*vcd",
        "HKR,,DCB,3,1C,00,00,00,80,25,00,00,11,10,00,00,00,00,00,01,"
        "00,01,08,00,00,11,13,00,00,00,00,00",
    ], "%s: child registry values" % path)
    add = s.get("RDCUSER.AddReg", [])
    check("HKR,,DevLoader,,*ntkern" in add, "%s: DevLoader" % path)
    check("HKR,,NTMPDriver,,rdcuser.sys" in add, "%s: NTMPDriver" % path)
    reg = {x.split(",")[2].lower(): x for x in add if len(x.split(",")) > 2}
    for low, name, bytes9, dword in SETTINGS:
        check(reg.get(low) == "HKR,,%s,0x00000003,%s" % (name, bytes9),
              "%s: %s" % (path, name))
    check(reg.get("rdcusbserialvcomm") ==
          "HKR,,RdcUsbSerialVcomm,0x00000003,01,00,00,00", "%s: Vcomm" % path)
    strings_defined(s, path)
    if "Strings" in s:
        st = strings_of(s["Strings"])
        for key, i in model_ids(usb_models, path, "Models", "RDCUSER"):
            check(key in st, "%s: no string %s" % (path, key))
        check(st.get("Provider") == '"Retro Driver Consortium"', "%s: Provider" % path)
        for k, v in st.items():
            if k not in ("Provider", "Disk", "Service"):
                check(v.endswith('(RDC)"'), "%s: %s has no (RDC)" % (path, k))


def nt_inf(s, path, *, child):
    klass, guid = ("Ports", CLASS_GUID) if child else ("MultiPortSerial", MULTIPORT_GUID)
    version = s.get("Version", [])
    check(value(version, "Signature=") == 'Signature="$Windows NT$"', "%s: Signature" % path)
    check((value(version, "Class=") or "").upper() == "CLASS=" + klass.upper(),
          "%s: Class must be %s" % (path, klass))
    check(value(version, "ClassGuid=") == "ClassGuid=" + guid, "%s: ClassGuid" % path)
    check(re.fullmatch(r"DriverVer=@DRIVERVER_DATE@,\d+\.\d+\.\d+\.\d+",
                       value(version, "DriverVer=") or ""), "%s: DriverVer" % path)
    check([line for line in version if line.lower().startswith("catalogfile")]
          == ["CatalogFile.NTamd64=rdcuser.cat"], "%s: CatalogFile.NTamd64=rdcuser.cat alone" % path)
    check(s.get("Manufacturer") == ["%Provider%=Models,NTx86,NTamd64"], "%s: Manufacturer" % path)
    want = {PORT_ID} if child else {MANUAL_ID} | NT_BRIDGE_IDS
    models = ("Models", "Models.NTx86", "Models.NTamd64")
    check({name for name in s if name.lower().startswith("models")} == set(models),
          "%s: expected only [Models], [Models.NTx86] and [Models.NTamd64]" % path)
    for name in models:
        entries = model_ids(s.get(name, []), path, name, "RDCUSER")
        ids = {i for _, i in entries}
        check(ids == want and len(entries) == len(want),
              "%s: [%s] expected %s model ids, got [%s]"
              % (path, name, "child" if child else "manual and MosChip bridge",
                 " ".join(sorted(ids))))
    install = ["CopyFiles=RDCUSER.Copy"]
    if child:
        check("RDCUSER.AddReg" not in s, "%s: adapter settings in child INF" % path)
    else:
        install.append("AddReg=RDCUSER.AddReg")
        add = s.get("RDCUSER.AddReg", [])
        check(add == ["HKR,,%s,0x00010003,%s" % (name, dword)
                      for _, name, _, dword in SETTINGS], "%s: adapter settings" % path)
    expected = {
        "SourceDisksNames": ["1=%Disk%,,,"],
        "SourceDisksFiles": ["rdcuser.sys=1"],
        "DestinationDirs": ["RDCUSER.Copy=12"],
        "RDCUSER.NT": install,
        "RDCUSER.Copy": ["rdcuser.sys"],
        "RDCUSER.NT.Services": ["AddService=rdcuser,0x00000002,RDCUSER.Service"],
        "RDCUSER.Service": ["DisplayName=%Service%", "ServiceType=1", "StartType=3",
                            "ErrorControl=1", r"ServiceBinary=%12%\rdcuser.sys"],
    }
    for name, lines in expected.items():
        check(s.get(name) == lines, "%s: [%s]" % (path, name))
    strings_defined(s, path)
    st = strings_of(s.get("Strings", []))
    check(st.get("Provider") == '"Retro Driver Consortium"', "%s: Provider" % path)
    check(st.get("Disk") == '"Retro Driver Consortium drivers"', "%s: Disk" % path)
    check(st.get("Service") == '"USB serial driver (RDC)"', "%s: Service" % path)
    for key, label in st.items():
        if key not in ("Provider", "Disk", "Service"):
            check(label.endswith('(RDC)"'), "%s: %s has no (RDC)" % (path, key))


def nt_selftest(root):
    serial = os.path.join(root, "src", "class", "serial")
    parent = sections(os.path.join(serial, "rdcuser2.inf"))
    child = sections(os.path.join(serial, "rdcuserc.inf"))
    cases = (
        (parent, False, "Version", "Class=MultiPortSerial", "Class=Ports", "Class must be MultiPortSerial"),
        (parent, False, "Models", None, r"%Manual%=RDCUSER,RDCUSER\PORT", "manual and MosChip bridge"),
        (child, True, "Version", "Class=Ports", "Class=MultiPortSerial", "Class must be Ports"),
        (child, True, "Models.NTx86", r"%Port%=RDCUSER,RDCUSER\PORT",
         r"%Port%=RDCUSER,RDCUSER\MANUAL_SERIAL", "expected child model ids"),
        (child, True, "Models.NTamd64", r"%Port%=RDCUSER,RDCUSER\PORT",
         r"%Port%=RDCUSER,RDCUSER\MANUAL_SERIAL", "[Models.NTamd64] expected child model ids"),
        (parent, False, "Models.NTamd64", r"%Manual%=RDCUSER,RDCUSER\MANUAL_SERIAL",
         r"%Manual%=RDCUSER,RDCUSER\PORT", "[Models.NTamd64] expected manual and MosChip bridge"),
        (parent, False, "Manufacturer", "%Provider%=Models,NTx86,NTamd64",
         "%Provider%=Models,NTx86", ": Manufacturer"),
        (child, True, "Version", "CatalogFile.NTamd64=rdcuser.cat",
         "CatalogFile=rdcuser.cat", "CatalogFile.NTamd64=rdcuser.cat alone"),
        (child, True, "RDCUSER.NT.Services", "AddService=rdcuser,0x00000002,RDCUSER.Service",
         "AddService=rdcuser,0,RDCUSER.Service", "[RDCUSER.NT.Services]"),
    )
    bad = len(fails)
    del fails[:]
    for source, is_child, name, old, new, expected in cases:
        changed = dict(source)
        changed[name] = [line for line in source[name] if line != old] + [new]
        nt_inf(changed, "case", child=is_child)
        if not any(expected in msg for msg in fails):
            print("FAIL selftest: expected " + expected)
            bad += 1
        del fails[:]
    return bad, len(cases)


def split_selftest():
    """The split's cases, on a synthetic boardids and the two INFs' shapes."""
    bad = total = 0

    def one(ok, msg):
        nonlocal bad, total
        total += 1
        if not ok:
            print("FAIL selftest: " + msg)
            bad += 1

    def cdcm(man, msg, want_pass):
        nonlocal bad, total
        total += 1
        del fails[:]
        check_cdcm(man, "case", composite)
        if (not fails) != want_pass:
            print("FAIL selftest: " + msg)
            bad += 1
        del fails[:]

    single, composite, esp32 = classify_boards([
        "2341:0043 single arduino-avr Uno",
        "2341:8036 composite arduino-avr Leonardo",
        "303A:0002 composite arduino-esp32 ESP32S2 Dev Module",
        "239A:800B composite adafruit-samd Feather M0",
    ])
    one(single == {"USB\\VID_2341&PID_0043"}, "single boards")
    one(composite == {"USB\\VID_2341&PID_8036", "USB\\VID_303A&PID_0002",
                      "USB\\VID_239A&PID_800B"}, "composite boards")
    one(esp32 == {"USB\\VID_303A&PID_0002"}, "arduino-esp32 boards")

    want = class_board_ids(single, composite, esp32)
    one("USB\\VID_303A&PID_0002&MI_00" not in want,
        "an arduino-esp32 &MI_00 binding wanted")
    one("USB\\VID_2341&PID_8036&MI_00" in want,
        "an arduino-avr &MI_00 binding missing")
    one("USB\\VID_239A&PID_800B&MI_00" in want,
        "an adafruit-samd &MI_00 binding missing")

    ids = ["%A%=ACM,USB\\VID_2341&PID_8036",
           "%B%=ACM,USB\\VID_303A&PID_0002",
           "%C%=ACM,USB\\VID_239A&PID_800B"]
    cdcm({"Manufacturer": ["%Provider%=Models,NTx86.5.1,NTamd64"],
          "Models": ids, "Models.NTx86.5.1": [], "Models.NTamd64": []},
         "a 2000-only rdcucdcm.inf failed", True)
    cdcm({"Manufacturer": ["%Provider%=Models.NTx86.5.0,"
                           "Models.NTx86.5.1,Models.NTamd64"],
          "Models.NTx86.5.0": ids,
          "Models.NTx86.5.1": [], "Models.NTamd64": []},
         "the decorated-name Manufacturer passed", False)
    cdcm({"Manufacturer": ["%Provider%=Models,NTx86.5.1,NTamd64"],
          "Models": ids,
          "Models.NTx86.5.1": ["%A%=ACM,USB\\VID_2341&PID_8036"],
          "Models.NTamd64": []},
         "a binding in a decorated section passed", False)
    cdcm({"Manufacturer": ["%Provider%=Models,NTx86.5.1,NTamd64"],
          "Models": ids, "Models.NTx86.5.1": []},
         "a decoration with no section passed", False)
    return bad, total


def bridge_selftest():
    root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    mod = os.path.join(root, "src", "manufacturer", "serial")
    sources = [(rel, read(os.path.join(mod, rel)).decode("ascii")) for rel in MODULES]
    expected, _ = bridge_ids(sources)
    if fails:
        for msg in fails:
            print("FAIL selftest: " + msg)
        return len(fails), 0
    mct = "USB\\VID_0711&PID_0230"
    oti = "USB\\VID_0EA0&PID_6858"
    other = "USB\\VID_0EA0&PID_6958"
    cases = (
        (sources + [("another module", "static const AC_ID g_Ids[] = {\n"
                     "    { 0x0711, 0x0230, AC_FAM_MCT },\n};")], expected, mct, "duplicate"),
        ([(p, text.replace("0x0EA0, 0x6858", "0x0EA0, 0x6958")) for p, text in sources],
         expected - {oti} | {other}, other, "substitution"),
    )
    bad = 0
    for changed, inf, changed_id, name in cases:
        ids, _ = bridge_ids(changed)
        check(ids == inf, "INF and module IDs differ")
        if not any(changed_id in msg for msg in fails):
            print("FAIL selftest: missed bridge ID " + name)
            bad += 1
        del fails[:]
    return bad, len(cases)


def selftest():
    """The %key% reading and the split's cases, on lines that must pass and
    lines that must fail."""
    cases = (  # a line, the [Strings] keys, whether it passes
        ('X="%Left%%Right%"', ("Left", "Right"), True),
        ('X="%Left%%Right%"', ("LeftRight",), False),
        ('X="%Left%%Right%"', ("Left",), False),
        ('X="100%%"', (), True),
        ('X="%%Left%%"', (), True),
        ('X="%12%/drivers"', (), True),
        ('X="%Missing%"', ("Left",), False),
    )
    bad = 0
    for line, keys, want in cases:
        del fails[:]
        s = {"Strings": ['%s="v"' % k for k in keys], "S": [line]}
        strings_defined(s, "case")
        if (not fails) != want:
            print("FAIL selftest: %s with %s" % (line, ", ".join(keys) or "no keys"))
            bad += 1
    del fails[:]
    split_bad, split_cases = split_selftest()
    bridge_bad, bridge_cases = bridge_selftest()
    bad += split_bad + bridge_bad
    root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    nt_bad, nt_cases = nt_selftest(root)
    bad += nt_bad
    child_id = PORT_ID
    serial_inf = read(os.path.join(root, "src", "class", "serial", "rdcuser9.inf")).decode("ascii")
    header, body = serial_inf.split("[Version]", 1)
    if header.count(child_id) != 1 or documents_child(
            header.replace(child_id, "the USB adapter", 1) + "[Version]" + body, child_id):
        print("FAIL selftest: an altered header must fail to document the child model")
        bad += 1
    print("check-serinf self-test: %d cases, %d failures"
          % (len(cases) + split_cases + bridge_cases + nt_cases + 1, bad))
    return 1 if bad else 0


def main():
    ap = argparse.ArgumentParser(description="check the serial INFs against their sources")
    ap.add_argument("--root")
    ap.add_argument("--selftest", action="store_true", help="run the %%key%% reading's cases and stop")
    args = ap.parse_args()
    if args.selftest:
        return selftest()
    root = args.root or os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    board = "candidate/usb-wdm-free/usbcom/boardids.txt"
    override = os.path.join(root, board)
    boards = read(override) if args.root and os.path.isfile(override) else candidate_bytes(board)
    inf_ids, manual_ids, cdc_ids = common(root, boards)
    p9 = os.path.join(root, "src", "class", "serial", "rdcuser9.inf")
    p2 = os.path.join(root, "src", "class", "serial", "rdcuser2.inf")
    inf9(p9, inf_ids, manual_ids, cdc_ids)
    pc = os.path.join(root, "src", "class", "serial", "rdcuserc.inf")
    check(NT_BRIDGE_IDS <= inf_ids, "%s: NT bridge ids missing from module tables" % p2)
    nt_inf(sections(p2), p2, child=False)
    nt_inf(sections(pc), pc, child=True)
    if fails:
        for f in fails:
            print("FAIL " + f)
        print("check-serinf: %d failures" % len(fails))
        return 1
    print("PASS check-serinf: rdcuser9 %d board ids, %d bridge ids and the class and manual"
          " models; rdcuser2 MultiPortSerial bridges; rdcuserc Ports child"
          % (len(cdc_ids), len(inf_ids)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
