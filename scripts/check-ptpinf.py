#!/usr/bin/env python3
# check-ptpinf.py - the Windows ME PTP camera INF, src/class/inf/rdcuptpm.inf
# (record 0045, sections 3, 4 and 7; task 11.2): its text, and every section
# it references, held to the section list and the values recorded in record
# 0045 from ME's sti.inf.
#
#   python -B scripts/check-ptpinf.py               check the INF
#   python -B scripts/check-ptpinf.py --self-test   check it, then each
#                                                   altered copy of it, each
#                                                   of which must be caught
#
# No file of Windows is read here. The section list and the values below were
# read from ME's sti.inf, SHA-256
# e3b413f0796a11c482ab26e1e8ca514e9b4ecd93f5b3e8151acfa3795d260f64, as record
# 0045, sections 1 and 4, records it.
#
# Exit 0 when every check passes; 1 otherwise.
#
# Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.

import argparse
import os
import re
import sys

from release_version import read_version

DEFAULT_INF = os.path.join(os.path.dirname(os.path.abspath(__file__)),
                           "..", "src", "class", "inf", "rdcuptpm.inf")

# The sections of ME's sti.inf that record 0045 names.
ME_SECTIONS = ("STI.USBSection", "STI.PTPUSBSection",
               "STI.PTPUSBDeviceData", "STI.PTPUSBDeviceEvents")
# Named by the record as absent from ME's sti.inf (question 857).
ME_SECTIONS_ABSENT = ("STI.USBSection.Services",)

# The values of ME's [STI.PTPUSBDeviceData], as read from ME's sti.inf.
# The third member says whether the value is a GUID, compared without case.
ME_DEVICE_DATA = (
    ("Model", "PIMA15740", False),
    ("Server", "local", False),
    ("UI DLL", "sti.dll", False),
    ("UI Class ID", "{4DB1AD10-3391-11D2-9A33-00C04FA36145}", True),
    ("TransportCLSID", "{65aab96d-71b5-44d1-ab9e-488f730e7870}", True),
)
ME_CONNECTED = "{A28BBADE-64B6-11d2-A231-00C04FA31809}"
ME_DISCONNECTED = "{143E4E83-6497-11d2-A231-00C04FA31809}"

# The INF's own sections, all it may have.
INF_SECTIONS = ("Version", "Manufacturer", "Models", "RdcuPtpM",
                "RdcuPtpM.DeviceData", "RdcuPtpM.Events", "Strings")
MODEL_ID = "USB\\Class_06&SubClass_01&Prot_01"
MODEL_NAME = "Digital still camera (PTP) (RDC)"
VERSION_KEYS = ("Signature", "LayoutFile", "Class", "ClassGUID", "Provider",
                "DriverVer")
MODEL_KEYS = ("Include", "Needs", "DeviceData", "SubClass", "DeviceType",
              "Capabilities", "Events")
FORBIDDEN_KEYS = ("Services", "CopyFiles", "AddReg", "DelFiles", "UpdateInis",
                  "AddService", "SourceDisksFiles", "SourceDisksNames")

KEY_RE = re.compile(r"%([^%\r\n]+)%")


def check_bytes(data, label):
    """Returns (checks made, failures) for the bytes of one INF."""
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
        return checks[0], fails

    text = data.decode("ascii")
    lines = text.split("\r\n")
    # The lines that are not comments: what the INF says, not its head.
    active = "\r\n".join(l for l in lines if not l.strip().startswith(";"))

    # The head comment, as rdcuprnm.inf has one.
    first = None
    for raw in lines:
        if raw.strip():
            first = raw.strip()
            break
    head = []
    for raw in lines:
        t = raw.strip()
        if t.startswith(";"):
            head.append(t)
        elif t:
            break
    want(first is not None and first.startswith(";"),
         "the file begins with its head comment")
    want(len(head) >= 3, "the head comment has three lines or more")
    want(any("PTP" in h for h in head) and any("ME" in h for h in head),
         "the head comment names PTP and ME")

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
        if "=" not in t:
            fails.append("%s: line %d: %r is not a key=value line"
                         % (label, number, t))
            continue
        key, value = t.split("=", 1)
        sections[current]["entries"].append(
            (number, key.strip(), value.strip()))

    def entries(section):
        found = sections.get(section.casefold())
        return found["entries"] if found else None

    def values(section_entries, key):
        return [v for (_, k, v) in section_entries
                if k.casefold() == key.casefold()]

    def one(section_entries, key, expected, section):
        got = values(section_entries, key)
        want(len(got) == 1, "[%s] %s: %d entries, expected one"
             % (section, key, len(got)))
        if len(got) == 1:
            want(got[0] == expected, "[%s] %s: %r, expected %r"
                 % (section, key, got[0], expected))

    def guid(section_entries, key, expected, section):
        got = values(section_entries, key)
        want(len(got) == 1, "[%s] %s: %d entries, expected one"
             % (section, key, len(got)))
        if len(got) == 1:
            want(got[0].upper() == expected.upper(),
                 "[%s] %s: %r, expected %r"
                 % (section, key, got[0], expected))

    def keys_are(section_entries, expected, section):
        got = [k for (_, k, _) in section_entries]
        want(len(got) == len(expected)
             and set(k.casefold() for k in got)
             == set(k.casefold() for k in expected),
             "[%s]: keys %s, expected %s"
             % (section, got, list(expected)))

    # The sections are the INF's own seven and no others.
    got_sections = set(s["name"].casefold() for s in sections.values())
    want(got_sections == set(n.casefold() for n in INF_SECTIONS),
         "sections %s, expected %s"
         % (sorted(s["name"] for s in sections.values()), list(INF_SECTIONS)))

    # [Version]
    version = entries("Version")
    want(version is not None, "no [Version]")
    if version is not None:
        keys_are(version, VERSION_KEYS, "Version")
        one(version, "Signature", '"$CHICAGO$"', "Version")
        one(version, "LayoutFile", "Layout.inf, Layout1.inf, Layout2.inf",
            "Version")
        one(version, "Class", "Image", "Version")
        one(version, "ClassGUID",
            "{6bdd1fc6-810f-11d0-bec7-08002be2092f}", "Version")
        one(version, "Provider", "%Provider%", "Version")
        one(version, "DriverVer", "@DRIVERVER_DATE@," + read_version(), "Version")

    # [Manufacturer] and [Models]: one model, the class id alone.
    manufacturer = entries("Manufacturer")
    want(manufacturer is not None, "no [Manufacturer]")
    if manufacturer is not None:
        keys_are(manufacturer, ("%Provider%",), "Manufacturer")
        one(manufacturer, "%Provider%", "Models", "Manufacturer")
    models = entries("Models")
    want(models is not None, "no [Models]")
    if models is not None:
        want(len(models) == 1, "[Models]: %d models, expected one"
             % len(models))
        if len(models) == 1:
            _, key, value = models[0]
            want(key.casefold() == "%ptpcamera%",
                 "[Models]: %r, expected %%PtpCamera%%" % key)
            want(value.casefold() == ("RdcuPtpM," + MODEL_ID).casefold(),
                 "[Models]: %r, expected %r"
                 % (value, "RdcuPtpM," + MODEL_ID))
    want(active.upper().count(MODEL_ID.upper()) == 1,
         "the class id appears once")
    want("VID_" not in active.upper(), "names no vendor id")

    # [RdcuPtpM]: the shape of kdk2x0.inf's [DC15740], with ME's values.
    model = entries("RdcuPtpM")
    want(model is not None, "no [RdcuPtpM]")
    if model is not None:
        keys_are(model, MODEL_KEYS, "RdcuPtpM")
        one(model, "Include", "sti.inf", "RdcuPtpM")
        one(model, "Needs", "STI.PTPUSBSection", "RdcuPtpM")
        one(model, "DeviceData", "RdcuPtpM.DeviceData", "RdcuPtpM")
        one(model, "SubClass", "StillImage", "RdcuPtpM")
        one(model, "DeviceType", "2", "RdcuPtpM")
        one(model, "Capabilities", "0x35", "RdcuPtpM")
        one(model, "Events", "RdcuPtpM.Events", "RdcuPtpM")
        for key in FORBIDDEN_KEYS:
            want(not values(model, key), "[RdcuPtpM] has no %s" % key)

    # Every section the INF references: its own sections exist; the one
    # section it Needs is one record 0045 names in ME's sti.inf.
    for need in values(model or [], "Needs"):
        want(need in ME_SECTIONS,
             "[RdcuPtpM] Needs %s, which record 0045 names in ME's sti.inf"
             % need)
    for key in ("DeviceData", "Events"):
        for ref in values(model or [], key):
            want(ref.casefold() in sections,
                 "[RdcuPtpM] %s names [%s], which does not exist"
                 % (key, ref))
    for absent in ME_SECTIONS_ABSENT:
        want(absent not in ME_SECTIONS,
             "%s is not a section of ME's sti.inf (record 0045)" % absent)
    want("STI.USBSection.Services".casefold() not in active.casefold(),
         "does not name STI.USBSection.Services")
    want(not any(s["name"].upper().endswith(".SERVICES")
                 for s in sections.values()), "no .Services section")

    # No file of its own and no registry value of its own.
    all_keys = set(k.casefold() for s in sections.values()
                   for (_, k, _) in s["entries"])
    for key in FORBIDDEN_KEYS:
        want(key.casefold() not in all_keys, "no %s anywhere" % key)
    for s in sections.values():
        upper = s["name"].upper()
        want(not (upper.endswith(".FILES") or upper.endswith(".ADDREG")
                  or upper.endswith(".HW") or upper.endswith(".SERVICES")),
             "no section [%s]" % s["name"])

    # [RdcuPtpM.DeviceData]: the values of ME's [STI.PTPUSBDeviceData].
    device = entries("RdcuPtpM.DeviceData")
    want(device is not None, "no [RdcuPtpM.DeviceData]")
    if device is not None:
        keys_are(device, [k for (k, _, _) in ME_DEVICE_DATA],
                 "RdcuPtpM.DeviceData")
        for key, expected, is_guid in ME_DEVICE_DATA:
            if is_guid:
                guid(device, key, expected, "RdcuPtpM.DeviceData")
            else:
                one(device, key, expected, "RdcuPtpM.DeviceData")

    # [RdcuPtpM.Events]: the two events of ME's [STI.PTPUSBDeviceEvents].
    events = entries("RdcuPtpM.Events")
    want(events is not None, "no [RdcuPtpM.Events]")
    if events is not None:
        keys_are(events, ("Connected", "Disconnected"), "RdcuPtpM.Events")
        for key, expected in (("Connected", ME_CONNECTED),
                              ("Disconnected", ME_DISCONNECTED)):
            got = values(events, key)
            want(len(got) == 1, "[RdcuPtpM.Events] %s: %d entries, expected one"
                 % (key, len(got)))
            if len(got) != 1:
                continue
            parts = [p.strip() for p in got[0].split(",")]
            want(len(parts) == 3,
                 "[RdcuPtpM.Events] %s: %r, expected name,guid,*"
                 % (key, got[0]))
            if len(parts) != 3:
                continue
            want(parts[0].startswith("%") and parts[0].endswith("%")
                 and len(parts[0]) > 2,
                 "[RdcuPtpM.Events] %s: %r is not a %%string%%"
                 % (key, parts[0]))
            want(parts[1].upper() == expected.upper(),
                 "[RdcuPtpM.Events] %s: %r, expected %r"
                 % (key, parts[1], expected))
            want(parts[2] == "*",
                 "[RdcuPtpM.Events] %s: %r, expected *" % (key, parts[2]))

    # [Strings]: the display name and every %string% used.
    strings = entries("Strings")
    want(strings is not None, "no [Strings]")
    if strings is not None:
        keys_are(strings, ("Provider", "PtpCamera", "CameraConnected",
                           "CameraDisconnected"), "Strings")
        one(strings, "Provider", '"Retro Driver Consortium"', "Strings")
        one(strings, "PtpCamera", '"%s"' % MODEL_NAME, "Strings")
        for (_, key, value) in strings:
            want(value.startswith('"') and value.endswith('"')
                 and len(value) > 2, "[Strings] %s is quoted and not empty"
                 % key)
        defined = set(k.casefold() for (_, k, _) in strings)
        used = set(m.casefold() for m in KEY_RE.findall(active))
        want(not (used - defined),
             "every %%string%% is defined; missing %s"
             % sorted(used - defined))
        want(not (defined - used),
             "every [Strings] entry is used; unused %s"
             % sorted(defined - used))

    return checks[0], fails


def replace(data, old, new):
    count = data.count(old)
    if count != 1:
        raise ValueError("%r appears %d times, expected once" % (old, count))
    return data.replace(old, new, 1)


def remove_line(data, line):
    return replace(data, line + b"\r\n", b"")


def append_section(data, block):
    return data.rstrip(b"\r\n") + b"\r\n\r\n" + block + b"\r\n"


def add_model_line(data, line):
    return replace(
        data,
        b"%PtpCamera%=RdcuPtpM," + MODEL_ID.encode("ascii") + b"\r\n",
        b"%PtpCamera%=RdcuPtpM," + MODEL_ID.encode("ascii") + b"\r\n"
        + line + b"\r\n")


def add_model_key(data, line):
    return replace(data, b"Capabilities=0x35\r\n",
                   b"Capabilities=0x35\r\n" + line + b"\r\n")


def drop_head_comment(data):
    lines = data.split(b"\r\n")
    first = 0
    while first < len(lines) and lines[first].strip().startswith(b";"):
        first += 1
    if first == 0:
        raise ValueError("the file does not begin with a comment")
    return b"\r\n".join(lines[first:])


# Each altered copy is a function of the INF's bytes; each must be caught.
MUTANTS = (
    ("the model id's protocol changed",
     lambda d: replace(d, b"Prot_01", b"Prot_02")),
    ("the model id's class changed",
     lambda d: replace(d, b"Class_06", b"Class_07")),
    ("a vendor and product id in the model id",
     lambda d: replace(d, MODEL_ID.encode("ascii"),
                       b"USB\\VID_040A&PID_0140")),
    ("Needs STI.USBSection",
     lambda d: replace(d, b"Needs=STI.PTPUSBSection",
                       b"Needs=STI.USBSection")),
    ("a .Services section",
     lambda d: append_section(d, b"[RdcuPtpM.Services]\r\n"
                                 b"Include=sti.inf\r\n"
                                 b"Needs=STI.USBSection.Services")),
    ("a Services value",
     lambda d: replace(d, b"Events=RdcuPtpM.Events\r\n",
                       b"Events=RdcuPtpM.Events\r\n"
                       b"Services=RdcuPtpM.Services\r\n")),
    ("an AddReg value and section",
     lambda d: append_section(
         add_model_key(d, b"AddReg=RdcuPtpM.AddReg"),
         b"[RdcuPtpM.AddReg]\r\nHKR,,DevLoader,,*NTKERN")),
    ("a CopyFiles value and section",
     lambda d: append_section(
         add_model_key(d, b"CopyFiles=RdcuPtpM.Files"),
         b"[RdcuPtpM.Files]\r\nptpusd.dll")),
    ("a second model line",
     lambda d: add_model_line(
         d, b"%PtpCamera2%=RdcuPtpM," + MODEL_ID.encode("ascii"))),
    ("a vendor id model line",
     lambda d: add_model_line(d, b"%OtherCamera%=RdcuPtpM,"
                                 b"USB\\VID_040A&PID_0140")),
    ("an unknown section",
     lambda d: append_section(d, b"[RdcuPtpM.HW]")),
    ("the class GUID changed",
     lambda d: replace(d, b"ClassGUID={6bdd1fc6-810f-11d0-bec7-08002be2092f}",
                       b"ClassGUID={36FC9E60-C465-11CF-8056-444553540000}")),
    ("the class changed to USB",
     lambda d: replace(d, b"Class=Image", b"Class=USB")),
    ("the provider changed",
     lambda d: replace(d, b'"Retro Driver Consortium"', b'"Another Vendor"')),
    ("the DriverVer date changed",
     lambda d: replace(d, b"@DRIVERVER_DATE@", b"01/02/2026")),
    ("the DriverVer version changed",
     lambda d: replace(d, ("@DRIVERVER_DATE@," + read_version()).encode("ascii"),
                       b"@DRIVERVER_DATE@,999.0.0")),
    ("no LayoutFile",
     lambda d: remove_line(d, b"LayoutFile=Layout.inf, Layout1.inf, "
                              b"Layout2.inf")),
    ("the display name changed",
     lambda d: replace(d, b'"Digital still camera (PTP) (RDC)"',
                       b'"Digital camera (RDC)"')),
    ("DeviceData's Model changed",
     lambda d: replace(d, b"Model=PIMA15740", b"Model=DCPTP")),
    ("DeviceData's Server changed",
     lambda d: replace(d, b"Server=local", b"Server=network")),
    ("DeviceData's UI DLL changed",
     lambda d: replace(d, b"UI DLL=sti.dll", b"UI DLL=ptpusd.dll")),
    ("DeviceData's UI Class ID changed",
     lambda d: replace(d, b"UI Class ID={4DB1AD10-3391-11D2-9A33-00C04FA36145}",
                       b"UI Class ID={B5EE90B0-D5C5-11D2-82D5-00C04F8EC183}")),
    ("DeviceData's TransportCLSID changed",
     lambda d: replace(d, b"TransportCLSID={65aab96d-71b5-44d1-ab9e-488f730e7870}",
                       b"TransportCLSID={00000000-0000-0000-0000-000000000000}")),
    ("DeviceData's Server line removed",
     lambda d: remove_line(d, b"Server=local")),
    ("an extra DeviceData value",
     lambda d: replace(d, b"UI DLL=sti.dll\r\n",
                       b"UI DLL=sti.dll\r\nExtra=1\r\n")),
    ("the connected event's GUID changed",
     lambda d: replace(d, ME_CONNECTED.encode("ascii"),
                       b"{00000000-0000-0000-0000-000000000000}")),
    ("the disconnected event's GUID changed",
     lambda d: replace(d, ME_DISCONNECTED.encode("ascii"),
                       b"{00000000-0000-0000-0000-000000000000}")),
    ("the disconnected event line removed",
     lambda d: remove_line(d, b"Disconnected=%CameraDisconnected%,"
                              b"{143E4E83-6497-11d2-A231-00C04FA31809},*")),
    ("an event name not in [Strings]",
     lambda d: replace(d, b"%CameraConnected%", b"%NoSuchString%")),
    ("Events names a missing section",
     lambda d: replace(d, b"Events=RdcuPtpM.Events",
                       b"Events=RdcuPtpM.Events2")),
    ("Capabilities changed",
     lambda d: replace(d, b"Capabilities=0x35", b"Capabilities=0x36")),
    ("SubClass changed",
     lambda d: replace(d, b"SubClass=StillImage", b"SubClass=Other")),
    ("DeviceType changed",
     lambda d: replace(d, b"DeviceType=2", b"DeviceType=1")),
    ("the signature of the NT family",
     lambda d: replace(d, b'"$CHICAGO$"', b'"$Windows NT$"')),
    ("the head comment removed",
     drop_head_comment),
    ("a byte of 0x80 or above",
     lambda d: replace(d, b"Class=Image\r\n", b"Class=\xc3Image\r\n")),
    ("an LF with no CR",
     lambda d: replace(d, b"Class=Image\r\n", b"Class=Image\n")),
    ("a CR with no LF",
     lambda d: replace(d, b"Class=Image\r\n", b"Class=Image\r")),
)


def main(argv):
    parser = argparse.ArgumentParser(
        description="Check the Windows ME PTP camera INF (record 0045).")
    parser.add_argument("--inf", default=DEFAULT_INF,
                        help="the INF to check")
    parser.add_argument("--self-test", action="store_true",
                        help="also check altered copies, each of which must "
                             "be caught")
    args = parser.parse_args(argv)

    path = os.path.normpath(args.inf)
    try:
        with open(path, "rb") as handle:
            data = handle.read()
    except OSError as error:
        print("FAIL: cannot read %s: %s" % (path, error))
        return 1

    label = os.path.basename(path)
    checks, fails = check_bytes(data, label)
    for failure in fails:
        print("FAIL: " + failure)
    if not args.self_test:
        if fails:
            print("check-ptpinf: %d checks, %d failures" % (checks, len(fails)))
            return 1
        print("OK: check-ptpinf: %s, %d checks, no failures" % (label, checks))
        return 0

    bad = 0
    if fails:
        print("FAIL: the INF itself: %d failures" % len(fails))
        bad += 1
    caught = 0
    for name, mutate in MUTANTS:
        try:
            altered = mutate(data)
        except (ValueError, TypeError) as error:
            print("FAIL: altered copy %r could not be made: %s"
                  % (name, error))
            bad += 1
            continue
        _, altered_fails = check_bytes(altered, "altered copy: " + name)
        if altered_fails:
            caught += 1
        else:
            print("FAIL: altered copy %r passed the check" % name)
            bad += 1
    total = len(MUTANTS)
    if bad:
        print("FAIL: check-ptpinf self-test: %d checks on the INF, %d "
              "failures; %d of %d altered copies caught"
              % (checks, len(fails), caught, total))
        return 1
    print("OK: check-ptpinf self-test: %d checks on the INF, no failures; "
          "%d of %d altered copies caught" % (checks, caught, total))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
