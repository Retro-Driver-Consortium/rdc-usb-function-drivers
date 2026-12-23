#!/usr/bin/env python3
"""Check the active release stamps, or sync the numeric INF fields."""

# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.

import argparse
import os
from pathlib import Path
import re
import sys

ROOT = Path(__file__).resolve().parents[1]
HEADER = ROOT / "src/include/rdcuver.h"
COMPONENTS = ("MAJOR", "MINOR", "BUILD", "REVISION")
INF_LINE = re.compile(r"^(\s*DriverVer[ \t]*=[ \t]*)([^;\r\n]*?)([ \t]*(?:;.*)?)$",
                      re.IGNORECASE)
DATE_TOKEN = "@DRIVERVER_DATE@"
MINIPORT = "src/class/net/rdcutnet/rdcutnet.c"
MINIPORT_STAMP = ("case OID_GEN_VENDOR_DRIVER_VERSION: "
                  "v = ((ULONG)RDCU_VERSION_MAJOR << 16) | RDCU_VERSION_MINOR; break;")
DDB_FIELDS = "0, 0x400, 0, RDCU_VERSION_MAJOR, RDCU_VERSION_MINOR,"
UNVERSIONED_INFS = {
    "src/class/net/rdcutnet/rdcutnet.inf", "tests/guests/msprobe/RDCUMSP.INF",
    "tests/guests/msprobe/RDCUMSPC.INF", "tests/guests/winwdm/RDCUMST.INF",
    "tests/guests/winwdm/RDCUSRT.INF", "tests/guests/devleg/RDCUHDT.INF",
}
DDBS = {
    "src/basic/storage/rdcumsbv.c": "RDCUMSBV_DDB",
    "src/basic/storage/rdcumsio.c": "RDCUMSIO_DDB",
}


def read_version():
    text = HEADER.read_text(encoding="ascii")
    names = ["RDCU_VERSION_" + part for part in COMPONENTS]
    parts = []
    for name, limit in zip(names, (255, 255, 65535, 65535)):
        values = re.findall(r"^#define " + name + r" (0|[1-9][0-9]*)$", text, re.M)
        if len(values) != 1 or int(values[0]) > limit:
            raise ValueError(f"{HEADER}: invalid {name}")
        parts.append(values[0])
    derived = {
        "TUPLE": ",".join(names),
        "STRINGIZE_(x)": "#x",
        "STRINGIZE(x)": "RDCU_VERSION_STRINGIZE_(x)",
        "STRING": ' "." '.join(f"RDCU_VERSION_STRINGIZE({name})" for name in names) + r' "\0"',
    }
    for name, expression in derived.items():
        if f"#define RDCU_VERSION_{name} {expression}" not in text.splitlines():
            raise ValueError(f"{HEADER}: invalid RDCU_VERSION_{name}")
    return ".".join(parts)


def inf_errors(path, lines, version, sync=False):
    matches = [(i, m) for i, line in enumerate(lines)
               if (m := INF_LINE.fullmatch(line))]
    if not matches and path in UNVERSIONED_INFS:
        return []
    if len(matches) != 1:
        return [f"{path}: expected one DriverVer, found {len(matches)}"]
    i, match = matches[0]
    expected = f"{DATE_TOKEN},{version}"
    if match[2] == expected:
        return []
    if sync and re.fullmatch(r"@DRIVERVER_DATE@,[0-9]+(?:\.[0-9]+){3}", match[2]):
        lines[i] = f"{match[1]}{expected}{match[3]}"
        return []
    return [f"{path}:{i + 1}: DriverVer is {match[2]!r}, expected {expected}"]


def source_errors(path, lines):
    checks = {}
    if path.lower().endswith(".rc"):
        if not any(re.search(r"\bVERSIONINFO\b", line, re.I) for line in lines):
            return []
        checks = {
            r"FILEVERSION\b": "FILEVERSION RDCU_VERSION_TUPLE",
            r"PRODUCTVERSION\b": "PRODUCTVERSION RDCU_VERSION_TUPLE",
            r'VALUE\s+"FileVersion"': 'VALUE "FileVersion", RDCU_VERSION_STRING',
            r'VALUE\s+"ProductVersion"': 'VALUE "ProductVersion", RDCU_VERSION_STRING',
        }
    elif path == MINIPORT:
        checks = {r"case\s+OID_GEN_VENDOR_DRIVER_VERSION\b": MINIPORT_STAMP}
    else:
        symbol = DDBS[path]
        checks = {rf"\w+\s+{symbol}\s*=": DDB_FIELDS}
    include = os.path.relpath(HEADER, ROOT / Path(path).parent).replace(os.sep, "/")
    errors = []
    if lines.count(f'#include "{include}"') != 1:
        errors.append(f"{path}: missing release version header")
    for pattern, expected in checks.items():
        matches = [i for i, line in enumerate(lines) if re.match(pattern, line.strip(), re.I)]
        if not matches:
            errors.append(f"{path}: missing {pattern}")
        for i in matches:
            if path in DDBS:
                number = i + 1
                actual = lines[number].strip() if number < len(lines) else ""
                valid = actual.startswith(expected)
            else:
                number = i
                valid = lines[i].strip() == expected
            if not valid:
                errors.append(f"{path}:{number + 1}: expected {expected}")
    for i, line in enumerate(lines, 1):
        if re.match(r"^\s*#\s*(?:define|undef)\s+RDCU_VERSION_", line):
            errors.append(f"{path}:{i}: redefines a release version macro")
    return errors


def self_test(version):
    path = "src/class/audio/example.rc"
    resource = ['#include "../../include/rdcuver.h"', "1 VERSIONINFO",
                "FILEVERSION RDCU_VERSION_TUPLE", "PRODUCTVERSION RDCU_VERSION_TUPLE",
                'VALUE "FileVersion", RDCU_VERSION_STRING',
                'VALUE "ProductVersion", RDCU_VERSION_STRING']
    assert not source_errors(path, resource)
    assert source_errors(path, resource[1:])
    for i in range(2, len(resource)):
        changed = resource.copy()
        changed[i] = changed[i].replace("RDCU_VERSION_TUPLE", "9,9,9,9")
        changed[i] = changed[i].replace("RDCU_VERSION_STRING", '"9.9.9.9"')
        assert source_errors(path, changed)
    ddb_path, symbol = next(iter(DDBS.items()))
    ddb = ['#include "../../include/rdcuver.h"', f"BV_DDB {symbol} = {{",
           DDB_FIELDS + " 0,"]
    assert not source_errors(ddb_path, ddb)
    assert source_errors(ddb_path, ddb[:2] + ["    0, 0x400, 0, 9, 9, 0,"])
    miniport = ['#include "../../../include/rdcuver.h"', MINIPORT_STAMP]
    assert not source_errors(MINIPORT, miniport)
    assert source_errors(MINIPORT, miniport[:1] +
                         ["case OID_GEN_VENDOR_DRIVER_VERSION: v = 0; break;"])
    inf = "src/example.inf"
    assert not inf_errors(inf, [f"DriverVer={DATE_TOKEN},{version}"], version)
    different = "9.9.9.9" if version != "9.9.9.9" else "8.8.8.8"
    lines = [f"DriverVer={DATE_TOKEN},{different}"]
    assert inf_errors(inf, lines, version)
    assert not inf_errors(inf, lines, version, sync=True)
    assert not inf_errors(inf, lines, version)
    assert inf_errors(inf, [], version)
    assert inf_errors(inf, lines * 2, version)
    assert inf_errors(inf, [f"DriverVer=bad,{version}"], version)
    print("release version self-test passed")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--sync-infs", action="store_true")
    mode.add_argument("--self-test", action="store_true")
    args = parser.parse_args()
    version = read_version()
    if args.self_test:
        self_test(version)
        return 0
    faults = []
    counts = {"INF": 0, "RC": 0, "C": 0}
    for directory in ("src", "tests"):
        for file in sorted((ROOT / directory).rglob("*")):
            path = file.relative_to(ROOT).as_posix()
            suffix = file.suffix.lower()
            if suffix in (".inf", ".inx"):
                original = file.read_text(encoding="ascii").splitlines()
                lines = original.copy()
                faults.extend(inf_errors(path, lines, version, args.sync_infs))
                counts["INF"] += any(INF_LINE.fullmatch(line) for line in lines)
                if lines != original:
                    file.write_bytes(("\r\n".join(lines) + "\r\n").encode("ascii"))
                    print(f"updated {path}")
            elif suffix == ".rc" or path in DDBS or path == MINIPORT:
                faults.extend(source_errors(path, file.read_text(encoding="ascii").splitlines()))
                counts["RC" if suffix == ".rc" else "C"] += 1
    for path in DDBS or path == MINIPORT:
        if not (ROOT / path).is_file():
            faults.append(f"{path}: missing versioned source")
    for fault in faults:
        print(f"FAIL: {fault}", file=sys.stderr)
    print(f"release version {version}: {counts['RC']} RC, {counts['INF']} INF and "
          f"{counts['C']} C files, {len(faults)} faults")
    return int(bool(faults))


if __name__ == "__main__":
    sys.exit(main())
