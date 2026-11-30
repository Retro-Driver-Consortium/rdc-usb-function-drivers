"""Text-mode NT Setup onto a USB disk, its offline reading and first GUI-mode start."""
# Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.

import argparse
from collections import Counter
import os
import re
import shutil
import struct
import subprocess
import sys
import tempfile
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import ntboot  # noqa: E402
import ntusbrig as rig  # noqa: E402



def say(m):
    line = time.strftime("%H:%M:%S ") + m
    rig.event(m)
    print(line, flush=True)
    with open(LOG, "a") as f:
        f.write(line + "\n")


def has(rows, words):
    t = " ".join(rows)
    return all(w in t for w in words)


# ---------------------------------------------------------------- a 2.88 MB FAT12 floppy

REQUIRED_DISK_FILES = ("TXTSETUP.OEM", "RDCUBOOT.TAG", "RDCUBOOT.SYS", "WDMHOST.SYS")


def driver_disk_files(folder):
    files = [(name.upper(), os.path.join(folder, name)) for name in sorted(os.listdir(folder))
             if os.path.isfile(os.path.join(folder, name))]
    names = [name for name, path in files]
    for name in REQUIRED_DISK_FILES:
        if name not in names:
            raise FileNotFoundError("missing input: %s" % os.path.join(folder, name))
    if len(set(names)) != len(names):
        raise OSError("driver disk has duplicate upper-case names")
    for name in names:
        if not re.fullmatch(r"[A-Z0-9!#$%&'()@^_`{}~-]{1,8}(\.[A-Z0-9!#$%&'()@^_`{}~-]{1,3})?", name):
            raise OSError("driver disk needs an 8.3 name: %s" % name)
    return files


def make288(image, files, label):
    SEC, TOTAL, RES, FATS, SPF, ROOT, SPC = 512, 5760, 1, 2, 9, 240, 2
    root_start = RES + FATS * SPF
    data_start = root_start + ROOT * 32 // SEC
    img = bytearray(SEC * TOTAL)
    b = bytearray(SEC)
    b[0:3] = b"\xEB\x3C\x90"
    b[3:11] = b"MSWIN4.1"
    struct.pack_into("<HBHBHHBHHHII", b, 11, SEC, SPC, RES, FATS, ROOT, TOTAL, 0xF0, SPF, 36, 2, 0, 0)
    struct.pack_into("<BBBI", b, 36, 0, 0, 0x29, 0x52444355)
    b[43:54] = label.upper().ljust(11)[:11].encode("ascii")
    b[54:62] = b"FAT12   "
    b[62:64] = b"\xEB\xFE"
    b[510:512] = b"\x55\xAA"
    img[0:SEC] = b
    fat = [0xFF0, 0xFFF]
    root = bytearray(ROOT * 32)
    root[0:11] = label.upper().ljust(11)[:11].encode("ascii")
    root[11] = 0x08
    cl = 2
    for slot, (name, data) in enumerate(files, 1):
        n = (len(data) + SEC * SPC - 1) // (SEC * SPC)
        first = cl if n else 0
        for i in range(n):
            fat.append(cl + 1 if i < n - 1 else 0xFFF)
            off = (data_start + (cl - 2) * SPC) * SEC
            chunk = data[i * SEC * SPC:(i + 1) * SEC * SPC]
            img[off:off + len(chunk)] = chunk
            cl += 1
        stem, _, ext = name.upper().partition(".")
        e = bytearray(32)
        e[0:11] = stem.ljust(8).encode("ascii") + ext.ljust(3).encode("ascii")
        e[11] = 0x20
        struct.pack_into("<HHHI", e, 22, 12 << 11, (15 << 9) | (1 << 5) | 1, first, len(data))
        root[slot * 32:(slot + 1) * 32] = e
    if data_start + (cl - 2) * SPC > TOTAL:
        raise ValueError("files do not fit 2.88 MB")
    fatb = bytearray(SPF * SEC)
    for i in range(0, len(fat), 2):
        x = fat[i]
        y = fat[i + 1] if i + 1 < len(fat) else 0
        o = i * 3 // 2
        fatb[o] = x & 0xFF
        fatb[o + 1] = ((x >> 8) & 0x0F) | ((y & 0x0F) << 4)
        fatb[o + 2] = (y >> 4) & 0xFF
    for k in range(FATS):
        o = (RES + k * SPF) * SEC
        img[o:o + len(fatb)] = fatb
    img[root_start * SEC:root_start * SEC + len(root)] = root
    with open(image, "wb") as f:
        f.write(img)


# ---------------------------------------------------------------- QEMU

PROC = []


def qemu_args(n, boot_usb, floppy):
    cmd = [a.qemu, "-machine", "pc", "-cpu", S["cpu"], "-m", str(S["mem"]), "-display", "none",
           "-vga", "std", "-rtc", "base=localtime", "-action", "reboot=shutdown", "-no-shutdown",
           "-net", "none", "-qmp", "tcp:127.0.0.1:%d,server=on,wait=off" % a.port,
           "-global", "floppy.drive-type=288"]
    cmd += ["-drive", ("if=floppy,index=0,format=raw,file=%s" % floppy) if floppy else "if=floppy,index=0"]
    if CD and a.system == "nt35":
        # NT 3.5's copy from an IDE CD stalls (nt31-msvc6-nt4ddk-load.md): the CD on an NCR 53C810, NCRC810.SYS
        cmd += ["-device", "lsi53c810,id=scsi0,addr=0x7",
                "-drive", "file=%s,if=none,id=cd,media=cdrom,readonly=on" % CD,
                "-device", "scsi-cd,drive=cd,bus=scsi0.0"]
    elif CD:
        cmd += ["-drive", "file=%s,if=ide,index=2,media=cdrom,readonly=on" % CD]
    for d in CTL:
        cmd += ["-device", d]
    cmd += ["-blockdev", "driver=raw,node-name=usbd,file.driver=file,file.filename=%s" % DISK,
            "-device", "usb-storage,id=dev1,bus=x1.0,port=1,drive=usbd,removable=off" +
            (",bootindex=0" if boot_usb else "")]
    if not boot_usb:
        cmd += ["-boot", "order=d" if not FLOPPIES else "order=a"]
    cmd += ["-debugcon", "file:%s" % os.path.join(a.run, "debugcon-%d.log" % n),
            "-global", "isa-debugcon.iobase=0xe9",
            "-chardev", "file,id=bios,path=%s" % os.path.join(a.run, "seabios-%d.log" % n),
            "-device", "isa-debugcon,iobase=0x402,chardev=bios"] + S["extra"]
    return cmd


def qemu(n, boot_usb, floppy):
    cmd = qemu_args(n, boot_usb, floppy)
    say("qemu %d: %s" % (n, " ".join(cmd)))
    out = open(os.path.join(a.run, "qemu-%d.log" % n), "wb")
    proc = subprocess.Popen(cmd, stdout=out, stderr=subprocess.STDOUT, stdin=subprocess.DEVNULL)
    PROC.append(proc)
    time.sleep(2)
    return proc, ntvm.Qmp(a.port, timeout=60)


def stop(proc, q):
    try:
        q.cmd("quit")
    except Exception:
        pass
    try:
        proc.wait(30)
    except Exception:
        proc.kill()


def status(q):
    try:
        return q.cmd("query-status").get("status", "?")
    except Exception as e:
        return "qmp error %s" % e


# ---------------------------------------------------------------- prepared disk

BIOS_HEADS, BIOS_SPT = 16, 63
DISK_SIGNATURE = 0x52444355
MBR_CODE_SIZE = 0x1B8
# NASM -f bin rdcumb16.asm. Kept here so guest runs need no assembler.
MBR_BOOT_CODE = (
    b"\xfa\x31\xc0\x8e\xd0\xbc\x00\x7c\x8e\xd8\x8e\xc0\xfc\xbe\x00\x7c"
    b"\xbf\x00\x06\xb9\x00\x01\xf3\xa5\xea\x1d\x06\x00\x00\xfb\x88\x16"
    b"\xc3\x06\xbe\xbe\x07\xb9\x04\x00\x80\x3c\x80\x74\x07\x83\xc6\x10"
    b"\xe2\xf6\xeb\x75\x89\x36\xc4\x06\xbb\xaa\x55\xb4\x41\x1e\xf9\xcd"
    b"\x13\x1f\x72\x2b\x81\xfb\x55\xaa\x75\x25\xf6\xc1\x01\x74\x20\x8b"
    b"\x36\xc4\x06\x8b\x44\x08\xa3\xe0\x06\x8b\x44\x0a\xa3\xe2\x06\xbe"
    b"\xd8\x06\x8a\x16\xc3\x06\xb4\x42\x1e\xf9\xcd\x13\x1f\x73\x1f\x8b"
    b"\x36\xc4\x06\x8a\x74\x01\x8b\x4c\x02\x8a\x16\xc3\x06\x31\xc0\x8e"
    b"\xc0\xbb\x00\x7c\xb8\x01\x02\x1e\xf9\xcd\x13\x1f\x72\x1b\x81\x3e"
    b"\xfe\x7d\x55\xaa\x75\x13\x31\xc0\x8e\xc0\x8b\x36\xc4\x06\x8a\x16"
    b"\xc3\x06\xfc\xfb\xea\x00\x7c\x00\x00\xbe\xc6\x06\xfc\xac\x84\xc0"
    b"\x74\x0d\xb4\x0e\xbb\x07\x00\x1e\x56\xcd\x10\x5e\x1f\xeb\xed\xfa"
    b"\xf4\xeb\xfc\x00\x00\x00\x4d\x42\x52\x20\x62\x6f\x6f\x74\x20\x65"
    b"\x72\x72\x6f\x72\x0d\x0a\x00\x00\x10\x00\x01\x00\x00\x7c\x00\x00"
    b"\x00\x00\x00\x00\x00\x00\x00\x00"
)


def encode_chs(lba):
    cylinder, within = divmod(lba, BIOS_HEADS * BIOS_SPT)
    head, sector = divmod(within, BIOS_SPT)
    return bytes((head, (sector + 1) | ((cylinder >> 2) & 0xc0), cylinder & 0xff))


def decode_chs(chs):
    head, sector, cylinder = chs
    return [cylinder | ((sector & 0xc0) << 2), head, sector & 0x3f]


def prepartition(f):
    """Prepare the fresh, zero-filled USB image using its SeaBIOS geometry."""
    sectors = f.seek(0, os.SEEK_END) // ntboot.SECTOR
    cylinders = sectors // (BIOS_HEADS * BIOS_SPT)
    if not 1 <= cylinders <= 1024:
        raise ValueError("--prepartition disk size is outside the 16x63 CHS range")
    start, end = BIOS_SPT, cylinders * BIOS_HEADS * BIOS_SPT
    mbr = bytearray(ntboot.SECTOR)
    mbr[:len(MBR_BOOT_CODE)] = MBR_BOOT_CODE
    struct.pack_into("<I", mbr, MBR_CODE_SIZE, DISK_SIGNATURE)
    struct.pack_into("<B3sB3sII", mbr, 446, 0x80, encode_chs(start), 0x06, encode_chs(end - 1),
                     start, end - start)
    mbr[510:512] = b"\x55\xaa"
    ntboot.write_fat16_volume(f, start, end - start, BIOS_HEADS, BIOS_SPT)
    f.seek(0)
    f.write(mbr)


def read_layout(path, stage):
    """Record the partition and BPB independently of the FAT16 file reader."""
    with open(path, "rb") as f:
        mbr = f.read(ntboot.SECTOR)
        if len(mbr) != ntboot.SECTOR:
            say("%s: short MBR read" % stage)
            return {}
        flag, start_chs, kind, end_chs, start, length = struct.unpack_from("<B3sB3sII", mbr, 446)
        sig, = struct.unpack_from("<I", mbr, MBR_CODE_SIZE)
        code = mbr[:MBR_CODE_SIZE]
        layout = dict(code_first_byte=code[0], code_present=any(code),
                      code_matches_prepared=code == MBR_BOOT_CODE.ljust(MBR_CODE_SIZE, b"\0"), signature=sig,
                      active_flag=flag, type=kind, start_chs=decode_chs(start_chs), start_lba=start,
                      end_chs=decode_chs(end_chs), length=length)
        say("%s: MBR code first byte 0x%02x, code area %s, disk signature 0x%08x" %
            (stage, mbr[0], "nonzero" if layout["code_present"] else "zero", sig))
        say("%s: MBR code area %s the prepared boot code" %
            (stage, "matches" if layout["code_matches_prepared"] else "differs from"))
        say("%s: partition 1 active flag 0x%02x, type 0x%02x, start CHS %d/%d/%d, start LBA %d, "
            "end CHS %d/%d/%d, length %d sectors" %
            (stage, flag, kind, *layout["start_chs"], start, *layout["end_chs"], length))
        if mbr[510:512] == b"\x55\xaa" and start and length:
            f.seek(start * ntboot.SECTOR)
            bs = f.read(ntboot.SECTOR)
            if bs[510:512] == b"\x55\xaa":
                spt, heads, hidden = struct.unpack_from("<HHI", bs, 24)
                layout["bpb"] = dict(hidden_sectors=hidden, heads=heads, sectors_per_track=spt)
                say("%s: boot sector BPB hidden sectors %d, heads %d, sectors per track %d" %
                    (stage, hidden, heads, spt))
                return layout
        say("%s: no valid partition boot sector at LBA %d" % (stage, start))
        return layout


# ---------------------------------------------------------------- phase 1: text-mode Setup

ANSWERS = [
    (["Welcome to Setup", "To set up Windows NT now, press ENTER"], ["ret"]),
    (["F8=I agree"], ["f8"]),
    (["Licensing Agreement", "PAGE DOWN=Next Page"], ["pgdn"]),
    (["Express Setup", "Custom Setup", "C=Custom Setup"], ["c"]),
    (["No Changes:", "The above list matches my computer"], ["ret"]),
    (["non-standard operating system", "C=Continue"], ["c"]),
    (["startup hard disk is new", "C=Continue Setup"], ["c"]),
    (["To install Windows NT from CD-ROM, press ENTER", "ENTER=CD-ROM Drive"], ["ret"]),
    (["Unpartitioned Disk Space", "ENTER=Install Windows NT"], ["ret"]),
    (["Unpartitioned space", "ENTER=Install", "C=Create Partition"], ["ret"]),
    (["Format to FAT", "Format to NTFS"], ["down", "ret"]),
    (["Format the partition using the FAT file system", "ENTER=Continue"], ["ret"]),
    (["F=Format", "permanently erase"], ["f"]),
    (["Choose the location", "\\winnt"], ["ret"]),
    (["location", "\\WINNT", "ENTER=Continue"], ["ret"]),
    (["examine your hard disk", "ENTER=Continue"], ["ret"]),
    (["To skip mass storage device detection, press S", "ENTER=Continue"], ["ret"]),
    (["exhaustive secondary examination", "ENTER=Continue"], ["ret"]),
]
ENTRY = "RDC USB drivers under WINWDM"


def list_rows(buffer):
    """Nonblank list rows, excluding the instructions and ENTER=Select footer."""
    rows = []
    for r in range(len(buffer) // 160):
        line = buffer[r * 160:(r + 1) * 160]
        chars = "".join(chr(c) if 32 <= c < 127 else " " for c in line[0::2])
        rows.append((r, chars, line[1::2]))
    footer = next((r for r, text, attrs in rows if "ENTER=Select" in text), None)
    if footer is None:
        return []
    # Setup separates the list from both its instruction paragraph and footer
    # with blank rows. Follow the last text block, including a scrolled list.
    end = footer
    while end and not rows[end - 1][1].strip():
        end -= 1
    start = end
    while start and rows[start - 1][1].strip():
        start -= 1
    return rows[start:end]


def highlighted(buffer, previous=None):
    """Find the list's minority attribute; after Down it must also have changed."""
    rows = list_rows(buffer)
    attributes = []
    for r, text, attrs in rows:
        body = [attr for char, attr in zip(text, attrs) if char != " "]
        attributes.append(Counter(body).most_common(1)[0][0])
    counts = Counter(attributes)
    candidates = [(r, text.strip()) for (r, text, attrs), attr in zip(rows, attributes)
                  if counts[attr] == 1 and counts[attr] < max(counts.values())]
    if len(candidates) != 1:
        return None
    r, text = candidates[0]
    if previous is not None:
        changed = [n for n, line, attrs in rows
                   if attrs != previous[n * 160 + 1:(n + 1) * 160:2]]
        if changed:
            if r not in changed:
                return None
        else:
            # At the scrolling edge the bar stays on the same screen row;
            # its attributes stay put while the text underneath moves.
            if highlighted(previous) is None or buffer[r * 160:(r + 1) * 160:2] == previous[r * 160:(r + 1) * 160:2]:
                return None
    return text


def choose(q, vram, key, target, limit=120):
    """Walk through the list, stopping at the target or after a wrap."""
    seen = []
    previous = None
    for i in range(limit + 1):
        q.text(vram)
        with open(vram, "rb") as f:
            current = f.read()
        h = highlighted(current, previous)
        if h is None:
            say("  list: no unambiguous changed highlight; rows seen %r" % seen)
            return False
        if target.lower() in h.lower():
            say("  list: %r highlighted after %d downs; rows seen %r" % (h, i, seen + [h]))
            return True
        if h in seen:
            break
        seen.append(h)
        if i < limit:
            previous = current
            key("down", 0.2)
    say("  list: %r not found; rows seen %r" % (target, seen))
    return False


def storage_prompt(rows, skip_detect, loaded, need_cd):
    """Answer either detection prompt or the recognized-device summary."""
    if skip_detect and has(rows, ["To skip mass storage device detection, press S"]):
        return "s", need_cd
    if skip_detect and has(rows, ["Setup has recognized the following mass storage devices"]):
        # The prompt can be missed altogether. A detected CD adapter already
        # supplies the CD; only an explicit empty list needs the manual step.
        need_cd = need_cd and any(re.fullmatch(r"<?none>?", r.strip(), re.I) for r in rows)
    if has(rows, ["S=Specify Additional Device"]) or has(rows, ["Specify additional", "S="]) or \
            has(rows, ["S=Specify Additional SCSI Adapter"]) or \
            has(rows, ["Setup has recognized the following mass storage devices"]):
        return ("s" if not loaded or need_cd else "ret"), need_cd
    return None, need_cd


def disk_listed(row):
    return bool(re.search(r"\d+ MB Disk (?:\d+ at Id|on Unknown Adapter)", row) or
                "on bus" in row and "Disk" in row)


def prepared_choice(rows):
    """Return the option rows and the target row for the prepared-disk menus."""
    flat = " ".join(rows)
    if "ENTER=Install" in flat:
        options = [i for i, row in enumerate(rows)
                   if re.match(r"\s*(?:[A-Z]:|Unpartitioned (?:Disk )?Space\b)", row, re.I)]
        if options:
            target = next((i for i in options if re.match(r"\s*C:.*\bFAT(?:16)?\b", rows[i], re.I)), None)
            return options, target
    if "ENTER=Continue" in flat:
        keep = r"\s*Leave the current file system intact\b"
        fat = r"\s*Format (?:to FAT\b|the partition using the FAT file system\b)"
        options = [i for i, row in enumerate(rows)
                   if re.match(r"\s*(?:Format (?:to|the partition)|Convert the partition|"
                               r"Leave the current file system intact)\b", row, re.I)]
        for pattern in (keep, fat):
            target = next((i for i in options if re.match(pattern, rows[i], re.I)), None)
            if target is not None:
                return options, target
        return options, None
    return [], None


def prepared_keys(rows, options, target, buffer):
    """Move from the highlighted option to the requested row."""
    if target is None:
        return []
    if len(options) == 1:
        return ["ret"]
    attrs = {}
    for i, row in enumerate(rows):
        if row.strip():
            attrs[i] = Counter(buffer[i * 160 + c * 2 + 1] for c, char in enumerate(row)
                               if char != " ").most_common(1)[0][0]
    normal = Counter(attrs[i] for i in attrs if i not in options).most_common(1)[0][0]
    selected = [i for i in options if attrs[i] != normal]
    if len(selected) != 1:
        return []
    delta = options.index(target) - options.index(selected[0])
    return ["down" if delta > 0 else "up"] * abs(delta) + ["ret"]


def phase1():
    proc, q = qemu(1, False, FLOPPIES[0] if FLOPPIES else OEMDISK)
    vram = os.path.join(a.run, "vram.bin")
    last, n, same, t0 = None, 0, 0, time.time()
    loaded = False
    need_cd = bool(a.skip_detect)
    restarting = False
    restart_since = None
    restart_wait = 90 * (2.0 if a.system == "nt351" else 1.0)
    seen_disk = []

    def key(k, wait=0.6):
        q.key(k, 0.2)
        time.sleep(wait)

    try:
        while time.time() - t0 < a.timeout:
            st = status(q)
            if st != "running":
                say("phase 1: guest status %s" % st)
                return restarting, seen_disk, restarting and st == "shutdown"
            try:
                rows = q.text(vram)
            except Exception as e:
                say("phase 1: no screen: %s" % e)
                return False, seen_disk, False
            text = "\n".join(rows)
            if text != last:
                restart_since = None
                last, same = text, 0
                n += 1
                name = os.path.join(a.run, "p1-%03d" % n)
                open(name + ".txt", "w").write(text + "\n")
                try:
                    q.shot(name + ".png")
                except Exception:
                    pass
                head = [x.strip() for x in rows if x.strip()][:3]
                say("screen %03d: %s" % (n, " | ".join(head)))
                for r in rows:
                    if disk_listed(r):
                        if r.strip() not in seen_disk:
                            seen_disk.append(r.strip())
                            say("  disk listed: %s" % r.strip())
            else:
                same += 1
            if has(rows, ["STOP:"]) or has(rows, ["*** STOP"]):
                say("phase 1: STOP screen")
                return False, seen_disk, False
            flat = " ".join(rows)
            if has(rows, ["did not find any hard drives"]) or has(rows, ["no hard disks"]) or \
                    has(rows, ["Setup did not find any hard disk"]):
                say("phase 1: Setup found no hard disk")
                return False, seen_disk, False
            m = re.search(r"insert the disk labeled\s+(.*?)\s+into drive A", flat, re.S | re.I)
            if m:
                label = " ".join(m.group(1).split())
                d = re.search(r"#\s*(\d+)", label)
                if "anufacturer" in label or "RDC USB" in label:
                    q.floppy(OEMDISK)
                    say("  the driver disk put in for %r" % label)
                elif d and int(d.group(1)) <= len(FLOPPIES):
                    q.floppy(FLOPPIES[int(d.group(1)) - 1])
                    say("  floppy %s put in for %r" % (d.group(1), label))
                else:
                    say("phase 1: asks for a disk there is no answer for: %s" % label)
                    return False, seen_disk, False
                time.sleep(2)
                key("ret", 5)
                continue
            answer, need_cd = storage_prompt(rows, a.skip_detect, loaded, need_cd)
            if answer:
                key(answer, 4)
                continue
            if has(rows, ["Other", "provided by a hardware manufacturer"]) and not has(rows, ["You have chosen"]):
                if need_cd:
                    if not choose(q, vram, key, a.skip_detect):
                        return False, seen_disk, False
                    key("ret", 4)
                    need_cd = False
                    say("  the CD's adapter chosen: %s" % a.skip_detect)
                    continue
                if a.skip_detect:
                    if not choose(q, vram, key, "Other (Requires"):
                        return False, seen_disk, False
                else:
                    for _ in range(a.other_downs):
                        key("down", 0.12)
                key("ret", 4)
                continue
            if has(rows, [ENTRY, "ENTER=Select"]) or has(rows, ["You have chosen to configure a SCSI Adapter"]):
                key("ret", 4)
                loaded = True
                say("  the driver disk's entry chosen")
                continue
            if has(rows, ["ENTER=Restart Computer"]) and not restarting:
                q.floppy(None)
                say("phase 1: text-mode Setup done; the restart")
                key("ret")
                restarting = True
                time.sleep(5)
                continue
            if restarting and "Restarting computer" in flat:
                if restart_since is None:
                    restart_since = time.time()
                if time.time() - restart_since >= restart_wait:
                    finding = "restart did not happen by itself within %g s of an unchanged Restarting computer screen" % restart_wait
                    say("phase 1: " + finding + "; text mode completed; quitting QEMU for offline reading and phase 2")
                    rig.observe("text-mode Setup restart", {"finding": finding, "unchanged_seconds": restart_wait})
                    return True, seen_disk, False
                time.sleep(3)
                continue
            if a.prepartition:
                options, target = prepared_choice(rows)
                if options:
                    with open(vram, "rb") as f:
                        keys = prepared_keys(rows, options, target, f.read())
                    if not keys:
                        say("phase 1: no unambiguous prepared-disk answer:\n" + text)
                        return False, seen_disk, False
                    say("  prepared disk choice: %s" % rows[target].strip())
                    for k in keys:
                        key(k)
                    time.sleep(4)
                    continue
            done = False
            for words, keys in ANSWERS:
                if has(rows, words):
                    for k in keys:
                        key(k)
                    time.sleep(4)
                    done = True
                    break
            if done:
                continue
            if same > 80 and not any(w in flat for w in ("%", "Please wait", "opying", "xamining", "nspecting")):
                say("phase 1: no answer for this screen:\n" + text)
                return False, seen_disk, False
            time.sleep(3)
        say("phase 1: timeout")
        return False, seen_disk, False
    finally:
        stop(proc, q)


# ---------------------------------------------------------------- offline reading

def offline():
    out = {"layout": read_layout(DISK, "offline")}
    try:
        fs = ntboot.Fat16(DISK, write=False)
    except Exception as e:
        say("offline: the USB disk not read as FAT16: %s" % e)
        return out
    try:
        for name in ("BOOT.INI", "NTBOOTDD.SYS", "NTLDR", "NTDETECT.COM"):
            try:
                data = fs.read_file(name)
                out[name] = data
                if name == "BOOT.INI":
                    say("offline: BOOT.INI: " + data.decode("latin1").replace("\r\n", " | "))
                    open(os.path.join(a.run, "BOOT.INI"), "wb").write(data)
                else:
                    say("offline: %s present, %d bytes" % (name, len(data)))
            except Exception:
                say("offline: no %s" % name)
        root = {"nt40": "WINNT", "nt351": "WINNT", "nt35": "WINNT", "nt31": "WINNT"}[a.system]
        for cand in (root, "WINNT35", "WINNT"):
            try:
                hive = fs.read_file(cand + "\\SYSTEM32\\CONFIG\\SYSTEM")
                break
            except Exception:
                hive = None
        if hive is None:
            say("offline: no SYSTEM hive found")
            return out
        open(os.path.join(a.run, "SYSTEM.hiv"), "wb").write(hive)
        hv = ntboot.Hive(hive)
        cs = hv.current_set()
        for svc in ("rdcuboot", "rdcuboot\\Parameters", "WDMHOST", "WDMHOST\\Drivers", "WDMHOST\\Drivers\\rdcumsc"):
            k = hv.find(cs + "\\Services\\" + svc)
            if k is None:
                say("offline: hive: no Services\\%s" % svc)
                continue
            vals = hv.values(k)
            show = []
            for nm in ("Type", "Start", "ErrorControl", "Group", "ImagePath", "Tag", "BootQuietMs", "BootWaitMs",
                       "RdcUsbBootKeysPending", "RdcUsbLendKeyboard", "RdcUsbBootLateWaitS", "HardwareIds"):
                v = ntboot.named(vals, nm)
                if v is not None:
                    show.append("%s=%r" % (nm, v[1]))
            say("offline: hive: Services\\%s: %s" % (svc, ", ".join(show) or "(no values read)"))
            out["svc:" + svc] = show
    finally:
        fs.close()
    return out


# ---------------------------------------------------------------- phase 2: the first start from the USB disk

def phase2():
    proc, q = qemu(2, True, None)
    vram = os.path.join(a.run, "vram.bin")
    t0 = time.time()
    k = 0
    graphic_since = None
    try:
        while time.time() - t0 < 900 * (2.0 if a.system == "nt351" else 1.0):
            time.sleep(15)
            k += 1
            try:
                q.shot(os.path.join(a.run, "p2-%02d.png" % k))
            except Exception:
                pass
            st = status(q)
            if st != "running":
                say("phase 2: guest status %s" % st)
                return False
            try:
                rows = q.text(vram)
            except Exception:
                rows = []
            text = "\n".join(rows)
            if any(r.strip() for r in rows):
                open(os.path.join(a.run, "p2-%02d.txt" % k), "w").write(text + "\n")
            if "STOP" in text or "*** " in text:
                say("phase 2: blue screen: %s" % next((r.strip() for r in rows if "STOP" in r), "?"))
                return False
            for bad in ("NTLDR is missing", "couldn't find NTLDR", "could not read from the selected boot disk",
                        "Boot failed", "Windows NT could not start", "Non-System disk", "Disk error"):
                if bad in text:
                    say("phase 2: loader message: %s" % bad)
                    return False
            graphic = not any(r.strip() for r in rows)
            if graphic and k > 2:
                if graphic_since is None:
                    graphic_since = time.time()
                    say("phase 2: graphic screen at %d s" % (time.time() - t0))
                elif time.time() - graphic_since > 120:
                    say("phase 2: graphic screen held 120 s (GUI-mode Setup)")
                    q.shot(os.path.join(a.run, "p2-gui.png"))
                    return True
            else:
                graphic_since = None
        say("phase 2: timeout")
        return False
    finally:
        stop(proc, q)


# ---------------------------------------------------------------- main

def configure(args, vm=None, fl=None):
    global a, ntvm, LOG, S, CTL, CD, FLOPPIES, DISK, OEMDISK
    a = args
    ntvm, floppy = (vm, fl) if vm is not None else rig.load_windows(a.windows)
    os.makedirs(a.run, exist_ok=True)
    LOG = os.path.join(a.run, "setusb.log")
    S = ntvm.SYSTEMS[a.system]
    CTL = {"xhci": ["qemu-xhci,id=x1,addr=0x5"],
           "uhci": ["piix3-usb-uhci,id=x1,addr=0x5"],
           "ohci": ["pci-ohci,id=x1,addr=0x5"],
           "ehci": ["ich9-usb-ehci1,id=x1,addr=1d.7,multifunction=on",
                    "ich9-usb-uhci1,masterbus=x1.0,firstport=0,addr=1d.0,multifunction=on",
                    "ich9-usb-uhci2,masterbus=x1.0,firstport=2,addr=1d.1,multifunction=on",
                    "ich9-usb-uhci3,masterbus=x1.0,firstport=4,addr=1d.2,multifunction=on"]}[a.controller]
    CD = a.cd
    FLOPPIES = [f for f in a.floppies.split(",") if f]
    DISK = os.path.join(a.run, "usbdisk.img")
    OEMDISK = os.path.join(a.run, "oemdisk.img")




def run(args):
    global a, ntvm, LOG, S, CTL, CD, FLOPPIES, DISK, OEMDISK
    configure(args)
    with open(DISK, "wb") as f:
        f.truncate(a.mb * 1024 * 1024)
        if a.prepartition:
            prepartition(f)
    if a.prepartition:
        rig.observe("prepared layout", read_layout(DISK, "prepared"))
    files = []
    for nm, path in driver_disk_files(a.disk):
        with open(path, "rb") as f:
            files.append((nm, f.read()))
    make288(OEMDISK, files, "RDCUOEM")
    say("driver disk: %s" % ", ".join("%s %d" % (nm, len(d)) for nm, d in files))
    ok1, disks, restarted = phase1()
    say("phase 1 %s; disks listed: %s" % ("completed" if ok1 else "FAILED", disks or "none"))
    rig.check("text-mode Setup completed", True if ok1 else None)
    rig.check("text-mode Setup restart", True if restarted else None,
              "restart did not happen by itself within the wait" if ok1 and not restarted else "")
    off = offline() if ok1 else {}
    rig.observe("offline reading", {k: (v.decode("latin1") if isinstance(v, bytes) else v) for k, v in off.items()})
    ok2 = phase2() if ok1 else False
    for log in ("debugcon-1.log", "debugcon-2.log"):
        pth = os.path.join(a.run, log)
        if os.path.exists(pth):
            lines = open(pth, "rb").read().decode("latin1", "replace").splitlines()
            hits = [x for x in lines if re.search(r"msc \d+ lun|SCSI port|waited|rdcuboot|hosted|nodes?", x)]
            say("%s: %d lines; %s" % (log, len(lines), " || ".join(hits[:12])))
    rig.check("GUI-mode Setup screen", True if ok2 else None)
    passed = ok1 and ok2 and restarted
    say("RESULT %s" % ("PASS" if passed else "NOT FINISHED" if ok1 and ok2 else "FAIL"))
    if passed and not a.keep:
        os.remove(DISK)
    return rig.finish(a.run)

def restart_tests(suite, folder):
    import json
    from unittest.mock import Mock, patch

    global a, LOG, DISK, OEMDISK, FLOPPIES
    for name, system, mode in (("stalled", "nt40", "stalled"),
                               ("scaled", "nt351", "stalled"),
                               ("changed", "nt40", "changed"),
                               ("shutdown", "nt40", "shutdown"),
                               ("no-enter", "nt40", "no-enter"),
                               ("stop", "nt40", "stop")):
        work = os.path.join(suite.work, "restart-" + name)
        os.makedirs(work, exist_ok=True)
        a = argparse.Namespace(system=system, run=work, timeout=220, skip_detect="",
                               disk=folder, mb=1, keep=True, prepartition=False)
        LOG = os.path.join(work, "setusb.log")
        DISK = os.path.join(work, "disk.img")
        OEMDISK = os.path.join(work, "oem.img")
        FLOPPIES = []
        clock = [0.0]
        first_restart = [None]
        last_change = [None]
        proc, q = Mock(), Mock()
        keys = []
        calls = []

        def sleep(seconds):
            clock[0] += seconds

        def screen(path):
            if mode != "no-enter" and not keys:
                return ["500 MB Disk on Unknown Adapter", "This portion of Setup has completed successfully",
                        "ENTER=Restart Computer"]
            if first_restart[0] is None:
                first_restart[0] = last_change[0] = clock[0]
            if mode == "stop" and clock[0] >= 30:
                return ["*** STOP: fixture"]
            changed = mode == "changed" and clock[0] >= 50
            if changed and last_change[0] == first_restart[0]:
                last_change[0] = clock[0]
            return ["Restarting computer..." + (" " if changed else "")]

        q.text.side_effect = screen
        q.key.side_effect = lambda key, wait: keys.append(key)
        q.cmd.side_effect = lambda command: calls.append(command)

        def guest_status(q):
            return "shutdown" if mode == "shutdown" and clock[0] >= 30 else "running"

        def read_offline():
            suite.ok(name + " QEMU quit before offline reading", "quit" in calls and proc.wait.called)
            calls.append("offline")
            return {}

        def first_boot():
            calls.append("phase2")
            return True

        rig.reset()
        with patch.dict(globals(), configure=lambda args: None, qemu=lambda *args: (proc, q),
                        status=guest_status, offline=read_offline, phase2=first_boot), \
                patch.object(time, "time", lambda: clock[0]), patch.object(time, "sleep", sleep):
            code = run(a)
        with open(os.path.join(work, "result.json")) as f:
            result = json.load(f)
        checks = {c["name"]: c["outcome"] for c in result["checks"]}
        finding = result["observed"].get("text-mode Setup restart")
        completed = mode not in ("no-enter", "stop")
        stalled = mode in ("stalled", "changed")
        suite.ok(name + " text-mode completion", checks["text-mode Setup completed"] ==
                 ("pass" if completed else "not-read"))
        suite.ok(name + " restart outcome", checks["text-mode Setup restart"] ==
                 ("pass" if mode == "shutdown" else "not-read"))
        suite.ok(name + " offline then phase 2", (calls[-2:] == ["offline", "phase2"]) == completed)
        suite.ok(name + " result verdict", code == result["exit"] ==
                 (0 if mode == "shutdown" else 3 if mode == "stop" else 2))
        suite.ok(name + " restart finding gate", bool(finding) == stalled)
        if stalled:
            wait = 180 if system == "nt351" else 90
            suite.ok(name + " unchanged wait boundary", wait <= clock[0] - last_change[0] < wait + 3)
            suite.ok(name + " scaled finding", finding["unchanged_seconds"] == wait)
            with open(LOG) as f:
                suite.ok(name + " finding logged", finding["finding"] in f.read())
        if completed:
            suite.ok(name + " ENTER sent once", keys == ["ret"])
            suite.ok(name + " disk listed in log", any("disk listed: 500 MB Disk on Unknown Adapter" in e
                                                       for e in result["events"]))
    rig.reset()


def prepartition_tests(suite, nasm):
    suite.ok("MBR boot code fits before the disk signature", 0 < len(MBR_BOOT_CODE) <= 0x1b8)
    if nasm:
        fd, binary = tempfile.mkstemp(suffix=".bin", dir=suite.work)
        os.close(fd)
        try:
            subprocess.run([nasm, "-f", "bin", "-o", binary, os.path.join(HERE, "rdcumb16.asm")],
                           check=True, timeout=30)
            with open(binary, "rb") as f:
                suite.ok("assembled MBR boot code matches the Python literal", f.read() == MBR_BOOT_CODE)
        finally:
            os.remove(binary)
    else:
        print("SKIP assembled MBR boot code comparison (NASM unavailable)")
    start_chs = encode_chs(63)
    suite.ok("LBA 63 at 16x63 is CHS 0/1/1", start_chs == b"\x01\x01\x00" and
             decode_chs(start_chs) == [0, 1, 1])
    path = os.path.join(suite.work, "prepared.img")
    with open(path, "w+b") as f:
        f.truncate(500 * 1024 * 1024)
        prepartition(f)
        f.seek(0)
        mbr = f.read(512)
        suite.ok("prepared MBR contains boot code and zero padding",
                 mbr[:440] == MBR_BOOT_CODE.ljust(440, b"\0"))
        suite.ok("prepared MBR disk signature, partition table and 55AA",
                 mbr[440:] == b"UCDR\0\0" + b"\x80\x01\x01\x00\x06\x0f\xff\xf6" +
                 struct.pack("<II", 63, 1023057) + bytes(48) + b"\x55\xaa")
        f.seek(63 * 512)
        bs = f.read(512)
        bps, spc, reserved, fats, roots, total16, media, spf = struct.unpack_from("<HBHBHHBH", bs, 11)
        spt, heads, hidden, total32 = struct.unpack_from("<HHII", bs, 24)
        suite.ok("prepared FAT16 BPB", (bps, reserved, fats, roots, total16, media) == (512, 1, 2, 512, 0, 0xf8) and
                 (spt, heads, hidden, total32) == (63, 16, 63, 1023057) and
                 bs[54:62] == b"FAT16   " and bs[510:] == b"\x55\xaa")
        clusters = (total32 - reserved - fats * spf - roots * 32 // bps) // spc
        fat = b"\xf8\xff\xff\xff" + bytes(spf * bps - 4)
        suite.ok("prepared FAT16 tables and empty root", 4085 <= clusters < 65525 and clusters + 2 <= spf * bps // 2 and
                 f.read(spf * bps) == fat and f.read(spf * bps) == fat and f.read(roots * 32) == bytes(roots * 32))
    prepared = read_layout(path, "prepared")
    suite.ok("offline reading recognizes unchanged prepared MBR code",
             prepared["code_matches_prepared"] and prepared["code_present"] and
             read_layout(path, "offline") == prepared)
    with open(path, "r+b") as f:
        f.seek(MBR_CODE_SIZE - 1)
        f.write(b"\x33")
    copied = read_layout(path, "offline")
    suite.ok("offline reading detects changed MBR code area with the same first byte",
             copied == dict(prepared, code_matches_prepared=False) and
             copied["start_chs"] == [0, 1, 1] and copied["end_chs"] == [1014, 15, 63] and
             copied["bpb"] == dict(hidden_sectors=63, heads=16, sectors_per_track=63))
    os.remove(path)

    def answer(rows, selected):
        buffer = b"".join(bytes((ord(char), 0x71 if i == selected else 0x1f))
                          for i, row in enumerate(rows) for char in row.ljust(80))
        options, target = prepared_choice(rows)
        return prepared_keys(rows, options, target, buffer)

    partition = ["Windows NT Setup", "    C: FAT    500 MB", "    Unpartitioned space    1 MB",
                 "ENTER=Install   D=Delete Partition"]
    suite.ok("prepared disk selects the existing C: FAT partition",
             answer(partition, 1) == ["ret"] and answer(partition, 2) == ["up", "ret"])
    suite.ok("prepared disk refuses an unpartitioned target", answer(partition[:1] + partition[2:], 1) == [])
    formats = ["Windows NT Setup", "    Format the partition using the NTFS file system",
               "    Format the partition using the FAT file system",
               "    Leave the current file system intact (no changes)", "ENTER=Continue   ESC=Cancel"]
    suite.ok("prepared disk keeps the existing file system when offered",
             answer(formats, 1) == ["down", "down", "ret"] and answer(formats, 3) == ["ret"])
    suite.ok("prepared disk formats FAT if keeping is unavailable",
             answer(formats[:3] + formats[4:], 1) == ["down", "ret"])
    suite.ok("prepared disk recognizes the short format options",
             answer(["Windows NT Setup", "Format to FAT", "Format to NTFS", "ENTER=Continue"], 2) == ["up", "ret"])
    suite.ok("prepared disk rejects an ambiguous highlight", answer(formats, None) == [])


def selftest(args):
    suite = rig.Suite(args.work)
    isolated = subprocess.run([sys.executable, "-I", os.path.abspath(__file__), "selftest", "--help"],
                              capture_output=True, text=True, timeout=30)
    suite.ok("isolated mode imports and selftest help", isolated.returncode == 0 and
             "usage:" in isolated.stdout and "ModuleNotFoundError" not in isolated.stderr)
    rig.common_tests(sys.modules[__name__], suite, setup=True)
    folder = os.path.join(args.work, "driver-disk")
    os.makedirs(folder, exist_ok=True)
    fixture = {name: (name + " fixture").encode("ascii") for name in REQUIRED_DISK_FILES}
    fixture["RDCUDISK.SYS"] = b"user disk driver fixture"
    for name, data in fixture.items():
        with open(os.path.join(folder, name.lower()), "wb") as f:
            f.write(data)
    os.makedirs(os.path.join(folder, "subdir"), exist_ok=True)
    files = []
    for name, path in driver_disk_files(folder):
        with open(path, "rb") as f:
            files.append((name, f.read()))
    image = os.path.join(args.work, "driver-disk.img")
    make288(image, files, "RDCUOEM")
    suite.ok("driver disk includes extra file and ignores subfolder", rig.fat12_files(image) == fixture)
    for name in REQUIRED_DISK_FILES:
        path = os.path.join(folder, name.lower())
        os.remove(path)
        try:
            driver_disk_files(folder)
        except FileNotFoundError:
            suite.ok("driver disk requires " + name, True)
        else:
            suite.ok("driver disk requires " + name, False)
        finally:
            with open(path, "wb") as f:
                f.write(fixture[name])
    os.remove(os.path.join(folder, "rdcuboot.sys"))
    refused = subprocess.run([sys.executable, "-I", os.path.abspath(__file__), "--system", "nt40",
                              "--disk", folder, "--qemu", sys.executable,
                              "--run", os.path.join(args.work, "missing-required")],
                             capture_output=True, text=True, timeout=30)
    suite.ok("missing required driver disk file refused", refused.returncode == 4 and
             "missing input:" in refused.stderr and "RDCUBOOT.SYS" in refused.stderr)
    with open(os.path.join(folder, "rdcuboot.sys"), "wb") as f:
        f.write(fixture["RDCUBOOT.SYS"])
    for words, keys in ANSWERS:
        rows = ["Windows NT Setup"] + words + ["footer"]
        matched = next((k for w, k in ANSWERS if has(rows, w)), None)
        suite.ok("answer " + " / ".join(words), matched == keys)
        suite.ok("incomplete screen " + words[0], not has(rows[0:1] + words[:-1], words))
    suite.ok("unknown screen has no answer", not any(has(["unknown screen"], w) for w, k in ANSWERS))
    vram = os.path.join(args.work, "vga.bin")
    def screen(items, selected, attr):
        b = bytearray(b" \x1f" * (80 * 50))
        def row(n, text, colour):
            for i, c in enumerate(text.encode("ascii")):
                b[n * 160 + i * 2:n * 160 + i * 2 + 2] = bytes((c, colour))
        row(2, "Windows NT Setup", attr)
        row(4, "You have asked to specify an additional SCSI adapter", attr)
        row(6, "Select an adapter using the arrow keys, then press ENTER.", 0x1f)
        for i, item in enumerate(items):
            # Leading whitespace keeps the first screen cell unhighlighted.
            row(9 + i, "    " + item, attr if i == selected else 0x1f)
        row(24, "ENTER=Select   F3=Exit", attr)
        return bytes(b)

    items = ["First adapter", "Second adapter", "CD adapter", "Other (Requires disk)"]
    for attr, name in ((0x71, "reverse video"), (0x1e, "light colour")):
        before = screen(items, 0, attr)
        after = screen(items, 1, attr)
        suite.ok(name + " minority bar", highlighted(before) == items[0])
        suite.ok(name + " changed bar", highlighted(after, before) == items[1])
        suite.ok(name + " unchanged bar rejected", highlighted(after, after) is None)
    suite.ok("no minority bar", highlighted(screen(items, -1, 0x71)) is None)
    before = bytearray(screen(items, 0, 0x71))
    before[10 * 160 + 9] = 0x1e
    suite.ok("unrelated changed row cannot confirm bar", highlighted(screen(items, 0, 0x71), before) is None)

    class ListQmp:
        def __init__(self, entries, attr):
            self.entries, self.attr, self.pos, self.downs = entries, attr, 0, 0
        def text(self, path):
            first = min(max(0, self.pos - 2), len(self.entries) - 4)
            b = screen(self.entries[first:first + 4], self.pos - first, self.attr)
            with open(path, "wb") as f:
                f.write(b)
        def key(self, k, wait):
            assert k == "down"
            self.pos = (self.pos + 1) % len(self.entries)
            self.downs += 1

    for attr, name in ((0x71, "reverse video"), (0x1e, "light colour")):
        q = ListQmp(items, attr)
        suite.ok(name + " walk finds target", choose(q, vram, q.key, "CD adapter") and q.downs == 2)
    entries = ["Adapter %d" % n for n in range(7)] + items[2:]
    q = ListQmp(entries, 0x1e)
    suite.ok("walk scrolls to target below first page", choose(q, vram, q.key, "CD adapter") and q.downs == 7)
    q = ListQmp(entries, 0x71)
    suite.ok("absent target stops at wrap", not choose(q, vram, q.key, "Missing") and q.downs == len(entries))

    summary = ["Setup has recognized the following mass storage devices", "",
               "CD adapter", "S=Specify Additional Device"]
    empty = summary[:2] + ["<none>"] + summary[3:]
    for loaded in (False, True):
        suite.ok("detected CD, loaded=%s" % loaded,
                 storage_prompt(summary, "CD adapter", loaded, True) == ("ret" if loaded else "s", False))
        suite.ok("no detected CD, loaded=%s" % loaded,
                 storage_prompt(empty, "CD adapter", loaded, True) == ("s", True))
    suite.ok("CD already added stays added", storage_prompt(empty, "CD adapter", True, False) == ("ret", False))
    prompt = ["Setup will detect mass storage devices", "To skip mass storage device detection, press S"]
    suite.ok("NT 4 detection prompt", storage_prompt(prompt, "CD adapter", False, True) == ("s", True))
    suite.ok("skip prompt absent at adapter list", storage_prompt(items, "CD adapter", False, True) == (None, True))
    # Exercise the same offline reader against a small installed-disk fixture.
    global DISK, LOG, a
    a = argparse.Namespace(system="nt40", run=args.work)
    LOG = os.path.join(args.work, "offline.log")
    prepartition_tests(suite, args.nasm or shutil.which("nasm"))
    DISK = os.path.join(args.work, "offline.img")
    ntboot.format_fat16(DISK)
    fs = ntboot.Fat16(DISK)
    bootini = b'[boot loader]\r\ntimeout=0\r\n[operating systems]\r\nscsi(0)disk(0)rdisk(0)partition(1)\\WINNT="NT"\r\n'
    data, said = ntboot.edit_hive(ntboot.tiny_hive(), "USB\\VID_46F4&PID_0001")
    try:
        fs.add_file("", "BOOT.INI", bootini)
        fs.add_file("", "NTBOOTDD.SYS", b"boot miniport fixture")
        for parent, name in (("", "WINNT"), ("WINNT", "SYSTEM32"), (r"WINNT\SYSTEM32", "CONFIG")):
            fs.add_folder(parent, name)
        fs.add_file(r"WINNT\SYSTEM32\CONFIG", "SYSTEM", data)
    finally:
        fs.close()
    out = offline()
    suite.ok("offline reading includes the disk layout", out["layout"]["start_lba"] == 63)
    suite.ok("offline BOOT.INI bytes", out.get("BOOT.INI") == bootini)
    suite.ok("offline NTBOOTDD.SYS bytes", out.get("NTBOOTDD.SYS") == b"boot miniport fixture")
    for svc in ("rdcuboot", "WDMHOST"):
        vals = out.get("svc:" + svc, [])
        suite.ok("offline " + svc + " start and group", "Start=0" in vals and "Group='SCSI miniport'" in vals)
    suite.ok("offline host waits", "BootQuietMs=4000" in out.get("svc:WDMHOST", []) and
             "BootWaitMs=10000" in out.get("svc:WDMHOST", []))
    suite.ok("offline storage image", "ImagePath='\\\\SystemRoot\\\\System32\\\\drivers\\\\rdcumsc.sys'" in out.get("svc:WDMHOST\\Drivers\\rdcumsc", []))
    suite.ok("offline missing loader is observed", "NTLDR" not in out)
    fs = ntboot.Fat16(DISK)
    try:
        # A disk with no readable SYSTEM hive must not claim service observations.
        hp = r"WINNT\SYSTEM32\CONFIG\SYSTEM"
        fs.replace_in_place(hp, b"bad!" + data[4:])
    finally:
        fs.close()
    try:
        offline()
    except ValueError:
        suite.ok("offline bad hive rejected", True)
    else:
        suite.ok("offline bad hive rejected", False)
    for row in ("500 MB Disk on Unknown Adapter", "500 MB Disk 0 at Id 0 on bus 0",
                "Disk 0 on bus 0"):
        suite.ok("disk listed: " + row, disk_listed(row))
    suite.ok("disk instructions are not a listing", not disk_listed("Select a Disk to install"))
    restart_tests(suite, folder)
    return suite.end()


def main():
    if len(sys.argv) > 1 and sys.argv[1] == "selftest":
        p = argparse.ArgumentParser()
        p.add_argument("--work", required=True)
        p.add_argument("--nasm", help="path to NASM for the MBR byte comparison (default: search PATH)")
        return selftest(p.parse_args(sys.argv[2:]))
    p = argparse.ArgumentParser()
    p.add_argument("--system", required=True, choices=("nt40", "nt351", "nt35", "nt31"))
    p.add_argument("--controller", default="xhci", choices=("xhci", "ehci", "uhci", "ohci"))
    p.add_argument("--cd", default="", help="the Setup CD (NT 4.0 boots it)")
    p.add_argument("--floppies", default="", help="the boot floppies, comma separated (NT 3.x boots the first)")
    p.add_argument("--disk", required=True, help="folder of the driver disk's files (all regular files are packed)")
    p.add_argument("--windows", default="")
    p.add_argument("--qemu", required=True)
    p.add_argument("--run", required=True)
    p.add_argument("--port", type=int, default=46100)
    p.add_argument("--mb", type=int, default=500)
    p.add_argument("--prepartition", action="store_true", help="prepare an active FAT16 partition for 16x63 BIOS geometry")
    p.add_argument("--timeout", type=int, default=5400)
    p.add_argument("--other-downs", type=int, default=60)
    p.add_argument("--keep", action="store_true")
    p.add_argument("--skip-detect", default="", help="skip Setup's mass storage detection and choose this adapter from the list first (the CD's)")
    a = p.parse_args()
    try:
        disk_files = driver_disk_files(a.disk)
    except OSError as e:
        print("refused: %s" % e, file=sys.stderr)
        return 4
    return rig.execute(a, run, [a.qemu] + ([a.cd] if a.cd else []) +
                       [x for x in a.floppies.split(",") if x] + [path for name, path in disk_files])


if __name__ == "__main__":
    sys.exit(main())
