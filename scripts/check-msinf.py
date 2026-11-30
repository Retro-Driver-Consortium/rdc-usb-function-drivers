#!/usr/bin/env python3
# check-msinf.py - the storage installation files: the front end's
# src/basic/storage/rdcumsc.inf and the manufacturer set's
# src/manufacturer/inf/rdcurtsm.inf (design record 0022, section 15;
# roadmap questions 1230 to 1232).
#
#   python -B scripts/check-msinf.py               check the two INFs
#   python -B scripts/check-msinf.py --self-test   check them, then each
#                                                   altered copy, each of
#                                                   which must be caught
#
# What is held:
#   - both: ASCII with CRLF, no control byte other than TAB; every %key%
#     used is a key of [Strings];
#   - rdcumsc.inf: [Models] the class rows of the unit core (Bulk-Only for
#     subclasses 02h, 05h and 06h, CBI, and UFI; record 0029, section 9.1),
#     and none of the Realtek readers' ids (question 1232);
#   - rdcurtsm.inf: [Models] the three Realtek readers' ids
#     USB\VID_0BDA&PID_0129, USB\VID_0BDA&PID_0139 and USB\VID_0BDA&PID_0140,
#     each installed by RdcuMsc and named by one string ending (RDC), no
#     class line; its [Version] and [Manufacturer] rdcumsc.inf's; the text
#     from [SourceDisksNames] up to [Strings] rdcumsc.inf's, byte for byte;
#     its [Strings] rdcumsc.inf's less Bulk, Cbi and Ufi, with the readers'
#     name (question 1232).
#
# Exit 0 when every check passes; 1 otherwise.
#
# Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.

import argparse
import os
import re
import sys

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
CLASS_INF = os.path.join(ROOT, "src", "basic", "storage", "rdcumsc.inf")
MAKER_INF = os.path.join(ROOT, "src", "manufacturer", "inf", "rdcurtsm.inf")

CLASS_ROWS = (
    ("Bulk", "RdcuMsc", "USB\\Class_08&SubClass_02&Prot_50"),
    ("Bulk", "RdcuMsc", "USB\\Class_08&SubClass_05&Prot_50"),
    ("Bulk", "RdcuMsc", "USB\\Class_08&SubClass_06&Prot_50"),
    ("Cbi",  "RdcuMsc", "USB\\Class_08&SubClass_06&Prot_00"),
    ("Cbi",  "RdcuMsc", "USB\\Class_08&SubClass_06&Prot_01"),
    ("Ufi",  "RdcuMsc", "USB\\Class_08&SubClass_04&Prot_00"),
    ("Ufi",  "RdcuMsc", "USB\\Class_08&SubClass_04&Prot_01"),
    ("Ufi",  "RdcuMsc", "USB\\Class_08&SubClass_04&Prot_50"),
)
READER_IDS = ("USB\\VID_0BDA&PID_0129", "USB\\VID_0BDA&PID_0139", "USB\\VID_0BDA&PID_0140")
READER_KEY = "RtsxRdr"
CLASS_ONLY_STRINGS = ("Bulk", "Cbi", "Ufi")
# The one string that names every reader row of rdcurtsm.inf (question 1232).
READER_NAME = "RtsxRdr"
KEY_RE = re.compile(r"%([^%\r\n]+)%")


def text_checks(data, label, want):
    for i, b in enumerate(data):
        if b >= 0x80:
            want(False, "%s: byte 0x%02x at %d is not ASCII" % (label, b, i))
            return
        if b == 0x0D and (i + 1 >= len(data) or data[i + 1] != 0x0A):
            want(False, "%s: CR not followed by LF at %d" % (label, i))
            return
        if b == 0x0A and (i == 0 or data[i - 1] != 0x0D):
            want(False, "%s: LF without CR at %d" % (label, i))
            return
        if b < 0x20 and b not in (0x09, 0x0D, 0x0A):
            want(False, "%s: control byte 0x%02x at %d" % (label, b, i))
            return
    want(True, "")


def sections(text):
    """{name: [lines without comments or blank lines]} and the order."""
    out, order, cur = {}, [], None
    for raw in text.split("\r\n"):
        line = raw.split(";", 1)[0].strip() if not raw.lstrip().startswith('"') else raw.strip()
        if not line:
            continue
        m = re.match(r"^\[([^\]]+)\]$", line)
        if m:
            cur = m.group(1)
            if cur in out:
                out[cur].append("\0duplicate")
            else:
                out[cur] = []
                order.append(cur)
            continue
        if cur is not None:
            out[cur].append(line)
    return out, order


def strings_of(sec):
    d = {}
    for line in sec.get("Strings", []):
        if "=" in line:
            k, v = line.split("=", 1)
            d[k.strip()] = v.strip()
    return d


def model_rows(sec, name):
    rows = []
    for line in sec.get(name, []):
        if "=" not in line:
            rows.append((None, None, line))
            continue
        left, right = line.split("=", 1)
        parts = [p.strip() for p in right.split(",")]
        rows.append((left.strip(), parts[0], parts[1:]))
    return rows


def check_pair(class_data, maker_data):
    """Returns (checks made, failures) for the bytes of the two INFs."""
    checks = [0]
    fails = []

    def want(condition, message):
        checks[0] += 1
        if not condition:
            fails.append(message)

    text_checks(class_data, "rdcumsc.inf", want)
    text_checks(maker_data, "rdcurtsm.inf", want)
    try:
        ct = class_data.decode("ascii")
        mt = maker_data.decode("ascii")
    except UnicodeDecodeError:
        return checks[0], fails or ["not ASCII"]
    cs, _ = sections(ct)
    ms, _ = sections(mt)
    for label, sec, text in (("rdcumsc.inf", cs, ct), ("rdcurtsm.inf", ms, mt)):
        want(not any("\0duplicate" in v for v in sec.values()), "%s: a section twice" % label)
        keys = strings_of(sec)
        body = text.split("[Strings]", 1)[0]
        used = set(KEY_RE.findall("\n".join(l.split(";", 1)[0] for l in body.split("\r\n"))))
        missing = sorted(k for k in used if k not in keys and not k.isdigit())
        want(not missing, "%s: %%key%% with no string: %s" % (label, ", ".join(missing)))
        want(sec.get("Manufacturer") == ["%Provider%=Models"],
             "%s: [Manufacturer] is not %%Provider%%=Models" % label)

    # the class INF: the unit core's class rows, and no reader id
    rows = model_rows(cs, "Models")
    want([(r[1], r[2]) for r in rows] == [("RdcuMsc", [i]) for _, _, i in CLASS_ROWS],
         "rdcumsc.inf: [Models] is not the class rows of the unit core")
    for i in READER_IDS:
        want(i not in ct, "rdcumsc.inf: names a reader id %s" % i)

    # the manufacturer INF (question 1232)
    rows = model_rows(ms, "Models")
    want([(r[1], r[2]) for r in rows] == [("RdcuMsc", [i]) for i in READER_IDS],
         "rdcurtsm.inf: [Models] is not the three Realtek readers' ids")
    seen = set()
    mstr = strings_of(ms)
    for key, install, ids in rows:
        want(install == "RdcuMsc", "rdcurtsm.inf: a row not installed by RdcuMsc: %s" % (key,))
        want(isinstance(ids, list) and len(ids) == 1 and ids[0] in READER_IDS,
             "rdcurtsm.inf: a row whose id is not one reader's USB\\VID_0BDA&PID_nnnn: %s" % (ids,))
        if isinstance(ids, list) and ids:
            want(ids[0].upper() not in seen, "rdcurtsm.inf: %s listed twice" % ids[0])
            seen.add(ids[0].upper())
        k = (key or "").strip("%")
        want(key is not None and key.startswith("%") and key.endswith("%") and k in mstr and
             mstr[k].endswith(' (RDC)"'), "rdcurtsm.inf: a row's name is not a string ending (RDC): %s" % (key,))
        want(key == "%" + READER_NAME + "%",
             "rdcurtsm.inf: a row not named by the one readers' string %%%s%%: %s" % (READER_NAME, key))
    want("USB\\Class_" not in mt, "rdcurtsm.inf: a class line")
    want(ms.get("Version") == cs.get("Version"), "rdcurtsm.inf: [Version] is not rdcumsc.inf's")

    def install_text(t):
        i = t.find("[SourceDisksNames]")
        j = t.find("[Strings]")
        return t[i:j] if 0 <= i < j else None
    a, b = install_text(ct), install_text(mt)
    want(a is not None and a == b,
         "rdcurtsm.inf: the text from [SourceDisksNames] up to [Strings] is not rdcumsc.inf's")
    cstr = strings_of(cs)
    want(all(k in cstr for k in CLASS_ONLY_STRINGS), "rdcumsc.inf: no Bulk, Cbi or Ufi string")
    shared = dict((k, v) for k, v in cstr.items() if k not in CLASS_ONLY_STRINGS)
    want(READER_NAME in mstr and dict((k, v) for k, v in mstr.items() if k != READER_NAME) == shared,
         "rdcurtsm.inf: [Strings] is not rdcumsc.inf's less Bulk, Cbi and Ufi, with the readers' name")
    return checks[0], fails


ALTERED = (
    ("maker INF: a second reader name", "m",
     "%RtsxRdr%=RdcuMsc,USB\\VID_0BDA&PID_0139",
     "%OtherRdr%=RdcuMsc,USB\\VID_0BDA&PID_0139"),
    ("maker INF: a second reader name with its string", "m",
     'RtsxRdr="Realtek USB card reader (RDC)"',
     'RtsxRdr="Realtek USB card reader (RDC)"\r\nOtherRdr="Another reader (RDC)"'),
    ("class INF: a reader id added", "c",
     "%Ufi%=RdcuMsc,USB\\Class_08&SubClass_04&Prot_50",
     "%Ufi%=RdcuMsc,USB\\Class_08&SubClass_04&Prot_50\r\n%RtsxRdr%=RdcuMsc,USB\\VID_0BDA&PID_0129"),
    ("class INF: the Bulk-Only 06h row dropped", "c",
     "%Bulk%=RdcuMsc,USB\\Class_08&SubClass_06&Prot_50\r\n", ""),
    ("maker INF: a class line", "m",
     "%RtsxRdr%=RdcuMsc,USB\\VID_0BDA&PID_0129",
     "%RtsxRdr%=RdcuMsc,USB\\VID_0BDA&PID_0129\r\n%Bulk%=RdcuMsc,USB\\Class_08&SubClass_06&Prot_50"),
    ("maker INF: another reader's id", "m",
     "USB\\VID_0BDA&PID_0140", "USB\\VID_0BDA&PID_0150"),
    ("maker INF: a whole device's id", "m",
     "USB\\VID_0BDA&PID_0129", "USB\\VID_0BDA&PID_0129&MI_00"),
    ("maker INF: another install section", "m",
     "%RtsxRdr%=RdcuMsc,USB\\VID_0BDA&PID_0129", "%RtsxRdr%=RdcuMscX,USB\\VID_0BDA&PID_0129"),
    ("maker INF: the setting dropped", "m",
     "HKR,,RdcUsbStorageMaxTransferKB,0x00000003,00,00,00,00\r\n", ""),
    ("maker INF: the setting's value changed", "m",
     "HKR,,RdcUsbStorageMaxTransferKB,0x00000003,00,00,00,00",
     "HKR,,RdcUsbStorageMaxTransferKB,0x00000003,01,00,00,00"),
    ("maker INF: a shared string changed", "m",
     'Disk="Retro Driver Consortium drivers"', 'Disk="Retro Driver Consortium"'),
    ("maker INF: a row's name with no string", "m",
     'RtsxRdr="Realtek USB card reader (RDC)"\r\n', ""),
    ("maker INF: a row's name without (RDC)", "m",
     'RtsxRdr="Realtek USB card reader (RDC)"', 'RtsxRdr="Realtek USB card reader"'),
    ("maker INF: another class", "m", "Class=USB", "Class=DiskDrive"),
    ("maker INF: a row twice", "m",
     "%RtsxRdr%=RdcuMsc,USB\\VID_0BDA&PID_0129",
     "%RtsxRdr%=RdcuMsc,USB\\VID_0BDA&PID_0129\r\n%RtsxRdr%=RdcuMsc,USB\\VID_0BDA&PID_0129"),
    ("maker INF: the ClassGUID changed", "m",
     "ClassGUID={36FC9E60-C465-11CF-8056-444553540000}", "ClassGUID={00000000-0000-0000-0000-000000000000}"),
    ("maker INF: a line ended by LF alone", "m", "[Models]\r\n", "[Models]\n"),
    ("maker INF: a byte that is not ASCII", "m", "[Models]\r\n", "[Models]\xe9\r\n"),
)


def main():
    ap = argparse.ArgumentParser(description="the storage installation files")
    ap.add_argument("--self-test", action="store_true")
    a = ap.parse_args()
    with open(CLASS_INF, "rb") as f:
        cd = f.read()
    with open(MAKER_INF, "rb") as f:
        md = f.read()
    checks, fails = check_pair(cd, md)
    for x in fails:
        print("FAIL: " + x)
    if fails:
        print("check-msinf: %d checks, %d failures" % (checks, len(fails)))
        return 1
    print("OK: check-msinf: rdcumsc.inf and rdcurtsm.inf, %d checks, no failures" % checks)
    if not a.self_test:
        return 0
    missed = []
    for name, which, old, new in ALTERED:
        src = (cd if which == "c" else md).decode("ascii")
        if src.count(old) != 1:
            missed.append("%s: its fragment is not in the file once" % name)
            continue
        alt = src.replace(old, new).encode("latin-1")
        _, f2 = check_pair(alt, md) if which == "c" else check_pair(cd, alt)
        if not f2:
            missed.append("%s: not caught" % name)
    for x in missed:
        print("FAIL: altered copy " + x)
    if missed:
        print("FAIL: check-msinf self-test: %d of %d altered copies not caught" % (len(missed), len(ALTERED)))
        return 1
    print("OK: check-msinf self-test: %d of %d altered copies caught" % (len(ALTERED), len(ALTERED)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
