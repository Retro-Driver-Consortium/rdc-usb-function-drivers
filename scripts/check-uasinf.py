#!/usr/bin/env python3
# check-uasinf.py - the shipped and lab UAS INFs (records 0052 and 0085):
# ASCII and CRLF, class models, referenced sections, hardware settings,
# string keys and agreement of the shared sections.
#
#   python -B scripts/check-uasinf.py               check UAS INFs and the storage switch
#   python -B scripts/check-uasinf.py --self-test   also check altered copies
#
# No file of Windows is read here.
#
# Exit 0 when every check passes; 1 otherwise.
#
# Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.

import argparse
import os
import re
import sys
from pathlib import Path

DEFAULT_INF = os.path.join(os.path.dirname(os.path.abspath(__file__)),
                           "..", "src", "basic", "uas", "rdcuas.inf")

DEFAULT_LAB_INF = os.path.join(os.path.dirname(DEFAULT_INF), "lab", "rdcuasmp.inf")

DEFAULT_STORAGE_INF = os.path.join(os.path.dirname(DEFAULT_INF),
                                   "..", "storage", "rdcumsc.inf")

SRC = Path(DEFAULT_INF).resolve().parents[2]
TARGET_DRIVERS = {"rdcumsc.sys", "rdcuas.sys"}

CLASS_ID = "USB\\Class_08&SubClass_06&Prot_62"
MANUFACTURER_VALUE = "UasModels,NTamd64"
# The 64-bit package's catalog, named for amd64 alone: rdc-usb-windows's
# make-packages.ps1 refuses a 64-bit INF that copies a .sys and names no
# catalog, and a catalog named for x86 (its question 44).
CATALOG = "rdcuas.cat"

# The INF binds the class line alone by the maintainers' decision
# (record 0052, section 2). Each entry is (string key, section, compatible id).
OWN_MODEL = ("%uasdesc%", "uas.dev", CLASS_ID.casefold())
MAP_MODEL = ("%uasmapdesc%", "uas.mapdev", CLASS_ID.casefold())
MODEL_SECTIONS = ("uasmodels", "uasmodels.ntamd64")
MAP_DESC = '"USB Attached SCSI Storage, Windows Map (RDC)"'

REQUIRED_SECTIONS = (
    "Uas.Dev", "Uas.Dev.HW", "Uas.MapDev", "Uas.MapDev.HW", "Uas.Map.HW.AddReg",
    "Uas.Dev.NTx86", "Uas.Dev.NTx86.Services", "Uas.Dev.NTx86.HW",
    "Uas.Dev.NTamd64", "Uas.Dev.NTamd64.Services", "Uas.Dev.NTamd64.HW",
    "Uas.Param98.AddReg", "Uas.ParamNt.AddReg",
    "Uas.Machine98.AddReg", "Uas.MachineNt.AddReg",
    "Uas.AddService", "Uas.CopyFiles", "Uas.AddReg",
)

# The device-only settings default to zero and preserve an existing value.
PARAM98_ADDREG = (
    "RdcUsbUasNoAtaPassThrough,0x00000003,00,00,00,00",
    "RdcUsbUasFastReset,0x00000003,00,00,00,00",
)
PARAMNT_ADDREG = (
    "RdcUsbUasNoAtaPassThrough,0x00010003,0",
    "RdcUsbUasFastReset,0x00010003,0",
)
MACHINE_KEY = r"HKLM,SYSTEM\CurrentControlSet\Services\RdcUsb,"
PERF_OFF = "RdcUsbUasPerf,0x00000001,00,00,00,00"
FIELD_SWITCHES = ("RdcUsbUasMaxCommands", "RdcUsbUasFixedTag", "RdcUsbUasMaxPieceKB")
SETTINGS = (
    ("Uas.Param98.AddReg", "HKR,,", PARAM98_ADDREG),
    ("Uas.ParamNt.AddReg", "HKR,,", PARAMNT_ADDREG),
    ("Uas.Machine98.AddReg", MACHINE_KEY,
     tuple(name + ",0x00000003,00,00,00,00" for name in FIELD_SWITCHES) +
     ("RdcUsbUasMaxRequestKB,0x00000003,40,00,00,00",
      PERF_OFF)),
    ("Uas.MachineNt.AddReg", MACHINE_KEY,
     tuple(name + ",0x00010003,0" for name in FIELD_SWITCHES) +
     ("RdcUsbUasMaxRequestKB,0x00010003,64", PERF_OFF)),
    ("Uas.Map.HW.AddReg", "HKR,,", (
        'upperfilters,0,"USBNTMAP.SYS"',
        "RdcUsbUasMapper,0x00000001,01,00,00,00",
    )),
)

# The AddReg section each device hardware section must name.
HW_ADDREG = (
    ("Uas.Dev.HW", "Uas.Param98.AddReg,Uas.Machine98.AddReg"),
    ("Uas.MapDev.HW", "Uas.Map.HW.AddReg,Uas.Param98.AddReg,Uas.Machine98.AddReg"),
    ("Uas.Dev.NTx86.HW", "Uas.ParamNt.AddReg,Uas.MachineNt.AddReg"),
    ("Uas.Dev.NTamd64.HW", "Uas.ParamNt.AddReg,Uas.MachineNt.AddReg"),
)

KEY_RE = re.compile(r"%([^%\r\n]+)%")


def check_bytes(data, label, lab=False):
    """Return the check count, failures and shared section content of one INF."""
    checks = [0]
    fails = []

    def want(condition, message):
        checks[0] += 1
        if not condition:
            fails.append("%s: %s" % (label, message))

    # The text: ASCII with CRLF and no control byte other than TAB.
    for i, b in enumerate(data):
        why = None
        if b >= 0x80:
            why = "byte 0x%02x is not ASCII" % b
        elif b == 0x0D:
            if i + 1 >= len(data) or data[i + 1] != 0x0A:
                why = "CR not followed by LF"
        elif b == 0x0A:
            if i == 0 or data[i - 1] != 0x0D:
                why = "LF not preceded by CR"
        elif b < 0x20 and b != 0x09:
            why = "control byte 0x%02x" % b
        elif b == 0x7F:
            why = "control byte 0x7f"
        if why:
            want(False, "offset %d: %s" % (i, why))
            break
    want(not fails, "the text is ASCII with CRLF and no other control byte")
    if fails:
        return checks[0], fails, {}

    text = data.decode("ascii")
    lines = text.split("\r\n")
    # The lines that are not comments: what the INF says, not its head.
    active = "\r\n".join(l for l in lines if not l.strip().startswith(";"))

    # Sections and their entries.
    sections = {}
    current = None
    for number, raw in enumerate(lines, 1):
        t = raw.strip()
        if not t or t.startswith(";"):
            continue
        if t.startswith("[") and t.endswith("]"):
            name = t[1:-1].strip()
            key = name.casefold()
            if key in sections:
                fails.append("%s: line %d: section [%s] repeats"
                             % (label, number, name))
            else:
                sections[key] = {"name": name, "entries": []}
            current = key
            continue
        if current is None:
            fails.append("%s: line %d: %r is outside a section"
                         % (label, number, t))
            continue
        if "=" in t:
            key, value = t.split("=", 1)
            sections[current]["entries"].append(
                (number, key.strip(), value.strip()))
        else:
            # A data line (an AddReg entry, a file of a CopyFiles section):
            # kept whole, as its own key.
            sections[current]["entries"].append((number, t, t))

    def entries(section):
        found = sections.get(section.casefold())
        return found["entries"] if found else None

    def norm(section_entries):
        if section_entries is None:
            return None
        return [(k.casefold(), v.casefold()) for (_, k, v) in section_entries]

    # [Manufacturer]: one models section with only the amd64 decoration.
    manufacturer = entries("Manufacturer")
    want(manufacturer is not None, "no [Manufacturer]")
    if manufacturer is not None:
        want(len(manufacturer) == 1,
             "[Manufacturer]: %d lines, expected one" % len(manufacturer))
        if len(manufacturer) == 1:
            _, key, value = manufacturer[0]
            want(key.casefold() == "%provider%",
                 "[Manufacturer]: key %r, expected %%Provider%%" % key)
            want(value.casefold() == MANUFACTURER_VALUE.casefold(),
                 "[Manufacturer]: %r, expected %r"
                 % (value, MANUFACTURER_VALUE))

    # [Version]: CatalogFile.NTamd64 alone names the catalog; no bare,
    # .NT or .NTx86 key, which an x86 system would read.
    version = entries("Version")
    want(version is not None, "no [Version]")
    if version is not None:
        cats = [(k, v) for (_, k, v) in version
                if k.casefold().startswith("catalogfile")]
        want(len(cats) == 1 and cats[0][0].casefold() == "catalogfile.ntamd64"
             and cats[0][1].casefold() == CATALOG.casefold(),
             "[Version]: catalog keys %r, expected CatalogFile.NTamd64=%s alone"
             % (cats, CATALOG))

        driverver = [v for (_, k, v) in version if k.casefold() == "driverver"]
        want(len(driverver) == 1 and
             re.fullmatch(r"@DRIVERVER_DATE@,[0-9]+(?:\.[0-9]+){3}", driverver[0]),
             "[Version]: expected one DriverVer with the build date token and version")

    wanted_models = ([MAP_MODEL], []) if lab else ([OWN_MODEL], [OWN_MODEL])
    for sec, expected in zip(MODEL_SECTIONS, wanted_models):
        model_entries = entries(sec)
        want(model_entries is not None, "no [%s]" % sec)
        if model_entries is None:
            continue
        got = [(key.casefold(), *(part.strip().casefold() for part in value.split(",")))
               for (_, key, value) in model_entries]
        want(got == expected, "[%s]: models %r, expected %r" % (sec, got, expected))

    want(norm(entries("Uas.MapDev")) == [("addreg", "uas.addreg"), ("copyfiles", "uas.copyfiles")],
         "[Uas.MapDev] shares the own-IOS driver loader and copy list")
    want(not any(sec.startswith("uas.mapdev.nt") for sec in sections),
         "mapper install sections are undecorated only")

    # No other USB id may appear in any section or field.
    for mid in re.findall(r'USB\\[^\s,;"%]+', active, re.IGNORECASE):
        want(mid.casefold() == CLASS_ID.casefold(),
             "id %r, expected only %r" % (mid, CLASS_ID))

    # The sections the INF must have, and every section it references.
    for sec in REQUIRED_SECTIONS:
        want(entries(sec) is not None, "no [%s]" % sec)
    for secinfo in sections.values():
        for (number, key, value) in secinfo["entries"]:
            k = key.casefold()
            if k in ("addreg", "copyfiles"):
                targets = [t.strip() for t in value.split(",")]
            elif k == "addservice":
                fields = [t.strip() for t in value.split(",")]
                # AddService=name,flags,install-section[,event-log,...]: the
                # third field names the service-install section, and an
                # event-log section in the fourth must exist too.
                want(len(fields) >= 3 and bool(fields[2]),
                     "[%s] line %d: AddService needs its third field"
                     % (secinfo["name"], number))
                targets = fields[2:4]
            else:
                continue
            for target in targets:
                want(target.casefold() in sections,
                     "[%s] line %d: %s names [%s], which does not exist"
                     % (secinfo["name"], number, key, target))
    # Each hardware section names its own settings AddReg (rule 7).
    for hw, target in HW_ADDREG:
        ent = entries(hw)
        want(ent is not None, "no [%s]" % hw)
        if ent is not None:
            got = norm(ent)
            want(got == [("addreg", target.casefold())],
                 "[%s]: entries %r, expected AddReg=%s" % (hw, got, target))

    # The device and machine settings.
    for sec, prefix, expected in SETTINGS:
        ent = entries(sec)
        want(ent is not None, "no [%s]" % sec)
        if ent is None:
            continue
        got = []
        for (number, key, value) in ent:
            line = key
            want(line.casefold().startswith(prefix.casefold()),
                 "[%s] line %d: %r, expected %s<name>,<flags>,<value>"
                 % (sec, number, line, prefix))
            got.append(line[len(prefix):].strip().casefold())
        want(set(got) == set(s.casefold() for s in expected)
             and len(got) == len(expected),
             "[%s]: values %s, expected %s"
             % (sec, sorted(got), list(expected)))

    # Every %key% used is in [Strings].
    strings = entries("Strings")
    want(strings is not None, "no [Strings]")
    if strings is not None:
        defined = set(k.casefold() for (_, k, _) in strings)
        want([v for (_, k, v) in strings if k.casefold() == "uasmapdesc"] == [MAP_DESC],
             "[Strings]: expected the approved mapper description")
        # %12% and its like are the system's own strings, not [Strings] keys.
        used = set(m.casefold() for m in KEY_RE.findall(active)
                   if not m.isdigit())
        want(not (used - defined),
             "every %%key%% used is defined; missing %s"
             % sorted(used - defined))

    # The validated shipped INF supplies the common table for the lab INF.
    # Keep string values case-sensitive and ignore line numbers.
    shared = {sec: [(key, value) for _, key, value in info["entries"]]
              for sec, info in sections.items() if sec not in MODEL_SECTIONS}
    return checks[0], fails, shared


def check_pair(shipped, lab, labels):
    shipped_count, shipped_fails, shipped_sections = check_bytes(shipped, labels[0])
    lab_count, lab_fails, lab_sections = check_bytes(lab, labels[1], lab=True)
    checks = shipped_count + lab_count
    fails = shipped_fails + lab_fails
    if not fails:
        for section in sorted(shipped_sections.keys() | lab_sections.keys()):
            checks += 1
            if shipped_sections.get(section) != lab_sections.get(section):
                fails.append("%s: [%s] differs from %s" % (labels[1], section, labels[0]))
    return checks, fails


def check_perf_paths(data, label):
    """Check each CopyFiles path for either driver and its local AddReg links."""
    sections = {}
    section = []
    for raw in data.decode("latin-1").splitlines():
        line = raw.partition(";")[0].strip().casefold()
        if line.startswith("[") and line.endswith("]"):
            section = sections.setdefault(line[1:-1].strip(), [])
        elif line:
            section.append(line)

    def fields(line):
        return tuple(part.strip().strip('"') for part in line.split(","))

    def targets(name, directive):
        for line in sections.get(name, []):
            key, sep, value = line.partition("=")
            if sep and key.strip() == directive:
                yield from fields(value)

    def copies_driver(target):
        if target.startswith("@"):
            return target[1:] in TARGET_DRIVERS
        return any(TARGET_DRIVERS.intersection(fields(line)[:2])
                   for line in sections.get(target, []))

    wanted = fields((MACHINE_KEY + PERF_OFF).casefold())
    checks = 0
    fails = []
    for name in sections:
        if not any(copies_driver(t) for t in targets(name, "copyfiles")):
            continue
        checks += 1
        pending = [name, name + ".hw", name + ".services"]
        visited = set()
        addreg = set()
        while pending:
            install = pending.pop()
            if install in visited:
                continue
            visited.add(install)
            pending.extend(targets(install, "needs"))
            pending.extend(fields(line.partition("=")[2])[2]
                           for line in sections.get(install, [])
                           if line.partition("=")[0].strip() == "addservice"
                           and len(fields(line.partition("=")[2])) >= 3)
            addreg.update(targets(install, "addreg"))
        settings = [row for target in addreg for line in sections.get(target, [])
                    for row in [fields(line)] if row[:3] == wanted[:3]]
        if settings != [wanted]:
            fails.append("%s: [%s] must overwrite the performance switch with binary zero"
                         % (label, name))
    return checks, fails


def replace(data, old, new):
    count = data.count(old)
    if count != 1:
        raise ValueError("%r appears %d times, expected once" % (old, count))
    return data.replace(old, new, 1)


def replace_first(data, old, new):
    if old not in data:
        raise ValueError("%r is not in the INF" % old)
    return data.replace(old, new, 1)


def replace_last(data, old, new):
    index = data.rfind(old)
    if index < 0:
        raise ValueError("%r is not in the INF" % old)
    return data[:index] + new + data[index + len(old):]


def remove_line(data, line):
    return replace(data, line + b"\r\n", b"")


def add_line_before(data, anchor, line):
    target = anchor + b"\r\n"
    index = data.find(target)
    if index < 0:
        raise ValueError("%r is not a line of the INF" % anchor)
    return data[:index] + line + b"\r\n" + data[index:]


def add_model_line(data, line):
    # Adds a model line at the end of [UasModels], before [UasModels.NTamd64].
    return add_line_before(data, b"[UasModels.NTamd64]", line)


# Each altered copy is a function of the INF's bytes; each must be caught.
MAP_LINE = b"%UasMapDesc%=Uas.MapDev,USB\\Class_08&SubClass_06&Prot_62"
OWN_LINE = b"%UasDesc%=Uas.Dev,USB\\Class_08&SubClass_06&Prot_62"

PERF_MUTANTS = (
    ("performance switch written on and preserved",
     lambda d: d.replace(PERF_OFF.encode("ascii"),
                       b"RdcUsbUasPerf,0x00000003,01,00,00,00")),
    ("performance switch preserves an existing value",
     lambda d: d.replace(PERF_OFF.encode("ascii"),
                       b"RdcUsbUasPerf,0x00000003,00,00,00,00")),
)

MUTANTS = PERF_MUTANTS + (
    ("field default put in the device key",
     lambda d: replace_first(d, (MACHINE_KEY + "RdcUsbUasMaxCommands").encode("ascii"),
                             b"HKR,,RdcUsbUasMaxCommands")),
    ("mapper model line present again (second match for the id)",
     lambda d: add_model_line(d, MAP_LINE)),
    ("second own-IOS line for the same id",
     lambda d: add_model_line(d, OWN_LINE)),
    ("mapper model placed first",
     lambda d: add_line_before(d, OWN_LINE, MAP_LINE)),
    ("mapper model added on NT",
     lambda d: add_line_before(d, b"[SourceDisksNames]", MAP_LINE)),
    ("mapper loader missing", lambda d: remove_line(d, b"[Uas.MapDev]")),
    ("mapper hardware settings bypassed",
     lambda d: replace(d, b"AddReg=Uas.Map.HW.AddReg,Uas.Param98.AddReg,Uas.Machine98.AddReg",
                       b"AddReg=Uas.AddReg")),
    ("upper filter removed", lambda d: remove_line(d, b'HKR,,upperfilters,0,"USBNTMAP.SYS"')),
    ("mapper value disabled",
     lambda d: replace(d, b"RdcUsbUasMapper,0x00000001,01", b"RdcUsbUasMapper,0x00000001,00")),
    ("mapper value set to preserve the existing value",
     lambda d: replace(d, b"RdcUsbUasMapper,0x00000001", b"RdcUsbUasMapper,0x00000003")),
    ("mapper description changed", lambda d: replace(d, b"Windows Map (RDC)", b"Mapper (RDC)")),
    ("a Prot_50 class line added",
     lambda d: add_model_line(
         d, b"%UasDesc%=Uas.Dev,USB\\Class_08&SubClass_06&Prot_50")),
    ("a class line with no protocol added",
     lambda d: add_model_line(
         d, b"%UasDesc%=Uas.Dev,USB\\Class_08&SubClass_06")),
    ("a bare class line added",
     lambda d: add_model_line(d, b"%UasDesc%=Uas.Dev,USB\\Class_08")),
    ("a hardware id added",
     lambda d: add_model_line(
         d, b"%UasDesc%=Uas.Dev,USB\\VID_174C&PID_5106")),
    ("the class line removed from [UasModels.NTamd64]",
     lambda d: replace_last(
         d, b"%UasDesc%=Uas.Dev,USB\\Class_08&SubClass_06&Prot_62\r\n", b"")),
    ("the class line protocol changed to 50",
     lambda d: replace_first(
         d, b"%UasDesc%=Uas.Dev,USB\\Class_08&SubClass_06&Prot_62",
         b"%UasDesc%=Uas.Dev,USB\\Class_08&SubClass_06&Prot_50")),
    ("an NTx86.6.2 decoration added",
     lambda d: replace(d, b"%Provider%=UasModels,NTamd64",
                       b"%Provider%=UasModels,NTx86.6.2,NTamd64")),
    ("a settings value set to 1",
     lambda d: replace(d, b"RdcUsbUasNoAtaPassThrough,0x00010003,0",
                       b"RdcUsbUasNoAtaPassThrough,0x00010003,1")),
    ("the 98 no-clobber bit dropped",
     lambda d: replace(
         d, b"RdcUsbUasNoAtaPassThrough,0x00000003,00,00,00,00",
         b"RdcUsbUasNoAtaPassThrough,0x00000001,00,00,00,00")),
    ("the NT no-clobber bit dropped",
     lambda d: replace(d, b"RdcUsbUasNoAtaPassThrough,0x00010003,0",
                       b"RdcUsbUasNoAtaPassThrough,0x00010001,0")),
    ("the amd64 catalog removed",
     lambda d: remove_line(d, b"CatalogFile.NTamd64=rdcuas.cat")),
    ("the catalog named for every architecture",
     lambda d: replace(d, b"CatalogFile.NTamd64=rdcuas.cat",
                       b"CatalogFile=rdcuas.cat")),
    ("an x86 catalog added",
     lambda d: replace(d, b"CatalogFile.NTamd64=rdcuas.cat\r\n",
                       b"CatalogFile.NTamd64=rdcuas.cat\r\nCatalogFile.NTx86=rdcuas.cat\r\n")),
    ("the catalog misnamed",
     lambda d: replace(d, b"CatalogFile.NTamd64=rdcuas.cat",
                       b"CatalogFile.NTamd64=rdcuasx.cat")),
    ("an LF with no CR",
     lambda d: replace(d, b"Class=USB\r\n", b"Class=USB\n")),
    ("a CR with no LF",
     lambda d: replace(d, b"Class=USB\r\n", b"Class=USB\r")),
    ("a byte of 0x80",
     lambda d: replace(d, b"Class=USB\r\n", b"Class=USB\x80\r\n")),
    ("a %key% not in [Strings]",
     lambda d: replace_first(d, b"%UasDesc%", b"%NoSuchString%")),
    ("a missing Services section",
     lambda d: remove_line(d, b"[Uas.Dev.NTx86.Services]")),
    ("a hardware section routed to the wrong settings",
     lambda d: replace(d, b"AddReg=Uas.Param98.AddReg,Uas.Machine98.AddReg",
                       b"AddReg=Uas.ParamNt.AddReg,Uas.MachineNt.AddReg")),
    ("a CopyFiles list naming a missing section",
     lambda d: replace_first(d, b"CopyFiles=Uas.CopyFiles",
                            b"CopyFiles=Uas.CopyFiles,DoesNotExist")),
    ("an AddReg list naming a missing section",
     lambda d: replace_first(d, b"AddReg=Uas.AddReg",
                            b"AddReg=Uas.AddReg,Missing.AddReg")),
    ("an AddService third field missing",
     lambda d: replace_first(
         d, b"AddService=rdcuas,0x00000002,Uas.AddService",
         b"AddService=rdcuas,0x00000002")),
)


LAB_MUTANTS = PERF_MUTANTS + (
    ("own-IOS model added", lambda d: add_model_line(d, OWN_LINE)),
    ("Map model duplicated", lambda d: add_model_line(d, MAP_LINE)),
    ("Map model missing", lambda d: remove_line(d, MAP_LINE)),
    ("Map model uses own-IOS install section",
     lambda d: replace(d, b"%UasMapDesc%=Uas.MapDev,", b"%UasMapDesc%=Uas.Dev,")),
    ("Map model added on amd64",
     lambda d: add_line_before(d, b"[SourceDisksNames]", MAP_LINE)),
    ("Map filter removed", lambda d: remove_line(d, b'HKR,,upperfilters,0,"USBNTMAP.SYS"')),
    ("source disk changed", lambda d: replace(d, b"rdcuas.sys=1", b"rdcuas.sys=2")),
    ("destination changed",
     lambda d: replace(d, b"DefaultDestDir=10,System32", b"DefaultDestDir=11,System32")),
    ("extra CopyFiles entry", lambda d: add_line_before(d, b"[Strings]", b"extra.sys")),
    ("disk label changed", lambda d: replace(d, b"Driver Disk", b"Lab Disk")),
    ("version changed",
     lambda d: replace(d, b"DriverVer=@DRIVERVER_DATE@,", b"DriverVer=@DRIVERVER_DATE@,99")),
    ("DriverVer token changed",
     lambda d: replace(d, b"@DRIVERVER_DATE@", b"@OTHER_DATE@")),
    ("catalog changed", lambda d: replace(d, b"rdcuas.cat", b"rdcuasmp.cat")),
    ("extra section", lambda d: d + b"[Extra]\r\n"),
)


def main(argv):
    parser = argparse.ArgumentParser(
        description="Check the shipped and lab UAS driver INFs (record 0085).")
    parser.add_argument("--inf", default=DEFAULT_INF,
                        help="the shipped INF to check")
    parser.add_argument("--lab-inf", default=DEFAULT_LAB_INF,
                        help="the Map lab INF to check")
    parser.add_argument("--storage-inf", default=DEFAULT_STORAGE_INF,
                        help="the storage INF whose shared switch is checked")
    parser.add_argument("--self-test", action="store_true",
                        help="also check altered copies, each of which must "
                             "be caught")
    args = parser.parse_args(argv)

    paths = [os.path.normpath(path) for path in (args.inf, args.lab_inf)]
    labels = [os.path.basename(path) for path in paths]
    pair = []
    for path in paths:
        try:
            with open(path, "rb") as handle:
                pair.append(handle.read())
        except OSError as error:
            print("FAIL: cannot read %s: %s" % (path, error))
            return 1

    checks, fails = check_pair(*pair, labels)
    storage_path = Path(args.storage_inf)
    paths_by_source = dict(zip((Path(DEFAULT_INF).resolve(),
                                Path(DEFAULT_LAB_INF).resolve(),
                                Path(DEFAULT_STORAGE_INF).resolve()),
                               (Path(args.inf), Path(args.lab_inf), storage_path)))
    realtek = None
    checked = []
    try:
        for source in sorted(SRC.rglob("*.inf")):
            path = paths_by_source.get(source, source)
            data = path.read_bytes()
            if not any(driver.encode("ascii") in data.lower() for driver in TARGET_DRIVERS):
                continue
            count, errors = check_perf_paths(data, path.name)
            if count:
                checked.append(path.name)
                checks += count
                fails.extend(errors)
            if source.name == "rdcurtsm.inf":
                realtek = data
        storage = storage_path.read_bytes()
    except OSError as error:
        print("FAIL: cannot read INF: %s" % error)
        return 1
    if fails:
        for failure in fails:
            print("FAIL: " + failure)
        print("FAIL: check-uasinf: %d checks, %d failures" % (checks, len(fails)))
        return 1
    print("OK: check-uasinf: %s, %d checks, no failures" % (", ".join(checked), checks))
    if not args.self_test:
        return 0

    bad = 0
    caught = 0
    for index, mutants in enumerate((MUTANTS, LAB_MUTANTS)):
        for name, mutate in mutants:
            name = "%s: %s" % (labels[index], name)
            altered = pair.copy()
            try:
                altered[index] = mutate(pair[index])
            except (ValueError, TypeError) as error:
                print("FAIL: altered copy %r could not be made: %s" % (name, error))
                bad += 1
                continue
            _, altered_fails = check_pair(*altered, labels)
            if altered_fails:
                caught += 1
            else:
                print("FAIL: altered copy %r passed the check" % name)
                bad += 1
    for name, mutate in PERF_MUTANTS:
        if not check_perf_paths(mutate(storage), storage_path.name)[1]:
            print("FAIL: storage altered copy %r passed the check" % name)
            bad += 1
        else:
            caught += 1
    altered = remove_line(realtek, (MACHINE_KEY + PERF_OFF).encode("ascii"))
    _, altered_fails = check_perf_paths(altered, "rdcurtsm.inf")
    if altered_fails:
        print("Caught altered copy: " + altered_fails[0])
        caught += 1
    else:
        print("FAIL: Realtek altered copy without the performance switch passed the check")
        bad += 1
    total = len(MUTANTS) + len(LAB_MUTANTS) + len(PERF_MUTANTS) + 1
    status = "FAIL" if bad else "OK"
    print("%s: check-uasinf self-test: %d of %d altered copies caught"
          % (status, caught, total))
    return int(bool(bad))


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
