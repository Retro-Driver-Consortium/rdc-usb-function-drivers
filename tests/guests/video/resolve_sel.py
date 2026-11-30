# Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
"""Resolve a Win16 selector using a viewer shutdown spin capture."""

import argparse
from dataclasses import dataclass
from pathlib import Path
import re
import struct


def match_hex(pattern, registers):
    match = re.search(pattern, registers, re.I | re.M)
    if match is None:
        raise ValueError(f"missing register fields matching {pattern}")
    return tuple(int(value, 16) for value in match.groups())


def register(name, registers):
    value, = match_hex(rf"\b{name}=([0-9a-f]+)", registers)
    return value


def word(data, offset):
    return struct.unpack_from("<H", data, offset)[0]


@dataclass(frozen=True)
class Descriptor:
    base: int
    limit: int
    access: int
    flags: int

    @classmethod
    def decode(cls, raw):
        limit_low, base_low, base_mid, access, flags, base_high = struct.unpack("<HHBBBB", raw)
        limit = limit_low | ((flags & 0xf) << 16)
        if flags & 0x80:
            limit = (limit << 12) | 0xfff
        return cls(base_low | (base_mid << 16) | (base_high << 24), limit, access, flags)

    @property
    def present(self):
        return bool(self.access & 0x80)

    @property
    def segment(self):
        return bool(self.access & 0x10)

    @property
    def code(self):
        return self.segment and bool(self.access & 8)


class LinearMemory:
    """Read a 32-bit 9x address space from a physical dump starting at zero."""

    def __init__(self, physical, registers):
        self.physical = physical
        self.paged = bool(register("CR0", registers) & 0x80000000)
        self.cr3 = register("CR3", registers)
        self.cr4 = register("CR4", registers) if re.search(r"\bCR4=", registers, re.I) else 0
        if self.paged and self.cr4 & 0x20:
            raise ValueError("PAE page tables are unsupported")

    def physical_bytes(self, address, size):
        if address + size > len(self.physical):
            raise LookupError("physical address outside the dump")
        return self.physical[address:address + size]

    def dword(self, address):
        return int.from_bytes(self.physical_bytes(address, 4), "little")

    def translate(self, address):
        if not self.paged:
            return address
        pde = self.dword((self.cr3 & 0xfffff000) + (address >> 22) * 4)
        if not pde & 1:
            raise LookupError("page directory entry absent")
        if self.cr4 & 0x10 and pde & 0x80:
            return ((pde & 0x001fe000) << 19) | (pde & 0xffc00000) | (address & 0x3fffff)
        pte = self.dword((pde & 0xfffff000) + ((address >> 12) & 0x3ff) * 4)
        if not pte & 1:
            raise LookupError("page table entry absent")
        return (pte & 0xfffff000) | (address & 0xfff)

    def read(self, address, size):
        if address + size > 0x100000000:
            raise LookupError("linear address wraps")
        result = bytearray()
        while size:
            count = min(size, 4096 - (address & 0xfff))
            result.extend(self.physical_bytes(self.translate(address), count))
            address += count
            size -= count
        return bytes(result)


@dataclass(frozen=True)
class Module:
    base: int
    name: str
    next_handle: int
    segments: tuple


def read_module(memory, desc):
    # Win9x loaded NE module database, as documented for Windows 95 by Pietrek.
    # +06 links HMODULEs. The on-disk 8-byte segment records are 10 bytes in RAM.
    base = desc.base
    if desc.limit < 0x3f or memory.read(base, 2) != b"NE":
        return None
    header = memory.read(base, 0x40)
    count = word(header, 0x1c)
    segtab = word(header, 0x22)
    names = word(header, 0x26)
    if count > 253 or not 0x40 <= names <= desc.limit:
        return None
    if count and not 0x40 <= segtab <= names - count * 10:
        return None
    length = memory.read(base + names, 1)[0]
    if not 1 <= length <= desc.limit - names - 2:
        return None
    name = memory.read(base + names + 1, length + 2)
    if word(name, length) != 0 or any(not 0x20 <= char <= 0x7e for char in name[:length]):
        return None
    table = memory.read(base + segtab, count * 10) if count else b""
    segments = tuple((word(table, at + 4), word(table, at + 8)) for at in range(0, len(table), 10))
    return Module(base, name[:length].decode("ascii"), word(header, 6), segments)


def module_owners(memory, descriptors, selector, target, offset):
    # Locate the KRNL386 list head through readable NE heap blocks addressed
    # by selectors. Then walk the in-memory links, validating each NE block.
    candidates = {}
    unreadable = 0
    for key, desc in descriptors.items():
        if not (desc.present and desc.segment) or desc.code or desc.limit < 0x3f:
            continue
        try:
            module = read_module(memory, desc)
        except LookupError:
            unreadable += 1
            continue
        if module is not None:
            candidates[key] = module

    linked = set()
    gaps = set()
    heads = [key for key, mod in candidates.items() if mod.name.upper() in ("KERNEL", "KRNL386")]
    for key in heads:
        chain = set()
        while key not in chain:
            chain.add(key)
            if key not in candidates:
                gaps.add(key)
                break
            linked.add(key)
            handle = candidates[key].next_handle
            if not handle:
                break
            key = handle & 0xfffc  # Keep TI and index, drop RPL or the movable-handle bit.
        else:
            gaps.add(key)

    matches = {}
    for key, mod in candidates.items():
        for number, (flags, handle) in enumerate(mod.segments, start=1):
            ne_code = not (flags & 1)
            if not handle or ne_code != target.code:
                continue
            segment = descriptors.get(handle & 0xfffc)
            if (segment is None or not segment.present or not segment.segment or
                    segment.code != target.code or segment.base != target.base or offset > segment.limit):
                continue
            rank = ((handle & 0xfffc) == (selector & 0xfffc), key in linked)
            identity = (mod.base, mod.name, number)
            matches[identity] = max(rank, matches.get(identity, (False, False)))
    return matches, bool(heads), gaps, unreadable


def resolve(registers, gdt, ldt, physical, selector, offset=None):
    (gdt_base, gdt_limit) = match_hex(r"^GDT\s*=[ \t]*([0-9a-f]+)[ \t]+([0-9a-f]+)", registers)
    (ldtr, ldt_base, ldt_limit) = match_hex(
        r"^LDT\s*=[ \t]*([0-9a-f]+)[ \t]+([0-9a-f]+)[ \t]+([0-9a-f]+)", registers)
    descriptors = {}
    print(f"GDTR base=0x{gdt_base:08x} limit=0x{gdt_limit:x}; "
          f"LDTR=0x{ldtr:04x} base=0x{ldt_base:08x} limit=0x{ldt_limit:x}")
    for ti, data, limit in ((0, gdt, gdt_limit), (4, ldt, ldt_limit)):
        if ti and not ldtr & 0xfff8:
            continue
        length = min(len(data), limit + 1, 65536)
        if length < limit + 1:
            print(f"Warning: {'LDT' if ti else 'GDT'} dump truncated to {length} bytes")
        for at in range(0, length - 7, 8):
            if at or ti:
                descriptors[at | ti] = Descriptor.decode(data[at:at + 8])

    ti = int(bool(selector & 4))
    print(f"Selector {selector:04X}: TI={ti} ({'LDT' if ti else 'GDT'}), "
          f"index=0x{selector >> 3:x} ({selector >> 3}), RPL={selector & 3}")
    target = descriptors.get(selector & 0xfffc)
    if target is None:
        raise ValueError("selector descriptor is absent from the captured table")
    kind = ("code" if target.code else "data") if target.segment else "system"
    print(f"Descriptor base=0x{target.base:08x} limit=0x{target.limit:08x} "
          f"type={kind}/0x{target.access & 0xf:x} DPL={(target.access >> 5) & 3} "
          f"present={int(target.present)} D/B={int(bool(target.flags & 0x40))}")
    if not (target.present and target.segment):
        raise ValueError("selector does not refer to a present code/data segment")
    cs, cs_base, cs_limit = match_hex(
        r"^CS\s*=[ \t]*([0-9a-f]+)[ \t]+([0-9a-f]+)[ \t]+([0-9a-f]+)", registers)
    if (cs & 0xfffc) == (selector & 0xfffc):
        if (cs_base, cs_limit) != (target.base, target.limit):
            raise ValueError("captured CS cache differs from the table descriptor")
        if offset is None:
            offset = register("EIP", registers)
    if offset is None or not 0 <= offset <= target.limit:
        raise ValueError("supply --offset within the segment when the sampled CS:EIP does not apply")
    print(f"Offset=0x{offset:04x}, linear=0x{(target.base + offset) & 0xffffffff:08x}")

    memory = LinearMemory(physical, registers)
    matches, have_head, gaps, unreadable = module_owners(memory, descriptors, selector, target, offset)
    if not have_head:
        print("KRNL386 list head unavailable; checking readable NE module blocks")
    if gaps:
        print("Incomplete or cyclic KRNL386 links at " + ", ".join(f"{key | 3:04X}" for key in sorted(gaps)))
    if unreadable:
        print(f"Descriptor candidates with pages missing from the dump: {unreadable}")
    if not matches:
        print("Module unresolved")
        return 1
    best = max(matches.values())
    owners = [owner for owner, rank in matches.items() if rank == best]
    exact, linked = best
    source = "KRNL386 list" if linked else "unlinked NE candidate"
    association = "selector match" if exact else "descriptor base alias"
    for base, name, number in sorted(owners):
        print(f"Module {name}, segment {number}, offset 0x{offset:04x} "
              f"(NE at 0x{base:08x}, {source}, {association})")
    if len(owners) > 1:
        print("Ambiguous module ownership")
        return 1
    return 0


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for argument in ("regs", "gdt"):
        parser.add_argument(argument, type=Path)
    parser.add_argument("ldt", type=Path, nargs="?", help="LDT dump (omit when LDTR is null)")
    parser.add_argument("pmem", type=Path)
    parser.add_argument("--selector", type=lambda value: int(value, 16), default=0x014f)
    parser.add_argument("--offset", type=lambda value: int(value, 16))
    args = parser.parse_args()
    if not 0 <= args.selector <= 0xffff:
        parser.error("selector must fit in 16 bits")
    try:
        return resolve(args.regs.read_text(encoding="ascii"), args.gdt.read_bytes(),
                       args.ldt.read_bytes() if args.ldt else b"", args.pmem.read_bytes(),
                       args.selector, args.offset)
    except (OSError, ValueError) as exc:
        parser.exit(1, f"resolve_sel: {exc}\n")


if __name__ == "__main__":
    raise SystemExit(main())
