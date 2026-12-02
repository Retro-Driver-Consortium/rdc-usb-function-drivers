"""Check the port driver resource converter with synthetic RC and LE data."""

# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.

from pathlib import Path
import runpy
import struct
import unittest

ROOT = Path(__file__).resolve().parents[2]
TOOL = runpy.run_path(str(ROOT / "scripts/vxd-version.py"))
ATTACH_VERSION = TOOL["attach_version"]
WIN16_RESOURCE = TOOL["win16_resource"]

# The first string's leaf ends at byte 15 and the second starts at byte 16
# in Win16. The enclosing table includes that padding byte.
FIXED = struct.pack("<13I", 0xfeef04bd, 0x10000, 0, 0, 0, 0, 0x3f, 0, 0x10004, 5, 0, 0, 0)
LEAF16 = b"\x0f\x00\x03\x00Value\0\0\0AB\0"
OTHER16 = b"\x0f\x00\x03\x00Other\0\0\0AB\0"
TABLE16 = b"\x2f\x00\0\0" + b"040904E4\0\0\0\0" + LEAF16 + b"\0" + OTHER16
STRINGS16 = b"\x43\x00\0\0StringFileInfo\0\0" + TABLE16
TRANSLATION = b"\x09\x04\xe4\x04"
VAR16 = b"\x24\x00\0\0VarFileInfo\0\x14\x00\x04\x00Translation\0" + TRANSLATION
PAYLOAD16 = b"\xb0\0\x34\0VS_VERSION_INFO\0" + FIXED + STRINGS16 + b"\0" + VAR16
RES16 = b"\xff\x10\0\xff\x01\0\x30\0\xb0\0\0\0" + PAYLOAD16


def block32(key, value=b"", value_length=0, kind=1, children=()):
    body = struct.pack("<HHH", 0, value_length, kind) + (key + "\0").encode("utf-16-le")
    body += bytes(-len(body) % 4) + value
    for child in children:
        body += bytes(-len(body) % 4) + child
    return struct.pack("<H", len(body)) + body[2:]


def res32():
    strings = block32("StringFileInfo", children=(
        block32("040904E4", children=tuple(
            block32(key, "AB\0".encode("utf-16-le"), 3) for key in ("Value", "Other"))),))
    var = block32("VarFileInfo", children=(block32("Translation", TRANSLATION, 4, 0),))
    payload = block32("VS_VERSION_INFO", FIXED, 52, 0, (strings, var))
    null_header = struct.pack("<II4H", 0, 32, 0xffff, 0, 0xffff, 0) + bytes(16)
    header = struct.pack("<II4HIHHII", len(payload), 32, 0xffff, 16, 0xffff, 1, 0, 0x30, 0x409, 0, 0)
    return null_header + header + payload


class VxdVersionTests(unittest.TestCase):
    def test_native_record(self):
        self.assertEqual(WIN16_RESOURCE(res32()), RES16)

    def test_rc16_record_passes_through(self):
        self.assertEqual(WIN16_RESOURCE(RES16), RES16)

    def test_bad_resources(self):
        for resource in (res32()[:-4], res32() + b"other", RES16[:-1], RES16 + RES16):
            with self.subTest(length=len(resource)), self.assertRaises(ValueError):
                WIN16_RESOURCE(resource)

    def test_attach_preserves_three_objects(self):
        le, table, pages = 0x40, 0xc4, 0x1000
        image = bytearray(pages + 2 * 0x1000 + 7)
        image[:2] = b"MZ"
        struct.pack_into("<I", image, 0x3c, le)
        image[le:le + 2] = b"LE"
        struct.pack_into("<I", image, le + 0x14, 3)
        struct.pack_into("<II", image, le + 0x28, 0x1000, 7)
        struct.pack_into("<III", image, le + 0x40, table, 3, table + 3 * 24)
        struct.pack_into("<I", image, le + 0x80, pages)
        for index, (content, flags) in enumerate(((b"code", 0x2045), (b"data", 0x2047),
                                                  (b"literal", 0x2045))):
            struct.pack_into("<6I", image, le + table + index * 24,
                             len(content), index * 0x1000, flags, index + 1, 1, 0)
            struct.pack_into(">I", image, le + table + 3 * 24 + index * 4, (index + 1) << 8)
            start = pages + index * 0x1000
            image[start:start + len(content)] = content
        result = ATTACH_VERSION(image, RES16)
        self.assertEqual(struct.unpack_from("<II", result, le + 0xb8), (len(image), len(RES16)))
        self.assertEqual(result[:le + 0xb8], image[:le + 0xb8])
        self.assertEqual(result[le + 0xc0:len(image)], image[le + 0xc0:])
        self.assertEqual(result[len(image):], RES16)

    def test_attach_at_unaligned_eof(self):
        image = bytearray(0x105)
        image[:2] = b"MZ"
        struct.pack_into("<I", image, 0x3c, 0x40)
        image[0x40:0x42] = b"LE"
        image[-1] = 0xaa
        expected = image[:0xf8] + struct.pack("<II", len(image), len(RES16)) + image[0x100:] + RES16
        self.assertEqual(ATTACH_VERSION(image, RES16), expected)
        with self.assertRaisesRegex(ValueError, "already has"):
            ATTACH_VERSION(expected, RES16)
        with self.assertRaisesRegex(ValueError, "LE VxD"):
            ATTACH_VERSION(image[:0x100], RES16)


if __name__ == "__main__":
    unittest.main()
