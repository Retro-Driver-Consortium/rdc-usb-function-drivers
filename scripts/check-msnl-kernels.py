"""Read the sampled NT kernels through the host test's loaded-image walk.

Build the test with test-msnl.ps1. Pass its baseline executable and the
four externally held ntoskrnl.exe files (NT 3.1, 3.5, 3.51, then 4.0). Each file
is checked against its SHA-256 and mapped by its section table, and its
export RVAs are read here, apart from the resolver, for the test to match.
The anchor is ZwCreateFile, the production resolver's; the test reports its
distance from the kernel header in pages.
Uses the Python standard library alone.
"""

# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.

import argparse
import hashlib
from pathlib import Path
import struct
import subprocess
import tempfile


SAMPLES = (
    ("NT 3.1", "3a73765d37b3254ae711a9043cdcd03ba1d22a3ca6b12737775224dbc99a305f"),
    ("NT 3.5", "53fbab64fc65db823540bb6987ffeac0b869b09744739c94eb5cdd1ecf3eea58"),
    ("NT 3.51", "16a0f9e28f3e8fba93ff5383cb477667a0dc11b5726ca36805c5545836f20fe1"),
    ("NT 4.0", "50732823246e25e6165cc309aeb6291b062e3c7f2c5cffeb6ee7c21d3b5869af"),
)
NAMES = (b"ZwCreateFile", b"ZwCreateSymbolicLinkObject",
         b"ZwOpenSymbolicLinkObject", b"ZwMakeTemporaryObject")


def mapped_image(data):
    """Lay the file out at its section RVAs (Microsoft PE format, section table)."""
    pe, = struct.unpack_from("<I", data, 0x3C)
    if data[:2] != b"MZ" or data[pe:pe + 4] != b"PE\x00\x00":
        raise SystemExit("not a PE image")
    sections, = struct.unpack_from("<H", data, pe + 6)
    optional_size, = struct.unpack_from("<H", data, pe + 20)
    optional = pe + 24
    if struct.unpack_from("<H", data, optional)[0] != 0x10B:
        raise SystemExit("not a PE32 image")
    size, = struct.unpack_from("<I", data, optional + 56)
    headers, = struct.unpack_from("<I", data, optional + 60)
    image = bytearray(size)
    image[:headers] = data[:headers]
    table = optional + optional_size
    for i in range(sections):
        vsize, rva, raw_size, raw = struct.unpack_from("<IIII", data, table + 40 * i + 8)
        length = min(raw_size, vsize) if vsize else raw_size
        image[rva:rva + length] = data[raw:raw + length]
    return bytes(image), optional


def export_rvas(image, optional):
    """The named exports' RVAs, forwarders left out (PE format, export directory)."""
    rva, span = struct.unpack_from("<II", image, optional + 96)
    funcs, names, functions, strings, ordinals = struct.unpack_from("<IIIII", image, rva + 20)
    found = {}
    for i in range(names):
        text, = struct.unpack_from("<I", image, strings + 4 * i)
        name = image[text:image.index(b"\x00", text)]
        ordinal, = struct.unpack_from("<H", image, ordinals + 2 * i)
        if ordinal >= funcs:
            continue
        entry, = struct.unpack_from("<I", image, functions + 4 * ordinal)
        if not rva <= entry < rva + span:
            found[name] = entry
    return found


def check(exe, paths, work):
    for (label, expected), path in zip(SAMPLES, paths):
        data = path.read_bytes()
        digest = hashlib.sha256(data).hexdigest()
        if digest != expected:
            raise SystemExit(f"{label}: unexpected kernel SHA-256 {digest}")
        loaded, optional = mapped_image(data)
        exports = export_rvas(loaded, optional)
        rvas = [exports[name] for name in NAMES]
        with tempfile.TemporaryDirectory(dir=work) as directory:
            mapped = Path(directory) / "mapped.bin"
            mapped.write_bytes(loaded)
            print(f"{label}: SHA-256 {digest}, image {len(loaded)} bytes, "
                  f"anchor RVA {rvas[0]:#x}", flush=True)
            subprocess.run([str(exe), str(mapped), *(f"{rva:x}" for rva in rvas)],
                           check=True)


def main():
    args = argparse.ArgumentParser(description=__doc__)
    args.add_argument("test_exe", type=Path)
    args.add_argument("nt31", type=Path)
    args.add_argument("nt35", type=Path)
    args.add_argument("nt351", type=Path)
    args.add_argument("nt40", type=Path)
    args.add_argument("--work", required=True, type=Path)
    options = args.parse_args()
    check(options.test_exe.resolve(), (options.nt31, options.nt35, options.nt351, options.nt40), options.work)


if __name__ == "__main__":
    main()
