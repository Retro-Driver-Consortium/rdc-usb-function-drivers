#!/usr/bin/env python3
"""Check release image versions and the sound driver subtype."""

# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.

import argparse
from pathlib import Path
import struct
import sys

from release_version import ROOT, read_version

SUFFIXES = {".sys", ".dll", ".exe", ".pdr", ".vxd"}
VERSION_TYPE = 16
VERSION_KEYS = ("FileVersion", "ProductVersion")
SOUND_DRIVERS = {"rdcuaud.sys", "rdcumidi.sys", "rdcuuac1.sys"}
VFT2_DRV_SOUND = 0x9


def region(data, offset, size):
    if offset < 0 or size < 0 or offset + size > len(data):
        raise ValueError("truncated header or resource")
    return data[offset:offset + size]


def pe_resources(data, header):
    count, = struct.unpack_from("<H", data, header + 6)
    optional_size, = struct.unpack_from("<H", data, header + 20)
    optional = region(data, header + 24, optional_size)
    magic, = struct.unpack_from("<H", optional)
    directories = {0x10b: 96, 0x20b: 112}.get(magic)
    if directories is None:
        raise ValueError("unknown PE optional header")
    if struct.unpack_from("<I", optional, directories - 4)[0] <= 2:
        return
    address, size = struct.unpack_from("<II", optional, directories + 16)
    if not address and not size:
        return
    sections = header + 24 + optional_size

    def at_rva(rva, length):
        for i in range(count):
            _, base, raw_size, raw_offset = struct.unpack_from("<IIII", data, sections + 40 * i + 8)
            if 0 <= rva - base < raw_size and rva - base + length <= raw_size:
                return region(data, raw_offset + rva - base, length)
        raise ValueError("resource RVA is outside the file-backed sections")

    tree = at_rva(address, size)

    def directory(offset):
        named, numbered = struct.unpack_from("<HH", tree, offset + 12)
        entries = region(tree, offset + 16, (named + numbered) * 8)
        return struct.iter_unpack("<II", entries)

    def children(entry):
        if not entry & 0x80000000:
            raise ValueError("expected PE resource directory")
        return directory(entry & 0x7fffffff)

    for kind, names in directory(0):
        if kind != VERSION_TYPE:
            continue
        for _, languages in children(names):
            for _, leaf in children(languages):
                if leaf & 0x80000000:
                    raise ValueError("expected PE resource data entry")
                rva, length, _, _ = struct.unpack_from("<IIII", tree, leaf)
                yield at_rva(rva, length)


def le_resources(data, header):
    # The Win9x VxD version resource uses the e32_winresoff/e32_winreslen
    # fields and a Win16 .res record (Microsoft KB Q201685).
    offset, size = struct.unpack_from("<II", data, header + 0xb8)
    if not offset and not size:
        return
    resource = region(data, offset, size)
    tag, kind, name_tag, ordinal, _, length = struct.unpack_from("<BHBHHI", resource)
    if (tag, kind, name_tag, ordinal) != (0xff, VERSION_TYPE, 0xff, 1):
        raise ValueError("invalid LE version resource record")
    yield region(resource, 12, length)


def align4(offset):
    return (offset + 3) & ~3


def version_block(data, offset, wide):
    length, value_length = struct.unpack_from("<HH", data, offset)
    block = region(data, offset, length)
    key_offset, width, encoding = (6, 2, "utf-16-le") if wide else (4, 1, "ascii")
    terminator = bytes(width)
    for pos in range(key_offset, length - width + 1, width):
        if block[pos:pos + width] == terminator:
            key = block[key_offset:pos].decode(encoding)
            break
    else:
        raise ValueError("unterminated version block key")
    if wide and struct.unpack_from("<H", block, 4)[0] == 1:
        value_length *= width
    value_offset = align4(pos + width)
    value = region(block, value_offset, value_length) if value_length else b""
    children_offset = align4(value_offset + value_length)
    return key, value, block[children_offset:], align4(offset + length)


def version_children(data, wide):
    offset = 0
    while offset < len(data):
        key, value, children, offset = version_block(data, offset, wide)
        yield key, value, children


def check_resource(data, wide, expected, subtype):
    key, fixed, children, _ = version_block(data, 0, wide)
    if key != "VS_VERSION_INFO" or len(fixed) != 52:
        raise ValueError("missing VS_FIXEDFILEINFO")
    signature, _, file_ms, file_ls, product_ms, product_ls = struct.unpack_from("<6I", fixed)
    if signature != 0xfeef04bd:
        raise ValueError("invalid VS_FIXEDFILEINFO signature")
    for name, ms, ls in zip(VERSION_KEYS, (file_ms, product_ms), (file_ls, product_ls)):
        actual = ".".join(str(part) for part in (ms >> 16, ms & 0xffff, ls >> 16, ls & 0xffff))
        if actual != expected:
            raise ValueError(f"fixed {name} is {actual}, expected {expected}")

    if subtype is not None:
        actual, = struct.unpack_from("<I", fixed, 10 * 4)  # dwFileSubtype
        if actual != subtype:
            raise ValueError(f"FILESUBTYPE is {actual:#x}, expected {subtype:#x}")

    tables = 0
    for key, _, strings in version_children(children, wide):
        if key != "StringFileInfo":
            continue
        for language, _, values in version_children(strings, wide):
            tables += 1
            fields = list(version_children(values, wide))
            encoding = "utf-16-le" if wide else "ascii"
            for name in VERSION_KEYS:
                actual = [value.decode(encoding).rstrip("\0")
                          for key, value, _ in fields if key == name]
                if actual != [expected] or not actual[0]:
                    raise ValueError(f"string {name} in {language} is {actual!r}, expected {expected}")
    if not tables:
        raise ValueError("missing version string table")


def check_image(data, expected, name=""):
    if data[:2] != b"MZ":
        raise ValueError("missing DOS header")
    header, = struct.unpack_from("<I", data, 0x3c)
    signature = region(data, header, 4)
    if signature == b"PE\0\0":
        wide, resources = True, list(pe_resources(data, header))
    elif signature == b"LE\0\0":
        wide, resources = False, list(le_resources(data, header))
    else:
        raise ValueError("expected a PE or LE image")
    if not resources:
        raise ValueError("missing version resource")
    subtype = VFT2_DRV_SOUND if name.lower() in SOUND_DRIVERS else None
    for resource in resources:
        check_resource(resource, wide, expected, subtype)
    return "PE" if wide else "LE"


def fixture(version, wide, wrong=None, nul_count=1, subtype=0):
    def block(key, value=b"", children=b"", string=False):
        encoding = "utf-16-le" if wide else "ascii"
        prefix_size = 6 if wide else 4
        name = (key + "\0").encode(encoding)
        value_length = len(value) // 2 if wide and string else len(value)
        value_offset = align4(prefix_size + len(name))
        payload = name.ljust(value_offset - prefix_size, b"\0") + value
        if children:
            payload = payload.ljust(align4(prefix_size + len(payload)) - prefix_size, b"\0")
        prefix = struct.pack("<HH", prefix_size + len(payload) + len(children), value_length)
        if wide:
            prefix += struct.pack("<H", int(string))
        result = prefix + payload + children
        return result.ljust(align4(len(result)), b"\0")

    def halves(text):
        a, b, c, d = map(int, text.split("."))
        return a << 16 | b, c << 16 | d

    other = "1.2.3.4" if version != "1.2.3.4" else "4.3.2.1"
    fixed = struct.pack("<13I", 0xfeef04bd, 0x10000,
                        *halves(other if wrong == "fixed FileVersion" else version),
                        *halves(other if wrong == "fixed ProductVersion" else version),
                        0, 0, 0, 0, subtype, 0, 0)
    if wrong == "missing version string table":
        return block("VS_VERSION_INFO", fixed)
    strings = b""
    encoding = "utf-16-le" if wide else "ascii"
    for name in VERSION_KEYS:
        text = other if wrong == "string " + name else version
        if wrong == "empty string " + name:
            text = ""
        strings += block(name, (text + "\0" * nul_count).encode(encoding), string=True)
    return block("VS_VERSION_INFO", fixed, block("StringFileInfo",
                 children=block("040904E4", children=strings)))


def fixture_image(resource, pe_magic=None, le_ordinal=1):
    data = bytearray(512)
    data[:2] = b"MZ"
    struct.pack_into("<I", data, 60, 64)
    if pe_magic is None:
        data[64:68] = b"LE\0\0"
        if resource:
            struct.pack_into("<II", data, 64 + 0xb8, len(data), 12 + len(resource))
            data += struct.pack("<BHBHHI", 0xff, VERSION_TYPE, 0xff, le_ordinal, 0x30, len(resource))
            data += resource
        return data

    data[64:68] = b"PE\0\0"
    struct.pack_into("<H", data, 70, 1)
    directories = {0x10b: 96, 0x20b: 112}[pe_magic]
    optional_size = directories + 16 * 8
    struct.pack_into("<H", data, 84, optional_size)
    struct.pack_into("<H", data, 88, pe_magic)
    struct.pack_into("<I", data, 88 + directories - 4, 16)
    if resource:
        tree = bytearray(88)
        for offset, key, entry in [(0, VERSION_TYPE, 0x80000018),
                                   (24, 1, 0x80000030), (48, 0x409, 72)]:
            struct.pack_into("<HII", tree, offset + 14, 1, key, entry)
        struct.pack_into("<II", tree, 72, 0x1000 + len(tree), len(resource))
        tree += resource
        struct.pack_into("<II", data, 88 + directories + 16, 0x1000, len(tree))
        struct.pack_into("<IIII", data, 88 + optional_size + 8, len(tree), 0x1000, len(tree), len(data))
        data += tree
    return data


def self_test(version):
    valid = 0
    faults = 0
    for pe_magic in (0x10b, 0x20b, None):
        wide = pe_magic is not None
        for nul_count in (0, 1, 2):
            resource = fixture(version, wide, nul_count=nul_count)
            check_image(fixture_image(resource, pe_magic), version)
            valid += 1
        missing_table = "missing version string table"
        cases = [
            ("missing version resource", fixture_image(b"", pe_magic)),
            (missing_table, fixture_image(fixture(version, wide, missing_table), pe_magic)),
        ]
        for form in ("fixed ", "string "):
            for name in VERSION_KEYS:
                key = form + name
                cases.append((key, fixture_image(fixture(version, wide, key), pe_magic)))
        empty_version = fixture(version, wide, "empty string FileVersion")
        cases.append(("string FileVersion", fixture_image(empty_version, pe_magic)))
        if not wide:
            bad_le = fixture_image(fixture(version, wide), le_ordinal=2)
            cases.append(("invalid LE version resource record", bad_le))
            # The IOS port drivers have subtype 0. The release checker
            # enforces subtypes only for sound drivers, so exercise the
            # subtype check directly on the resource extracted from LE.
            sound = fixture_image(fixture(version, wide, subtype=VFT2_DRV_SOUND))
            port = fixture_image(fixture(version, wide, subtype=0))
            check_image(port, version, "rdcumsio.pdr")
            port_resource, = le_resources(port, 64)
            check_resource(port_resource, wide, version, 0)
            valid += 1
            sound_resource, = le_resources(sound, 64)
            try:
                check_resource(sound_resource, wide, version, 0)
            except ValueError as exc:
                if str(exc) != "FILESUBTYPE is 0x9, expected 0x0":
                    raise
                faults += 1
            else:
                raise ValueError("self-test: wrong LE FILESUBTYPE passed")
        named_cases = [(reason, image, "") for reason, image in cases]
        if wide:
            sound = fixture_image(fixture(version, wide, subtype=VFT2_DRV_SOUND), pe_magic)
            system = fixture_image(fixture(version, wide, subtype=0x7), pe_magic)
            for name in sorted(SOUND_DRIVERS):
                check_image(sound, version, name.upper())
                valid += 1
                named_cases.append(("FILESUBTYPE is 0x7, expected 0x9", system, name))
            check_image(system, version, "system.sys")
            valid += 1
        for reason, image, name in named_cases:
            try:
                check_image(image, version, name)
            except ValueError as exc:
                if reason not in str(exc):
                    raise ValueError(f"self-test {reason}: unexpected error: {exc}") from exc
                faults += 1
            else:
                raise ValueError(f"self-test {reason}: image passed")
    print(f"Image version self-test passed for PE32, PE32+ and LE ({valid} valid images, {faults} faults caught)")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("tree", nargs="?", type=Path, default=ROOT / "releases")
    parser.add_argument("--self-test", action="store_true")
    args = parser.parse_args()
    try:
        expected = read_version()
        if args.self_test:
            self_test(expected)
            return 0
        images = sorted(path for path in args.tree.rglob("*")
                        if path.suffix.lower() in SUFFIXES and path.is_file())
        if not images:
            raise ValueError(f"{args.tree}: no packaged images")
        faults = 0
        for path in images:
            name = path.relative_to(args.tree).as_posix()
            try:
                kind = check_image(path.read_bytes(), expected, path.name)
            except (OSError, ValueError, struct.error) as exc:
                print(f"FAIL {name}: {exc}")
                faults += 1
            else:
                print(f"OK {kind} {name}: FileVersion={expected}, ProductVersion={expected} (string and fixed)")
        print(f"{len(images)} packaged images, {faults} faults")
        return int(bool(faults))
    except (OSError, ValueError, struct.error) as exc:
        print(f"FAIL: {exc}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
