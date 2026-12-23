#!/usr/bin/env python3
# check-infcat.py - the catalog each installation file of src/ names, by
# the rule rdc-usb-windows's packages hold them to (its scripts\
# make-packages.ps1, the family catalog rule, and scripts\sign-test.ps1): a
# file that installs a .sys on 64-bit Windows names its 64-bit catalog with
# CatalogFile.NTamd64 alone, so that the 64-bit package is accepted and its
# catalog made; no file names a catalog for x86 (a bare CatalogFile,
# CatalogFile.NT or CatalogFile.NTx86), no 32-bit catalog being made (that
# repository's question 44); a file that installs no .sys names none.
#
#   python -B scripts/check-infcat.py               check the files
#   python -B scripts/check-infcat.py --self-test   check them, then each
#                                                   altered copy, each of
#                                                   which must be caught
#
# The files of candidate/ are not read. No file of Windows is read here.
# Exit 0 when every check passes; 1 otherwise.
#
# Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.

import argparse
import os
import re
import sys

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")

# The templates that name a catalog for 64-bit Windows. The UAS lab twin
# retains the shipped catalog directive and has no amd64 model.
# Every other INF in src/ must name no catalog.
CATALOGS = {
    "src/basic/uas/rdcuas.inf": "rdcuas.cat",
    "src/basic/uas/lab/rdcuasmp.inf": "rdcuas.cat",
    "src/class/audio/rdcuaud.inf": "rdcuaud.cat",
    "src/class/midi/rdcumidi.inf": "rdcumidi.cat",
    "src/class/serial/rdcuser2.inf": "rdcuser.cat",
    "src/class/serial/rdcuserc.inf": "rdcuser.cat",
    "src/manufacturer/gamepad/rdcupad/rdcupadx.inf": "rdcupad.cat",
    "src/manufacturer/inf/rdcumidm.inf": "rdcumidm.cat",
}


def version_catalogs(text):
    """[(key, value)] of the catalog keys of [Version], comments dropped."""
    out, cur = [], None
    for raw in text.split("\n"):
        line = raw.split(";", 1)[0].strip()
        if not line:
            continue
        m = re.match(r"^\[([^\]]+)\]$", line)
        if m:
            cur = m.group(1).strip().lower()
            continue
        if cur == "version" and "=" in line:
            k, v = line.split("=", 1)
            if k.strip().lower().startswith("catalogfile"):
                out.append((k.strip(), v.strip().strip('"')))
    return out


def check_one(rel, data):
    """Failures for the bytes of one file."""
    try:
        text = data.decode("ascii")
    except UnicodeDecodeError:
        return ["%s: not ASCII" % rel]
    cats = version_catalogs(text)
    want = CATALOGS.get(rel)
    if want is None:
        return ["%s: names a catalog %r, but installs no .sys on 64-bit Windows" % (rel, cats)] if cats else []
    if len(cats) != 1 or cats[0][0].lower() != "catalogfile.ntamd64" or cats[0][1].lower() != want.lower():
        return ["%s: catalog keys %r, expected CatalogFile.NTamd64=%s alone" % (rel, cats, want)]
    return []


def files():
    out = []
    for base, dirs, names in os.walk(os.path.join(ROOT, "src")):
        for n in names:
            if n.lower().endswith(".inf"):
                out.append(os.path.relpath(os.path.join(base, n), ROOT).replace(os.sep, "/"))
    return sorted(out)


def altered(datas):
    """(name, rel, bytes) altered copies, each of which must be caught."""
    uas = "src/basic/uas/rdcuas.inf"
    aud = "src/class/audio/rdcuaud.inf"
    pad = "src/manufacturer/gamepad/rdcupad/rdcupadx.inf"
    cdc = "src/class/inf/rdcucdc.inf"
    ser = "src/class/serial/rdcuserc.inf"
    a = datas[aud]
    p = datas[pad]
    yield "rdcuaud.inf: its catalog removed", aud, a.replace(b"CatalogFile.NTamd64=rdcuaud.cat\r\n", b"")
    yield "rdcuaud.inf: named for every architecture", aud, a.replace(b"CatalogFile.NTamd64=", b"CatalogFile=")
    yield "rdcuaud.inf: named for .NT", aud, a.replace(b"CatalogFile.NTamd64=", b"CatalogFile.NT=")
    yield "rdcupadx.inf: an x86 catalog added", pad, p.replace(
        b"CatalogFile.NTamd64=rdcupad.cat\r\n", b"CatalogFile.NTamd64=rdcupad.cat\r\nCatalogFile.NTx86=rdcupad.cat\r\n")
    yield "rdcupadx.inf: the catalog misnamed", pad, p.replace(b"=rdcupad.cat", b"=rdcupadx.cat")
    yield "rdcuas.inf: its catalog removed", uas, datas[uas].replace(b"CatalogFile.NTamd64=rdcuas.cat\r\n", b"")
    yield "rdcuserc.inf: its catalog removed", ser, datas[ser].replace(b"CatalogFile.NTamd64=rdcuser.cat\r\n", b"")
    yield "rdcuserc.inf: named for x86 too", ser, datas[ser].replace(
        b"CatalogFile.NTamd64=rdcuser.cat\r\n", b"CatalogFile.NTamd64=rdcuser.cat\r\nCatalogFile.NTx86=rdcuser.cat\r\n")
    yield "rdcucdc.inf: an INF-only file naming a catalog", cdc, datas[cdc].replace(
        b"[Version]\r\n", b"[Version]\r\nCatalogFile.NTamd64=rdcucdc.cat\r\n", 1)


def main(argv):
    ap = argparse.ArgumentParser(description="the catalogs the installation files name")
    ap.add_argument("--self-test", action="store_true")
    a = ap.parse_args(argv)
    datas = {}
    fails = []
    for rel in files():
        with open(os.path.join(ROOT, rel), "rb") as f:
            datas[rel] = f.read()
        fails += check_one(rel, datas[rel])
    for rel in CATALOGS:
        if rel not in datas:
            fails.append("%s: listed, not found" % rel)
    for x in fails:
        print("FAIL: " + x)
    if fails:
        print("check-infcat: %d files, %d failures" % (len(datas), len(fails)))
        return 1
    print("OK: check-infcat: %d files, %d naming a 64-bit catalog, no failures" % (len(datas), len(CATALOGS)))
    if not a.self_test:
        return 0
    total = caught = 0
    for name, rel, data in altered(datas):
        total += 1
        if data == datas[rel]:
            print("FAIL: altered copy %r could not be made" % name)
            continue
        if check_one(rel, data):
            caught += 1
        else:
            print("FAIL: altered copy %r passed" % name)
    if caught != total:
        print("FAIL: check-infcat self-test: %d of %d altered copies caught" % (caught, total))
        return 1
    print("OK: check-infcat self-test: %d of %d altered copies caught" % (caught, total))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
