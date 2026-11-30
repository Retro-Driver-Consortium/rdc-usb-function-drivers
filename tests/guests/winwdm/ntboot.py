"""The boot case of the NT storage readings, made offline on a copy of an
installed NT 3.5, 3.51 or 4.0 disk (raw, one FAT16 partition): the files and
the registry keys that put rdc-winwdm's WDMHOST.SYS and rdc-usb-windows's
boot piece rdcuboot.sys at the system's boot start, as rdc-usb-windows's
design record 0068 (section 3) and rdc-winwdm's design record 0035
(sections 2 and 5) have the installed system after text-mode Setup:

  Services\\rdcuboot   Type 1, Start 0, ErrorControl 1, Group "SCSI miniport";
                      Parameters\\RdcUsbBootKeysPending 1, so that the piece
                      writes its carried key list where missing (record
                      0068, section 3.1, item 4)
  Services\\WDMHOST    Type 1, Start 0, ErrorControl 1, Group "SCSI miniport",
                      BootQuietMs 4000 and BootWaitMs 10000 from the driver disk;
                      BootDiskWaitMs 25000 from the hosted USB boot conversion
                      preset (rdc-usb-windows, src/bootconv/rdcubcp.c);
                      Drivers\\rdcumsc with its
                      ImagePath and HardwareIds, which the piece's list does
                      not carry (its generator lists the bus drivers and
                      the HID minidriver alone)
  System32\\drivers    WDMHOST.SYS and RDCUBOOT.SYS
  Control\\Windows     ErrorMode 2, so that no hard error box waits for a key:
                      the storage side's placeholder slots, removable disks
                      with no medium, have letters at a boot start

NT's disk class is a boot start driver that asks the ports for their units
at its own start (this repository's record 0029, section 11.3), so the
storage side's port has to be made before it: in "SCSI miniport", with the
hosted images taken from the piece, since no file opens at a boot start.

The registry is written by a small editor of the hive file format (regf):
cells taken from the hive's own free cells, so the file keeps its size; a
subkey added to its parent's list in name order, as the system looks keys
up; the base block's checksum written again. Every write is read back.
Test code only.

Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
"""
import struct

SECTOR = 512


# ---------------------------------------------------------------- FAT16

class Fat16:
    """The first partition of a raw disk image, FAT16, read and written in
    place: files found by path, a file's bytes replaced at the same size,
    a new file written into an existing folder."""

    def __init__(self, path, write=True):
        self.f = open(path, "r+b" if write else "rb")
        mbr = self.read_at(0, SECTOR)
        if mbr[510:512] != b"\x55\xaa":
            raise ValueError("no partition table")
        self.base = struct.unpack("<I", mbr[454:458])[0] * SECTOR
        bs = self.read_at(self.base, SECTOR)
        (self.bps, self.spc, res, self.nfats, nroot, total16, _media, self.spf) = \
            struct.unpack("<HBHBHHBH", bs[11:24])
        if self.bps != SECTOR or self.spf == 0 or bs[54:62] != b"FAT16   ":
            raise ValueError("not FAT16 with 512-byte sectors")
        total = total16 or struct.unpack("<I", bs[32:36])[0]
        self.fat_off = self.base + res * self.bps
        self.root_off = self.fat_off + self.nfats * self.spf * self.bps
        self.root_bytes = nroot * 32
        self.data_off = self.root_off + self.root_bytes
        self.clus = self.spc * self.bps
        self.nclus = (total - res - self.nfats * self.spf - self.root_bytes // self.bps) // self.spc + 2
        self.fat = bytearray(self.read_at(self.fat_off, self.spf * self.bps))

    def close(self):
        self.f.close()

    def read_at(self, off, n):
        self.f.seek(off)
        return self.f.read(n)

    def write_at(self, off, b):
        self.f.seek(off)
        self.f.write(b)

    def next(self, c):
        return struct.unpack("<H", self.fat[c * 2:c * 2 + 2])[0]

    def chain(self, c):
        out = []
        while 2 <= c < 0xFFF8:
            if c in out or len(out) > self.nclus:
                raise ValueError("a looped cluster chain")
            out.append(c)
            c = self.next(c)
        return out

    def coff(self, c):
        return self.data_off + (c - 2) * self.clus

    def flush_fat(self):
        for i in range(self.nfats):
            self.write_at(self.fat_off + i * self.spf * self.bps, bytes(self.fat))

    def dir_slots(self, where):
        """(offset of each 32-byte entry, its bytes) of a folder: where is
        None for the root, else the folder's first cluster."""
        if where is None:
            d = self.read_at(self.root_off, self.root_bytes)
            return [(self.root_off + i, d[i:i + 32]) for i in range(0, len(d), 32)]
        out = []
        for c in self.chain(where):
            d = self.read_at(self.coff(c), self.clus)
            out += [(self.coff(c) + i, d[i:i + 32]) for i in range(0, len(d), 32)]
        return out

    @staticmethod
    def name83(e):
        n = e[0:8].decode("latin1").rstrip()
        x = e[8:11].decode("latin1").rstrip()
        return n + ("." + x if x else "")

    def lookup(self, where, name):
        for off, e in self.dir_slots(where):
            if e[0] == 0:
                break
            if e[0] == 0xE5 or e[11] == 0x0F or e[11] & 0x08:
                continue
            if self.name83(e).upper() == name.upper():
                return off, e
        return None

    def folder(self, path):
        """The first cluster of a folder given as A\\B\\C, None for the root."""
        where = None
        for part in [p for p in path.replace("/", "\\").split("\\") if p]:
            hit = self.lookup(where, part)
            if hit is None or not hit[1][11] & 0x10:
                raise KeyError("no folder %s in %s" % (part, path))
            where = struct.unpack("<H", hit[1][26:28])[0]
        return where

    def read_file(self, path):
        parts = path.replace("/", "\\").split("\\")
        hit = self.lookup(self.folder("\\".join(parts[:-1])), parts[-1])
        if hit is None:
            raise KeyError(path)
        e = hit[1]
        size = struct.unpack("<I", e[28:32])[0]
        first = struct.unpack("<H", e[26:28])[0]
        data = b"".join(self.read_at(self.coff(c), self.clus) for c in self.chain(first))
        return data[:size]

    def replace_in_place(self, path, data):
        """A file's bytes written over in place: its clusters kept, and free
        clusters added at the chain's end where the bytes grew past them (a
        hive one bin longer). It may not shrink."""
        parts = path.replace("/", "\\").split("\\")
        hit = self.lookup(self.folder("\\".join(parts[:-1])), parts[-1])
        if hit is None:
            raise KeyError(path)
        off, e = hit
        if len(data) < struct.unpack("<I", e[28:32])[0]:
            raise ValueError("%s: the file would shrink" % path)
        chain = self.chain(struct.unpack("<H", e[26:28])[0])
        more = (len(data) + self.clus - 1) // self.clus - len(chain)
        if more > 0:
            add = self.free_clusters(more)
            links = chain[-1:] + add
            for i, c in enumerate(links):
                self.fat[c * 2:c * 2 + 2] = struct.pack("<H", links[i + 1] if i + 1 < len(links) else 0xFFFF)
            self.flush_fat()
            chain += add
        self.write_at(off + 28, struct.pack("<I", len(data)))
        for i, c in enumerate(chain):
            part = data[i * self.clus:(i + 1) * self.clus]
            if part:
                self.write_at(self.coff(c), part)

    def add_folder(self, parent, name):
        """A new, empty folder NAME in PARENT (for the selftest's disk)."""
        where = self.folder(parent)
        if self.lookup(where, name) is not None:
            raise ValueError("%s\\%s is there already" % (parent, name))
        slot = self.take_slot(where, parent)
        c = self.free_clusters(1)[0]
        self.fat[c * 2:c * 2 + 2] = struct.pack("<H", 0xFFFF)
        self.flush_fat()
        body = bytearray(self.clus)
        body[0:32] = entry(".", 0x10, c, 0)
        body[32:64] = entry("..", 0x10, where or 0, 0)
        self.write_at(self.coff(c), bytes(body))
        self.write_at(slot, entry(name, 0x10, c, 0))

    def take_slot(self, where, what):
        """A free entry of a folder for a new name. Where it is the folder's
        end mark (a first byte of 0), the entry after it is made the end
        mark, so that bytes left past the old mark never read as entries."""
        slots = self.dir_slots(where)
        for i, (off, e) in enumerate(slots):
            if e[0] == 0xE5:
                return off
            if e[0] == 0:
                if i + 1 < len(slots):
                    self.write_at(slots[i + 1][0], b"\0" * 32)
                return off
        raise ValueError("no free entry in %s" % what)

    def free_clusters(self, n):
        out = []
        for c in range(2, self.nclus):
            if self.next(c) == 0:
                out.append(c)
                if len(out) == n:
                    return out
        raise ValueError("the volume has fewer than %d free clusters" % n)

    def add_file(self, folder, name, data):
        """A new file NAME (8.3, upper case) in FOLDER; one already there by
        that name is refused, so that nothing of the system is replaced."""
        where = self.folder(folder)
        stem, _, ext = name.upper().partition(".")
        if not stem or len(stem) > 8 or len(ext) > 3:
            raise ValueError("not an 8.3 name: %s" % name)
        if self.lookup(where, name) is not None:
            raise ValueError("%s\\%s is there already" % (folder, name))
        slot = self.take_slot(where, folder)
        n = max(1, (len(data) + self.clus - 1) // self.clus)
        cl = self.free_clusters(n)
        for i, c in enumerate(cl):
            self.fat[c * 2:c * 2 + 2] = struct.pack("<H", cl[i + 1] if i + 1 < n else 0xFFFF)
            self.write_at(self.coff(c), data[i * self.clus:(i + 1) * self.clus].ljust(self.clus, b"\0"))
        self.flush_fat()
        self.write_at(slot, entry(name, 0x20, cl[0], len(data)))
        if self.read_file(folder + "\\" + name) != data:
            raise ValueError("%s\\%s did not read back" % (folder, name))


def entry(name, attr, first, size):
    """A 32-byte FAT folder entry; its date is the oldest FAT can hold,
    which nothing here reads."""
    if name in (".", ".."):
        n, x = name, ""
    else:
        n, _, x = name.upper().partition(".")
    return n.ljust(8).encode("ascii") + x.ljust(3).encode("ascii") + bytes([attr]) + b"\0" * 10 + \
        struct.pack("<HHHI", 0, 0x21, first, size)


def format_fat16(path, mb=40):
    """A blank disk image of MB megabytes, one FAT16 partition from sector
    63 with clusters of 8 KB (for the selftest's disk)."""
    sectors = mb * 2048
    part = sectors - 63
    with open(path, "wb") as f:
        f.truncate(sectors * SECTOR)
        mbr = bytearray(SECTOR)
        mbr[446:462] = bytes([0x80, 1, 1, 0, 6, 254, 63, 255]) + struct.pack("<II", 63, part)
        mbr[510:512] = b"\x55\xaa"
        f.seek(0)
        f.write(mbr)
        write_fat16_volume(f, 63, part, 255, 63, spc=16)


def write_fat16_volume(f, start, sectors, heads, spt, spc=None):
    """Write the FAT16 boot sector and FATs in a zero-filled partition."""
    res, nroot = 1, 512
    choices = (spc,) if spc is not None else (16, 8, 4, 2, 1, 32, 64)
    for cluster_sectors in choices:
        # Size the FAT for an upper bound on the number of data clusters.
        entries = (sectors - res - nroot * 32 // SECTOR) // cluster_sectors + 2
        spf = (entries * 2 + SECTOR - 1) // SECTOR
        clusters = (sectors - res - 2 * spf - nroot * 32 // SECTOR) // cluster_sectors
        if spc is not None or 4085 <= clusters < 65525:
            break
    else:
        raise ValueError("partition size cannot hold a FAT16 volume")
    bs = bytearray(SECTOR)
    bs[0:3] = b"\xeb\x3c\x90"
    bs[3:11] = b"RDCRIG  "
    total16 = sectors if sectors <= 0xffff else 0
    struct.pack_into("<HBHBHHBHHHII", bs, 11, SECTOR, cluster_sectors, res, 2, nroot,
                     total16, 0xF8, spf, spt, heads, start, 0 if total16 else sectors)
    bs[36] = 0x80
    bs[38] = 0x29
    bs[43:54] = b"NO NAME    "
    bs[54:62] = b"FAT16   "
    bs[510:512] = b"\x55\xaa"
    f.seek(start * SECTOR)
    f.write(bs)
    fat = bytearray(spf * SECTOR)
    fat[0:4] = b"\xf8\xff\xff\xff"
    for i in range(2):
        f.seek((start + res + i * spf) * SECTOR)
        f.write(fat)


# ---------------------------------------------------------------- the hive

REG_SZ, REG_EXPAND_SZ, REG_DWORD, REG_MULTI_SZ = 1, 2, 4, 7
BASE = 4096
BIN = 4096


class Hive:
    """A regf hive in memory: keys found and added, values set, cells taken
    from the hive's free cells only (the file keeps its size)."""

    def __init__(self, data):
        self.h = bytearray(data)
        if self.h[0:4] != b"regf":
            raise ValueError("not a hive")
        if self.u32(4) != self.u32(8):
            raise ValueError("the hive's two sequence numbers differ (a log to replay)")
        self.end = BASE + self.u32(40)
        self.root = self.u32(36)
        self.grown = 0
        if len(self.h) < self.end:
            raise ValueError("the hive is shorter than its bins")
        del self.h[self.end:]

    def u16(self, o):
        return struct.unpack("<H", self.h[o:o + 2])[0]

    def u32(self, o):
        return struct.unpack("<I", self.h[o:o + 4])[0]

    def put32(self, o, v):
        self.h[o:o + 4] = struct.pack("<I", v)

    def cell(self, off):
        """The file offset of a cell's data (after its size)."""
        return BASE + off + 4

    def cells(self):
        """(cell offset, signed size) of every cell, walking the bins."""
        o = BASE
        out = []
        while o < self.end:
            if self.h[o:o + 4] != b"hbin":
                raise ValueError("no hbin at %x" % o)
            size = self.u32(o + 8)
            c = o + 32
            while c < o + size:
                cs = struct.unpack("<i", self.h[c:c + 4])[0]
                if cs == 0 or abs(cs) % 8 or c + abs(cs) > o + size:
                    raise ValueError("a bad cell at %x" % c)
                out.append((c - BASE, cs))
                c += abs(cs)
            o += size
        return out

    def alloc(self, n):
        need = (n + 4 + 7) & ~7
        best = None
        for off, cs in self.cells():
            if cs >= need and (best is None or cs < best[1]):
                best = (off, cs)
        if best is None:
            if need > BIN - 32:
                raise ValueError("no free cell of %d bytes in the hive" % need)
            self.grow()
            return self.alloc(n)
        off, cs = best
        o = BASE + off
        rest = cs - need
        if rest >= 16:
            self.h[o:o + 4] = struct.pack("<i", -need)
            self.h[o + need:o + need + 4] = struct.pack("<i", rest)
        else:
            self.h[o:o + 4] = struct.pack("<i", -cs)
        size = need if rest >= 16 else cs
        self.h[o + 4:o + size] = b"\0" * (size - 4)
        return off

    def grow(self):
        """One bin of BIN bytes added at the hive's end, all one free cell."""
        first = bytes(self.h[BASE:BASE + 32])
        at = self.end - BASE
        b = bytearray(BIN)
        b[0:32] = first
        b[0:4] = b"hbin"
        struct.pack_into("<II", b, 4, at, BIN)
        struct.pack_into("<i", b, 32, BIN - 32)
        self.h += b
        self.end += BIN
        self.put32(40, self.end - BASE)
        self.grown += 1

    def cell_size(self, off):
        return -struct.unpack("<i", self.h[BASE + off:BASE + off + 4])[0]

    # keys

    def nk_name(self, off):
        c = self.cell(off)
        n = self.u16(c + 72)
        raw = bytes(self.h[c + 76:c + 76 + n])
        if self.u16(c + 2) & 0x20:
            return raw.decode("latin1")
        return raw.decode("utf-16le")

    def subkeys(self, off):
        c = self.cell(off)
        if self.u32(c + 20) == 0:
            return []
        return self.list_items(self.u32(c + 28))

    def list_items(self, lst):
        c = self.cell(lst)
        sig, n = bytes(self.h[c:c + 2]), self.u16(c + 2)
        if sig == b"ri":
            out = []
            for i in range(n):
                out += self.list_items(self.u32(c + 4 + 4 * i))
            return out
        step = 4 if sig == b"li" else 8
        if sig not in (b"li", b"lf", b"lh"):
            raise ValueError("an unknown subkey list %r" % sig)
        return [self.u32(c + 4 + step * i) for i in range(n)]

    def child(self, off, name):
        for s in self.subkeys(off):
            if self.nk_name(s).upper() == name.upper():
                return s
        return None

    def find(self, path):
        k = self.root
        for p in path.split("\\"):
            k = self.child(k, p)
            if k is None:
                return None
        return k

    def current_set(self):
        """The control set the next start takes: Select's Default (the
        system's loader boots it unless Last Known Good is chosen), else
        its Current."""
        sel = self.find("Select")
        v = self.values(sel)
        got = named(v, "Default") or named(v, "Current") or (REG_DWORD, 1)
        return "ControlSet%03d" % got[1]

    @staticmethod
    def hint(name):
        b = name.encode("latin1")[:4]
        return b.ljust(4, b"\0")

    def add_key(self, parent, name):
        """A new subkey NAME of PARENT (its offset), kept in name order in
        the parent's list; an existing one is returned as it is."""
        got = self.child(parent, name)
        if got is not None:
            return got
        pc = self.cell(parent)
        tmpl = self.subkeys(parent)
        nb = name.encode("latin1")
        nk = self.alloc(76 + len(nb))
        c = self.cell(nk)
        self.h[c:c + 2] = b"nk"
        flags = 0x20
        if tmpl and not self.u16(self.cell(tmpl[0]) + 2) & 0x20:
            raise ValueError("the hive stores its key names wide, which this editor does not write")
        self.h[c + 2:c + 4] = struct.pack("<H", flags)
        self.h[c + 4:c + 12] = self.h[pc + 4:pc + 12]          # the parent's time
        self.put32(c + 16, parent)
        for o in (28, 32, 40, 48):
            self.put32(c + o, 0xFFFFFFFF)
        sk = self.u32(pc + 44)
        self.put32(c + 44, sk)
        skc = self.cell(sk)
        if bytes(self.h[skc:skc + 2]) != b"sk":
            raise ValueError("the parent's security cell is not one")
        self.put32(skc + 12, self.u32(skc + 12) + 1)
        self.h[c + 72:c + 74] = struct.pack("<H", len(nb))
        self.h[c + 76:c + 76 + len(nb)] = nb
        self.insert_subkey(parent, nk, name)
        if self.child(parent, name) != nk:
            raise ValueError("the new key %s is not found again" % name)
        return nk

    def insert_subkey(self, parent, nk, name):
        pc = self.cell(parent)
        items = self.subkeys(parent)
        names = [self.nk_name(s).upper() for s in items]
        at = 0
        while at < len(names) and names[at] < name.upper():
            at += 1
        items.insert(at, nk)
        old = self.u32(pc + 28) if self.u32(pc + 20) else None
        sig = b"li"
        if old is not None:
            s = bytes(self.h[self.cell(old):self.cell(old) + 2])
            sig = s if s in (b"lf", b"lh") else b"li"
        step = 4 if sig == b"li" else 8
        need = 4 + step * len(items)
        if old is not None and bytes(self.h[self.cell(old):self.cell(old) + 2]) != b"ri" and \
                self.cell_size(old) - 4 >= need:
            lst = old
        else:
            lst = self.alloc(need)
            if old is not None:
                self.free_list(old)
        c = self.cell(lst)
        self.h[c:c + 2] = sig
        self.h[c + 2:c + 4] = struct.pack("<H", len(items))
        for i, s in enumerate(items):
            self.put32(c + 4 + step * i, s)
            if step == 8:
                nm = self.nk_name(s)
                if sig == b"lf":
                    self.h[c + 8 + step * i:c + 12 + step * i] = self.hint(nm)
                else:
                    hv = 0
                    for ch in nm.upper():
                        hv = (hv * 37 + ord(ch)) & 0xFFFFFFFF
                    self.put32(c + 8 + step * i, hv)
        self.put32(pc + 28, lst)
        self.put32(pc + 20, len(items))
        ln = len(name) * 2
        if self.u32(pc + 52) < ln:
            self.put32(pc + 52, ln)

    def free_list(self, off):
        c = self.cell(off)
        if bytes(self.h[c:c + 2]) == b"ri":
            for i in range(self.u16(c + 2)):
                self.free_cell(self.u32(c + 4 + 4 * i))
        self.free_cell(off)

    def free_cell(self, off):
        o = BASE + off
        self.h[o:o + 4] = struct.pack("<i", self.cell_size(off))

    # values

    def values(self, key):
        c = self.cell(key)
        n = self.u32(c + 36)
        out = {}
        if not n:
            return out
        lc = self.cell(self.u32(c + 40))
        for i in range(n):
            vo = self.u32(lc + 4 * i)
            v = self.cell(vo)
            ln = self.u16(v + 2)
            size = self.u32(v + 4)
            typ = self.u32(v + 12)
            raw = bytes(self.h[v + 20:v + 20 + ln])
            name = raw.decode("latin1") if self.u16(v + 16) & 1 else raw.decode("utf-16le")
            if size & 0x80000000:
                data = bytes(self.h[v + 8:v + 8 + (size & 0x7FFFFFFF)])
            else:
                data = bytes(self.h[self.cell(self.u32(v + 8)):self.cell(self.u32(v + 8)) + size])
            out[name] = (typ, decode(typ, data))
        return out

    def set_value(self, key, name, typ, value):
        """NAME of KEY set to VALUE: a new value, or an existing one's data
        written again (a new data cell where it does not fit)."""
        data = encode(typ, value)
        c = self.cell(key)
        n = self.u32(c + 36)
        found = None
        if n:
            lc = self.cell(self.u32(c + 40))
            for i in range(n):
                vo = self.u32(lc + 4 * i)
                v = self.cell(vo)
                ln = self.u16(v + 2)
                raw = bytes(self.h[v + 20:v + 20 + ln])
                nm = raw.decode("latin1") if self.u16(v + 16) & 1 else raw.decode("utf-16le")
                if nm.upper() == name.upper():
                    found = vo
                    break
        if found is None:
            nb = name.encode("latin1")
            found = self.alloc(20 + len(nb))
            v = self.cell(found)
            self.h[v:v + 2] = b"vk"
            self.h[v + 2:v + 4] = struct.pack("<H", len(nb))
            self.h[v + 16:v + 18] = struct.pack("<H", 1)
            self.h[v + 20:v + 20 + len(nb)] = nb
            old = self.u32(c + 40) if n else None
            if old is not None and self.cell_size(old) - 4 >= 4 * (n + 1):
                lst = old
            else:
                lst = self.alloc(4 * (n + 1))
                if old is not None:
                    self.h[self.cell(lst):self.cell(lst) + 4 * n] = self.h[self.cell(old):self.cell(old) + 4 * n]
                    self.free_cell(old)
            self.put32(self.cell(lst) + 4 * n, found)
            self.put32(c + 40, lst)
            self.put32(c + 36, n + 1)
            if self.u32(c + 60) < len(nb) * 2:
                self.put32(c + 60, len(nb) * 2)
        v = self.cell(found)
        old_size = self.u32(v + 4)
        if not old_size & 0x80000000 and old_size:
            self.free_cell(self.u32(v + 8))
        if len(data) <= 4:
            self.put32(v + 4, 0x80000000 | len(data))
            self.h[v + 8:v + 12] = data.ljust(4, b"\0")
        else:
            d = self.alloc(len(data))
            self.h[self.cell(d):self.cell(d) + len(data)] = data
            self.put32(v + 4, len(data))
            self.put32(v + 8, d)
        self.put32(v + 12, typ)
        if self.u32(c + 64) < len(data):
            self.put32(c + 64, len(data))
        if named(self.values(key), name) != (typ, value):
            raise ValueError("%s did not read back" % name)

    def finish(self):
        """The base block's checksum written again; the hive's bytes."""
        self.put32(508, checksum(self.h))
        self.cells()
        return bytes(self.h)


def checksum(h):
    """The base block's checksum: the first 127 doublewords XORed, with 0
    written as 1 and all ones as all ones but the lowest bit, the two values
    the system does not take as a checksum (the hive format as ReactOS's
    cmlib, hivesum.c, reads it)."""
    s = 0
    for i in range(127):
        s ^= struct.unpack("<I", bytes(h[4 * i:4 * i + 4]))[0]
    if s == 0:
        return 1
    if s == 0xFFFFFFFF:
        return 0xFFFFFFFE
    return s


def named(values, name):
    """A value of VALUES ({name: (type, data)}) by its name in any case."""
    for n, v in values.items():
        if n.upper() == name.upper():
            return v
    return None


def encode(typ, value):
    if typ == REG_DWORD:
        return struct.pack("<I", value)
    if typ in (REG_SZ, REG_EXPAND_SZ):
        return (value + "\0").encode("utf-16le")
    if typ == REG_MULTI_SZ:
        return ("".join(s + "\0" for s in value) + "\0").encode("utf-16le")
    raise ValueError("type %d" % typ)


def decode(typ, data):
    if typ == REG_DWORD:
        return struct.unpack("<I", data[:4])[0]
    if typ in (REG_SZ, REG_EXPAND_SZ):
        return data.decode("utf-16le").split("\0")[0]
    if typ == REG_MULTI_SZ:
        return [s for s in data.decode("utf-16le").split("\0") if s]
    return data


# ---------------------------------------------------------------- the boot case

SYSROOT = {"nt31": "WINNT", "nt35": "WINNT35", "nt351": "WINNT35", "nt40": "WINNT"}
GROUP = "SCSI miniport"
WAITS = (("BootQuietMs", 4000), ("BootWaitMs", 10000), ("BootDiskWaitMs", 25000))
# The key and the wait-entry diagnostic from rdc-winwdm's bootWait
# (record 0035, section 4.1) identify the host build. The guest reading
# checks the wait itself.
BOOT_DISK_WAIT_KEY = "BootDiskWaitMs\0".encode("utf-16le")
BOOT_DISK_WAIT_MARKERS = (BOOT_DISK_WAIT_KEY, b"host: USB boot disk wait (%u ms)\n\0")
BOOT_DISK_WAIT_REQUIRED = "WDMHOST.SYS with BootDiskWaitMs support"
# Services an installed base starts and that fail at every start of it, set disabled (Start 4)
# in the boot case's copy: the Service Control Manager's box is a hard error, and the "No Disk"
# box of RUN.CMD's IF EXIST waits behind it. NT 3.5's base has the NCR 53C810 miniport of the
# machine it was installed on.
BASE_OFF = {"nt35": ("ncrc810",)}


def has_boot_disk_wait(host):
    return all(marker in host for marker in BOOT_DISK_WAIT_MARKERS)


def boot_keys(hwid, extra=()):
    """What the boot case writes, key by key under the current control set:
    (path, [(name, type, value)]). EXTRA is [(driver name, hardware ID)]: further hosted drivers
    under WDMHOST\\Drivers (the combined case's keyboard and serial drivers; HOSTCTL install cannot
    add them once the host is loaded, as it copies WDMHOST.SYS over the running image)."""
    svc = "Services\\"
    more = [(svc + "WDMHOST\\Drivers\\" + n, [("ImagePath", REG_SZ, "\\SystemRoot\\System32\\drivers\\%s.sys" % n),
                                             ("HardwareIds", REG_MULTI_SZ, [h])]) for n, h in extra]
    return more + [
        (svc + "rdcuboot", [("Type", REG_DWORD, 1), ("Start", REG_DWORD, 0), ("ErrorControl", REG_DWORD, 1),
                            ("Group", REG_SZ, GROUP)]),
        (svc + "rdcuboot\\Parameters", [("RdcUsbBootKeysPending", REG_DWORD, 1)]),
        (svc + "WDMHOST", [("Type", REG_DWORD, 1), ("Start", REG_DWORD, 0), ("ErrorControl", REG_DWORD, 1),
                           ("Group", REG_SZ, GROUP), ("DisplayName", REG_SZ, "WINWDM driver host")] +
         [(n, REG_DWORD, v) for n, v in WAITS]),
        (svc + "WDMHOST\\Drivers\\rdcumsc", [("ImagePath", REG_SZ, "\\SystemRoot\\System32\\drivers\\rdcumsc.sys"),
                                            ("HardwareIds", REG_MULTI_SZ, [hwid])]),
        # The storage side's placeholder slots are removable disks with no medium, which the disk
        # class gives letters at a boot start; RUN.CMD's IF EXIST on one raised NT's "No Disk" box,
        # which waits for a key. ErrorMode 2 takes the box's failure at once and logs it instead.
        ("Control\\Windows", [("ErrorMode", REG_DWORD, 2)]),
    ]


def winusb_keys():
    """The control case's keys (WINUSB 1.x's MANUAL-NT.md, Manual installation, less the Winlogon
    Userinit entry): the winusbnt service at boot start in "SCSI miniport"; kbdclass and mouclass
    connect to several ports, as winusbnt.sys sets them itself when it finds them 0."""
    svc = "Services\\"
    return [
        (svc + "winusbnt", [("Type", REG_DWORD, 1), ("Start", REG_DWORD, 0), ("ErrorControl", REG_DWORD, 1),
                            ("Group", REG_SZ, GROUP),
                            ("ImagePath", REG_EXPAND_SZ, "System32\\drivers\\winusbnt.sys")]),
        (svc + "Kbdclass\\Parameters", [("ConnectMultiplePorts", REG_DWORD, 1)]),
        (svc + "Mouclass\\Parameters", [("ConnectMultiplePorts", REG_DWORD, 1)]),
    ]


def edit_hive(data, hwid, keys=None):
    """The boot case's keys (KEYS, else boot_keys(hwid)) written into a SYSTEM hive's bytes; the new
    bytes (a bin longer where the free cells did not hold them) and the
    lines that say what was written."""
    keys = boot_keys(hwid) if keys is None else keys
    hv = Hive(data)
    cs = hv.current_set()
    said = ["hive: control set %s" % cs]
    for path, vals in keys:
        k = hv.find(cs)
        if k is None:
            raise ValueError("no %s" % cs)
        for p in path.split("\\"):
            k = hv.add_key(k, p)
        for name, typ, value in vals:
            hv.set_value(k, name, typ, value)
        said.append("hive: %s\\%s: %s" % (cs, path, ", ".join("%s=%r" % (n, v) for n, _, v in vals)))
    out = hv.finish()
    if hv.grown:
        said.append("hive: %d bin(s) of %d bytes added" % (hv.grown, BIN))
    check = Hive(out)
    for path, vals in keys:
        k = check.find(cs + "\\" + path)
        got = check.values(k) if k is not None else {}
        for name, typ, value in vals:
            if named(got, name) != (typ, value):
                raise ValueError("%s\\%s\\%s did not read back" % (cs, path, name))
    return out, said


def disable_services(data, names):
    """Each of NAMES under the current control set's Services set to Start 4
    where the key is there; the new bytes and the lines that say so."""
    hv = Hive(data)
    cs = hv.current_set()
    said = []
    for name in names:
        k = hv.find(cs + "\\Services\\" + name)
        if k is None:
            said.append("hive: no %s\\Services\\%s" % (cs, name))
            continue
        hv.set_value(k, "Start", REG_DWORD, 4)
        said.append("hive: %s\\Services\\%s: Start=4 (it fails at every start of this base)" % (cs, name))
    return hv.finish(), said


def prepare(disk, system, files, hwid, keys=None, off=None):
    """The boot case made on DISK (a raw copy of the system's installed
    disk): FILES ({8.3 name: bytes}) added to System32\\drivers, the SYSTEM
    hive edited in place, the services OFF (BASE_OFF's for the system when
    not given) disabled. The lines that say what was done."""
    if off is None:
        off = BASE_OFF.get(system, ())
    root = SYSROOT[system]
    fs = Fat16(disk)
    try:
        said = []
        drivers = root + "\\SYSTEM32\\DRIVERS"
        for name, data in sorted(files.items()):
            fs.add_file(drivers, name, data)
            said.append("disk: %s\\%s, %d bytes" % (drivers, name, len(data)))
        hive_path = root + "\\SYSTEM32\\CONFIG\\SYSTEM"
        new, lines = edit_hive(fs.read_file(hive_path), hwid, keys)
        if off:
            new, more = disable_services(new, off)
            lines += more
        fs.replace_in_place(hive_path, new)
        if fs.read_file(hive_path) != new:
            raise ValueError("the SYSTEM hive did not read back")
        return said + lines
    finally:
        fs.close()


IDE_DISK_CLASS = {"nt351": "Scsidisk", "nt40": "Disk"}


def prepare_ide_only(disk, system):
    """Give the test copy of the FAT16 base to the old IDE driver."""
    disk_class = IDE_DISK_CLASS[system]
    root = SYSROOT[system] + "\\SYSTEM32"
    path = root + "\\CONFIG\\SYSTEM"
    fs = Fat16(disk)
    try:
        for driver in ("Atdisk", "Atapi", disk_class):
            fs.read_file(root + "\\DRIVERS\\" + driver + ".SYS")
        hive = Hive(fs.read_file(path))
        cs = hive.current_set()
        services = {}
        for driver in ("Atdisk", "Atapi", disk_class):
            key = hive.find(cs + "\\Services\\" + driver)
            start = named(hive.values(key), "Start") if key is not None else None
            if start is None or start[0] != REG_DWORD or (driver == disk_class and start[1] != 0):
                raise ValueError("IDE-only case needs an existing DWORD Start for %s (%s must be boot start)" %
                                 (driver, disk_class))
            services[driver] = key
        expected = {"Atdisk": 0, "Atapi": 4, disk_class: 0}
        for driver in ("Atdisk", "Atapi"):
            hive.set_value(services[driver], "Start", REG_DWORD, expected[driver])
        # A class that finds no SCSI disk can fail its boot start. Keep it
        # available for late loading and tell NT to ignore that boot error.
        hive.set_value(services[disk_class], "ErrorControl", REG_DWORD, 0)
        win = hive.find(cs + "\\Control\\Windows")
        if win is None:
            raise ValueError("IDE-only case needs Control\\Windows in the selected control set")
        hive.set_value(win, "ErrorMode", REG_DWORD, 2)
        fs.replace_in_place(path, hive.finish())
        after = Hive(fs.read_file(path))
        for driver, start in expected.items():
            if named(after.values(services[driver]), "Start") != (REG_DWORD, start):
                raise ValueError("IDE-only Start did not read back for " + driver)
        if named(after.values(services[disk_class]), "ErrorControl") != (REG_DWORD, 0) or \
                named(after.values(win), "ErrorMode") != (REG_DWORD, 2):
            raise ValueError("IDE-only error settings did not read back")
        return "IDE-only fixture: %s has Atdisk Start 0, Atapi Start 4, %s Start 0, ErrorControl 0, ErrorMode 2" % (
            cs, disk_class)
    finally:
        fs.close()


# ---------------------------------------------------------------- a hive made here, for the selftest

def tiny_hive(list_sig=b"li", spare=8192, default=1):
    """A small hive of this module's own: Select (Current 1, Default
    DEFAULT) and each of those control sets' Services with two services, in
    one bin with a large free cell; for the selftest, which needs no
    installed system."""
    size = spare
    h = bytearray(BASE + size)
    h[0:4] = b"regf"
    struct.pack_into("<IIII", h, 4, 1, 1, 0, 0)
    struct.pack_into("<IIII", h, 20, 1, 2, 0, 1)
    struct.pack_into("<I", h, 40, size)
    h[BASE:BASE + 4] = b"hbin"
    struct.pack_into("<II", h, BASE + 4, 0, size)
    struct.pack_into("<i", h, BASE + 32, size - 32)
    hv = Hive(bytes(h))
    hv.h = h
    # the security cell, then the root key
    sk = hv.alloc(20)
    c = hv.cell(sk)
    hv.h[c:c + 2] = b"sk"
    struct.pack_into("<IIII", hv.h, c + 4, sk, sk, 0, 0)
    root = hv.alloc(80)
    c = hv.cell(root)
    hv.h[c:c + 2] = b"nk"
    hv.h[c + 2:c + 4] = struct.pack("<H", 0x2C)
    for o in (28, 32, 40, 48):
        hv.put32(c + o, 0xFFFFFFFF)
    hv.put32(c + 44, sk)
    nm = b"ROOT"
    hv.h[c + 72:c + 74] = struct.pack("<H", len(nm))
    hv.h[c + 76:c + 76 + len(nm)] = nm
    hv.root = root
    struct.pack_into("<I", hv.h, 36, root)
    sel = hv.add_key(root, "Select")
    hv.set_value(sel, "Current", REG_DWORD, 1)
    hv.set_value(sel, "Default", REG_DWORD, default)
    for n in sorted({1, default}):
        svc = hv.add_key(hv.add_key(root, "ControlSet%03d" % n), "Services")
        for name in ("atapi", "Scsidisk"):
            k = hv.add_key(svc, name)
            hv.set_value(k, "Start", REG_DWORD, 0)
    svc = hv.find("ControlSet%03d\\Services" % default)
    if list_sig != b"li":
        lst = hv.u32(hv.cell(svc) + 28)
        items = hv.list_items(lst)
        hv.free_cell(lst)
        new = hv.alloc(4 + 8 * len(items))
        c = hv.cell(new)
        hv.h[c:c + 2] = list_sig
        hv.h[c + 2:c + 4] = struct.pack("<H", len(items))
        for i, s in enumerate(items):
            hv.put32(c + 4 + 8 * i, s)
            hv.h[c + 8 + 8 * i:c + 12 + 8 * i] = Hive.hint(hv.nk_name(s))
        hv.put32(hv.cell(svc) + 28, new)
    return hv.finish()


# ---------------------------------------------------------------- the selftest

HWID = "USB\\VID_46F4&PID_0001"


def checksum_ok(h):
    return checksum(h) == struct.unpack("<I", h[508:512])[0]


def keys_hold(h, hwid, cs=None):
    """Every key and value of the boot case there, and the Services list
    in name order, in hive bytes H (in control set CS, else the one the
    next start takes)."""
    hv = Hive(h)
    cs = cs or hv.current_set()
    for path, vals in boot_keys(hwid):
        k = hv.find(cs + "\\" + path)
        if k is None:
            return False
        got = hv.values(k)
        if any(named(got, n) != (t, v) for n, t, v in vals):
            return False
    names = [hv.nk_name(k).upper() for k in hv.subkeys(hv.find(cs + "\\Services"))]
    return names == sorted(names)


def selftest(ok, work):
    """The editor on hives and a disk of its own: OK(what, cond) for each."""
    import os
    for sig in (b"li", b"lf"):
        h = tiny_hive(sig)
        out, _ = edit_hive(h, HWID)
        ok("ntboot: a hive with a %s list holds the boot case's keys, its Services in name order, its checksum "
           "right and its size kept" % sig.decode(), keys_hold(out, HWID) and checksum_ok(out) and len(out) == len(h))
        again, _ = edit_hive(out, HWID)
        hv1, hv2 = Hive(out), Hive(again)
        ok("ntboot (%s): a second edit adds no key" % sig.decode(),
           keys_hold(again, HWID) and len(hv1.subkeys(hv1.find("ControlSet001\\Services"))) ==
           len(hv2.subkeys(hv2.find("ControlSet001\\Services"))))
    small = tiny_hive(b"li", 1024)
    full = Hive(small)
    while True:
        free = [cs for _, cs in full.cells() if cs > 0]
        if not free:
            break
        full.alloc(max(free) - 4 - 7)
    full.grown = 0
    h = full.finish()
    out, said = edit_hive(h, HWID)
    ok("ntboot: a hive with no free cell left gets one bin more and still holds the keys",
       len(out) == len(h) + BIN and keys_hold(out, HWID) and checksum_ok(out) and any("bin(s)" in l for l in said))
    two = tiny_hive(b"li", default=2)
    out, said = edit_hive(two, HWID)
    other = Hive(out).find("ControlSet001\\Services\\WDMHOST")
    ok("ntboot: with Select's Current 1 and Default 2 the keys go to ControlSet002, the set the next start takes",
       keys_hold(out, HWID, "ControlSet002") and other is None and "hive: control set ControlSet002" in said)
    zero = bytearray(512)
    ones = bytearray(512)
    struct.pack_into("<I", ones, 0, 0xFFFFFFFF)
    flip = bytearray(512)
    struct.pack_into("<I", flip, 0, 0x12345678)
    ok("ntboot: the checksum writes 1 for a XOR of 0, 0xFFFFFFFE for one of all ones, the XOR otherwise",
       checksum(zero) == 1 and checksum(ones) == 0xFFFFFFFE and checksum(flip) == 0x12345678)
    odd = Hive(tiny_hive(b"li"))
    k = odd.find("ControlSet001\\Services\\atapi")
    odd.set_value(k, "errorcontrol", REG_DWORD, 0)
    odd.set_value(k, "ErrorControl", REG_DWORD, 1)
    ok("ntboot: a value set again under another case of its name is the same value, its new data read back",
       len(odd.values(k)) == 2 and named(odd.values(k), "ERRORCONTROL") == (REG_DWORD, 1))
    wide = bytearray(tiny_hive(b"li"))
    hv = Hive(bytes(wide))
    for k in hv.subkeys(hv.find("ControlSet001\\Services")):
        c = hv.cell(k)
        wide[c + 2:c + 4] = struct.pack("<H", hv.u16(c + 2) & ~0x20)
    try:
        edit_hive(bytes(wide), HWID)
        refused = False
    except ValueError:
        refused = True
    ok("ntboot: a hive whose key names are stored wide is refused, not written in the other form", refused)
    # the disk: FAT16, the system's folders, a hive with room in its last cluster
    disk = os.path.join(work, "ntboot-disk.img")
    format_fat16(disk)
    fs = Fat16(disk)
    for parent, name in (("", "WINNT35"), ("WINNT35", "SYSTEM32"), ("WINNT35\\SYSTEM32", "DRIVERS"),
                         ("WINNT35\\SYSTEM32", "CONFIG")):
        fs.add_folder(parent, name)
    hive = tiny_hive(b"li", 4096)
    fs.add_file("WINNT35\\SYSTEM32\\CONFIG", "SYSTEM", hive)
    fs.close()
    files = {"WDMHOST.SYS": bytes(range(256)) * 900, "RDCUBOOT.SYS": b"MZ" + b"\x5a" * 20000}
    said = prepare(disk, "nt351", files, HWID)
    fs = Fat16(disk, write=False)
    try:
        back = {n: fs.read_file("WINNT35\\SYSTEM32\\DRIVERS\\" + n) for n in files}
        h2 = fs.read_file("WINNT35\\SYSTEM32\\CONFIG\\SYSTEM")
        fats = [fs.read_at(fs.fat_off + i * fs.spf * fs.bps, fs.spf * fs.bps) for i in range(fs.nfats)]
    finally:
        fs.close()
    ok("ntboot: the disk holds both images as given, both FATs alike", back == files and fats[0] == fats[1])
    ok("ntboot: the disk's SYSTEM hive holds the boot case's keys (%d lines said)" % len(said),
       keys_hold(h2, HWID) and checksum_ok(h2))
    try:
        prepare(disk, "nt351", files, HWID)
        twice = False
    except ValueError:
        twice = True
    ok("ntboot: a second prepare of the same disk is refused (an image already there is not replaced)", twice)
    os.remove(disk)
    # a base's failing service disabled: one there set to Start 4, one not there only said, the rest kept
    format_fat16(disk)
    fs = Fat16(disk)
    for parent, name in (("", "WINNT35"), ("WINNT35", "SYSTEM32"), ("WINNT35\\SYSTEM32", "DRIVERS"),
                         ("WINNT35\\SYSTEM32", "CONFIG")):
        fs.add_folder(parent, name)
    fs.add_file("WINNT35\\SYSTEM32\\CONFIG", "SYSTEM", tiny_hive(b"li", 4096))
    fs.close()
    said = prepare(disk, "nt35", files, HWID, off=("Scsidisk", "ncrc810"))
    fs = Fat16(disk, write=False)
    try:
        h2 = fs.read_file("WINNT35\\SYSTEM32\\CONFIG\\SYSTEM")
    finally:
        fs.close()
    hv = Hive(h2)
    cs = hv.current_set()
    starts = {n: named(hv.values(hv.find(cs + "\\Services\\" + n)), "Start") for n in ("Scsidisk", "atapi")}
    ok("ntboot: a base's failing service is set to Start 4, one not there is said, the others and the boot "
       "case's keys kept", starts == {"Scsidisk": (REG_DWORD, 4), "atapi": (REG_DWORD, 0)}
       and keys_hold(h2, HWID) and checksum_ok(h2) and any("no %s\\Services\\ncrc810" % cs in l for l in said)
       and BASE_OFF.get("nt35") == ("ncrc810",) and not BASE_OFF.get("nt351") and not BASE_OFF.get("nt40"))
    os.remove(disk)
    # bytes left past a folder's end mark: a stale entry must stay unseen
    format_fat16(disk)
    fs = Fat16(disk)
    try:
        fs.add_folder("", "OLD")
        where = fs.folder("OLD")
        slots = fs.dir_slots(where)
        fs.write_at(slots[3][0], entry("WDMHOST.SYS", 0x20, 0, 0))
        fs.add_file("OLD", "RDCUBOOT.SYS", b"x" * 100)
        fs.add_file("OLD", "WDMHOST.SYS", b"y" * 100)
        stale = fs.read_file("OLD\\WDMHOST.SYS") == b"y" * 100 and fs.read_file("OLD\\RDCUBOOT.SYS") == b"x" * 100
    except ValueError:
        stale = False
    finally:
        fs.close()
    ok("ntboot: a name added at a folder's end mark moves the mark on; an entry left past the old mark stays unseen",
       stale)
    os.remove(disk)
    # a hive with no free cell, filling its last cluster: it grows a bin and its file a cluster
    format_fat16(disk)
    fs = Fat16(disk)
    for parent, name in (("", "WINNT"), ("WINNT", "SYSTEM32"), ("WINNT\\SYSTEM32", "DRIVERS"),
                         ("WINNT\\SYSTEM32", "CONFIG")):
        fs.add_folder(parent, name)
    tight = Hive(tiny_hive(b"lf", fs.clus - BASE))
    while True:
        free = [cs for _, cs in tight.cells() if cs > 0]
        if not free:
            break
        tight.alloc(max(free) - 4 - 7)
    tight.grown = 0
    h = tight.finish()
    fs.add_file("WINNT\\SYSTEM32\\CONFIG", "SYSTEM", h)
    first = len(fs.chain(struct.unpack("<H", fs.lookup(fs.folder("WINNT\\SYSTEM32\\CONFIG"), "SYSTEM")[1][26:28])[0]))
    fs.close()
    said = prepare(disk, "nt40", files, HWID)
    fs = Fat16(disk, write=False)
    try:
        h2 = fs.read_file("WINNT\\SYSTEM32\\CONFIG\\SYSTEM")
        e = fs.lookup(fs.folder("WINNT\\SYSTEM32\\CONFIG"), "SYSTEM")[1]
        grown = len(fs.chain(struct.unpack("<H", e[26:28])[0]))
        fats = [fs.read_at(fs.fat_off + i * fs.spf * fs.bps, fs.spf * fs.bps) for i in range(fs.nfats)]
    finally:
        fs.close()
    ok("ntboot: a full hive that fills its cluster gets a bin, its file a cluster more, both FATs alike, the "
       "keys held", len(h) == fs.clus and len(h2) == len(h) + BIN and grown == first + 1 and fats[0] == fats[1]
       and keys_hold(h2, HWID) and checksum_ok(h2) and any("bin(s)" in l for l in said))
    os.remove(disk)
