"""mkiso.py OUT.iso LABEL FILE...: a minimal ISO 9660 image (level 1 names,
one root directory, no extensions) holding each FILE under its upper-case
8.3 name with ";1". The class rig's own copy of rdc-usb-windows's retired
helper, tests/guests/nt/helper/mkiso.py; test code only.

Source: rdc-usb-windows, tests/guests/nt/helper/mkiso.py
(maintainers: "Accept (Recommended)"). SHA-256 of the Git blob:
463d642fc2f479b733496f4f30417fefb6d79c9d26588596162161983b512c15
Git blob ID: 7394bb774ff551bdadee4cf0541f5b8e049d94e0.
Source SHA-256: 463d642fc2f479b733496f4f30417fefb6d79c9d26588596162161983b512c15.
No notice in the source file; the repository states GPL-2.0-or-later.
Only this header and line endings differ; see docs/legal-provenance.md.
"""
import os
import struct
import sys

SECTOR = 2048


def both16(v):
    return struct.pack("<H", v) + struct.pack(">H", v)


def both32(v):
    return struct.pack("<I", v) + struct.pack(">I", v)


def pad(b, n):
    return b + b" " * (n - len(b))


def record(extent, size, flags, name):
    n = len(name)
    ln = 33 + n + (0 if n % 2 else 1)
    r = bytes([ln, 0]) + both32(extent) + both32(size) + bytes([100, 1, 1, 0, 0, 0, 0]) + bytes([flags, 0, 0])
    r += both16(1) + bytes([n]) + name
    return r + b"\0" * (ln - len(r))


def check(label, files):
    """Refuses what this writer cannot represent, rather than write a corrupt
    image: a label over 32 characters or outside the d-characters, a name that
    is not 8.3 in A-Z, 0-9 and _, a name given twice, a root directory that
    would not fit one sector."""
    ok = set("ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_")
    if not label or len(label) > 32 or not set(label.upper()) <= ok:
        raise ValueError("label %r: 1 to 32 characters of A-Z, 0-9 and _" % label)
    seen, used = set(), 68
    for p in files:
        name = os.path.basename(p).upper()
        base, dot, ext = name.partition(".")
        if (not base or len(base) > 8 or len(ext) > 3 or "." in ext or not set(base + ext) <= ok
                or (dot and not ext)):
            raise ValueError("file name %r is not an 8.3 name of A-Z, 0-9 and _" % os.path.basename(p))
        if name in seen:
            raise ValueError("file name %r given twice" % name)
        seen.add(name)
        n = len(name) + 2
        used += 33 + n + (0 if n % 2 else 1)
    if used > SECTOR:
        raise ValueError("the root directory (%d bytes) would not fit one sector" % used)


def make(out, label, files):
    check(label, files)
    data, pos = [], 21
    entries = []
    for p in files:
        d = open(p, "rb").read()
        name = os.path.basename(p).upper().encode("ascii") + b";1"
        entries.append((name, pos, len(d)))
        data.append(d + b"\0" * (-len(d) % SECTOR))
        pos += (len(d) + SECTOR - 1) // SECTOR
    root = record(20, SECTOR, 2, b"\0") + record(20, SECTOR, 2, b"\1")
    for name, ext, size in entries:
        root += record(ext, size, 0, name)
    root += b"\0" * (SECTOR - len(root))
    ptl = struct.pack("<BBIH", 1, 0, 20, 1) + b"\0\0"
    ptm = struct.pack(">BBIH", 1, 0, 20, 1) + b"\0\0"
    z17 = b"0000000000000000"
    pvd = bytes([1]) + b"CD001" + bytes([1, 0]) + pad(b"", 32) + pad(label.upper().encode("ascii"), 32) + b"\0" * 8
    pvd += both32(pos) + b"\0" * 32 + both16(1) + both16(1) + both16(SECTOR)
    pvd += both32(len(ptl)) + struct.pack("<I", 18) + struct.pack("<I", 0) + struct.pack(">I", 19) + struct.pack(">I", 0)
    pvd += record(20, SECTOR, 2, b"\0")
    pvd += pad(b"", 128) * 4
    pvd += pad(b"", 37) * 3
    pvd += z17 + b"\0" + z17 + b"\0" + b"0" * 16 + b"\0" + b"0" * 16 + b"\0" + bytes([1, 0])
    pvd = pvd + b"\0" * (SECTOR - len(pvd))
    term = bytes([255]) + b"CD001" + bytes([1]) + b"\0" * (SECTOR - 7)
    img = b"\0" * (16 * SECTOR) + pvd + term
    img += ptl + b"\0" * (SECTOR - len(ptl)) + ptm + b"\0" * (SECTOR - len(ptm)) + root
    img += b"".join(data)
    open(out, "wb").write(img)
    return len(img)


if __name__ == "__main__":
    if len(sys.argv) < 4:
        sys.exit("usage: mkiso.py OUT.iso LABEL FILE...")
    try:
        print("%d bytes" % make(sys.argv[1], sys.argv[2], sys.argv[3:]))
    except ValueError as e:
        sys.exit("mkiso.py: %s" % e)
