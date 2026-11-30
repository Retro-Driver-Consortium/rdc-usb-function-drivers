# Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
"""Exercise the Win16 selector lookup with synthetic descriptor and NE data."""

from contextlib import redirect_stdout
from io import StringIO
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import unittest

import resolve_sel


REGISTERS = """\
CR0=80000001 CR3=00001000 CR4=00000000
EIP=00005dde
CS =014f 00500000 0000ffff 0000fb00
GDT=     00010000 00000027
LDT=0028 00020000 0000014f 00008200
"""

# Synthetic loaded NE bytes for the chapter 7 layout. Nonzero disk fields
# and allocation sizes distinguish them from the flags and loaded handles.
SPIN_NE = bytes.fromhex("""
    4e 45 00 00 00 00 00 00 00 00 00 00 00 00 00 00
    00 00 00 00 00 00 00 00 00 00 00 00 02 00 00 00
    00 00 40 00 00 00 54 00 00 00 00 00 00 00 00 00
    00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00
    20 00 00 01 01 00 00 02 00 00
    40 00 00 02 00 00 00 03 4f 01
    08 46 41 4b 45 53 50 49 4e 00 00
""")


def put_descriptor(table, selector, base, limit, access, flags=0):
    struct.pack_into("<HHBBBB", table, selector & ~7,
                     limit & 0xffff, base & 0xffff, (base >> 16) & 0xff,
                     access, flags | (limit >> 16), base >> 24)


def ne_module(name, next_handle, segments=()):
    data = bytearray(0x100)
    data[:2] = b"NE"
    names = 0x40 + 10 * len(segments)
    for at, value in ((6, next_handle), (0x1c, len(segments)), (0x22, 0x40), (0x26, names)):
        struct.pack_into("<H", data, at, value)
    for at, (flags, handle) in enumerate(segments):
        struct.pack_into("<H2xH", data, 0x44 + 10 * at, flags, handle)
    data[names] = len(name)
    data[names + 1:names + 1 + len(name)] = name
    return data


class SelectorResolution(unittest.TestCase):
    def setUp(self):
        self.gdt, self.ldt = bytearray(0x28), bytearray(0x150)
        self.physical = bytearray(0x8000)
        struct.pack_into("<I", self.physical, 0x1004, 0x2001)
        struct.pack_into("<IIII", self.physical, 0x2000, 0x3001, 0x6001, 0x7001, 0x9001)
        put_descriptor(self.gdt, 0x0b, 0x400ffc, 0xff, 0xf3)
        put_descriptor(self.ldt, 0x17, 0x402100, 0xff, 0xf3)
        put_descriptor(self.ldt, 0x1f, 0x403000, 0xff, 0xf3)
        put_descriptor(self.ldt, 0x14f, 0x500000, 0xffff, 0xfb)
        put_descriptor(self.gdt, 0x1b, 0x500000, 0xf, 0xfb, 0x80)
        kernel = ne_module(b"KERNEL", 0x17)
        self.physical[0x3ffc:0x4000] = kernel[:4]
        self.physical[0x6000:0x60fc] = kernel[4:]
        self.physical[0x7100:0x7100 + len(SPIN_NE)] = SPIN_NE

    def put_spin(self, handle, next_handle=0):
        self.physical[0x7100:0x7200] = ne_module(b"FAKESPIN", next_handle, ((1, 0), (0, handle)))

    def put_other(self, segments):
        struct.pack_into("<I", self.physical, 0x200c, 0x5001)
        self.physical[0x5000:0x5100] = ne_module(b"OTHER", 0, segments)

    def resolve(self, selector=0x14f, offset=None, registers=REGISTERS):
        output = StringIO()
        with redirect_stdout(output):
            result = resolve_sel.resolve(registers, self.gdt, self.ldt, self.physical, selector, offset)
        return result, output.getvalue()

    def cli(self, registers, ldt, *options):
        with tempfile.TemporaryDirectory() as directory:
            files = [("regs.txt", registers.encode("ascii")), ("gdt.bin", self.gdt)]
            if ldt is not None:
                files.append(("ldt.bin", ldt))
            files.append(("phys.bin", self.physical))
            paths = []
            for name, data in files:
                path = Path(directory, name)
                path.write_bytes(data)
                paths.append(str(path))
            return subprocess.run([sys.executable, "-B", resolve_sel.__file__, *paths, *options],
                                  capture_output=True, text=True)

    def test_cli_linked_selector_across_physical_pages(self):
        result = self.cli(REGISTERS, self.ldt)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("Selector 014F: TI=1 (LDT), index=0x29 (41), RPL=3", result.stdout)
        self.assertIn("Module FAKESPIN, segment 2, offset 0x5dde", result.stdout)
        self.assertIn("KRNL386 list, selector match", result.stdout)
        self.assertIn("pages missing from the dump: 1", result.stdout)

    def test_cli_gdt_selector_with_null_ldtr_and_no_ldt_file(self):
        registers = REGISTERS.replace("LDT=0028 00020000 0000014f", "LDT=0000 00000000 00000000")
        put_descriptor(self.gdt, 0x13, 0x402100, 0xff, 0xf3)
        self.put_spin(0x1b)
        result = self.cli(registers, None, "--selector", "001b", "--offset", "5dde")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("Selector 001B: TI=0 (GDT)", result.stdout)
        self.assertIn("Module FAKESPIN, segment 2, offset 0x5dde", result.stdout)
        self.assertNotIn("LDT dump truncated", result.stdout)

    def test_null_ldtr_ignores_ldt_bytes_even_with_low_selector_bits(self):
        for ldtr in ("0000", "0004"):
            with self.subTest(ldtr=ldtr):
                registers = REGISTERS.replace("LDT=0028", f"LDT={ldtr}")
                with self.assertRaisesRegex(ValueError, "selector descriptor is absent"):
                    self.resolve(registers=registers)

    def test_alias_and_granular_gdt_descriptor(self):
        self.put_spin(0x1b)
        result, output = self.resolve()
        self.assertEqual(result, 0)
        self.assertIn("KRNL386 list, descriptor base alias", output)
        result, output = self.resolve(0x1b, 0x5dde)
        self.assertEqual(result, 0)
        self.assertIn("base=0x00500000 limit=0x0000ffff", output)
        self.assertIn("KRNL386 list, selector match", output)

    def test_cyclic_list(self):
        self.put_spin(0x14f, next_handle=0x0b)
        result, output = self.resolve()
        self.assertEqual(result, 0)
        self.assertIn("Incomplete or cyclic KRNL386 links at 000B", output)
        self.assertIn("KRNL386 list, selector match", output)

    def test_rejects_competing_segments_with_wrong_base_kind_or_limit(self):
        self.put_spin(0x1b, next_handle=0x1f)
        put_descriptor(self.gdt, 0x13, 0x510000, 0xffff, 0xfb)
        put_descriptor(self.gdt, 0x23, 0x500000, 0x5ddd, 0xfb)
        self.put_other(((0, 0x13), (1, 0x14f), (0, 0x23)))
        result, output = self.resolve()
        self.assertEqual(result, 0, output)
        self.assertIn("Module FAKESPIN, segment 2", output)
        self.assertNotIn("Module OTHER", output)

    def test_rejects_competing_segments_with_invalid_descriptors(self):
        cases = (
            ("absent selector", 0x2b, None, 0xfb, 0),
            ("non-present descriptor", 0x23, 0x7b, 0xfb, 0),
            # A system descriptor decodes as non-code, so use a data target
            # to exercise the system-descriptor check independently.
            ("present system descriptor", 0x23, 0xe2, 0xf3, 1),
            ("data descriptor for a code record", 0x23, 0xf3, 0xfb, 0),
        )
        for case, handle, access, target_access, flags in cases:
            with self.subTest(case=case):
                put_descriptor(self.ldt, 0x14f, 0x500000, 0xffff, target_access)
                put_descriptor(self.gdt, 0x1b, 0x500000, 0xffff, target_access)
                if access is not None:
                    put_descriptor(self.gdt, handle, 0x500000, 0xffff, access)
                self.physical[0x7100:0x7200] = ne_module(b"FAKESPIN", 0x1f, ((1, 0), (flags, 0x1b)))
                self.put_other(((flags, handle),))
                result, output = self.resolve()
                self.assertEqual(result, 0, output)
                self.assertIn("Module FAKESPIN, segment 2", output)
                self.assertNotIn("Module OTHER", output)

    def test_equal_rank_linked_owners_are_ambiguous(self):
        self.put_spin(0x14f, next_handle=0x1f)
        self.put_other(((0, 0x14f),))
        result = self.cli(REGISTERS, self.ldt)
        self.assertEqual(result.returncode, 1)
        self.assertIn("Module FAKESPIN, segment 2", result.stdout)
        self.assertIn("Module OTHER, segment 1", result.stdout)
        self.assertIn("Ambiguous module ownership", result.stdout)

    def test_invalid_target_descriptor(self):
        for access in (0x7b, 0xe2):  # Non-present code, then present system descriptor.
            with self.subTest(access=access):
                put_descriptor(self.ldt, 0x14f, 0x500000, 0xffff, access)
                with self.assertRaisesRegex(ValueError, "does not refer to a present code/data segment"):
                    self.resolve()

    def test_offset_must_be_within_target_segment(self):
        for offset in (None, -1, 0x10000):
            with self.subTest(offset=offset):
                with self.assertRaisesRegex(ValueError, "supply --offset within the segment"):
                    self.resolve(0x1b, offset)

    def test_module_page_outside_dump(self):
        struct.pack_into("<I", self.physical, 0x2008, 0x9001)
        result, output = self.resolve()
        self.assertEqual(result, 1)
        self.assertIn("Incomplete or cyclic KRNL386 links at 0017", output)
        self.assertIn("pages missing from the dump: 2", output)
        self.assertIn("Module unresolved", output)


if __name__ == "__main__":
    unittest.main()
