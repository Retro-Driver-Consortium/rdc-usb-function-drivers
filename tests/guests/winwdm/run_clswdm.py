"""The class guest rig: this project's drivers hosted by rdc-winwdm in a guest.

One reading installs rdc-winwdm's driver host (WDMHOST.SYS on Windows NT
3.51 and 4.0) or its VxD (WINWDM.386 on Windows 95), rdc-usb-windows's
rdcuxhci.sys on QEMU's qemu-xhci, and one driver of this repository bound to
the USB device QEMU puts on that controller; boots; drives the device from
QMP where the case asks it (unplugged and plugged again; on Windows 95 keys
typed, the pointer moved and its buttons pressed); and reads back the debug
console (port 0xE9), the guest's COM1, the device's own side and, on
Windows 95, what the rig's own programs in the guest write.
README.md says what each case proves.

  run_clswdm.py nt   --system nt40|nt351|nt35|nt31 --case CASE --base IMG --pkg DIR
                     --run DIR [--qemu EXE] [--port N] [--timeout S]
                     [--windows DIR] [--controller xhci|ehci|uhci|ohci] (msc-boot)
  run_clswdm.py w95  --case CASE --base IMG --boot IMG --pkg DIR --run DIR
                     [--controller xhci|uhci|ohci|ehci] [--system 95rtm|95osr2]
                     [--qemu EXE] [--port N] [--seconds S] [--windows DIR]
  run_clswdm.py wdm  --system 98se|98fe|me|2000|xp --controller uhci|ohci|ehci|xhci
                     --case msc|msc2|uas|uas2 --base IMG --pkg DIR --e0cm EXE
                     --run DIR --windows DIR [--winpkg DIR] [--qemu EXE]
                     [--port N]
  run_clswdm.py topology --system nt40|95osr2 --controller xhci|ehci
                     --base IMG --pkg DIR --run DIR --windows DIR --qemu EXE
                     [--boot IMG] [--port N] [--timeout S] [--seconds S]
                     [--with-uas --log-e9]
  run_clswdm.py check nt|w95 CASE DIR [--system S]
  run_clswdm.py check wdm - DIR
                     the checks again over a run folder's logs
  run_clswdm.py selftest --pkg DIR [--boot IMG] --work DIR [--windows DIR]
                     host only: the package, the media each case makes and
                     the checks against logs made up for each outcome

NT cases: hid-kbd, hid-mouse, hid-tablet, hid-replug, hid-absent, hid-status
and hid-status-out (NT 4.0; the HID class stand-in's status record, task
6.6-R, with RdcUsbHidPollMs seeded, --poll-ms N in place of 35 and 5000),
ser-ftdi, ser-wow-ms, ser-pl2303, ser-cp210x, ser-acm, ser-two,
msc-stick, msc-ide-only, msc-replug, msc-pass, msc-boot.
Windows 95 cases: hid-kbd, hid-keys, hid-mouse, hid-buttons, hid-middle,
hid-tablet, hid-status, hid-status-out, ser-ftdi, msc-stick; and usbboot-base, usbboot-xhci (the
system started from a USB disk, design record 0049's U1: an observation,
exit 0 once the run ended and result.json is written); combo (a stick, a
keyboard and an FTDI adapter in one start; with hid-kbd, ser-ftdi and
msc-stick it takes --controller uhci, ohci or ehci).
wdm (Windows 98 SE, ME, 2000 and XP, the images installed natively, no
rdc-winwdm): msc, msc2, uas, uas2, rtsx (98 SE and ME); stowdm.py runs them and stochecks.py
holds every storage check (README.md, "The storage cases").

The machines, QMP, the keys, the screens, the floppy and the Windows 95
set-up start are rdc-usb-windows's: tests/guests/nt/ntvm.py and floppy.py
and tests/guests/winwdm-usbd/run_wwusbd.py, imported from a checkout of
that repository (--windows, else RDCU_WINDOWS, else the sibling
..\\rdc-usb-windows beside this repository) and only read. The PL2303 of
case ser-pl2303 uses usb-wdm-free chipemu.py from this repository's
Git history, run by this script and exported to QEMU over usbredir.

--pkg is a folder holding the case's files (package_names below); --base the
installed system's disk, only read (the run works on a qcow2 overlay in
--run, deleted at the end); --boot (Windows 95) an MS-DOS 7.1 boot floppy,
only read. The exit code: 0 every check passed, 1 a check failed, 2 the run
did not finish, 3 the guest stopped (a blue screen), 4 a case this system
does not have or a file missing. A check that needs what is not yet in
rdc-winwdm, or that the rig cannot read, is listed under "not_read" in
result.json, with its reason, and neither passes nor fails; a reading the
design records ask for as an answer, not a pass, is listed under
"observed" with what was read.
"""
import argparse
import contextlib
import hashlib
import io
import json
import os
from pathlib import Path
import random
import re
import shutil
import socket
import struct
import subprocess
import sys
import tempfile
import zlib
import threading
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import serports  # noqa: E402
import mkiso  # noqa: E402
import stochecks  # noqa: E402
import stowdm  # noqa: E402

SYSTEMS_WDM, CONTROLLERS_WDM, CASES_WDM = stowdm.SYSTEMS, stowdm.CONTROLLERS, stowdm.CASES
REPO = os.path.normpath(os.path.join(HERE, "..", "..", ".."))
CHIPEMU = None

XHCI = "PCI\\VEN_1B36&DEV_000D"
ROOT_HUB = "USB\\RDCUXHCI_ROOT_HUB"
# QEMU's HID devices: 0627:0001 each; the serial string of each, which the
# Windows 95 instance id carries with the controller's address and the port
# (hw/usb/dev-hid.c, STR_SERIAL_*; rdc-winwdm docs/testing/vmm-stage-2.md,
# section 4.1, boot 3, for the tablet).
HID_SERIAL = {"usb-kbd": "68284", "usb-mouse": "89126", "usb-tablet": "28754"}
W5 = ("rdc-winwdm W5 (this repository's design record 0032, section 8): the host started before the "
      "Keyboard Class and Pointer Class groups; until then kbdclass and mouclass do not connect to the ports")

CASES = {
    "hid-kbd": {"kind": "hid", "device": "usb-kbd", "input": "keys typed reach kbdclass; Caps Lock's light set "
                "through the minidriver's SET_REPORT"},
    "hid-mouse": {"kind": "hid", "device": "usb-mouse", "input": "motion, buttons and the wheel reach mouclass"},
    "hid-tablet": {"kind": "hid", "device": "usb-tablet", "input": "the absolute position reaches mouclass"},
    "hid-replug": {"kind": "hid", "device": "usb-kbd", "replug": True, "input": None},
    # no hidclass.sys anywhere: the host must refuse the minidriver by its dependency's name
    "hid-absent": {"kind": "hid", "device": "usb-kbd", "absent": True, "input": None},
    "ser-ftdi": {"kind": "ser", "hwid": "USB\\VID_0403&PID_6001", "gone": True, "wow": True},
    "ser-pl2303": {"kind": "ser", "hwid": "USB\\VID_067B&PID_2303", "chip": "pl2303hx", "gone": True},
    "ser-cp210x": {"kind": "ser", "hwid": "USB\\VID_10C4&PID_EA60", "chip": "cp2102", "gone": True, "test_inf": True},
    "ser-acm": {"kind": "ser", "hwid": "USB\\Class_02&SubClass_02", "acm": True, "gone": True},
    "ser-wow-ms": {"kind": "ser", "wow": True, "native_serial": True},
    "ser-two": {"kind": "ser", "hwid": "USB\\VID_0403&PID_6001", "two": True, "gone": False, "wow": True},
    # The storage image rdcumsc.sys's NT side under WDMHOST.SYS (record 0029,
    # section 11; N1 to N4) and its I/O Supervisor side under WINWDM.386 on
    # Windows 95 (record 0034; A1 to A5): QEMU's usb-storage on qemu-xhci, a
    # FAT16 volume holding TESTDATA.BIN; the guest's own lines (ST ...) on COM1.
    "msc-stick": {"kind": "msc", "hwid": "USB\\VID_46F4&PID_0001"},
    "msc-ide-only": {"kind": "msc", "hwid": "USB\\VID_46F4&PID_0001", "ide_only": True},
    "msc-replug": {"kind": "msc", "hwid": "USB\\VID_46F4&PID_0001", "replug": True},
    "msc-pass": {"kind": "msc", "hwid": "USB\\VID_46F4&PID_0001"},
    # The boot case (record 0029, section 11.3): NT's disk class is a boot
    # start driver, so the side's port must be made before it. WDMHOST.SYS
    # and rdc-usb-windows's boot piece rdcuboot.sys, which carries
    # rdcuxhci.sys and rdcumsc.sys, are put on a copy of the installed disk
    # as boot start services in "SCSI miniport" (ntboot.py), as text-mode
    # Setup leaves them (rdc-usb-windows's record 0068, section 3;
    # rdc-winwdm's record 0035, sections 2 and 5); RUN.CMD installs nothing.
    "msc-boot": {"kind": "msc", "hwid": "USB\\VID_46F4&PID_0001", "boot": True},
    # A USB optical drive under the host started after log on (the CD class
    # late load, record 0029, section 11.3): QEMU's usb-bot with a scsi-cd
    # holding an ISO 9660 image of TESTDATA.BIN, present from power-on.
    # msc-cd keeps the base's ATAPI disk and adds the rig's ATAPI CD drive,
    # so the CD class has a drive at boot; msc-cd-nocd has no ATAPI CD
    # drive; msc-cd-ide-only gives the system disk to Atdisk (no SCSI or
    # ATAPI port at boot). The guest reads the file and writes nothing.
    "msc-cd": {"kind": "msc", "hwid": "USB\\VID_46F4&PID_0001", "cd": True},
    "msc-cd-nocd": {"kind": "msc", "hwid": "USB\\VID_46F4&PID_0001", "cd": True, "no_atapi_cd": True},
    "msc-cd-ide-only": {"kind": "msc", "hwid": "USB\\VID_46F4&PID_0001", "cd": True, "ide_only": True},
    # msc-cd on NT 4.0 with the Cdrom service's Autorun set to 0 or 1 before
    # the host starts: with 1 the CD class polls the drive for its medium, so
    # QEMU's trace shows whether the alias's drive follows the user's value.
    "msc-cd-autorun0": {"kind": "msc", "hwid": "USB\\VID_46F4&PID_0001", "cd": True, "autorun": 0},
    "msc-cd-autorun1": {"kind": "msc", "hwid": "USB\\VID_46F4&PID_0001", "cd": True, "autorun": 1},
}
# The combined case (one boot per system and controller): a Bulk-Only stick, a keyboard and an
# FTDI adapter on one controller in one start; RUN.CMD installs the three drivers, starts the host once, reads
# the stick (ST ...), runs the serial session (SR ...) with the adapter taken away and put back; the keyboard
# is plugged once the command is typed (plugged_late). The checks are the three cases' own: msc-stick's
# (stochecks.nt_msc_checks), hid-kbd's and ser-ftdi's (nt_checks).
CASES["combo"] = {"kind": "combo", "parts": ("msc", "hid", "ser"), "device": "usb-kbd",
                  "hwid": "USB\\VID_46F4&PID_0001", "ser_hwid": "USB\\VID_0403&PID_6001", "gone": True,
                  "input": "keys typed reach kbdclass; Caps Lock's light set through the minidriver's SET_REPORT"}
# WINUSB control mode (lane winusb-ctl): the same stick read with WINUSB 1.x's winusbnt.sys in place of this
# project's drivers, to tell a product fault from a rig or QEMU limit. The service is put on a copy of the installed
# disk at its boot start (ntboot.winusb_keys; the manual's "Manual installation", which is also what the driver disk
# leaves), the host is not used, RUN.CMD only reads the stick. winusb-combo has the keyboard and the FTDI adapter
# of the combined case on the bus from the boot as well.
CASES["winusb-boot"] = {"kind": "msc", "hwid": "USB\\VID_46F4&PID_0001", "boot": True, "winusb": True}
CASES["winusb-combo"] = {"kind": "msc", "parts": ("msc", "ser"), "hwid": "USB\\VID_46F4&PID_0001", "boot": True,
                         "winusb": True, "extras": True}
CASES["uas-sj"] = {"kind": "msc", "hwid": "USB\\Class_08", "boot": True, "uas": True}
# Task 6.6-R (design record 0023, section 13): the HID class stand-in's status record, read by the rig's
# rdcuhcrd.exe (HS ...). Two minidrivers register: rdcuhdu.sys for the keyboard and the game pad driver
# rdcupad.sys, on NT for a pad id no device has (WDMHOST.SYS loads every installed driver at its start, in the
# registry's order, so rdcuhdu's DriverEntry comes first), on Windows 95 bound to a second HID devnode. The key of
# the first one is given RdcUsbHidPollMs before the start: 35 is in the bounds and in force, 5000 is outside them
# and the default is in force (a changed value applied at the next start: each run is a start of its own).
CASES["hid-status"] = {"kind": "hid", "device": "usb-kbd", "status": 35, "input": CASES["hid-kbd"]["input"]}
CASES["hid-status-out"] = dict(CASES["hid-status"], status=5000)
PAD_HWID = "USB\\VID_045E&PID_028E"      # rdcupad9.inf's wired Xbox 360 pad: no such device on the machine
POLL_MS = [None]                         # --poll-ms: the value seeded in place of the case's own
NT_CASES = tuple(sorted(CASES))
NT_SYSTEMS = ("nt40", "nt351", "nt35", "nt31")

# The NT kind's controller (--controller): the device QEMU gives the guest, all on bus x1.0 (UHCI's two root
# ports: the keyboard of the combined case on a second UHCI, x2.0), and the image of rdc-usb-windows's winwdm
# folder HOSTCTL installs from its INF: rdcuxhci.sys for xHCI, rdcuehci.sys (UHCI, OHCI and EHCI cores in one
# image) for the others. EHCI is ICH9's set (EHCI with three UHCI companions), as rdc-usb-windows's older
# systems' INF rig (tests/guests/winwdm-usbd/oldinf.py, ICH9_DEVICES) gives it: a high-speed device on the
# EHCI, a full-speed one on a companion.
NT_CTL = {
    "xhci": {"svc": "rdcuxhci", "image": "rdcuxhci.sys", "inf": "rdcuxhci.inf",
             "dev": ["qemu-xhci,id=x1,addr=0x5"], "kbd_bus": "x1.0"},
    "uhci": {"svc": "rdcuehci", "image": "rdcuehci.sys", "inf": "rdcuehcw.inf",
             "dev": ["piix3-usb-uhci,id=x1,addr=0x5", "piix3-usb-uhci,id=x2,addr=0x6"], "kbd_bus": "x2.0"},
    "ohci": {"svc": "rdcuehci", "image": "rdcuehci.sys", "inf": "rdcuehcw.inf",
             "dev": ["pci-ohci,id=x1,addr=0x5"], "kbd_bus": "x1.0"},
    "ehci": {"svc": "rdcuehci", "image": "rdcuehci.sys", "inf": "rdcuehcw.inf",
             "dev": ["ich9-usb-ehci1,id=x1,addr=1d.7,multifunction=on",
                     "ich9-usb-uhci1,masterbus=x1.0,firstport=0,addr=1d.0,multifunction=on",
                     "ich9-usb-uhci2,masterbus=x1.0,firstport=2,addr=1d.1,multifunction=on",
                     "ich9-usb-uhci3,masterbus=x1.0,firstport=4,addr=1d.2,multifunction=on"], "kbd_bus": "x1.0"},
}
CONTROLLER = ["xhci"]


def ctl():
    """The NT kind's controller (NT_CTL entry), as --controller set it."""
    return NT_CTL[CONTROLLER[0]]


# The combined case on NT 3.51 and 4.0 with xHCI takes the boot path of msc-boot (NT's disk class asks the ports for
# their units at its own start, record 0029 section 11.3, so a stick whose side starts after log on gets no drive:
# the six first combo shakes all read "ST DRIVE none"). rdcuboot.sys carries rdcuxhci.sys and rdcumsc.sys, so no
# other controller and no NT 3.1/3.5 have the route (the combined case's boot path is set for NT 3.51 and 4.0 only). Set by main().
COMBO_BOOT = [False]


def combo_boot(system, controller):
    return controller == "xhci" and system in ("nt351", "nt40")


def boot(case):
    """Whether an NT case starts the host and the storage side at the system's boot start."""
    c = CASES[case]
    return bool(c.get("boot") or (c["kind"] == "combo" and COMBO_BOOT[0]))


def has(case, part):
    """Whether an NT case carries a part (msc, hid, ser): its kind, or one of the combined case's parts."""
    c = CASES[case]
    return part in c.get("parts", (c["kind"],))


def dev_id(case, part):
    """The QMP id of a part's device: dev1 alone, three ids in the combined case."""
    if CASES[case]["kind"] != "combo":
        return "dev1"
    return {"msc": "dev1", "hid": "kbd1", "ser": "ser1"}[part]
W95_SYSTEMS = ("95rtm", "95osr2")
STICK_SERIAL = "RDCSTOR0001"
DATA_BYTES = 65536                # TESTDATA.BIN and the usual RAND.BIN
W95_STICK_WRITE_BYTES = 256 * 1024

# Windows 95: "hid" reads the start alone; "hidin" drives QMP input into the USB device and reads what
# reaches Windows and an MS-DOS box (record 0035, section 2.9, V1 to V5); "ser" the VCOMM side (record
# 0038, section 10; this rig's serial job S4); "msc" the storage image's I/O Supervisor side (record 0034).
W95 = {
    "hid-kbd": {"kind": "hid", "device": "usb-kbd"},
    "hid-keys": {"kind": "hidin", "device": "usb-kbd", "reading": "V1"},
    "hid-mouse": {"kind": "hidin", "device": "usb-mouse", "reading": "V2"},
    "hid-buttons": {"kind": "hidin", "device": "usb-mouse", "reading": "V3"},
    "hid-middle": {"kind": "hidin", "device": "usb-mouse", "reading": "V4"},
    "hid-tablet": {"kind": "hidin", "device": "usb-tablet", "reading": "V5"},
    "ser-ftdi": {"kind": "ser", "hwid": "USB\\VID_0403&PID_6001", "gone": True},
    "msc-stick": {"kind": "msc", "hwid": "USB\\VID_46F4&PID_0001"},
}
# The combined case on Windows 95 (one boot per controller): a Bulk-Only stick, a keyboard plugged once the guest
# has begun, and an FTDI adapter on one controller; STRUN.BAT reads the stick and then runs the serial session
# (SR ...), the adapter taken away and put back. The checks are the three cases' own (msc-stick's by
# stochecks.w95_msc_checks, hid-kbd's and ser-ftdi's), names prefixed stick:, kbd: and ftdi:.
W95["combo"] = {"kind": "combo", "parts": ("msc", "hid", "ser"), "device": "usb-kbd", "hwid": "USB\\VID_0403&PID_6001",
                "gone": True}
W95["msc-depth1"] = dict(W95["msc-stick"])
W95["msc-r55-release"] = dict(W95["msc-stick"])
W95["msc-r55-order"] = dict(W95["msc-stick"])
W95["uas-sj"] = {"kind": "msc", "hwid": "USB\\VID_174C&PID_5106", "uas": True}
W95["ser-ports"] = dict(W95["ser-ftdi"])
# Task 6.6-R on Windows 95: the keyboard (rdcuhdu.sys, port 1) and QEMU's usb-mouse on port 2 bound to rdcupad.sys
# (a second minidriver's DriverEntry); HSRUN.BAT runs rdcuhcrd.exe from the Run key, its output on COM1.
W95["hid-status"] = {"kind": "hidst", "device": "usb-kbd", "status": 35, "pad_port": 2}
W95["hid-status-out"] = dict(W95["hid-status"], status=5000)
W95_CASES = tuple(sorted(W95))
# the cases the other controllers (--controller uhci, ohci, ehci) are read with
W95_ON_OTHERS = ("ser-ports", "combo", "hid-kbd", "msc-stick", "ser-ftdi", "uas-sj")
W95_COMBO = [False]       # set while the combined case's checks run: every controller of the case is asked for
# QEMU's usb-serial serial string, which the instance id begins with (the NT 4.0 ser-ftdi reading's
# HOSTCTL tree: "instance 1-0000:00:05.0-1")
FTDI_SERIAL = "1"

# The Windows 95 kind's controller (--controller), as the Add New Hardware wizard leaves its devnodes (the older
# systems' INF rig, rdc-usb-windows tests/guests/winwdm-usbd/run_oldinf.py, read on 95 OSR2 and the first
# release: ENUMPCI.REG, ENUMUSB.REG and CLS.REG). Each controller is a devnode under Enum\PCI whose software key
# (Class\USB\NNNN) holds DevLoader *WDMKIT and NTMPDriver rdcuehci.sys, and its root hub a devnode under
# Enum\USB\<kind>\<parent's FNV-1a hash>&0 with a key of its own; they are written into SETUP.REG before the
# first start, as the xHCI ones are, so that no wizard runs and the base disk is an unchanged one. 'pci' is the
# id Windows lists a controller under, 'loc' its devnode's bus, device and function, 'rev' its revision
# (the HardwareID's REV_), 'addr' how WINWDM.386 writes its address in a child's instance id (the ICH9 companions'
# children carry the EHCI's: 0000:00:1D.7, read on 95 OSR2).
W95_PCI = {
    "xhci": dict(pci=XHCI, loc="BUS_00&DEV_05&FUNC_00", rev="01", cc="0C0330", hub=ROOT_HUB,
                 desc="QEMU xHCI host controller (RDC)", hubdesc="USB 3 Root Hub (RDC)", addr="0000:00:05.0"),
    "piix3a": dict(pci="PCI\\VEN_8086&DEV_7020", loc="BUS_00&DEV_05&FUNC_00", rev="01", cc="0C0300",
                   hub="USB\\RDCUUHCI_ROOT_HUB", desc="USB Universal Host Controller (RDC)",
                   hubdesc="USB Root Hub (RDC)", addr="0000:00:05.0"),
    "piix3b": dict(pci="PCI\\VEN_8086&DEV_7020", loc="BUS_00&DEV_06&FUNC_00", rev="01", cc="0C0300",
                   hub="USB\\RDCUUHCI_ROOT_HUB", desc="USB Universal Host Controller (RDC)",
                   hubdesc="USB Root Hub (RDC)", addr="0000:00:06.0"),
    "ohci": dict(pci="PCI\\VEN_106B&DEV_003F", loc="BUS_00&DEV_05&FUNC_00", rev="00", cc="0C0310",
                 hub="USB\\RDCUOHCI_ROOT_HUB", desc="USB Open Host Controller (RDC)",
                 hubdesc="USB Root Hub (RDC)", addr="0000:00:05.0"),
    "ehci": dict(pci="PCI\\VEN_8086&DEV_293A", loc="BUS_00&DEV_1D&FUNC_07", rev="03", cc="0C0320",
                 hub="USB\\RDCUEHCI_ROOT_HUB", desc="USB 2.0 Enhanced Host Controller (RDC)",
                 hubdesc="USB 2.0 Root Hub (RDC)", addr="0000:00:1D.7"),
}
for _n, _f in (("uhci1", 0), ("uhci2", 1), ("uhci3", 2)):
    W95_PCI[_n] = dict(pci="PCI\\VEN_8086&DEV_293%d" % (4 + _f), loc="BUS_00&DEV_1D&FUNC_%02d" % _f, rev="03",
                       cc="0C0300", hub="USB\\RDCUUHCI_ROOT_HUB", desc="USB Universal Host Controller (RDC)",
                       hubdesc="USB Root Hub (RDC)", addr="0000:00:1D.7")
# The values the INF's Ehci.Settings95.AddReg writes into a controller's software key (four bytes each).
W95_EHCI_VALUES = ["\"RdcUsbLogVerbosity\"=hex:01,00,00,00", "\"RdcUsbVendorConfig\"=hex:01,00,00,00",
                   "\"RdcUsbDisableControllers\"=hex:00,00,00,00", "\"RdcUsbUsb3Hubs\"=hex:01,00,00,00",
                   "\"RdcUsbHubMultiTt\"=hex:00,00,00,00", "\"RdcUsbOhciOutPackets\"=hex:00,00,00,00"]
# controller -> the controllers (W95_PCI keys) of the leg, the second controller the combined case's keyboard sits on
# (UHCI has two ports), and the QEMU devices. The ICH9 set is the older systems' rig's: an EHCI with three UHCI
# companions, a high-speed device on the EHCI and a full-speed one on a companion.
W95_LEG = {
    "xhci": dict(ctl=("xhci",), dev=("qemu-xhci,id=x1,addr=0x5",), more_ctl=(), more_dev=()),
    "uhci": dict(ctl=("piix3a",), dev=("piix3-usb-uhci,id=x1,addr=0x5",), more_ctl=("piix3b",),
                 more_dev=("piix3-usb-uhci,id=x2,addr=0x6",)),
    "ohci": dict(ctl=("ohci",), dev=("pci-ohci,id=x1,addr=0x5",), more_ctl=(), more_dev=()),
    "ehci": dict(ctl=("ehci", "uhci1", "uhci2", "uhci3"),
                 dev=("ich9-usb-ehci1,id=x1,addr=1d.7,multifunction=on",
                      "ich9-usb-uhci1,masterbus=x1.0,firstport=0,addr=1d.0,multifunction=on",
                      "ich9-usb-uhci2,masterbus=x1.0,firstport=2,addr=1d.1,multifunction=on",
                      "ich9-usb-uhci3,masterbus=x1.0,firstport=4,addr=1d.2,multifunction=on"),
                 more_ctl=(), more_dev=()),
}
# controller -> "one" (a case with one device) or "combo" -> part -> (bus, port, the controller address the
# instance id carries, an extra device property). A stick's instance is its serial string alone; the keyboard
# and the adapter, whose serial strings are short, carry the address and the port. On the ICH9 set the keyboard
# is full speed (usb_version=1: a companion's), the stick high speed on the EHCI, and a full-speed device on bus
# port N is on the companion that has it (ports 1 and 2 the first, 3 and 4 the second).
W95_AT = {
    "xhci": {"one": {"msc": ("x1.0", None, None, ""), "hid": ("x1.0", 1, "0000:00:05.0", ""),
                     "ser": ("x1.0", 1, "0000:00:05.0", "")},
             "combo": {"msc": ("x1.0", 3, None, ""), "hid": ("x1.0", 1, "0000:00:05.0", ""),
                       "ser": ("x1.0", 2, "0000:00:05.0", "")}},
    "uhci": {"one": {"msc": ("x1.0", None, None, ""), "hid": ("x1.0", 1, "0000:00:05.0", ""),
                     "ser": ("x1.0", 1, "0000:00:05.0", "")},
             "combo": {"msc": ("x1.0", 1, None, ""), "hid": ("x2.0", 1, "0000:00:06.0", ""),
                       "ser": ("x1.0", 2, "0000:00:05.0", "")}},
    "ohci": {"one": {"msc": ("x1.0", None, None, ""), "hid": ("x1.0", 1, "0000:00:05.0", ""),
                     "ser": ("x1.0", 1, "0000:00:05.0", "")},
             "combo": {"msc": ("x1.0", 1, None, ""), "hid": ("x1.0", 3, "0000:00:05.0", ""),
                       "ser": ("x1.0", 2, "0000:00:05.0", "")}},
    "ehci": {"one": {"msc": ("x1.0", None, None, ""), "hid": ("x1.0", 1, "0000:00:1D.7", ",usb_version=1"),
                     "ser": ("x1.0", 1, "0000:00:1D.7", "")},
             "combo": {"msc": ("x1.0", 2, None, ""), "hid": ("x1.0", 1, "0000:00:1D.7", ",usb_version=1"),
                       "ser": ("x1.0", 3, "0000:00:1D.7", "")}},
}
BOX = "c:\\windows\\winwdm\\rdcuh16"     # the rig's DOS program as the Run box is given it
VMOUSE_OFF = r"hidclass: VMOUSE does not answer"
NO_UPPER = r"hidclass: (VMM \d+\.\d+: )?no upper side"


# The Windows 95 storage case's controls (task 5.5-R, the slow guest clock after the pull): "nopull" leaves the
# stick in place, "nostorage" stages no storage image (rdcumsc.sys, rdcumsio.pdr, the child's INF), "winwdm"
# stages no hosted driver at all (WINWDM.386 alone, the stick and qemu-xhci still on the machine). Set from
# run_clswdm.py w95 --control; "none" is the reading itself. "copy-only" ends after the readback.
W95_CONTROL = ["none"]
W95_CONTROL_DROP = {"none": (), "nopull": (), "copy-only": (), "nostorage": ("rdcumsc.sys", "rdcumsio.pdr", "RDCUMSPC.INF"),
                    "winwdm": ("rdcuxhci.sys", "rdcumsc.sys", "rdcumsio.pdr", "RDCUMSPC.INF")}


def w95_dropped(names):
    """names without the files the control leaves out (case-blind)."""
    drop = {x.upper() for x in W95_CONTROL_DROP[W95_CONTROL[0]]}
    if W95_CONTROL[0] == "winwdm":
        drop.add(ctl()["image"].upper())   # no hosted driver: the controller's image too, whichever it is
    return [n for n in names if n.upper() not in drop]


def package_names(kind, case, system=None):
    """The files a case's package must hold."""
    if kind == "nt":
        c = CASES[case]
        if c.get("winusb"):
            return ["winusbnt.sys", "HOSTCTL.EXE"]
        base = ["WDMHOST.SYS", "HOSTCTL.EXE", ctl()["image"], ctl()["inf"]]
        if c["kind"] == "combo":
            rest = ["rdcuhdu.sys", "hidclass.sys", "rdcuser.sys", "rdcusrss.exe"]
            if boot(case):
                return ["WDMHOST.SYS", "HOSTCTL.EXE", "rdcuboot.sys"] + rest
            return base + ["rdcumsc.sys"] + rest
        if c["kind"] == "ser":
            return (base + ["rdcuser.sys", "rdcusrss.exe"]
                    + (["rdcuserw.inf"] if c.get("acm") else [])
                    + (["rdcusr16.exe"] if c.get("wow") else []))
        if boot(case):
            extra = ["rdcumsc.sys", ctl()["image"]] if c.get("topology") or c.get("uas") else []
            if c.get("uas"):
                extra += ["rdcumscw.inf", uas_controller_name()]
            return ["WDMHOST.SYS", "HOSTCTL.EXE", "rdcuboot.sys"] + extra
        if c["kind"] == "msc":
            return base + ["rdcumsc.sys"]
        return base + ["rdcuhdu.sys"] + ([] if c.get("absent") else ["hidclass.sys"]) + \
            (["rdcupad.sys", "rdcuhcrd.exe"] if c.get("status") else [])
    if case in USBBOOT:
        return package_names(kind, USBBOOT[case]["setup"]) if USBBOOT[case]["setup"] else []
    c = W95[case]
    if WINUSB95[0]:
        return list(WINUSB95_FILES)
    img = ctl()["image"]
    if case == "ser-ports":
        hosted = [] if system == "98fe" else ["WINWDM.386", img]
        return hosted + list(serports.FILES) + (["RDE9.COM"] if system == "98fe" else [])
    if c["kind"] == "combo":
        return ["WINWDM.386", img, "rdcumsc.sys", "rdcumsio.pdr", "rdcuhdu.sys", "hidclass.sys", "rdcuser.sys",
                "rdcusrss.exe"]
    if c["kind"] == "ser":
        return ["WINWDM.386", img, "rdcuser.sys", "rdcusrss.exe"]
    if c["kind"] == "msc":
        # the port driver file of the side, which the I/O Supervisor loads for
        # the child devnode (record 0034, sections 2.12 and 2.16)
        release = ["rdcumsio.inf"] if case == "msc-r55-release" else []
        return w95_dropped(["WINWDM.386", img, "rdcumsc.sys", "rdcumsio.pdr"] + release) + (
            ["rdcumscw.inf", uas_controller_name(), "RST95.EXE"] if c.get("uas") else [])
    return ["WINWDM.386", img, "rdcuhdu.sys", "hidclass.sys"] + \
        (["rdcuhit.exe", "rdcuh16.com"] if c["kind"] == "hidin" else []) + \
        (["rdcupad.sys", "rdcuhcrd.exe"] if c["kind"] == "hidst" else [])


# ---------------------------------------------------------------- the status record (task 6.6-R)

def _header_values(path, pattern):
    """{name: number} of the #define lines of a header of this repository that match pattern."""
    with open(os.path.join(REPO, path), "rb") as f:
        text = f.read().decode("ascii")
    return {m.group(1): int(m.group(2), 0) for m in re.finditer(pattern, text, re.M)}


# The record's definition and the poll setting's bounds as the stand-in's own headers give them.
HS_FLAGS = _header_values("src/basic/standin/hidclass/rdcuhcsr.h", r"^#define RDCUHC_STF_(\w+)\s+(0x[0-9A-Fa-f]+)UL")
HS_POLL = _header_values("src/basic/standin/hidclass/rdcuhcsp.h", r"^#define RDCUHC_POLL_(\w+)\s+(\d+)UL")
HS_VERSION = _header_values("src/basic/standin/hidclass/rdcuhcsr.h", r"^#define RDCUHC_ST_(VERSION)\s+(\d+)UL")["VERSION"]
HS_SIZE = 36 + 2 * _header_values("src/basic/standin/hidclass/rdcuhcsr.h",
                                  r"^#define RDCUHC_ST_(PATH_CHARS)\s+(\d+)")["PATH_CHARS"]
HS_ERR = {"other": 1, "short": 122}      # NT: STATUS_INVALID_DEVICE_REQUEST and STATUS_BUFFER_TOO_SMALL as Win32 errors


def hs_seed(case, kind="nt"):
    """The RdcUsbHidPollMs a status case seeds: --poll-ms, else the case's own."""
    return POLL_MS[0] if POLL_MS[0] is not None else (CASES if kind == "nt" else W95)[case]["status"]


def hs_expect(seed):
    """(the interval in force, whether the stored number is): the stored number where it is within the bounds,
    else the default (rdcuhcwm.c, RdcuHcStSet)."""
    used = HS_POLL["MIN"] <= seed <= HS_POLL["MAX"]
    return (seed if used else HS_POLL["DEFAULT"]), used


def hs_lines(com):
    """rdcuhcrd.exe's lines: {word: [the rest of each line with that word]}."""
    out = {}
    for line in com.splitlines():
        m = re.match(r"^HS (\w+)(?: (.*))?$", line.strip())
        if m:
            out.setdefault(m.group(1), []).append((m.group(2) or "").strip())
    return out


# rdcuhcrd.exe's lines of a record answered whole, in the order it writes them
HS_ORDER = ("open", "answer", "Size", "Version", "Flags", "AppliedMs", "StoredMs", "DefaultMs", "MinMs", "MaxMs",
            "PathBytes", "Path", "other", "short", "END")


def hs_checks(com, seed, how, path_want):
    """The status record's checks over rdcuhcrd.exe's lines: one transcript, each word once; how it opened
    (direct on NT, gate on Windows 95); the record answered whole; each field against the seed (None where the
    run's seed evidence is not valid: every field check that needs it fails); the whole path, case-blind, as the
    loader gives it to the DriverEntry of the first minidriver whose registration made the stand-in; the other
    code and the short output refused with ERROR_INVALID_FUNCTION and ERROR_INSUFFICIENT_BUFFER (the NT statuses
    as NT's I/O manager and the gateway, rdc-winwdm src/kernel/vxd_gate.c errorOf, both map them)."""
    h = hs_lines(com)

    def one(k):
        v = h.get(k, [])
        return v[0] if len(v) == 1 else None

    def num(k, base=10):
        v = one(k)
        if v is None or not re.match(r"^[0-9a-fA-F]{1,8}$" if base == 16 else r"^[0-9]{1,10}$", v):
            return None                                     # a DWORD's digits at most
        return int(v, base)
    applied, used = hs_expect(seed) if seed is not None else (None, None)
    flags = num("Flags", 16)
    want = HS_FLAGS["PATH"] | HS_FLAGS["KEY"] | HS_FLAGS["READ"] | HS_FLAGS["REGISTERED"]
    path = one("Path")
    seq = [l.strip() for l in com.splitlines() if l.strip().startswith("HS")]
    words = [m.group(1) if m else None for m in (re.match(r"^HS (\w+)(?: \S.*)?$", l) for l in seq)]
    return [("one transcript: every HS word once (no field twice, no second run)",
             bool(h) and all(len(v) == 1 for v in h.values())),
            ("the reader's lines in its order, %s, HS END last, no other or malformed HS line" % " ".join(HS_ORDER),
             words == list(HS_ORDER)),
            ("rdcuhcrd.exe ran to its end: HS END", one("END") == ""),
            ("the status device answered its name: no HS absent", "absent" not in h),
            ("the status device opened %s: HS open %s" % ({"direct": "by its link \\\\.\\RdcuHidClass",
                                                          "gate": "through the gateway (WK_GATE_OPEN)"}[how], how),
             re.match(r"^%s after=\d+$" % how, one("open") or "") is not None),
            ("RDCUHC_IOCTL_STATUS answered %d bytes: HS answer 1 0 %d" % (HS_SIZE, HS_SIZE),
             one("answer") == "1 0 %d" % HS_SIZE),
            ("the record's Size: HS Size %d" % HS_SIZE, num("Size") == HS_SIZE),
            ("the record's Version: HS Version %d" % HS_VERSION, num("Version") == HS_VERSION),
            ("Flags hold PATH, KEY, READ and REGISTERED, STORED_USED as the seed's bounds say and no PATH_CUT",
             seed is not None and flags is not None and flags & want == want and not flags & HS_FLAGS["PATH_CUT"]
             and bool(flags & HS_FLAGS["STORED_USED"]) == used),
            ("StoredMs is the seeded RdcUsbHidPollMs (%s)" % seed, seed is not None and num("StoredMs") == seed),
            ("AppliedMs is the interval in force (%s: the stored number within the bounds, else the default)" % applied,
             applied is not None and num("AppliedMs") == applied),
            ("the default and the bounds: HS DefaultMs %d, HS MinMs %d, HS MaxMs %d" %
             (HS_POLL["DEFAULT"], HS_POLL["MIN"], HS_POLL["MAX"]),
             (num("DefaultMs"), num("MinMs"), num("MaxMs")) == (HS_POLL["DEFAULT"], HS_POLL["MIN"], HS_POLL["MAX"])),
            ("the path is the first registering minidriver's key, %s, and PathBytes its length" % path_want,
             path is not None and path.lower() == path_want.lower() and num("PathBytes") == 2 * len(path)),
            ("another control code refused: HS other 0 %d (ERROR_INVALID_FUNCTION)" % HS_ERR["other"],
             one("other") == "0 %d" % HS_ERR["other"]),
            ("a 7-byte output refused: HS short 0 %d (ERROR_INSUFFICIENT_BUFFER)" % HS_ERR["short"],
             one("short") == "0 %d" % HS_ERR["short"])]


# The registry paths the loaders give the first minidriver's DriverEntry. On NT the host's own path is the one NT's
# I/O manager gave WDMHOST.SYS, which the host logs at its start ("WINWDM host: <path> at <address>"; NT 4.0 names
# the control set it runs on, \REGISTRY\Machine\System\ControlSet001\Services\WDMHOST, rdc-winwdm
# docs/testing/evidence/wdm-110b-nt40-debugcon.txt), and the host appends \Drivers\<service> (its src/host/hmain.c,
# hostDriver): the record's path is checked against the path the run itself logged. WINWDM.386 gives the devnode's
# software key with no \Registry\ prefix (its src/kernel/vxd_pnp.c).
HS_NT_HOST_LINE = "WINWDM host: \\REGISTRY\\Machine\\System\\ControlSet001\\Services\\WDMHOST at fe40c000"
HS_NT_PATH = "\\REGISTRY\\Machine\\System\\ControlSet001\\Services\\WDMHOST\\Drivers\\rdcuhdu"

HS_NT_HOST_RE = (r"^WINWDM host: (\\REGISTRY\\Machine\\System\\(?:CurrentControlSet|ControlSet[0-9]{3})\\Services\\WDMHOST)"
                 r" at [0-9a-fA-F]+\s*$")


def hs_nt_path(log):
    """The path rdcuhdu's DriverEntry was given: the host's logged path and its Drivers\\rdcuhdu below; None where
    the host logged its path not exactly once, or a path that is not a control set's Services\\WDMHOST."""
    lines = [l for l in log.splitlines() if re.match(r"^WINWDM host: \\", l, re.I)]
    m = re.match(HS_NT_HOST_RE, lines[0], re.I) if len(lines) == 1 else None
    return m.group(1) + "\\Drivers\\rdcuhdu" if m else None


def hs_w95_path(case):
    return "System\\CurrentControlSet\\Services\\Class\\USB\\%04d" % w95_hid_class(case)


def hs_seed_note(run, seed):
    """seed.txt in the run folder: the value seeded, which `check` reads again."""
    with open(os.path.join(run, "seed.txt"), "w") as f:
        f.write("%d\n" % seed)


def hs_seed_of(t, case, kind):
    """(the value the run seeded, [its check]): seed.txt must hold one number, within the bounds for a case
    whose own value is (hid-status) and outside them for one whose own value is not (hid-status-out); a
    missing or malformed file, or a number on the wrong side, is no evidence (None) and fails."""
    own = (CASES if kind == "nt" else W95)[case]["status"]
    text = t.get("seed", "")
    seed = int(text.strip()) if re.match(r"^[0-9]{1,10}\s*$", text or "") else None
    inside = hs_expect(own)[1]
    ok = seed is not None and seed <= 0xFFFFFFFF and hs_expect(seed)[1] == inside
    return (seed if ok else None), [("seed.txt holds the value seeded, one DWORD %s the bounds %d to %d (%s)" %
                                     ("within" if inside else "outside", HS_POLL["MIN"], HS_POLL["MAX"],
                                      text.strip()[:20] or "absent"), ok)]


def nt_poll_reg(case):
    """POLL.REG: RdcUsbHidPollMs in rdcuhdu's key under the host's Drivers (the registry path WDMHOST.SYS gives
    its DriverEntry, rdc-winwdm src/host/hmain.c), imported by NT 4.0's REGEDIT before the host starts."""
    return "\n".join(["REGEDIT4", "",
                      "[HKEY_LOCAL_MACHINE\\System\\CurrentControlSet\\Services\\WDMHOST\\Drivers\\rdcuhdu]",
                      "\"RdcUsbHidPollMs\"=dword:%08x" % hs_seed(case), ""]) + "\n"


def errmode_case(system, case):
    """NT 3.1 cases whose command prompt runs under ERRMODE.EXE, so an
    empty drive's hard-error box does not stop the volume search."""
    return system == "nt31" and (case in ("msc-boot", "msc-stick") or CASES[case].get("cd", False))


def floppy_names(case, system=None):
    """The package's files an NT case's floppy carries: all of them, but
    in the boot case HOSTCTL.EXE and, on NT 3.1, ERRMODE.EXE
    (the others go onto the disk)."""
    names = package_names("nt", case)
    if CASES[case].get("native_serial"):
        return ["rdcusr16.exe", "rdcusrss.exe"]
    if CASES[case]["kind"] == "combo" and boot(case):
        return [n for n in names if n not in ("WDMHOST.SYS", "rdcuboot.sys")]
    if CASES[case].get("boot"):
        return ["HOSTCTL.EXE"] + (["ERRMODE.EXE"] if errmode_case(system, case) else [])
    return names + (["ERRMODE.EXE"] if errmode_case(system, case) else [])


# The name WDMHOST.SYS answers the boot piece on (rdc-winwdm's record 0035,
# section 2); rdc-usb-windows's make-nt-setup-disk.ps1 refuses a host
# without it, which would host nothing at a boot start.
PROVIDER = "\\Device\\WdmHostImages".encode("utf-16le")
# WhFindSystemModules logs this in rdc-winwdm src/host/hload.c:212 (record 0035, section 5).
BOOT_MODULE_FALLBACK = b"no loader record of its own"


FLOPPY_BYTES = 1457664            # what a 1.44 MB FAT12 floppy holds for files (2,847 clusters)


def data_files(case, write_bytes=DATA_BYTES):
    """TESTDATA.BIN (on the stick and the floppy) and RAND.BIN (written to
    the stick by the guest), the same bytes for a case at every run, so
    that a reading's compare on the host needs nothing kept from the run."""
    r = random.Random("rdc-clswdm-" + case)
    return {"TESTDATA.BIN": bytes(r.getrandbits(8) for _ in range(DATA_BYTES)),
            "RAND.BIN": bytes(r.getrandbits(8) for _ in range(write_bytes))}


def w95_data_files(case):
    size = W95_STICK_WRITE_BYTES if case in ("msc-stick", "msc-depth1", "msc-r55-release", "msc-r55-order") else DATA_BYTES
    return data_files(case, write_bytes=size)


# ---------------------------------------------------------------- rdc-usb-windows's pieces

def load_windows(path):
    """ntvm, floppy and run_wwusbd from an rdc-usb-windows checkout."""
    if not path:
        path = os.environ.get("RDCU_WINDOWS") or os.path.join(REPO, "..", "rdc-usb-windows")
    g = os.path.join(os.path.abspath(path), "tests", "guests")
    for sub in ("nt", "winwdm-usbd"):
        if not os.path.isdir(os.path.join(g, sub)):
            raise SystemExit("no tests/guests/%s under %s (--windows)" % (sub, path))
        if os.path.join(g, sub) not in sys.path:
            sys.path.insert(0, os.path.join(g, sub))
    if g not in sys.path:
        sys.path.append(g)
    import floppy  # noqa: E402
    import ntvm  # noqa: E402
    import run_wwusbd  # noqa: E402
    return floppy, ntvm, run_wwusbd


def qemuguest():
    """rdc-usb-windows's tests/guests/qemuguest.py (the FAT16 stick and its
    read-back), from the checkout load_windows put on the path."""
    import qemuguest as q  # noqa: E402
    return q


def sha256(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for b in iter(lambda: f.read(1 << 20), b""):
            h.update(b)
    return h.hexdigest()


def crlf(text):
    return text.replace("\r\n", "\n").replace("\n", "\r\n").encode("ascii")


STAGE2 = b"WINWDM: stage 2 started"
DEPTH1_TRACE = (b"Register_Device_Driver enter devnode %lx",
                b"config callback enter devnode %lx",
                b"start deferred for uncached image")


def first_stage(path):
    """True for a WINWDM.386 without stage 2: the imported tree's own image
    (rdc-winwdm bin/WIN3, of the first stage only) writes the kit's start-up
    lines and never takes a devnode, so no case can be read with it; the
    image built from rdc-winwdm's source (make build/WINWDM.386) has it."""
    with open(path, "rb") as f:
        return STAGE2 not in f.read()


def check_package(pkg, kind, case, system=None):
    names = package_names(kind, case, system)
    if kind == "w95" and w95_native_b3(case):
        names = names + ["RST95.EXE"]
    if kind == "nt" and system == "nt31" and case == "msc-boot":
        names = list(dict.fromkeys(names + list(BOOT_INSTALL_FILES) + ["ERRMODE.EXE"]))
    elif kind == "nt" and errmode_case(system, case):
        names = list(dict.fromkeys(names + ["ERRMODE.EXE"]))
    missing = [n for n in names if not os.path.isfile(os.path.join(pkg, n))]
    if missing:
        return None, missing
    if kind == "w95" and case == "msc-r55-release":
        if any(b"msprobe: " in Path(pkg, name).read_bytes() for name in ("rdcumsc.sys", "rdcumsio.pdr")):
            return None, ["shipping rdcumsc.sys and rdcumsio.pdr"]
        if not re.search(r"^DriverVer=[0-9]{2}/[0-9]{2}/[0-9]{4},",
                         read(os.path.join(pkg, "rdcumsio.inf")), re.M | re.I):
            return None, ["release-stamped rdcumsio.inf"]
    if kind == "w95" and case == "msc-depth1":
        image = Path(pkg, "WINWDM.386").read_bytes()
        if not all(marker in image for marker in DEPTH1_TRACE):
            return None, ["WINWDM.386 with deferred start and CONFIGMG tracing"]
    if kind == "w95" and case == "msc-r55-order":
        if not probe_image(pkg) or b" unconfigured" not in Path(pkg, "rdcumsc.sys").read_bytes():
            return None, ["rdcumsc.sys with the IOS DCB probe"]
        if b"msprobe: " not in Path(pkg, "rdcumsio.pdr").read_bytes():
            return None, ["rdcumsio.pdr with the IOS probe"]
        if b"CM_Remove_SubTree devnode %lx result %lx" not in Path(pkg, "WINWDM.386").read_bytes():
            return None, ["WINWDM.386 with the native removal result trace"]
    if (CASES if kind == "nt" else W95)[case].get("uas"):
        try:
            uas_controller_inf(read(os.path.join(pkg, uas_controller_name())))
        except ValueError as e:
            return None, [str(e)]
    if kind == "w95" and "WINWDM.386" in names and not WINUSB95[0] and first_stage(os.path.join(pkg, "WINWDM.386")):
        return None, ["WINWDM.386 with stage 2 (this one is of the first stage only)"]
    if kind == "nt" and boot(case) and not CASES[case].get("winusb"):
        with open(os.path.join(pkg, "WDMHOST.SYS"), "rb") as f:
            host = f.read()
        if PROVIDER not in host:
            return None, ["WDMHOST.SYS with the boot provider's name (rdc-winwdm's record 0035, section 2)"]
        if BOOT_MODULE_FALLBACK not in host:
            return None, ["WDMHOST.SYS with the boot system-module fallback"]
        import ntboot
        if not ntboot.has_boot_disk_wait(host):
            return None, [ntboot.BOOT_DISK_WAIT_REQUIRED]
        if CASES[case].get("uas"):
            provider = open(os.path.join(pkg, "rdcuboot.sys"), "rb").read()
            for name in ("rdcumsc.sys", ctl()["image"]):
                image = open(os.path.join(pkg, name), "rb").read()
                if not image or image not in provider:
                    return None, ["rdcuboot.sys carrying the package copy of " + name]
        if CASES[case]["kind"] == "combo":
            # At boot start no disk file can be opened. HOSTCTL start later accepts the running host
            # without retrying its failed loads, so the provider must already carry the serial image.
            with open(os.path.join(pkg, "rdcuser.sys"), "rb") as f:
                serial = f.read()
            with open(os.path.join(pkg, "rdcuboot.sys"), "rb") as f:
                provider = f.read()
            if not serial or serial not in provider:
                return None, ["rdcuboot.sys carrying rdcuser.sys (build-clsboot.ps1)"]
    return {n: sha256(os.path.join(pkg, n)) for n in names}, []


# ---------------------------------------------------------------- NT media

def st_find(word, label, tries, mark="TESTDATA.BIN"):
    """Command lines (NT 3.51 and 4.0 cmd, no extensions needed) that look
    for the stick's volume (the file 'mark' at a root, C to Z) every 10 s,
    'tries' times, and say ST <word> <letter> ok, or ST <word> none."""
    return ["set S=", "set N=",
            ":%s" % label,
            "for %%d in (C D E F G H I J K L M N O P Q R S T U V W X Y Z) do if exist %%d:\\" + mark + " set S=%%d",
            "if not \"%%S%%\"==\"\" goto %sgot" % label,
            "if \"%%N%%\"==\"%s\" goto %snone" % ("x" * tries, label),
            "a:\\hostctl hold NUL 10 > nul",
            "set N=%N%x",
            "goto %s" % label,
            ":%snone" % label,
            "echo ST %s none >COM1" % word,
            "goto %send" % label,
            ":%sgot" % label,
            "echo ST %s %%S%% ok >COM1" % word]


def st_compare(word, a, b, label):
    """fc /b of two files, ST <word> ok or ST <word> fail."""
    return ["fc /b %s %s > nul" % (a, b),
            "if errorlevel 1 goto %sbad" % label,
            "echo ST %s ok >COM1" % word,
            "goto %sdone" % label,
            ":%sbad" % label,
            "echo ST %s fail >COM1" % word,
            ":%sdone" % label]


def atapi_cd(case):
    """An optical case whose guest has the rig's ATAPI CD drive too."""
    c = CASES[case]
    return bool(c.get("cd")) and not c.get("ide_only") and not c.get("no_atapi_cd")


def nt_msc_lines(case, booted=None):
    """The storage case's part of RUN.CMD: the volume found, its known
    file compared, a file written and compared; for msc-replug, the stick
    pulled and put back by the host between ST PULL-WAIT and ST PLUG-WAIT,
    then the volume found and its file read again."""
    c = CASES[case]
    if boot(case) if booted is None else booted:
        # the host and its drivers started with the system: nothing to install or start
        lines = ["echo ST BEGIN >COM1"]
    else:
        lines = ["regedit /s a:\\autorun.reg"] if "autorun" in c else []
        lines += ["a:\\hostctl install rdcumsc a:\\rdcumsc.sys \"%s\" >> a:\\inst.txt" % c["hwid"],
                 "a:\\hostctl start > a:\\start.txt"]
        if c.get("ide_only"):
            lines += ["if errorlevel 1 goto f1end"]
        lines += ["a:\\hostctl hold NUL 30 > nul", "echo ST BEGIN >COM1"]
    if c.get("ide_only") and not c.get("cd"):
        lines += ["echo ST IDE-PLUG >COM1"]
    # the optical medium alone holds its mark file, so the letter found is the USB drive's
    lines += st_find("DRIVE", "f1", 18, USB_CD_MARK if c.get("cd") else "TESTDATA.BIN")
    lines += ["dir %S%:\\ > a:\\dir.txt"]
    lines += st_compare("READ", "a:\\TESTDATA.BIN", "%S%:\\TESTDATA.BIN", "r1")
    if atapi_cd(case):
        # the CD drive the class served since the boot is still read beside the USB one
        lines += st_find("ATAPI", "a1", 2, CD_MARK) + ["type %S%:\\" + CD_MARK + " >COM1", ":a1end"]
    if "autorun" in c:
        lines += ["echo ST POLL-BEGIN >COM1", "a:\\hostctl hold NUL 40 > nul", "echo ST POLL-END >COM1",
                  "a:\\hostctl hold NUL 10 > nul",
                  "regedit /e a:\\enum.txt HKEY_LOCAL_MACHINE\\SYSTEM\\CurrentControlSet\\Enum\\Root"]
    if not c.get("cd"):
        lines += ["copy a:\\RAND.BIN %S%:\\RAND1.BIN > nul"]
        lines += st_compare("WRITE", "a:\\RAND.BIN", "%S%:\\RAND1.BIN", "w1")
    if c.get("replug"):
        lines += ["echo ST PULL-WAIT >COM1", "a:\\hostctl hold NUL 40 > nul",
                  "echo ST PLUG-WAIT >COM1", "a:\\hostctl hold NUL 40 > nul"]
        lines += st_find("DRIVE2", "f2", 18)
        lines += st_compare("REREAD", "a:\\RAND.BIN", "%S%:\\RAND1.BIN", "r2")
        lines += [":f2end"]
    lines += [":f1end", "echo ST END >COM1"]
    return lines


def nt_run_cmd(case):
    c = CASES[case]
    if c.get("native_serial"):
        return "\n".join([
            "@echo off", "echo SR RUN-BEGIN >COM1", "a:\\rdcusr16.exe COM2",
            "a:\\rdcusrss sess COM2 >COM1", "a:\\rdcusrss ovl COM2 >COM1", "echo SR RUN-END >COM1", "echo DONE > a:\\done.txt", "",
        ])
    if c.get("topology"):
        import hubtopo
        return hubtopo.guest_lines(sys.modules[__name__], c["topology"], nt=True)
    lines = ["@echo off"]
    if not boot(case):
        k = ctl()
        lines.append("a:\\hostctl install %s a:\\%s /inf a:\\%s > a:\\inst.txt" % (k["svc"], k["image"], k["inf"]))
    if c["kind"] == "combo":
        if boot(case):
            # the host started with the system and holds the keyboard's and the adapter's drivers from the
            # disk's registry keys (boot_disk): nothing to install, only the host's state to wait for
            lines += ["a:\\hostctl start > a:\\start.txt", "a:\\hostctl hold NUL 30 > nul"]
        else:
            lines += ["copy a:\\hidclass.sys %SystemRoot%\\system32\\drivers\\hidclass.sys > a:\\copy.txt",
                      "a:\\hostctl install rdcuhdu a:\\rdcuhdu.sys \"USB\\VID_0627&PID_0001\" >> a:\\inst.txt",
                      "a:\\hostctl install rdcuser a:\\rdcuser.sys \"%s\" >> a:\\inst.txt" % c["ser_hwid"]]
        lines += nt_msc_lines("msc-stick", booted=boot(case))
        lines += ["echo SR RUN-BEGIN >COM1",
                  "a:\\rdcusrss sess COM3 >COM1",
                  "a:\\rdcusrss gone COM3 >COM1",
                  "echo SR RUN-END >COM1"]
    elif c["kind"] == "msc":
        lines += nt_msc_lines(case)
    elif c["kind"] == "hid":
        if not c.get("absent"):
            lines.append("copy a:\\hidclass.sys %SystemRoot%\\system32\\drivers\\hidclass.sys > a:\\copy.txt")
        lines += ["a:\\hostctl install rdcuhdu a:\\rdcuhdu.sys \"USB\\VID_0627&PID_0001\" >> a:\\inst.txt"]
        if c.get("status"):
            # the second minidriver, and the poll setting in the first one's key before the host starts
            lines += ["a:\\hostctl install rdcupad a:\\rdcupad.sys \"%s\" >> a:\\inst.txt" % PAD_HWID,
                      "start /wait regedit /s a:\\poll.reg"]
        lines += ["a:\\hostctl start > a:\\start.txt",
                  "a:\\hostctl hold NUL %d > nul" % (240 if c.get("replug") else 30)]
        if c.get("status"):
            # NT's start leaves "DSsDSs..." on COM1 with no line end: the reader's first line begins a line
            lines += ["echo. >COM1", "a:\\rdcuhcrd 60 >COM1"]
    else:
        binding = "/inf a:\\rdcuserw.inf" if c.get("acm") else '"%s"' % c["hwid"]
        if c.get("test_inf"):
            binding = "/inf a:\\rdcucpt.inf"
        lines += ["a:\\hostctl install rdcuser a:\\rdcuser.sys %s >> a:\\inst.txt" % binding,
                  "a:\\hostctl start > a:\\start.txt",
                  "a:\\hostctl hold NUL 15 > nul",
                  "echo SR RUN-BEGIN >COM1"]
        if c.get("two"):
            for phase, count, _, _ in SERIAL_TWO:
                lines += ["a:\\rdcusrss snapshot %s %d >COM1" % (phase, count),
                          "if errorlevel 1 goto serialend"]
                if phase == "AB":
                    lines += ["a:\\rdcusrss sess COM3 >COM1",
                              "a:\\rdcusr16.exe",
                              "a:\\rdcusrss sess COM4 >COM1",
                              "echo SR TWO-SESSIONS-END>COM1"]
            lines.append(":serialend")
        else:
            lines.append("a:\\rdcusrss sess COM3 >COM1")
            if case == "ser-ftdi":
                lines.append("a:\\rdcusrss ovl COM3 >COM1")
            if c.get("wow"):
                lines.append("a:\\rdcusr16.exe")
            if c["gone"]:
                lines.append("a:\\rdcusrss gone COM3 >COM1")
        lines.append("echo SR RUN-END >COM1")
    lines += ["a:\\hostctl tree > a:\\tree.txt",
              "a:\\hostctl log > a:\\log.txt",
              "echo DONE > a:\\done.txt"]
    return "\n".join(lines) + "\n"


def uas_controller_name():
    return "rdcuxhcw.inf" if CONTROLLER[0] == "xhci" else "rdcuehcw.inf"


def uas_controller_inf(text):
    """Test medium only: allow UAS on EHCI; keep the shipped xHCI policy."""
    pattern = r"(?im)^(HKR,,RdcUsbForceBulkOnly,)([^,\r\n]+),([^;\r\n]+)"
    rows = list(re.finditer(pattern, text))
    if len(rows) != 2:
        raise ValueError("controller INF needs both ForceBulkOnly install values")
    for row in rows:
        binary = not (int(row[2], 0) & 0x10000)
        value = row[3].strip()
        if value not in (("00,00,00,00", "01,00,00,00") if binary else ("0", "1")):
            raise ValueError("unrecognized controller ForceBulkOnly value")
        if CONTROLLER[0] == "xhci" and value != ("00,00,00,00" if binary else "0"):
            raise ValueError("shipped rdcuxhcw.inf must allow UAS (ForceBulkOnly 0)")
    if CONTROLLER[0] == "ehci":
        text = re.sub(pattern, lambda m: m[1] + m[2] + "," +
                      ("00,00,00,00" if not (int(m[2], 0) & 0x10000) else "0"), text)
    return crlf(text)


def uas_trace(run):
    return ["-trace", "usb_set_interface", "-trace", "usb_uas_*", "-trace", "usb_msd_*",
            "-trace", "usb_xhci_xfer_start", "-D", os.path.join(run, "qtrace.log")]


def uas_args(img):
    port = 3 if CONTROLLER[0] == "xhci" else 1
    return ["-blockdev", "driver=raw,node-name=stk,file.driver=file,file.filename=%s" % img,
            "-device", "usb-uas-storejet,id=dev1,bus=x1.0,port=%d,drive=stk,serial=%s" % (port, STICK_SERIAL)]


def nt_floppy(fl, pkg, case, out, work, system=None):
    names = floppy_names(case, system)
    stage = os.path.join(work, "floppy-files")
    os.makedirs(stage, exist_ok=True)
    files = []
    for n in names:
        shutil.copyfile(os.path.join(pkg, n), os.path.join(stage, n.upper()))
        files.append(os.path.join(stage, n.upper()))
    if CASES[case].get("test_inf"):
        # The shipped NT INF does not list this device. Use the NT section
        # of the rig's serial test INF, with the case's hardware ID.
        inf = os.path.join(stage, "RDCUCPT.INF")
        template = read(os.path.join(HERE, "RDCUSRT.INF"))
        template = "\n".join(line for line in template.splitlines() if not line.startswith(";"))
        with open(inf, "wb") as f:
            f.write(crlf(template.replace(CASES["ser-ftdi"]["hwid"], CASES[case]["hwid"]) + "\n"))
        files.append(inf)
    if CASES[case].get("uas"):
        inf = os.path.join(stage, "RDCUMSCW.INF")
        shutil.copyfile(os.path.join(pkg, "rdcumscw.inf"), inf)
        files.append(inf)
        inf = os.path.join(stage, uas_controller_name().upper())
        with open(inf, "wb") as f:
            f.write(uas_controller_inf(read(os.path.join(pkg, uas_controller_name()))))
        files.append(inf)
    with open(os.path.join(stage, "RUN.CMD"), "wb") as f:
        f.write(crlf(nt_run_cmd(case)))
    files.append(os.path.join(stage, "RUN.CMD"))
    if CASES[case].get("status"):
        with open(os.path.join(stage, "POLL.REG"), "wb") as f:
            f.write(crlf(nt_poll_reg(case)))
        files.append(os.path.join(stage, "POLL.REG"))
    if "autorun" in CASES[case]:
        with open(os.path.join(stage, "AUTORUN.REG"), "wb") as f:
            f.write(crlf("REGEDIT4\n\n[HKEY_LOCAL_MACHINE\\SYSTEM\\CurrentControlSet\\Services\\Cdrom]\n"
                         "\"Autorun\"=dword:%08x\n" % CASES[case]["autorun"]))
        files.append(os.path.join(stage, "AUTORUN.REG"))
    if has(case, "msc"):
        for n, b in data_files(case).items():
            with open(os.path.join(stage, n), "wb") as f:
                f.write(b)
            files.append(os.path.join(stage, n))
    size = sum((os.path.getsize(p) + 511) // 512 * 512 for p in files)
    if size > FLOPPY_BYTES:
        raise SystemExit("the floppy's files take %d bytes, more than %d" % (size, FLOPPY_BYTES))
    fl.make(out, files, label="CLSWDM")
    return files


def ports(base):
    """The ports of one run: QMP, the serial device's character device, usbredir."""
    return {"qmp": base, "serial": base + 2, "redir": base + 3, "serial2": base + 4,
            "redir2": base + 5, "serial3": base + 6}


def plugged_late(case):
    """QEMU gives the keys it is sent to the keyboard added last (its USB
    keyboard takes the input at its start), so with usb-kbd on the bus from
    the boot the log-on keys never reach the PS/2 keyboard NT reads: the
    NT 4.0 hid-kbd reading stood at Begin Logon for 900 s. On NT the USB
    keyboard is plugged (QMP device_add) once the command is typed, and
    unplugged before the keys of the shutdown."""
    return CASES[case].get("device") == "usb-kbd"


def stick_args(img, bus="x1.0", port=None, attached=True):
    """QEMU's usb-storage on the controller (qemu-xhci) over a -blockdev node, which a
    device_del leaves in place (a -drive would go with the device), so the
    replug can add the device again over the same node. The Windows 95 kind
    names the port, so that a device plugged again is on the one it left."""
    args = ["-blockdev", "driver=qcow2,node-name=stk,file.driver=file,file.filename=%s" % img]
    if attached:
        args += ["-device", "usb-storage,id=dev1,bus=%s%s,drive=stk,removable=on,serial=%s" %
                 (bus, "" if port is None else ",port=%d" % port, STICK_SERIAL)]
    return args


def stick_image(qimg, case, work):
    """The stick: FAT16 (one partition) holding the case's TESTDATA.BIN, as
    qcow2, made by QEMU's vvfat (rdc-usb-windows qemuguest.make_fat_image)."""
    src = os.path.join(work, "stick-src")
    os.makedirs(src, exist_ok=True)
    with open(os.path.join(src, "TESTDATA.BIN"), "wb") as f:
        f.write(data_files(case)["TESTDATA.BIN"])
    img = os.path.join(work, "stick.qcow2")
    qemuguest().make_fat_image(qimg, src, img)
    if CASES.get(case, {}).get("uas"):
        raw = os.path.join(work, "stick.raw")
        subprocess.run([qimg, "convert", "-O", "raw", img, raw], check=True, capture_output=True)
        os.remove(img)
        return raw
    return img


# Each snapshot releases the next host action. A single adapter changes
# between snapshots, except when both are removed before swapping order.
SERIAL_TWO = (
    ("A", 1, (), "b"),
    ("AB", 2, ("a",), None),
    ("B", 1, (), "a"),
    ("A-BACK", 2, ("a",), None),
    ("B-ALONE", 1, (), "c"),
    ("BC", 2, ("c",), None),
    ("B-AGAIN", 1, (), "a"),
    ("BA", 2, ("a", "b"), None),
    ("EMPTY", 0, (), "b"),
    ("B-FIRST", 1, (), "a"),
    ("BA-LAST", 2, (), None),
)


def nt_serial_device(case, adapter="a"):
    c = CASES[case]
    if c.get("two"):
        return dict(driver="usb-serial", id={"a": "dev1", "b": "dev2", "c": "dev3"}[adapter],
                    bus="x1.0", chardev={"a": "ser0", "b": "ser1", "c": "ser2"}[adapter],
                    serial="RDC-SER-" + adapter.upper())
    if "chip" in c:
        return dict(driver="usb-redir", id="dev1", bus="x1.0", port="1", chardev="red0")
    if c.get("acm"):
        return dict(driver="usb-userial", id="dev1", bus="x1.0", port="1", chardev="ser0", kind="acm", serial="RDC-ACM-1")
    # a fixed serial string: QEMU makes up one that changes at each plug when none is given, which no driver can recognise again
    return dict(driver="usb-serial", id=dev_id(case, "ser"), bus="x1.0", port="1", chardev="ser0", serial="RDC-SER-1")


def serial_socket(name, port):
    return "socket,id=%s,host=127.0.0.1,port=%d,server=on,wait=off" % (name, port)


def cd_image(case, work):
    """The USB optical drive's medium: a level 1 ISO 9660 image (mkiso.py)
    holding the case's TESTDATA.BIN and the mark file no other volume has."""
    src = os.path.join(work, "cd-usb-src")
    os.makedirs(src, exist_ok=True)
    path = os.path.join(src, "TESTDATA.BIN")
    with open(path, "wb") as f:
        f.write(data_files(case)["TESTDATA.BIN"])
    mark = os.path.join(src, USB_CD_MARK)
    with open(mark, "wb") as f:
        f.write(b"RDC USB optical drive\r\n")
    out = os.path.join(work, "usbcd.iso")
    mkiso.make(out, USB_CD_LABEL, [path, mark])
    return out


def cd_args(iso, bus="x1.0"):
    """QEMU's usb-bot on the controller with one scsi-cd (LUN 0) over a
    read-only -blockdev node: a Bulk-Only optical drive."""
    return ["-blockdev", "driver=raw,node-name=usbcd,read-only=on,file.driver=file,file.filename=%s" % iso,
            "-device", "usb-bot,id=dev1,bus=%s" % bus,
            "-device", "scsi-cd,bus=dev1.0,scsi-id=0,lun=0,drive=usbcd"]


def nt_devices(case, p, stick=None, run=None):
    c = CASES[case]
    if c.get("native_serial"):
        # ntvm puts the COM1 log first, so this UART becomes COM2.
        return ["-chardev", serial_socket("ser0", p["serial"]), "-serial", "chardev:ser0"]
    if c.get("topology"):
        import hubtopo
        args = [arg for d in hubtopo.controller_devices(ctl()["dev"]) for arg in ("-device", d)]
        return args + hubtopo.device_args(run, c["topology"])
    a = []
    for d in ctl()["dev"]:
        if c.get("uas") and CONTROLLER[0] == "xhci":
            d += ",p2=0,p3=4"
        a += ["-device", d]
    if c["kind"] == "combo":
        a += stick_args(stick or "stick.qcow2")
        a += ["-chardev", "socket,id=ser0,host=127.0.0.1,port=%d,server=on,wait=off" % p["serial"],
              "-device", "usb-serial,id=ser1,bus=x1.0,chardev=ser0"]
    elif c["kind"] == "msc":
        if c.get("cd"):
            if CONTROLLER[0] != "xhci":
                raise SystemExit("case %s: the USB optical drive is read on qemu-xhci only" % case)
            a += cd_args(stick or "usbcd.iso")
        elif c.get("uas"):
            a += uas_args(stick or "stick.raw")
        elif c.get("ide_only"):
            a += stick_args(stick or "stick.qcow2")[:2]
        else:
            dev = stick_args(stick or "stick.qcow2")
            if CONTROLLER[0] == "ehci":
                dev[-1] += ",port=1"   # QEMU's usb-storage has no usb_version property; port 1 is the EHCI's own
            a += dev
        if c.get("extras"):
            a += ["-device", "usb-kbd,id=dev2,bus=%s" % ctl()["kbd_bus"],
                  "-chardev", "socket,id=ser0,host=127.0.0.1,port=%d,server=on,wait=off" % p["serial"],
                  "-device", "usb-serial,id=ser1,bus=x1.0,chardev=ser0"]
    elif plugged_late(case):
        pass
    elif c["kind"] == "hid":
        a += ["-device", "%s,id=dev1,bus=x1.0" % c["device"]]
    else:
        if "chip" in c:
            a += ["-chardev", "socket,id=red0,host=127.0.0.1,port=%d" % p["redir"]]
        else:
            a += ["-chardev", serial_socket("ser0", p["serial"])]
            if c.get("two"):
                a += ["-chardev", serial_socket("ser1", p["serial2"]),
                      "-chardev", serial_socket("ser2", p["serial3"])]
        dev = nt_serial_device(case)
        a += ["-device", ",".join([dev.pop("driver")] + ["%s=%s" % item for item in dev.items()])]
    return a


CD_LABEL = "RDCCLSCD"
USB_CD_LABEL = "RDCUSBCD"
USB_CD_MARK = "USBCDMRK.TXT"
CD_MARK = "CDMARK.TXT"


def boot_disk(base, disk, system, pkg, hwid, winusb=False, combo=False, uas=False):
    """The boot case's disk: a raw copy of the installed system's disk (the
    base, never written), with WDMHOST.SYS and rdcuboot.sys as boot start
    services (ntboot.py). The lines that say what was done."""
    import ntboot  # noqa: E402
    with open(base, "rb") as f:
        if f.read(4) == b"QFI\xfb":
            raise SystemExit("the boot case needs a raw base disk, not qcow2: %s" % base)
    shutil.copyfile(base, disk)
    if system == "nt31" and not uas:
        return ["boot case: a raw copy for installation inside NT 3.1"]
    files = {}
    if winusb:
        with open(os.path.join(pkg, "winusbnt.sys"), "rb") as f:
            files["WINUSBNT.SYS"] = f.read()
        return ["WINUSB control: a raw copy of %s, winusbnt.sys at boot start" % base] + \
            ntboot.prepare(disk, system, files, hwid, ntboot.winusb_keys())
    names = ["WDMHOST.SYS", "rdcuboot.sys"]
    extra = ()
    if combo:
        # the keyboard's and the adapter's drivers and hidclass.sys go onto the disk, and the drivers into the
        # host's registry keys as the stick's driver is: HOSTCTL install cannot add a driver to a loaded host
        names += ["rdcuhdu.sys", "rdcuser.sys", "hidclass.sys"]
        extra = (("rdcuhdu", "USB\\VID_0627&PID_0001"), ("rdcuser", CASES["combo"]["ser_hwid"]))
    for n in names:
        with open(os.path.join(pkg, n), "rb") as f:
            files[n.upper()] = f.read()
    keys = ntboot.boot_keys(hwid, extra)
    if uas:
        keys += uas_controller_keys(ntboot, pkg)
    return ["boot case: a raw copy of %s" % base] + \
        ntboot.prepare(disk, system, files, hwid, keys)


def uas_controller_keys(nb, pkg):
    # The boot provider writes only missing values: set the test policy before it runs.
    text = uas_controller_inf(read(os.path.join(pkg, uas_controller_name()))).decode("ascii")
    ids = re.findall(r"(?im)^%[^%]+%=[^,\r\n]+,(PCI\\[^;\s]+)", text)
    if not ids:
        raise ValueError("controller INF has no PCI models")
    return [("Services\\WDMHOST\\Drivers\\" + ctl()["svc"] + "\\AddReg\\" +
             hwid.replace("\\", "#") + "\\Driver", [("RdcUsbForceBulkOnly", nb.REG_DWORD, 0)])
            for hwid in ids]


BOOT_INSTALL_FILES = ("BOOTINST.EXE", "SCSIDISK.SYS", "WDMHOST.SYS", "RDCUBOOT.SYS")


def boot_install_disk(pkg, out):
    """The NT 3.1 source disk, separate from the empty log floppy."""
    import ntboot
    ntboot.format_fat16(out)
    volume = ntboot.Fat16(out)
    try:
        for name in BOOT_INSTALL_FILES:
            with open(os.path.join(pkg, name), "rb") as f:
                volume.add_file("", name, f.read())
    finally:
        volume.close()


def boot_install_ok(data):
    return bool(data and data.splitlines() and data.splitlines()[-1] == b"BOOTINST OK")


def boot_install_args(ntvm, disk, source, img, run):
    args = ntvm.qemu_command("nt31", disk, 0, floppy=img, boot="c",
                             log=os.path.join(run, "install-serial.log"),
                             extra=["-drive", "file=%s,format=raw,if=ide,index=1" % source,
                                    "-debugcon", "file:" + os.path.join(run, "debugcon.log"),
                                    "-global", "isa-debugcon.iobase=0xe9"])[1:]
    i = args.index("-qmp")
    del args[i:i + 2]
    return args


def nt_ide_only_disk(base, disk, system):
    import ntboot
    with open(base, "rb") as f:
        if f.read(4) == b"QFI\xfb":
            raise SystemExit("the IDE-only case needs the raw NT 3.51 or 4.0 FAT16 base")
    shutil.copyfile(base, disk)
    return ntboot.prepare_ide_only(disk, system)


def nt_cd_image(ntvm, run):
    """The storage cases' CD, with a medium. Where no drive is named at IDE
    index 2, QEMU's pc machine gives the guest an empty CD-ROM there, and
    RUN.CMD's IF EXIST on its letter raises NT's "No Disk" box (Abort, Retry,
    Ignore), which waits for a key: on NT 3.51 cmd stood at that box for D:
    and the volume search never went on. A level 1 ISO 9660 image of one
    small file (this rig's own mkiso.py) keeps the
    drive ready, so IF EXIST answers for it at once, as for any letter."""
    src = os.path.join(run, "cd-src")
    os.makedirs(src, exist_ok=True)
    mark = os.path.join(src, CD_MARK)
    with open(mark, "wb") as f:
        f.write(b"RDC class rig CD\r\n")
    out = os.path.join(run, "cdmark.iso")
    mkiso.make(out, CD_LABEL, [mark])
    return out


def nt_qemu_args(ntvm, system, case, disk, fl, run, p, stick=None):
    extra = ["-debugcon", "file:%s" % os.path.join(run, "debugcon.log"), "-global", "isa-debugcon.iobase=0xe9"]
    extra += nt_devices(case, p, stick, run)
    if has(case, "msc") and not CASES[case].get("ide_only") and not CASES[case].get("no_atapi_cd"):
        extra += ["-drive", "file=%s,media=cdrom,if=ide,index=2,readonly=on" % nt_cd_image(ntvm, run)]
    elif CASES[case].get("cd"):
        # QEMU's pc machine adds an empty IDE CD drive at index 2 when that
        # index is free; the optical cases without one leave out the defaults
        # (every device the guest uses is named on the command line).
        extra += ["-nodefaults"]
    if CASES[case].get("uas"):
        extra += uas_trace(run)
    if "autorun" in CASES[case]:
        extra += ["-trace", "scsi_req_parsed", "-D", os.path.join(run, "qtrace.log")]
    if has(case, "ser") and not (CASES[case].get("acm") or CASES[case].get("native_serial")):
        extra += ["-trace", "usb_serial_*", "-D", os.path.join(run, "qtrace.log")]
    args = ntvm.qemu_command(system, disk, 0, floppy=fl, boot="c", extra=extra, log=os.path.join(run, "com1.log"))
    args = args[1:]
    i = args.index("-qmp")
    del args[i:i + 2]
    return args


# ---------------------------------------------------------------- the device's far side

SERIAL_TOKEN = re.compile(rb"!RDC-SR:([A-Z-]+):(COM[1-9][0-9]*)!")


class Echo(threading.Thread):
    """The far end of QEMU's usb-serial: every byte sent back, counted."""

    def __init__(self, port, path):
        threading.Thread.__init__(self, daemon=True)
        self.port, self.path, self.stop = port, path, False
        self.total, self.sum = 0, 0
        self.token_tail = b""

    def note(self, msg):
        with open(self.path, "a") as f:
            f.write("%s %s\n" % (time.strftime("%H:%M:%S"), msg))

    def run(self):
        s = None
        t0 = time.time()
        while not self.stop and time.time() - t0 < 120:
            try:
                s = socket.create_connection(("127.0.0.1", self.port), 5)
                break
            except OSError:
                time.sleep(1)
        if s is None:
            self.note("no connection to the serial device's port %d" % self.port)
            return
        self.note("connected to port %d" % self.port)
        s.settimeout(1)
        last = 0
        while not self.stop:
            try:
                b = s.recv(4096)
            except socket.timeout:
                if self.total != last:
                    self.note("echoed %d bytes in all, sum %08x" % (self.total, self.sum & 0xFFFFFFFF))
                    last = self.total
                continue
            except OSError as e:
                self.note("socket ended: %s" % e)
                break
            if not b:
                self.note("closed by QEMU")
                break
            stream = self.token_tail + b
            for token in SERIAL_TOKEN.finditer(stream):
                if token.end() > len(self.token_tail):
                    self.note(token[0].decode("ascii"))
            self.token_tail = stream[-64:]
            self.total += len(b)
            self.sum += sum(b)
            try:
                s.sendall(b)
            except OSError as e:
                self.note("send failed: %s" % e)
                break
        self.note("end: echoed %d bytes, sum %08x" % (self.total, self.sum & 0xFFFFFFFF))
        try:
            s.close()
        except OSError:
            pass


CHIP_INPUTS = ("acmemu.py", "chipemu.py")


def chipemu_source(name):
    sys.dont_write_bytecode = True
    sys.path.insert(0, os.path.join(REPO, "scripts", "arrival"))
    from candidate_history import candidate_bytes
    return candidate_bytes("candidate/usb-wdm-free/usbcom/" + name)


def chipemu_path(run):
    if CHIPEMU is not None:
        return CHIPEMU
    for name in CHIP_INPUTS:
        with open(os.path.join(run, name), "wb") as f:
            f.write(chipemu_source(name))
    return os.path.join(run, "chipemu.py")


def start_chip(part, port, run, python, suffix=""):
    log = os.path.join(run, "chipemu%s.jsonl" % suffix)
    output = os.path.join(run, "chipemu-out%s.log" % suffix)
    out = open(output, "wb")
    try:
        p = subprocess.Popen([python, "-I", "-B", chipemu_path(run), "--port", str(port), "--log", log, "--part", part],
                             stdout=out, stderr=subprocess.STDOUT, stdin=subprocess.DEVNULL)
    except BaseException:
        out.close()
        raise
    # The child is this function's until it is handed back listening: any
    # failure or interruption before that ends it here.
    try:
        with open(os.path.join(run, "pids.txt"), "a") as f:
            f.write("chipemu %d\n" % p.pid)
        # chipemu.py serves one connection, QEMU's: no probe of the port, its
        # own line says when it listens.
        t0 = time.time()
        while time.time() - t0 < 30:
            with open(output, "rb") as f:
                if b"listening" in f.read():
                    return p, out
            if p.poll() is not None:
                break
            time.sleep(0.5)
        raise SystemExit("chipemu.py did not listen on %d" % port)
    except BaseException:
        if p.poll() is None:
            p.kill()
        p.wait(10)
        out.close()
        raise


def stop_chip(chip):
    try:
        chip[0].wait(15)
    except subprocess.TimeoutExpired:
        chip[0].kill()
        chip[0].wait(10)
    finally:
        chip[1].close()


def redir_backend(port):
    return {"type": "socket", "data": {"addr": {"type": "inet",
            "data": {"host": "127.0.0.1", "port": str(port)}}, "server": False}}


# ---------------------------------------------------------------- NT run

def read(path):
    try:
        with open(path, "rb") as f:
            return f.read().decode("latin-1").replace("\r\n", "\n")
    except OSError:
        return ""


def collect_boot_log(disk, system, run):
    """After QEMU exits, read the provider log without changing the disk."""
    import ntboot
    fs = None
    try:
        fs = ntboot.Fat16(disk, write=False)
        data = fs.read_file(ntboot.SYSROOT[system] + "\\SYSTEM32\\CONFIG\\SYSTEM")
        hive = ntboot.Hive(data)
        key = hive.find(hive.current_set() + "\\Services\\rdcuboot")
        value = ntboot.named(hive.values(key), "Log")
        body = value[1] if value else "rdcuboot Log absent"
        with open(os.path.join(run, "provider-log.txt"), "w") as f:
            f.write(str(body))
    except Exception as e:
        with open(os.path.join(run, "provider-log.txt"), "w") as f:
            f.write("provider log collection failed: " + str(e))
    finally:
        if fs:
            fs.close()


def make_nt_run(ww, fl, ntvm):
    class NtRun(ww.NtRun):
        """rdc-usb-windows's NT steps (log on, a command prompt, A:\\RUN,
        DONE.TXT waited for, the guest shut down), with this case's actions
        taken while the guest's command runs."""

        def go(self):
            a = self.a
            os.makedirs(self.run, exist_ok=True)
            self.p = ports(a.port)
            ww.say(self.run, "controller: " + CONTROLLER[0])
            c = CASES[a.case]
            if c.get("status"):
                hs_seed_note(self.run, hs_seed(a.case))
            disk = os.path.join(self.run, "disk.img" if boot(a.case) or c.get("ide_only") else "disk.qcow2")
            img = os.path.join(self.run, "floppy.img")
            nt_floppy(fl, a.pkg, a.case, img, self.run, a.system)
            self.echo, self.chip, self.g = [], None, None
            rc = 2
            try:
                # Everything started from here on is ended in finally, also
                # when the overlay, chipemu.py or QEMU fails to start.
                if boot(a.case):
                    for line in boot_disk(a.base, disk, a.system, a.pkg, c["hwid"], c.get("winusb", False),
                                          c["kind"] == "combo", c.get("uas", False)):
                        ww.say(self.run, line)
                elif c.get("ide_only"):
                    ww.say(self.run, nt_ide_only_disk(a.base, disk, a.system))
                else:
                    ww.overlay(ww.qemu_img_for(a.qemu), a.base, disk)
                    ww.say(self.run, "overlay on %s" % a.base)
                if a.system == "nt31" and a.case == "msc-boot" and not self.install_boot(disk):
                    return 2
                stick = None
                if c.get("cd"):
                    stick = cd_image(a.case, self.run)
                    ww.say(self.run, "USB optical medium %s (ISO 9660, TESTDATA.BIN)" % stick)
                elif has(a.case, "msc") and not c.get("topology"):
                    stick = stick_image(ww.qemu_img_for(a.qemu), a.case, self.run)
                    ww.say(self.run, "stick %s (FAT16, TESTDATA.BIN)" % stick)
                if "chip" in c:
                    self.chip = start_chip(c["chip"], self.p["redir"], self.run, sys.executable)
                self.g = ww.Guest(a.qemu, nt_qemu_args(ntvm, a.system, a.case, disk, img, self.run, self.p, stick),
                                  self.run, self.p["qmp"], "nt")
                if has(a.case, "ser") and "chip" not in c:
                    channels = [("serial", "echo.log")]
                    if c.get("two"):
                        channels += [("serial2", "echo2.log"), ("serial3", "echo3.log")]
                    for port, log in channels:
                        echo = Echo(self.p[port], os.path.join(self.run, log))
                        echo.start()
                        self.echo.append(echo)
                self.state = 0
                self.t_state = time.time()
                rc = self.steps()
            finally:
                if self.g:
                    self.g.quit()
                    ww.say(self.run, "QEMU ended")
                for echo in self.echo:
                    echo.stop = True
                    echo.join(10)
                if self.chip:
                    stop_chip(self.chip)
                self.collect(img)
                if c.get("uas"):
                    collect_boot_log(disk, a.system, self.run)
                media = (disk, os.path.join(self.run, "stick.qcow2"), os.path.join(self.run, "stick.raw"))
                for f in (() if c.get("uas") else media) + (os.path.join(self.run, "vram.bin"),
                                                          os.path.join(self.run, "settle.ppm")):
                    try:
                        os.remove(f)
                    except OSError:
                        pass
            return rc

        def install_boot(self, disk):
            """Install on the IDE copy before the case start; never open NTFS."""
            parent = self.run
            phase = os.path.join(parent, "phase0")
            os.makedirs(phase, exist_ok=True)
            img = os.path.join(phase, "install.img")
            source = os.path.join(phase, "source.img")
            boot_install_disk(self.a.pkg, source)
            fl.make(img, [], label="BOOTLOG")
            self.run = phase
            try:
                self.g = ww.Guest(self.a.qemu, boot_install_args(ntvm, disk, source, img, phase),
                                  phase, self.p["qmp"], "install")
                self.settle("boot", 120, 420)
                if self.dead("boot"):
                    return False
                q = self.g.q
                q.key("ctrl-alt-delete", 3)
                q.key("alt-u", 1)
                q.type("Administrator")
                q.key("ret")
                self.settle("logon", 30, 300)
                if self.dead("logon"):
                    return False
                q.key("alt-f", 1)
                q.key("r", 2)
                q.type("d:\\bootinst d:\\\n")
                t0 = time.time()
                while time.time() - t0 < self.a.timeout * self.scale:
                    try:
                        data = fl.get(img, "BOOTINST.TXT")
                    except (KeyError, OSError, ValueError):
                        data = b""
                    if data:
                        with open(os.path.join(phase, "BOOTINST.TXT"), "wb") as f:
                            f.write(data)
                    if boot_install_ok(data):
                        break
                    if b"BOOTINST FAILED" in data or self.dead("install"):
                        return False
                    time.sleep(4)
                else:
                    ww.say(phase, "TIMEOUT: no final BOOTINST OK")
                    return False
                self.shot("installed")
                q.key("ctrl-alt-delete", 3)
                q.key("alt-s", 3)
                q.key("ret", 2)
                self.settle("shutdown-end", 30, 240, 10)
                stopped = self.dead("shutdown-end")
                return not stopped or stopped.startswith("guest status shutdown")
            finally:
                if self.g:
                    self.g.quit()
                self.g = None
                self.run = parent

        def qmp(self, name, **args):
            try:
                self.g.q.cmd(name, **args)
                ww.say(self.run, "QMP %s %s: done" % (name, json.dumps(args)))
                return True
            except Exception as e:
                ww.say(self.run, "QMP %s %s: %s" % (name, json.dumps(args), e))
                return False

        def to(self, state):
            self.state, self.t_state = state, time.time()

        def during(self):
            """One step of the case's actions; called every few seconds."""
            c = CASES[self.a.case]
            since = time.time() - self.t_state
            if c["kind"] == "msc":
                if c.get("cd"):
                    # the optical drive is present from power-on; its polls are counted over the guest's wait
                    if "autorun" in c:
                        com = _lines(read(os.path.join(self.run, "com1.log")))
                        for state, word in ((0, "BEGIN"), (1, "END")):
                            if self.state == state and "ST POLL-" + word in com:
                                n = stochecks.unit_ready_count(read(os.path.join(self.run, "qtrace.log")))
                                ww.say(self.run, "TEST UNIT READY at POLL-%s: %d" % (word, n))
                                self.to(state + 1)
                elif c.get("ide_only"):
                    if self.state == 0 and "ST IDE-PLUG" in _lines(read(os.path.join(self.run, "com1.log"))):
                        if self.qmp("device_add", driver="usb-storage", id="dev1", bus="x1.0", port="1",
                                    drive="stk", removable=True, serial=STICK_SERIAL):
                            ww.say(self.run, "IDE-only stick plugged")
                            self.to(1)
                elif c.get("replug"):
                    com = read(os.path.join(self.run, "com1.log"))
                    if self.state == 0 and "ST PULL-WAIT" in com:
                        self.qmp("device_del", id="dev1")
                        self.to(1)
                    elif self.state == 1 and "ST PLUG-WAIT" in com:
                        if self.qmp("device_add", driver="usb-storage", id="dev1", bus="x1.0", drive="stk",
                                    removable=True, serial=STICK_SERIAL):
                            self.to(2)
                        elif since > 60:
                            self.to(9)
            elif c.get("replug"):
                log = read(os.path.join(self.run, "debugcon.log"))
                if self.state == 0 and len(re.findall(r"passed up whole", log)) >= 1 and \
                        re.search(r"collection\(s\) served", log):
                    time.sleep(5)
                    self.qmp("device_del", id="dev1")
                    self.to(1)
                elif self.state == 1 and since > 20:
                    if self.qmp("device_add", driver=c["device"], id="dev1", bus="x1.0"):
                        self.to(2)
                    elif since > 60:
                        self.to(9)
            elif c.get("two"):
                com = _lines(read(os.path.join(self.run, "com1.log")))
                if self.state < len(SERIAL_TWO):
                    phase, _, remove, add = SERIAL_TWO[self.state]
                    # The sessions and WOW open run with both adapters present.
                    marker = "SR TWO-SESSIONS-END" if phase == "AB" else "SR SNAP %s ready" % phase
                    if marker in com:
                        for adapter in remove:
                            if not self.qmp("device_del", id=nt_serial_device(self.a.case, adapter)["id"]):
                                self.to(len(SERIAL_TWO))
                                return
                        if add and not self.qmp("device_add", **nt_serial_device(self.a.case, add)):
                            self.to(len(SERIAL_TWO))
                            return
                        self.to(self.state + 1)
            elif c.get("gone"):
                com = read(os.path.join(self.run, "com1.log"))
                sid = dev_id(self.a.case, "ser")
                if self.state == 0 and "SR GONE-WAIT" in com:
                    time.sleep(3)
                    self.to(1 if self.qmp("device_del", id=sid) else 9)
                elif self.state == 1 and ("SR GONE-REOPEN-WAIT" in com and since > 10 or since > 60):
                    if "chip" in c:
                        # Device removal can also remove the original chardev.
                        # The bridge serves one connection, so start a fresh listener.
                        chip, self.chip = self.chip, None
                        stop_chip(chip)
                        self.chip = start_chip(c["chip"], self.p["redir2"], self.run, sys.executable, "-replug")
                        if not self.qmp("chardev-add", id="red1", backend=redir_backend(self.p["redir2"])):
                            self.to(9)
                            return
                        self.to(3)
                        self.add_serial_bridge()
                    elif self.qmp("device_add", **nt_serial_device(self.a.case)):
                        self.to(2)
                    elif since > 90:
                        self.to(9)
                elif self.state == 3:
                    if not self.add_serial_bridge() and since > 90:
                        self.to(9)

        def add_serial_bridge(self):
            device = nt_serial_device(self.a.case)
            device["chardev"] = "red1"
            if self.qmp("device_add", **device):
                self.to(2)
                return True
            return False

        def steps(self):
            a, q = self.a, self.g.q
            self.settle("boot", 60, 420)
            r = self.dead("boot")
            if r:
                ww.say(self.run, "FAILED at boot: " + r)
                return 3
            q.key("ctrl-alt-delete", 3)
            q.key("alt-u", 1)
            q.type("Administrator")
            q.key("ret")
            self.settle("logon", 30, 300)
            if self.shell == "explorer":
                q.key("ret", 3)      # the Welcome box
                q.key("ctrl-esc", 2)
                q.key("r", 2)
            else:
                q.key("alt-f", 1)
                q.key("r", 2)
            q.type("cmd\n")
            self.settle("cmd", 5, 60, 3)
            r = self.dead("cmd")
            if r:
                ww.say(self.run, "FAILED before the command: " + r)
                return 3
            q.type("a:\\errmode a:\\run.cmd\n" if errmode_case(a.system, a.case) else "a:\\run\n")
            self.shot("typed")
            late = plugged_late(a.case)
            kid = dev_id(a.case, "hid")
            if late and not self.qmp("device_add", driver=CASES[a.case]["device"], id=kid, bus=ctl()["kbd_bus"]):
                return 2
            t0 = time.time()
            img = os.path.join(self.run, "floppy.img")
            while time.time() - t0 < a.timeout * self.scale:
                try:
                    fl.get(img, "DONE.TXT")
                    break
                except (KeyError, OSError, ValueError):
                    pass
                r = self.dead("wait")
                if r:
                    ww.say(self.run, "GUEST STOPPED during the command: " + r)
                    return 3
                self.during()
                time.sleep(4)
            else:
                ww.say(self.run, "TIMEOUT: no DONE.TXT after %d s" % a.timeout)
                self.shot("timeout")
                return 2
            ww.say(self.run, "DONE.TXT arrived")
            if CASES[a.case].get("topology"):
                import hubtopo
                hubtopo.capture_usb(q, self.run)
            time.sleep(5)
            r = self.dead("after")
            if r:
                ww.say(self.run, "GUEST STOPPED after DONE: " + r)
                return 3
            if late:
                self.qmp("device_del", id=kid)
                time.sleep(5)
            q.key("ctrl-alt-delete", 3)
            q.key("alt-s", 3)
            q.key("ret", 2)
            self.settle("shutdown-end", 30, 240, 10)
            r = self.dead("shutdown-end")
            if r and not r.startswith("guest status shutdown"):
                ww.say(self.run, "GUEST STOPPED in shutdown: " + r)
                return 3
            return 0
    return NtRun


# ---------------------------------------------------------------- Windows 95 media

def fnv1a(text):
    """WINWDM.386's WkPnpIdHash: the 32-bit FNV-1a of the text in upper case."""
    h = 2166136261
    for ch in text.upper():
        h = ((h ^ ord(ch)) * 16777619) & 0xFFFFFFFF
    return h


def root_hub_ids(key="xhci"):
    """The root hub's devnode ids of a controller (W95_PCI's key), unqualified and qualified with its parent."""
    s = W95_PCI[key]
    return [s["hub"] + "\\0", s["hub"] + "\\%08X&0" % fnv1a(s["pci"] + "\\" + s["loc"])]


def w95_parts(case):
    """The devices a Windows 95 case has: msc, hid, ser (the combined case all three, in that order)."""
    c = W95[case]
    return c.get("parts") or ({"msc": "msc", "ser": "ser"}.get(c["kind"], "hid"),)


def w95_ctls(case):
    """The W95_PCI keys of the controllers a case has: the leg's, and the second UHCI for the combined case."""
    leg = W95_LEG[CONTROLLER[0]]
    return tuple(leg["ctl"]) + (tuple(leg["more_ctl"]) if W95[case]["kind"] == "combo" else ())


def w95_devs(case):
    """The QEMU -device values of the case's controllers."""
    leg = W95_LEG[CONTROLLER[0]]
    return tuple(leg["dev"]) + (tuple(leg["more_dev"]) if W95[case]["kind"] == "combo" else ())


def w95_at(case, part):
    """(bus, port, address, extra property) of a part's device in a case, as W95_AT has it."""
    return W95_AT[CONTROLLER[0]]["combo" if W95[case]["kind"] == "combo" else "one"][part]


def w95_instance(case, part=None):
    c = W95[case]
    part = part or w95_parts(case)[0]
    if part == "msc":
        # The device's serial string alone: QEMU's usb-storage answers one,
        # and WINWDM.386 made the devnode with it as the instance id (read
        # on 95 OSR2: "child USB\\VID_46F4&PID_0001\\RDCSTOR0001 of
        # USB\\RDCUXHCI_ROOT_HUB\\0").
        return ("USB\\VID_174C&PID_5106\\%s" if c.get("uas") else
                "USB\\VID_46F4&PID_0001\\%s") % STICK_SERIAL
    bus, port, addr, _ = w95_at(case, part)
    if part == "ser":
        return "USB\\VID_0403&PID_6001\\%s-%s-%d" % (FTDI_SERIAL, addr, port)
    return "USB\\VID_0627&PID_0001\\%s-%s-%d" % (HID_SERIAL[c["device"]], addr, port)


def w95_hid_class(case):
    """The keyboard's software key number (Class\\USB\\NNNN) in a Windows 95 case: after the controllers' and
    their root hubs' keys."""
    return 2 * len(w95_ctls(case))


def w95_pad_class(case):
    """The status case's second devnode's software key number: the one after the keyboard's."""
    return w95_hid_class(case) + 1


def w95_pad_instance(case):
    """The status case's second devnode: QEMU's usb-mouse on its own port, its instance as the keyboard's is made."""
    bus, _, addr, _ = w95_at(case, "hid")
    return "USB\\VID_0627&PID_0001\\%s-%s-%d" % (HID_SERIAL["usb-mouse"], addr, W95[case]["pad_port"])


def w95_hsrun():
    """HSRUN.BAT, the status case's reading, started at the shell's start: rdcuhcrd.exe, its output on COM1,
    waiting up to 240 s for the stand-in's device."""
    return "@ECHO OFF\nC:\\WINDOWS\\WINWDM\\RDCUHCRD.EXE 240 >COM1\n"


def w95_setup_reg(case, no_winwdm=False, system=None):
    if WINUSB95[0]:
        return w95_setup_reg_winusb(case)
    """WINWDM.386 registered as rdc-winwdm's installer registers it, and
    three devnodes given their hosted drivers as rdc-winwdm's readings give
    them (DevLoader *WDMKIT, NTMPDriver): the controller, its root hub and
    the USB device, each key written before the first start so that no
    New Hardware wizard runs. The serial case's driver key holds
    RdcUsbSerialVcomm 1, the VCOMM side's switch (record 0013, section
    7.1); the input and serial cases start the rig's program from the Run
    key at the shell's start. With no_winwdm, keep identification but omit
    the static host registration and all *WDMKIT DevLoader values."""
    c = W95[case]

    def node(key, desc, hwid, compat, driver_key):
        return ["[HKEY_LOCAL_MACHINE\\Enum\\%s]" % key,
                "\"Class\"=\"USB\"",
                "\"Driver\"=\"%s\"" % driver_key.replace("\\", "\\\\"),
                "\"DeviceDesc\"=\"%s\"" % desc,
                "\"Mfg\"=\"QEMU\"",
                "\"HardwareID\"=\"%s\"" % hwid.replace("\\", "\\\\"),
                "\"CompatibleIDs\"=\"%s\"" % compat.replace("\\", "\\\\"),
                "\"ConfigFlags\"=hex:00,00,00,00",
                ""]

    def cls(n, image, extra=()):
        return ["[HKEY_LOCAL_MACHINE\\System\\CurrentControlSet\\Services\\Class\\USB\\%04d]" % n,
                '"DriverDesc"="%s%s (RDC)"' % (image, "" if system == "98fe" else " hosted by WINWDM"),
                *([] if no_winwdm else ['"DevLoader"="%s"' % ("*ntkern" if system == "98fe" else "*WDMKIT")]),
                "\"NTMPDriver\"=\"%s\"" % image] + list(extra) + [""]
    lines = ["REGEDIT4", ""]
    if not no_winwdm and system != "98fe":
        lines += ["[HKEY_LOCAL_MACHINE\\System\\CurrentControlSet\\Services\\VxD\\WDMKIT]",
                  "\"StaticVxD\"=\"C:\\\\WINDOWS\\\\WINWDM\\\\WINWDM.386\"", ""]
    lines += ["[HKEY_LOCAL_MACHINE\\System\\CurrentControlSet\\Services\\Class\\USB]",
             "@=\"Universal serial bus controller\"", "\"Icon\"=\"-20\"", ""]
    # Each controller's key and its root hub's (0000 and 0001, the next two for a second controller), then one
    # key per device: the controllers' keys carry the INF's values for rdcuehci.sys, as the wizard leaves them.
    image = ctl()["image"]
    ctls = () if system == "98fe" else w95_ctls(case)
    for i, k in enumerate(ctls):
        values = [] if k == "xhci" else list(W95_EHCI_VALUES)
        if c.get("uas"):
            values += ['"RdcUsbForceBulkOnly"=hex:00,00,00,00']
        lines += cls(2 * i, image, values) + cls(2 * i + 1, image)
    dev_cls = {}
    for part in w95_parts(case):
        dev_cls[part] = 999 if system == "98fe" else 2 * len(ctls) + len(dev_cls)
        if part == "ser":
            lines += cls(dev_cls[part], "rdcuser.sys", ["\"RdcUsbSerialVcomm\"=dword:00000001"])
        elif part == "msc":
            lines += cls(dev_cls[part], "rdcumsc.sys")
        else:
            lines += cls(dev_cls[part], "rdcuhdu.sys",
                         ["\"RdcUsbHidPollMs\"=dword:%08x" % hs_seed(case, "w95")] if c.get("status") else [])
    if c.get("status"):
        # the second minidriver's devnode, with a software key of its own after the keyboard's
        lines += cls(w95_pad_class(case), "rdcupad.sys")
    for i, k in enumerate(ctls):
        s = W95_PCI[k]
        pci, rev = s["pci"], s["rev"]
        compat = "PCI\\CC_%s,PCI\\CC_%s" % (s["cc"], s["cc"][:4])
        if k == "xhci":
            compat = (pci + "&REV_01," + pci + ",PCI\\VEN_1B36&CC_0C0330,PCI\\VEN_1B36&CC_0C03,PCI\\VEN_1B36,"
                      "PCI\\CC_0C0330,PCI\\CC_0C03")
        lines += node(pci + "\\" + s["loc"], s["desc"],
                      pci + "&SUBSYS_11001AF4&REV_" + rev + "," + pci + "&SUBSYS_11001AF4," + pci + "&REV_" + rev +
                      "," + pci, compat, "USB\\%04d" % (2 * i))
        # The root hub under both forms of WINWDM.386's child id: "0" as the
        # hub answers it, and, from rdc-winwdm dev db0984a on, qualified with the
        # FNV-1a hash of its parent's devnode id (rdc-winwdm record 0004, section
        # 3.9), read on 95 OSR2 as USB\\RDCUXHCI_ROOT_HUB\\BA93C6D8&0.
        # (Hubs of one kind under more than one controller, the ICH9 companions and a second UHCI, have the
        # qualified id alone: the "0" form would be one devnode for all of them.)
        same = [x for x in ctls if W95_PCI[x]["hub"] == s["hub"]]
        for hub in root_hub_ids(k)[(1 if len(same) > 1 else 0):]:
            lines += node(hub, s["hubdesc"], s["hub"], s["hub"], "USB\\%04d" % (2 * i + 1))
    if "msc" in dev_cls:
        storage_key = "USB\\%04d" % dev_cls["msc"]
        if c.get("topology"):
            import hubtopo
            controller_key = "USB\\%04d" % (2 * ctls.index(CONTROLLER[0]) + 1)
            lines += hubtopo.w95_nodes(sys.modules[__name__], c["topology"], node, controller_key, storage_key)
            if any(disk[-1] == hubtopo.UAS_ID for disk in c["topology"][2]):
                lines += [r"[HKEY_LOCAL_MACHINE\System\CurrentControlSet\Services\RdcUsb]",
                          '"RdcUsbForceBulkOnly"=hex:00,00,00,00',
                          '"RdcUsbXhciStreamsOff"=hex:00,00,00,00', ""]
        else:
            lines += node(w95_instance(case, "msc"), "QEMU USB storage device",
                          "USB\\VID_46F4&PID_0001&REV_0000,USB\\VID_46F4&PID_0001",
                          "USB\\Class_08&SubClass_06&Prot_50,USB\\Class_08&SubClass_06,USB\\Class_08",
                          storage_key)
        # The guest's own leg, started at every logon in a DOS box, its
        # critical errors failed at once (COMMAND.COM /F): the search for the
        # stick's letter asks an empty CD drive too, which would otherwise
        # stop at "Not ready reading drive E" (read on 95 OSR2).
        lines += ["[HKEY_LOCAL_MACHINE\\Software\\Microsoft\\Windows\\CurrentVersion\\Run]",
                  "\"RdcStorLeg\"=\"%s\"" % W95_STRUN_CMD.replace("\\", "\\\\"), ""]
    if "ser" in dev_cls:
        # QEMU's usb-serial: bcdDevice 0400, class FFh (hw/usb/dev-serial.c)
        hw = "USB\\VID_0403&PID_6001"
        lines += node(w95_instance(case, "ser"), "QEMU USB SERIAL",
                      hw + "&REV_0400," + hw,
                      "USB\\Class_FF&SubClass_FF&Prot_FF,USB\\Class_FF&SubClass_FF,USB\\Class_FF",
                      "USB\\%04d" % dev_cls["ser"])
    if "hid" in dev_cls:
        lines += node(w95_instance(case, "hid"), "QEMU USB HID device",
                      "USB\\VID_0627&PID_0001&REV_0000,USB\\VID_0627&PID_0001",
                      "USB\\Class_03&SubClass_01,USB\\Class_03", "USB\\%04d" % dev_cls["hid"])
    if c.get("status"):
        lines += node(w95_pad_instance(case), "QEMU USB HID device (second minidriver)",
                      "USB\\VID_0627&PID_0001&REV_0000,USB\\VID_0627&PID_0001",
                      "USB\\Class_03&SubClass_01,USB\\Class_03", "USB\\%04d" % w95_pad_class(case))
    run = {"hidin": "C:\\\\WINDOWS\\\\WINWDM\\\\RDCUHIT.EXE",
           "hidst": "C:\\\\WINDOWS\\\\COMMAND.COM /C C:\\\\WINDOWS\\\\WINWDM\\\\HSRUN.BAT",
           "ser": "C:\\\\WINDOWS\\\\COMMAND.COM /C C:\\\\WINDOWS\\\\WINWDM\\\\SRRUN.BAT"}.get(c["kind"])
    if case == "ser-ports":
        run = W95_STRUN_CMD.replace(r"\ST\STRUN.BAT", r"\WINDOWS\WINWDM\SRRUN.BAT").replace("\\", "\\\\")
    if run:
        lines += ["[HKEY_LOCAL_MACHINE\\Software\\Microsoft\\Windows\\CurrentVersion\\Run]",
                  "\"RdcuRig\"=\"%s\"" % run, ""]
    text = "\n".join(lines) + "\n"
    if c.get("uas"):
        child = "RDCUMS\\GENDISK\\%08X&0" % fnv1a(w95_instance(case, "msc"))
        text += "\n".join([
            "[HKEY_LOCAL_MACHINE\\System\\CurrentControlSet\\Services\\Class\\Storage]",
            '@="Storage device"', '"Icon"="-9"', "",
            "[HKEY_LOCAL_MACHINE\\System\\CurrentControlSet\\Services\\Class\\Storage\\0000]",
            '"DevLoader"="*IOS"', '"PortDriver"="RDCUMSIO.PDR"', '"PreloadDrivers"=""', "",
            "[HKEY_LOCAL_MACHINE\\Enum\\" + child + "]", '"Class"="Storage"',
            '"Driver"="Storage\\\\0000"', '"HardwareID"="RDCUMS\\\\GenDisk"',
            '"DeviceDesc"="USB storage probe disk, test only (RDC)"',
            '"ConfigFlags"=hex:00,00,00,00', ""])
    if c.get("uas"):
        text = text.replace("VID_46F4&PID_0001", "VID_174C&PID_5106").replace("REV_0000", "REV_8000")
        text = text.replace("Class_08&SubClass_06&Prot_50", "Class_08&SubClass_06&Prot_62")
    return text


# Minimize the DOS box so CHOICE's BIOS waits do not starve the New Hardware
# wizard installing the stick's RDCUMS\GenDisk child. A single 95 OSR2 UHCI
# emulator reading with -icount shift=2 spent 69 percent of instruction samples
# in the BIOS yield loop; the drive appeared only after about 35 host minutes.
W95_STRUN_CMD = "C:\\WINDOWS\\COMMAND\\START.EXE /M C:\\WINDOWS\\COMMAND.COM /F /C C:\\ST\\STRUN.BAT"


def w95_seconds(case, controller):
    """Default run limit, allowing the older controllers time to install the disk child."""
    if case in USBBOOT:
        return USBBOOT_SECONDS
    if case in ("msc-stick", "combo") and controller in ("uhci", "ohci", "ehci"):
        return 3900
    return 900


R55_ENUM = r"HKEY_LOCAL_MACHINE\Enum\RDCUMS\GenDisk"
R55_CLASS = r"HKEY_LOCAL_MACHINE\System\CurrentControlSet\Services\Class\Storage"


def w95_r55_exports():
    lines = []
    for name, key in (("ENUM", R55_ENUM), ("CLASS", R55_CLASS)):
        path = r"C:\ST\R55" + name + ".REG"
        lines += ["if exist %s del %s" % (path, path),
                  r"C:\WINDOWS\COMMAND\START.EXE /W C:\WINDOWS\REGEDIT.EXE /E %s %s" % (path, key),
                  "echo ST R55-%s-BEGIN >COM1" % name, "if exist %s type %s >COM1" % (path, path),
                  "echo. >COM1", "echo ST R55-%s-END >COM1" % name]
    return lines


def w95_strun(combo=False, uas=False, native_b3=False, copy_only=False, release_r55=False):
    """STRUN.BAT: the storage case's guest side on Windows 95, run at logon
    in a DOS box (COMMAND.COM: no arithmetic; CHOICE for the waits; FC and
    FIND for the compares, as rdc-usb-windows's E0STICK.BAT does). Its lines
    go to COM1 as ST <word> ...; the host pulls the stick between
    ST PULL-WAIT and ST PLUG-WAIT. In the combined case the serial case's
    session follows ST END, its output redirected to COM1 (>COM1) as the
    batch file's own lines are and as SRRUN.BAT has it."""
    if uas:
        # Read the helper's own result after START /W. DOS may relay its
        # output only once the helper has closed its Win32 handles.
        return "\n".join([
            "@echo off", "if not exist C:\\ST\\RETURN.TXT goto attempt",
            'find "ok" C:\\ST\\RETURN.TXT >NUL', "if not errorlevel 1 goto end",
            ":attempt", "if exist C:\\ST\\RETURN.TXT del C:\\ST\\RETURN.TXT",
            "if exist C:\\ST\\STATUS.TXT del C:\\ST\\STATUS.TXT",
            "if exist C:\\ST\\PROBE.LOG del C:\\ST\\PROBE.LOG",
            "echo attempted>C:\\ST\\ATTEMPT.TXT",
            "C:\\WINDOWS\\COMMAND\\START.EXE /W /M C:\\WINDOWS\\WINWDM\\RST95.EXE",
            "if not exist C:\\ST\\STATUS.TXT goto failed",
            'find "exit ok" C:\\ST\\STATUS.TXT >NUL', "if errorlevel 1 goto failed",
            "echo ok>C:\\ST\\RETURN.TXT", "goto relay",
            ":failed", "echo failed>C:\\ST\\RETURN.TXT",
            ":relay", "if not exist C:\\ST\\PROBE.LOG goto end",
            'find "com1-dos-relay" C:\\ST\\STATUS.TXT >NUL', "if errorlevel 1 goto end",
            "type C:\\ST\\PROBE.LOG >COM1", ":end", ""])
    def find(word, label, letters="D E F G H I J K L M N"):
        return ["set N=", ":%s" % label, "set S=",
                "for %%%%d in (%s) do if exist %%%%d:\\TESTDATA.BIN set S=%%%%d" % letters,
                "if not \"%%S%%\"==\"\" goto %sgot" % label,
                "if \"%%N%%\"==\"%s\" goto %snone" % ("x" * 18, label),
                "choice /c:x /t:x,10 /n >NUL", "set N=%N%x"] + beat(word + "-%N%") + ["goto %s" % label,
                ":%snone" % label, "echo ST %s none >COM1" % word, "goto %send" % label,
                ":%sgot" % label, "echo ST %s %%S%% ok >COM1" % word]

    def beat(tag):
        # A heartbeat: a line with the guest's own clock (TIME's prompt, answered by the empty line), so that a
        # run shows whether Windows 95 itself goes on or stops while the batch file waits.
        return ["echo ST BEAT %s >COM1" % tag, "echo.|time >COM1"]

    def compare(word, a, b, label):
        return ["fc /b %s %s >C:\\ST\\FC.TXT" % (a, b), "find \"no differences\" C:\\ST\\FC.TXT >NUL",
                "if errorlevel 1 goto %sbad" % label, "echo ST %s ok >COM1" % word, "goto %sdone" % label,
                ":%sbad" % label, "echo ST %s fail >COM1" % word, ":%sdone" % label]
    lines = ["@echo off", "if exist C:\\ST\\DONE.TXT goto end", "echo x>C:\\ST\\DONE.TXT", "echo ST BEGIN >COM1"]
    lines += find("DRIVE", "f1")
    if release_r55:
        lines += w95_r55_exports()
    lines += ["dir %S%:\\ >C:\\ST\\DIR.TXT", "find \"TESTDATA\" C:\\ST\\DIR.TXT >NUL",
              "if errorlevel 1 goto dirbad", "echo ST DIR ok >COM1", "goto dirdone", ":dirbad",
              "echo ST DIR fail >COM1", ":dirdone"]
    lines += compare("READ", "C:\\ST\\TESTDATA.BIN", "%S%:\\TESTDATA.BIN", "r1")
    if copy_only:
        lines += ["echo ST COPY begin >COM1",
                  r"copy /b C:\ST\RAND.BIN %S%:\RAND1.BIN >NUL",
                  "if errorlevel 1 goto w1bad", "echo ST COPY ok >COM1",
                  r"copy /b %S%:\RAND1.BIN C:\ST\READBACK.BIN >NUL",
                  "if errorlevel 1 goto w1bad", "echo ST READBACK ok >COM1"]
        lines += compare("WRITE", r"C:\ST\RAND.BIN", r"C:\ST\READBACK.BIN", "w1")
        lines += [":f1end", "echo ST END >COM1", ":end"]
        return "\n".join(lines) + "\n"
    lines += ["echo ST COPY begin >COM1",
              "copy C:\\ST\\RAND.BIN %S%:\\RAND1.BIN >NUL",
              "echo ST COPY returned >COM1"]
    lines += compare("WRITE", "C:\\ST\\RAND.BIN", "%S%:\\RAND1.BIN", "w1")
    if native_b3:
        # START /W yields to Windows while the probe waits. The DOS box
        # relays each completed phase even on bases without a VCOMM COM1.
        def probe(phase):
            return ["if exist C:\\ST\\B3.LOG del C:\\ST\\B3.LOG",
                    "C:\\WINDOWS\\COMMAND\\START.EXE /W /M C:\\WINDOWS\\WINWDM\\RST95.EXE " + phase + " %S%",
                    "if exist C:\\ST\\B3.LOG type C:\\ST\\B3.LOG >COM1"]
        lines += ["echo ST B3 native >COM1", "echo ST PULL-WAIT >COM1"] + probe("G")
        lines += ["echo ST PLUG-WAIT >COM1"] + probe("R")
    else:
        lines += w95_dos_b3(beat, find)
    lines += [":f1end", "echo ST END >COM1"]
    if combo:
        p = "C:\\WINDOWS\\WINWDM\\RDCUSRSS.EXE "
        lines += [p + x + " >COM1" for x in ("note RUN-BEGIN", "wait COM3 300", "sess COM3", "gone COM3", "note RUN-END")]
    lines += [":end"]
    return "\n".join(lines) + "\n"


def w95_dos_b3(beat, find):
    # After the pull only the stick's own letter is asked: another (an empty
    # CD drive, E: on 95 OSR2) stops the batch file at "Not ready reading
    # drive E" whatever COMMAND.COM's /F (read on 95 OSR2).
    lines = ["echo ST PULL-WAIT >COM1"]
    for i in range(1, 7):
        lines += ["choice /c:x /t:x,10 /n >NUL"] + beat("pull-%d" % i)
    lines += ["set L=%S%", "set G=",
              "if exist %L%:\\TESTDATA.BIN set G=%L%",
              "if \"%G%\"==\"\" echo ST GONE ok >COM1", "if not \"%G%\"==\"\" echo ST GONE fail %G% >COM1",
              "echo ST PLUG-WAIT >COM1"]
    lines += find("DRIVE2", "f2", "%L%")
    return lines + [":f2end"]


def w95_srrun():
    """SRRUN.BAT, the serial case's session, started at the shell's start:
    every line on COM1 is the session program's own, its output redirected
    there (>COM1) as on 98 and ME: on one Windows 95 OSR2 reading the
    program's own open (-o COM1) gave no SR line although the session
    echoed. The port is waited for first, since it is added when the
    adapter starts."""
    p = "C:\\WINDOWS\\WINWDM\\RDCUSRSS.EXE "
    return "\n".join(["@ECHO OFF"] + [p + x + " >COM1" for x in ("note RUN-BEGIN", "wait COM3 300", "sess COM3",
                                                                  "gone COM3", "note RUN-END")]) + "\n"


# Where the set-up start puts each file: WINWDM.386 and the library hidclass.sys in WINWDM's own folder (from
# which it loads a library: rdc-winwdm's design record 0020), the drivers in System32\Drivers, the rig's programs
# beside WINWDM.386.
W95_PLACE = {"WINWDM.386": "WINWDM", "HIDCLASS.SYS": "WINWDM", "RDCUXHCI.SYS": "SYSTEM32\\DRIVERS",
             "RST95.EXE": "WINWDM", "RDCUEHCI.SYS": "SYSTEM32\\DRIVERS", "RDCUMSCW.INF": "INF",
             "RDCUXHCW.INF": "INF", "RDCUEHCW.INF": "INF",
             "RDCUHDU.SYS": "SYSTEM32\\DRIVERS", "RDCUSER.SYS": "SYSTEM32\\DRIVERS", "RDCUHIT.EXE": "WINWDM",
             "RDCUH16.COM": "WINWDM", "RDCUSRSS.EXE": "WINWDM", "SRRUN.BAT": "WINWDM",
             "RDCUPAD.SYS": "SYSTEM32\\DRIVERS", "RDCUHCRD.EXE": "WINWDM", "HSRUN.BAT": "WINWDM",
             "RDCUMSC.SYS": "SYSTEM32\\DRIVERS", "RDCUMSIO.PDR": "SYSTEM\\IOSUBSYS", "RDCUMSPC.INF": "INF",
             "WINUSB.VXD": "SYSTEM", "WIN4G.VXD": "SYSTEM", "WINDRVCI.DLL": "SYSTEM", "WINUSB.PDR": "SYSTEM\\IOSUBSYS"}
W95_PLACE.update({n.upper(): "WINWDM" for n in serports.FILES if n.endswith(".exe")})
W95_PLACE.update({"RDCUSER9.INF": "INF", "RDCUSRPD.VXD": "SYSTEM", "RDE9.COM": "WINWDM"})
W95_PLACE["RDCUMSIO.INF"] = r"INF\OTHER"
W95_PLACE.update({n: "INF" for n in ("WINUSB.INF", "WINUSBD.INF", "WINUSBH.INF", "WINUSBA.INF", "WINUSBV.INF",
                                     "WINUSBS.INF", "WINKBD.INF", "WINMOU.INF")})
# The child devnode's test INF (tests/guests/msprobe/RDCUMSPC.INF, which carries no file): in the INF folder, so
# that the device installer binds RDCUMS\GenDisk to the I/O Supervisor with RDCUMSIO.PDR, as on 98 and ME.
CHILD_INF = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "msprobe", "RDCUMSPC.INF")


# WINUSB control mode on Windows 95 (lane winusb-ctl; run_clswdm.py w95 --winusb DIR, DIR the release's bin\WIN9X
# folder): the storage case's stick read with WINUSB.VXD and WINUSB.PDR in place of WINWDM.386 and this project's
# drivers, as MANUAL.md section 3b has them installed (INSTUSB's copies; the INF files in the INF folder; the VxD
# loaded at boot, here by its StaticVxD key, which is what SYSTEM.INI's device= line comes to; the controller's
# devnode given the WINDRV driver's keys, as the device manager leaves them). The heartbeat is the same one.
WINUSB95 = [None]
WINUSB95_FILES = ("WINUSB.VXD", "WIN4G.VXD", "WINUSB.PDR", "WINDRVCI.DLL", "WINUSB.INF", "WINUSBD.INF", "WINUSBH.INF", "WINUSBA.INF",
                  "WINUSBV.INF", "WINUSBS.INF", "WINKBD.INF", "WINMOU.INF")


def w95_setup_reg_winusb(case):
    s = W95_PCI["xhci"]
    pci, rev = s["pci"], s["rev"]
    compat = (pci + "&REV_01," + pci + ",PCI\\VEN_1B36&CC_0C0330,PCI\\VEN_1B36&CC_0C03,PCI\\VEN_1B36,"
              "PCI\\CC_0C0330,PCI\\CC_0C03")
    q = lambda t: t.replace("\\", "\\\\")
    lines = ["REGEDIT4", "",
             "[HKEY_LOCAL_MACHINE\\System\\CurrentControlSet\\Services\\VxD\\WIN4G]",
             "\"StaticVxD\"=\"C:\\\\WINDOWS\\\\SYSTEM\\\\WIN4G.VXD\"", "",
             "[HKEY_LOCAL_MACHINE\\System\\CurrentControlSet\\Services\\VxD\\WINUSB]",
             "\"StaticVxD\"=\"C:\\\\WINDOWS\\\\SYSTEM\\\\WINUSB.VXD\"", "",
             "[HKEY_LOCAL_MACHINE\\System\\CurrentControlSet\\Services\\Class\\USB]",
             "@=\"Universal Serial Bus controllers\"", "\"Icon\"=\"2\"", "",
             "[HKEY_LOCAL_MACHINE\\System\\CurrentControlSet\\Services\\Class\\USB\\0000]",
             "\"DriverDesc\"=\"WINDRV WINUSB 1.3\"", "\"DevLoader\"=\"WINUSB.VXD\"", "\"Options\"=\"\"", "",
             "[HKEY_LOCAL_MACHINE\\Enum\\%s\\%s]" % (pci, s["loc"]),
             "\"Class\"=\"USB\"", "\"Driver\"=\"USB\\\\0000\"",
             "\"DeviceDesc\"=\"WINUSB USB 3.x xHCI eXtensible Host Controller\"", "\"Mfg\"=\"WINDRV\"",
             "\"HardwareID\"=\"%s\"" % q(pci + "&SUBSYS_11001AF4&REV_" + rev + "," + pci + "&SUBSYS_11001AF4," + pci +
                                          "&REV_" + rev + "," + pci),
             "\"CompatibleIDs\"=\"%s\"" % q(compat), "\"ConfigFlags\"=hex:00,00,00,00", ""]
    lines += ["[HKEY_LOCAL_MACHINE\\Software\\Microsoft\\Windows\\CurrentVersion\\Run]",
              "\"RdcStorLeg\"=\"%s\"" % W95_STRUN_CMD.replace("\\", "\\\\"), ""]
    return chr(10).join(lines) + chr(10)


def w95_native_b3(case):
    return case in ("msc-stick", "msc-r55-order") and not WINUSB95[0] and W95_CONTROL[0] == "none"


def w95_files(case, no_winwdm=False, native_b3=False, system=None):
    if WINUSB95[0]:
        return [n for n in WINUSB95_FILES]
    if no_winwdm:
        return []
    k = W95[case]["kind"]
    return [n.upper() for n in package_names("w95", case, system)] + (["SRRUN.BAT"] if k == "ser" else []) + \
        (["HSRUN.BAT"] if k == "hidst" else []) + \
        w95_dropped(["RDCUMSPC.INF"] if k in ("msc", "combo") and case != "msc-r55-release" else []) + (["RST95.EXE"] if native_b3 else [])


W95_APPROX_INI = b"\r\n[WINWDM]\r\nWdmApproximate=1\r\n"


def w95_needs_system(case):
    """The status cases: --system must be given, since w95_disk_import depends on it."""
    return case in W95 and W95[case]["kind"] == "hidst"


def w95_disk_import(case, system):
    """Whether SETUP.REG is imported under the installed disk's DOS at the run start: the first release's real-mode
    REGEDIT does not run under the boot floppy's (its cases read so far: ser-ports and the status cases)."""
    return system == "95rtm" and (case == "ser-ports" or W95[case]["kind"] == "hidst")


def w95_autoexec(case, msbv=False, no_winwdm=False, native_b3=False, wdm_approximate=False, system=None):
    lines = ["@ECHO OFF", "C:", "ECHO ##SETUP %s## > COM1" % case, "MD C:\\WINDOWS\\SYSTEM32",
             "MD C:\\WINDOWS\\SYSTEM32\\DRIVERS", "MD C:\\WINDOWS\\WINWDM"]
    if case == "msc-r55-release":
        lines += [r"MD C:\WINDOWS\INF\OTHER"]
    if case == "ser-ports":
        lines += [r"MD \E0", r"MD \WINDOWS\INF\OTHER"]
    for n in w95_files(case, no_winwdm, native_b3, system):
        lines += [r"COPY B:\%s C:\WINDOWS\%s\%s" % (n, W95_PLACE[n], n)]
        if case == "ser-ports":
            lines += ["IF ERRORLEVEL 1 GOTO SETUPFAIL"]
    if case == "ser-ports":
        lines += [r"COPY B:\RDCUSER9.INF \WINDOWS\INF\OTHER\RDCUSER9.INF",
                  "IF ERRORLEVEL 1 GOTO SETUPFAIL"]
        for directory in (r"\WINDOWS\INF", r"\WINDOWS\INF\OTHER"):
            for n in ("RDCUSER.SYS", "RDCUSRPD.VXD"):
                lines += [r"COPY B:\%s %s\%s" % (n, directory, n), "IF ERRORLEVEL 1 GOTO SETUPFAIL"]
    if W95[case]["kind"] in ("msc", "combo"):
        lines += ["MD C:\\ST",
                  "COPY B:\\STRUN.BAT C:\\ST\\STRUN.BAT",
                  "COPY B:\\TESTDATA.BIN C:\\ST\\TESTDATA.BIN",
                  "COPY B:\\RAND.BIN C:\\ST\\RAND.BIN",
                  "DIR C:\\ST > COM1"]
    if msbv:
        lines += msbv_autoexec_lines()
    if wdm_approximate:
        lines += [r"COPY /B C:\WINDOWS\SYSTEM.INI+B:\CAP.INI C:\WDMTEST.INI",
                  "IF ERRORLEVEL 1 GOTO SETUPFAIL",
                  r"COPY /B C:\WDMTEST.INI C:\WINDOWS\SYSTEM.INI",
                  "IF ERRORLEVEL 1 GOTO SETUPFAIL"]
    if w95_disk_import(case, system):
        # RTM's real-mode REGEDIT requires the installed disk's DOS.
        lines += [r"COPY B:\SETUP.REG \PORTSET.REG", "IF ERRORLEVEL 1 GOTO SETUPFAIL",
                  r"IF NOT EXIST \AUTOEXEC.BAT GOTO NOAUTO",
                  r"COPY /B B:\PORTSET.BAT+\AUTOEXEC.BAT \P95START.BAT",
                  "IF ERRORLEVEL 1 GOTO SETUPFAIL", "GOTO SETAUTO", ":NOAUTO",
                  r"COPY B:\PORTSET.BAT \P95START.BAT", "IF ERRORLEVEL 1 GOTO SETUPFAIL",
                  ":SETAUTO", r"COPY /Y \P95START.BAT \AUTOEXEC.BAT",
                  "IF ERRORLEVEL 1 GOTO SETUPFAIL"]
    else:
        lines += ["C:\\WINDOWS\\REGEDIT.EXE /L:C:\\WINDOWS\\SYSTEM.DAT /R:C:\\WINDOWS\\USER.DAT B:\\SETUP.REG"]
    lines += ["DIR C:\\WINDOWS\\WINWDM > COM1",
              "DIR C:\\WINDOWS\\SYSTEM32\\DRIVERS > COM1",
              "ECHO ##DONE## > COM1"]
    if wdm_approximate or case == "ser-ports" or w95_disk_import(case, system):
        lines += ["GOTO SETUPEND", ":SETUPFAIL", "ECHO ##SETUP-FAIL## > COM1", ":SETUPEND"]
    return "\n".join(lines) + "\n"


BOOT_DROP = ["JO.SYS", "AUTOEXEC.BAT", "CONFIG.SYS"]


def w95_media(ww, fl, pkg, boot, case, work, msbv=None, ini=None, no_winwdm=False, wdm_approximate=False, system=None):
    """The set-up start's boot floppy and data floppy; with msbv (and the edited SYSTEM.INI, ini) the VxD of
    --msbv installed as well. With no_winwdm, only identification, marker and data files accompany it."""
    fs = ww.Fat12(open(boot, "rb").read())
    for n in BOOT_DROP:
        fs.delete(n)
    release_r55 = case == "msc-r55-release"
    copy_only = release_r55 or case == "msc-depth1" or W95_CONTROL[0] == "copy-only"
    # usbboot-xhci reuses this setup with packages that need no native probe.
    native_b3 = (not no_winwdm and w95_native_b3(case) and
                 os.path.isfile(os.path.join(pkg, "RST95.EXE")))
    fs.add("AUTOEXEC.BAT", crlf(w95_autoexec(case, msbv=bool(msbv), no_winwdm=no_winwdm, native_b3=native_b3,
                                            wdm_approximate=wdm_approximate, system=system)))
    fs.add("CONFIG.SYS", crlf("FILES=30\n"))
    if msbv:
        msbv_boot(fs, msbv)
    os.makedirs(work, exist_ok=True)
    a = os.path.join(work, "boot-a.img")
    with open(a, "wb") as f:
        f.write(fs.img)
    stage = os.path.join(work, "floppy-files")
    os.makedirs(stage, exist_ok=True)
    files = []
    names = [] if no_winwdm else package_names("w95", case, system)
    for n in names + (["RST95.EXE"] if native_b3 else []):
        shutil.copyfile(os.path.join(pkg, n), os.path.join(stage, n.upper()))
        files.append(os.path.join(stage, n.upper()))
    if not no_winwdm and W95[case].get("uas"):
        with open(os.path.join(stage, uas_controller_name().upper()), "wb") as f:
            f.write(uas_controller_inf(read(os.path.join(pkg, uas_controller_name()))))
    made = {"SETUP.REG": w95_setup_reg(case, no_winwdm, system)}
    if w95_disk_import(case, system):
        made["PORTSET.BAT"] = "\n".join([
            "@ECHO OFF", r"IF NOT EXIST \PORTSET.REG GOTO PORTSETEND",
            r"\WINDOWS\REGEDIT.EXE \PORTSET.REG",
            r"IF NOT ERRORLEVEL 1 DEL \PORTSET.REG", ":PORTSETEND", ""])
    if wdm_approximate:
        cap = os.path.join(stage, "CAP.INI")
        with open(cap, "wb") as f:
            f.write(W95_APPROX_INI)
        files.append(cap)
    if W95[case]["kind"] == "ser":
        made["SRRUN.BAT"] = serports.batch(system == "98fe") if case == "ser-ports" else w95_srrun()
    if W95[case]["kind"] == "hidst":
        made["HSRUN.BAT"] = w95_hsrun()
    if W95[case]["kind"] in ("msc", "combo"):
        topology = W95[case].get("topology")
        if topology:
            import hubtopo
            made["STRUN.BAT"] = hubtopo.guest_lines(sys.modules[__name__], topology, nt=False)
        else:
            made["STRUN.BAT"] = w95_strun(W95[case]["kind"] == "combo", W95[case].get("uas", False),
                                         native_b3, copy_only=copy_only, release_r55=release_r55)
        if "RDCUMSPC.INF" in w95_files(case, no_winwdm, native_b3):
            shutil.copyfile(CHILD_INF, os.path.join(stage, "RDCUMSPC.INF"))
            files.append(os.path.join(stage, "RDCUMSPC.INF"))
        for n, b in w95_data_files(case).items():
            with open(os.path.join(stage, n), "wb") as f:
                f.write(b)
            files.append(os.path.join(stage, n))
    if msbv:
        files += msbv_stage(stage, msbv, ini)
    for n, text in sorted(made.items()):
        with open(os.path.join(stage, n), "wb") as f:
            f.write(crlf(text))
        files.append(os.path.join(stage, n))
    size = sum((os.path.getsize(p) + 511) // 512 * 512 for p in files)
    if size > FLOPPY_BYTES:
        raise SystemExit("the data floppy's files take %d bytes, more than %d" % (size, FLOPPY_BYTES))
    b = os.path.join(work, "data-b.img")
    fl.make(b, files, label="CLSWDM")
    return a, b


def w95_run_args(ww, case, run, p, disk, system=None):
    """QEMU's arguments for the run start of an input or serial case, QMP
    left out (Guest adds it): run_wwusbd.py's Windows 95 machine with its
    VGA given an id, vga0, and the USB device bound to it (display=vga0).
    QEMU gives an input event sent for a console to a device bound to that
    console, and one sent for none to the devices bound to none: so the
    rig's events for vga0 reach the USB device alone, and its HMP sendkey
    and unnamed pointer events the PS/2 keyboard and mouse alone, whichever
    device the guest used last. The device sits on the controller's port 1,
    named, so that the serial adapter plugged again has its first instance
    id and registry key again."""
    c = W95[case]
    args = list(ww.W95_ARGS)
    if system == "98fe":
        args[args.index("-machine") + 1] += ",acpi=off"
        args[args.index("-cpu") + 1] = "pentium3"
        args[args.index("-m") + 1] = "256"
        args[args.index("-icount") + 1] = "shift=1"
    i = args.index("-vga")
    args[i:i + 2] = ["-vga", "none", "-device", "VGA,id=vga0"]
    args += ["-drive", "file=%s,format=qcow2,if=ide,index=0" % disk, "-boot", "c"]
    for d in w95_devs(case):
        args += ["-device", d]
    if c["kind"] == "ser":
        bus, port, _, _ = w95_at(case, "ser")
        args += ["-chardev", "socket,id=ser0,host=127.0.0.1,port=%d,server=on,wait=off" % p["serial"],
                 "-device", "usb-serial,id=dev1,bus=%s,port=%d,chardev=ser0" % (bus, port),
                 "-trace", "usb_serial_*", "-D", os.path.join(run, "qtrace.log")]
    else:
        # QEMU's usb-mouse has no display property (usb-kbd and usb-tablet have): unbound, it takes the
        # pointer events of no console, which the guest's USB mouse gets once its driver polls it
        bind = "" if c["device"] == "usb-mouse" else ",display=vga0"
        bus, port, _, extra = w95_at(case, "hid")
        args += ["-device", "%s,id=dev1,bus=%s,port=%d%s%s" % (c["device"], bus, port, bind, extra)]
        if c["reading"] == "V1":
            # A trace event on from the start, so that QEMU writes the log; the one read (a control
            # request's setup stage) is turned on by QMP around the lock keys alone.
            args += ["-trace", "usb_xhci_reset", "-D", os.path.join(run, "ltrace.log")]
    args += ["-serial", "file:" + os.path.join(run, "run-serial.log"),
             "-debugcon", "file:" + os.path.join(run, "run-debugcon.log")]
    return args


def png_size(path):
    """(width, height) of a PNG from its IHDR, or None."""
    try:
        with open(path, "rb") as f:
            b = f.read(24)
    except OSError:
        return None
    if len(b) < 24 or b[:8] != b"\x89PNG\r\n\x1a\n":
        return None
    return int.from_bytes(b[16:20], "big"), int.from_bytes(b[20:24], "big")


class Halt(Exception):
    """A step's wait ended without what it waited for, or QEMU ended."""


def kev(qcode, down):
    return {"type": "key", "data": {"down": down, "key": {"type": "qcode", "data": qcode}}}


class Drive:
    """The run start of a Windows 95 input or serial case: QEMU running, its
    logs read, and the steps of the case."""

    def __init__(self, ww, g, run, case):
        self.ww, self.g, self.run, self.case = ww, g, run, case
        self.marks = 0
        self.exited = False
        self.state, self.t_state = 0, time.time()

    def debug(self):
        return read(os.path.join(self.run, "run-debugcon.log"))

    def serial(self):
        return read(os.path.join(self.run, "run-serial.log"))

    def say(self, msg):
        self.ww.say(self.run, msg)

    def alive(self):
        if self.g.p.poll() is not None:
            self.exited = True
            with open(os.path.join(self.run, "run-exited.txt"), "w") as f:
                f.write("QEMU ended by itself, exit %s\n" % self.g.p.returncode)
            raise Halt("QEMU ended by itself")

    def wait(self, pred, limit, what):
        t0 = time.time()
        while True:
            self.alive()
            self.tick()
            if pred():
                self.say("seen: %s (%.0f s)" % (what, time.time() - t0))
                return
            if time.time() - t0 > limit:
                raise Halt("no %s in %d s" % (what, limit))
            time.sleep(2)

    def pause(self, s):
        end = time.time() + s
        while time.time() < end:
            self.alive()
            time.sleep(min(0.5, max(0.0, end - time.time())))

    def qmp(self, name, /, **args):
        try:
            self.g.q.cmd(name, **args)
            return True
        except Exception as e:
            self.say("QMP %s %s: %s" % (name, json.dumps(args), e))
            return False

    def usb(self, *events):
        self.qmp("input-send-event", device="vga0", events=list(events))

    def tap(self, *keys):
        """A chord on the USB keyboard: each key down in order, then up in reverse."""
        self.say("USB keys %s" % "+".join(keys))
        self.usb(*[kev(k, True) for k in keys])
        time.sleep(0.15)
        self.usb(*[kev(k, False) for k in reversed(keys)])
        self.pause(1)

    def hold(self, key, s):
        self.say("USB key %s held %s s" % (key, s))
        self.usb(kev(key, True))
        self.pause(s)
        self.usb(kev(key, False))

    def sendkey(self, k):
        """Keys on the PS/2 keyboard (HMP sendkey goes to no console)."""
        self.say("PS/2 keys %s" % k)
        self.g.q.key(k, 0.3)

    def btn(self, button, down, usb=True):
        self.say("%s button %s %s" % ("USB" if usb else "PS/2", button, "down" if down else "up"))
        ev = [{"type": "btn", "data": {"down": down, "button": button}}]
        if usb:
            self.usb(*ev)
        else:
            self.qmp("input-send-event", events=ev)

    def click(self, button):
        self.btn(button, True)
        self.pause(0.5)
        self.btn(button, False)
        self.pause(2)

    def rel(self, dx, dy, usb=True):
        ev = [{"type": "rel", "data": {"axis": "x", "value": dx}}, {"type": "rel", "data": {"axis": "y", "value": dy}}]
        if usb:
            self.usb(*ev)
        else:
            self.qmp("input-send-event", events=ev)

    def abs(self, fx, fy):
        """The tablet at a fraction of its range, 0 to 0x7FFF on each axis (QEMU's absolute range)."""
        self.say("USB tablet at %.2f %.2f" % (fx, fy))
        self.usb({"type": "abs", "data": {"axis": "x", "value": int(round(fx * 0x7FFF))}},
                 {"type": "abs", "data": {"axis": "y", "value": int(round(fy * 0x7FFF))}})

    def mark(self):
        """Ctrl+Alt+F11 on the PS/2 keyboard: rdcuhit.exe's mark, waited for."""
        n = self.marks + 1
        self.sendkey("ctrl-alt-f11")
        self.wait(lambda: ("HT MARK n=%d\r" % n) in self.debug() or ("HT MARK n=%d\n" % n) in self.debug(),
                  90, "HT MARK n=%d" % n)
        self.marks = n
        self.pause(2)

    def run_box(self, line):
        """A command started from the Start menu's Run box, typed on the PS/2 keyboard."""
        self.sendkey("ctrl-esc")
        self.pause(3)
        self.sendkey("r")
        self.pause(4)
        self.say("PS/2 typed: %s" % line)
        self.g.q.type(line, 0.2)
        self.sendkey("ret")

    def shot(self, label, full_screen=None):
        path = os.path.abspath(os.path.join(self.run, "%s.png" % label))
        deadline = time.monotonic() + 30
        while True:
            captured = self.qmp("screendump", filename=path, format="png")
            size = png_size(path) if captured else None
            if (full_screen is None or (size is not None and _text_mode(size) == full_screen)
                    or time.monotonic() >= deadline):
                break
            self.pause(1)
        time.sleep(1)
        with open(os.path.join(self.run, "shots.txt"), "a") as f:
            f.write("%s %s\n" % (label, "%dx%d" % size if size else "none"))

    def offset(self, label):
        """Where the debug console's text (as read() gives it) stands now, in offsets.txt, so that a
        check can read what came between two steps."""
        with open(os.path.join(self.run, "offsets.txt"), "a") as f:
            f.write("%s %d\n" % (label, len(self.debug())))

    def trace(self, name, on):
        self.qmp("trace-event-set-state", name=name, enable=on)

    native_ports = False

    def tick(self):
        """The serial case's removal: when the session program waits on a read, the adapter
        is taken away; once it waits for the port again, plugged back on port 1."""
        if W95[self.case]["kind"] != "ser":
            return
        com = self.debug() if self.native_ports else self.serial()
        since = time.time() - self.t_state
        bus, port, _, _ = w95_at(self.case, "ser")
        pull = "SERPORTS PULL-WAIT" if self.native_ports else "SR GONE-WAIT"
        if self.state == 0 and pull in com:
            time.sleep(3)
            if self.qmp("device_del", id="dev1"):
                self.say("adapter taken away")
                self.state, self.t_state = 1, time.time()
        elif self.state == 1 and ((self.native_ports or "SR GONE-REOPEN-WAIT" in com) and since > 10 or since > 60):
            self.say("adapter plugged again")
            if self.qmp("device_add", driver="usb-serial", id="dev1", bus=bus, port=str(port), chardev="ser0"):
                if self.case == "ser-ports":
                    self.say("adapter replugged")
                self.state, self.t_state = 2, time.time()
            elif since > 90:
                self.state = 9


def hid_ready(d, seconds):
    """The HID device's outcome and rdcuhit.exe's start, then a settle."""
    dev = r"^WINWDM PnP: " + re.escape("USB\\VID_0627&PID_0001\\") + r"\S*: (START_DEVICE|not started)"
    d.wait(lambda: re.search(dev, d.debug(), re.M) is not None and "HT READY" in d.debug(), seconds,
           "the HID device's outcome and HT READY")
    d.pause(15)


def steps_keys(d, seconds):
    """V1 (record 0035, section 2.9): the USB keyboard's keys into the rig's window, then into an MS-DOS box."""
    hid_ready(d, seconds)
    d.mark()                                    # 1: letters and Shift
    for k in ("a", "b", "c"):
        d.tap(k)
    d.tap("shift", "a")
    d.mark()                                    # 2: the E0 keys
    for k in ("up", "down", "left", "right", "insert", "kp_enter", "kp_divide"):
        d.tap(k)
    d.mark()                                    # 3: Pause and Ctrl+Pause
    d.tap("pause")
    d.tap("ctrl", "pause")
    d.mark()                                    # 4: Print Screen
    d.tap("print")
    d.pause(4)
    d.mark()                                    # 5: Alt+Print Screen
    d.tap("alt", "print")
    d.pause(4)
    d.mark()                                    # 6: a held key's repeat
    d.hold("x", 3)
    d.pause(2)
    d.mark()                                    # 7: the lock keys and the light
    d.trace("usb_xhci_fetch_trb", True)
    d.tap("caps_lock")
    d.pause(3)
    d.tap("caps_lock")
    d.pause(3)
    d.tap("num_lock")
    d.pause(3)
    d.trace("usb_xhci_fetch_trb", False)
    d.run_box("notepad")                        # a second window for Alt+Tab, before mark 8 so that its
    d.pause(10)                                 # PS/2 Ctrl+Esc falls in no mark of the USB keys
    d.mark()                                    # 8: Ctrl+Esc
    d.tap("ctrl", "esc")
    d.pause(3)
    d.sendkey("esc")
    d.pause(2)
    d.mark()                                    # 9: Alt+Tab
    d.tap("alt", "tab")
    d.pause(3)
    d.mark()                                    # 10: Ctrl+Alt+Del
    d.shot("cad-before")
    d.tap("ctrl", "alt", "delete")
    d.pause(5)
    d.shot("cad-usb")
    d.sendkey("esc")
    d.pause(3)
    d.mark()                                    # 11: a PS/2 keyboard typing beside it
    d.usb(kev("w", True))
    d.pause(0.3)
    d.sendkey("q")
    d.usb(kev("w", False))
    d.pause(2)
    d.mark()                                    # 12: an MS-DOS box
    d.run_box(BOX + " k")
    d.wait(lambda: "HD START K" in d.debug(), 120, "HD START K")
    d.pause(4)
    for k in ("a", "b", "c", "up", "insert", "kp_enter"):
        d.tap(k)
    d.sendkey("1")
    d.pause(2)
    d.shot("dos-window")
    d.tap("alt", "ret")
    d.pause(8)
    d.shot("dos-full", full_screen=True)
    d.sendkey("2")
    d.pause(2)
    d.tap("d")
    d.tap("right")
    d.tap("alt", "ret")
    d.pause(8)
    d.shot("dos-back", full_screen=False)
    d.tap("esc")
    d.wait(lambda: "HD END" in d.debug(), 60, "HD END")
    d.mark()                                    # 13: PS/2 Close Program control
    d.shot("cad-ps2-before")
    d.sendkey("ctrl-alt-delete")
    d.pause(5)
    d.shot("cad-ps2")
    d.sendkey("esc")


def steps_mouse(d, seconds):
    """V2: the USB mouse's motion and buttons in Windows, the PS/2 mouse beside it, INT 33h in an MS-DOS box."""
    hid_ready(d, seconds)
    d.mark()                                    # 1: motion right and down
    for _ in range(6):
        d.rel(20, 12)
        d.pause(0.4)
    d.pause(2)
    d.mark()                                    # 2: left and right buttons
    d.click("left")
    d.click("right")
    d.mark()                                    # 3: the PS/2 mouse, left and up
    for _ in range(6):
        d.rel(-20, -12, usb=False)
        d.pause(0.4)
    d.pause(2)
    d.mark()                                    # 4: INT 33h, full screen
    d.run_box(BOX + " m")
    d.wait(lambda: "HD M24" in d.debug(), 120, "HD M24")
    d.pause(3)
    d.sendkey("alt-ret")
    d.pause(8)
    d.shot("dos-full", full_screen=True)
    for _ in range(6):
        d.rel(16, 8)
        d.pause(0.4)
    d.pause(2)
    d.btn("left", True)
    d.pause(2)
    d.btn("left", False)
    d.pause(3)
    d.sendkey("esc")
    d.wait(lambda: "HD END" in d.debug(), 60, "HD END")


def steps_buttons(d, seconds):
    """V3: a PS/2 and a USB button held across each other, in both orders."""
    hid_ready(d, seconds)
    d.mark()                                    # 1: PS/2 left held, USB right
    d.btn("left", True, usb=False)
    d.pause(1.5)
    d.btn("right", True)
    d.pause(1.5)
    d.btn("left", False, usb=False)
    d.pause(1.5)
    d.btn("right", False)
    d.pause(2)
    d.mark()                                    # 2: USB left held, PS/2 right
    d.btn("left", True)
    d.pause(1.5)
    d.btn("right", True, usb=False)
    d.pause(1.5)
    d.btn("left", False)
    d.pause(1.5)
    d.btn("right", False, usb=False)
    d.pause(3)


def steps_middle(d, seconds):
    """V4: the USB mouse's middle button, with left and right as the control."""
    hid_ready(d, seconds)
    d.mark()
    d.click("left")
    d.mark()
    d.click("right")
    d.mark()
    d.click("middle")
    d.pause(2)


def steps_tablet(d, seconds):
    """V5: the tablet's absolute position in Windows, with an MS-DOS box windowed, full screen and behind."""
    hid_ready(d, seconds)
    d.mark()                                    # 1: two positions
    d.abs(0.25, 0.25)
    d.pause(3)
    d.abs(0.75, 0.5)
    d.pause(3)
    d.mark()                                    # 2: the tablet's button at the centre
    d.abs(0.5, 0.5)
    d.pause(2)
    d.click("left")
    d.mark()                                    # 3: an MS-DOS box windowed and in front, then full screen
    d.run_box(BOX + " m")
    d.wait(lambda: "HD START M" in d.debug(), 120, "HD START M")
    d.pause(4)
    d.abs(0.3, 0.3)
    d.pause(4)
    d.sendkey("alt-ret")
    d.pause(8)
    d.shot("dos-full", full_screen=True)
    d.offset("full-begin")
    d.abs(0.6, 0.6)
    d.pause(4)
    d.offset("full-end")
    d.sendkey("alt-ret")
    d.pause(8)
    d.sendkey("alt-tab")                        # the rig's window in front, the box behind it
    d.pause(4)
    d.mark()                                    # 4: the box behind
    d.abs(0.4, 0.7)
    d.pause(4)


def steps_serial(d, seconds):
    """S4: SRRUN.BAT's session to its end, the adapter taken away and plugged again on the way (tick)."""
    if d.case == "ser-ports":
        if not serports.drive(d, seconds):
            raise Halt("no SR RUN-END in %d s; see the latest complete Ports snapshot" % seconds)
    else:
        d.wait(lambda: "SR RUN-END" in d.serial(), seconds + 600, "SR RUN-END")
    d.pause(5)


STEPS = {"hid-keys": steps_keys, "hid-mouse": steps_mouse, "hid-buttons": steps_buttons,
         "hid-middle": steps_middle, "hid-tablet": steps_tablet, "ser-ftdi": steps_serial, "ser-ports": steps_serial}


def w95_drive(ww, a, run, disk):
    if a.case == "ser-ports" and a.system != "98fe":
        sys.path.insert(0, os.path.join(os.path.abspath(a.windows or
                         os.environ.get("RDCU_WINDOWS") or os.path.join(REPO, "..", "rdc-usb-windows")),
                         "tests", "guests", "installer"))
    p = ports(a.port)
    for n in ("run-serial.log", "run-debugcon.log"):
        open(os.path.join(run, n), "wb").close()
    g, echo, rc = None, None, 2
    try:
        g = ww.Guest(a.qemu, w95_run_args(ww, a.case, run, p, disk, a.system), run, p["qmp"], "run")
        if W95[a.case]["kind"] == "ser":
            echo = Echo(p["serial"], os.path.join(run, "echo.log"))
            echo.start()
        d = Drive(ww, g, run, a.case)
        d.native_ports = a.case == "ser-ports" and a.system == "98fe"
        if a.case == "ser-ports" and not d.native_ports:
            import inst_w95

            d.ports_installer = inst_w95
        t0 = time.time()
        try:
            STEPS[a.case](d, a.seconds)
            rc = 0
        except Halt as e:
            ww.say(run, "STOPPED: %s" % e)
            rc = 3 if d.exited else 2
        ww.say(run, "run start: %.0f s, %s" % (time.time() - t0, "every step ran" if rc == 0 else "ended early"))
        if not d.exited:
            g.shot(os.path.join(run, "run-final.png"))
    finally:
        if g:
            g.quit()
            ww.say(run, "QEMU ended")
        if echo:
            echo.stop = True
            echo.join(10)
    return rc


def w95_go(ww, fl, a):
    run = os.path.abspath(a.run)
    os.makedirs(run, exist_ok=True)
    disk = os.path.join(run, "disk.qcow2")
    if W95[a.case].get("status"):
        hs_seed_note(run, hs_seed(a.case, "w95"))
    ww.overlay(ww.qemu_img_for(a.qemu), a.base, disk)
    ww.say(run, "overlay on %s" % a.base)
    ini = None
    if getattr(a, "msbv", None):
        ini = msbv_ini(ww, a, run, disk)
        if ini is None:
            ww.say(run, "no %s on the installed disk: the VxD of --msbv cannot be installed" % MSBV_INI)
            os.remove(disk)
            return 4
    fa, fb = w95_media(ww, fl, a.pkg, a.boot, a.case, run, getattr(a, "msbv", None), ini,
                       wdm_approximate=getattr(a, "wdm_approximate", False), system=a.system)
    drive = ["-drive", "file=%s,format=qcow2,if=ide,index=0" % disk]
    try:
        ok = ww.w95_boot(a, run, "setup", drive + ["-drive", "file=%s,format=raw,if=floppy,index=0" % fa,
                                                    "-drive", "file=%s,format=raw,if=floppy,index=1" % fb,
                                                    "-boot", "a"], 600,
                         lambda s, d: b"##DONE##" in s or b"##SETUP-FAIL##" in s)
        if not ok or "##SETUP-FAIL##" in read(os.path.join(run, "setup-serial.log")):
            ww.say(run, "the set-up start did not end with ##DONE##")
            return 2
        if W95[a.case].get("topology"):
            import hubtopo
            return hubtopo.w95_run(sys.modules[__name__], ww, a, run, drive, W95[a.case]["topology"])
        if W95[a.case]["kind"] == "msc":
            if getattr(a, "msbv", None):
                msbv_snapshot(ww, a, run, disk)
            return w95_sto_run(ww, a, run, drive, disk)
        if W95[a.case]["kind"] == "combo":
            return w95_combo_run(ww, a, run, drive)
        if W95[a.case]["kind"] == "hidst":
            # rdcuhcrd.exe's last line ends the run start
            if not ww.w95_boot(a, run, "run", drive + w95_hid_devs(a.case), a.seconds,
                               lambda serial, debug: re.search(rb"^HS END", serial, re.M) is not None):
                ww.say(run, "the run start ended without rdcuhcrd.exe's HS END")
                return 3 if os.path.exists(os.path.join(run, "run-exited.txt")) else 2
            return 0
        if W95[a.case]["kind"] != "hid":
            return w95_drive(ww, a, run, disk)
        dev = re.escape(b"USB\\VID_0627&PID_0001\\")

        def done(serial, debug):
            # The instance id holds colons ("68284-0000:00:05.0-1") and no space.
            return re.search(rb"^WINWDM PnP: " + dev + rb"\S*: (START_DEVICE|not started)", debug, re.M) is not None
        if not ww.w95_boot(a, run, "run", drive + w95_hid_devs(a.case), a.seconds, done):
            ww.say(run, "the run start ended without the HID device's outcome")
            return 3 if os.path.exists(os.path.join(run, "run-exited.txt")) else 2
        return 0
    finally:
        for f in (() if W95[a.case].get("uas") else
                  (disk, os.path.join(run, "stick.qcow2"), os.path.join(run, "stick.raw"))):
            try:
                os.remove(f)
            except OSError:
                pass


def w95_hid_devs(case):
    """The hid-kbd case's run start: boot from the disk, the controller's devices and the keyboard on them."""
    bus, port, _, extra = w95_at(case, "hid")
    devs = ["-boot", "c"]
    for d in w95_devs(case):
        devs += ["-device", d]
    devs += ["-device", "%s,id=dev1,bus=%s,port=%d%s" % (W95[case]["device"], bus, port, extra)]
    if W95[case].get("status"):
        devs += ["-device", "usb-mouse,id=dev2,bus=%s,port=%d%s" % (bus, W95[case]["pad_port"], extra)]
    return devs


def w95_sto_args(ww, case, run, drive, stick):
    serial = os.path.join(run, "run-serial.log")
    debug = os.path.join(run, "run-debugcon.log")
    mbus, mport, _, _ = w95_at(case, "msc")
    args = ww.W95_ARGS + drive + ["-boot", "c"]
    for d in w95_devs(case):
        if W95[case].get("uas") and CONTROLLER[0] == "xhci":
            d += ",p2=0,p3=4"
        args += ["-device", d]
    args += (uas_args(stick) if W95[case].get("uas") else
             stick_args(stick, mbus, mport, attached=case != "msc-depth1"))
    if W95[case].get("uas"):
        args += uas_trace(run)
    args += ["-serial", "file:" + serial, "-debugcon", "file:" + debug]
    return args


def w95_sj_status(raw):
    """Read STRUN.BAT and RST95.EXE status from the boot disk's FAT16 volume."""
    import ntboot
    fs = ntboot.Fat16(raw, write=False)
    files = {}
    try:
        for name in ("ATTEMPT", "STATUS", "RETURN"):
            try:
                files[name.lower()] = fs.read_file("ST\\" + name + ".TXT").decode("ascii", "replace").splitlines()
            except KeyError:
                files[name.lower()] = []
    finally:
        fs.close()
    status = [line for line in files["status"] if line != "com1-dos-relay" and
              not re.fullmatch(r"com1-open-(?:last-)?error=[0-9]+", line)]
    returned = files["return"]
    failures = ("com1-open-failed", "com1-write-failed", "com1-short-write")
    if files["attempt"] != ["attempted"]:
        outcome = "not-attempted"
    elif not status:
        outcome = "helper-no-entry" if returned else "launch-incomplete"
    elif status[0] != "entered":
        outcome = "invalid-helper-status"
    elif len(status) >= 2 and status[1] in failures:
        outcome = status[1]
    elif status == ["entered", "exit failed"]:
        outcome = "helper-failed"
    elif status == ["entered", "exit ok"]:
        outcome = "ok" if returned == ["ok"] else "batch-incomplete"
    else:
        outcome = "helper-incomplete"
    return dict(files, outcome=outcome)


def depth1_hub_ready(log):
    hub = r"^WINWDM PnP: USB\\RDCUXHCI_ROOT_HUB\\\S+: "
    return (re.search(hub + r"START_DEVICE 00000000$", log, re.M) is not None and
            re.search(hub + r"Register_Device_Driver leave devnode [0-9a-f]+ result 0$", log, re.M | re.I)
            is not None)


def w95_plug_stick(cmd, bus, port):
    cmd("device_add", driver="usb-storage", id="dev1", bus=bus, drive="stk", removable=True,
        serial=STICK_SERIAL, **({} if port is None else {"port": str(port)}))


def w95_sto_run(ww, a, run, drive, disk):
    """The storage case's run start on Windows 95: the stick on qemu-xhci
    from power-on; STRUN.BAT's lines read from COM1 every 3 s; the stick
    pulled at ST PULL-WAIT and put back at ST PLUG-WAIT; the start ends at
    ST END or the limit. Then the file the guest wrote is read back from
    the stick's image on the host (readback.json)."""
    qimg = ww.qemu_img_for(a.qemu)
    stick = stick_image(qimg, a.case, run)
    serial = os.path.join(run, "run-serial.log")
    debug = os.path.join(run, "run-debugcon.log")
    for f in (serial, debug):
        open(f, "wb").close()
    mbus, mport, _, _ = w95_at(a.case, "msc")
    args = w95_sto_args(ww, a.case, run, drive, stick)
    g = ww.Guest(a.qemu, args, run, a.port, "run")
    t0, state, finished, cut = time.time(), 0, False, None
    tick, ticks = None, 0
    late_plug = a.case == "msc-depth1"
    plugged = False
    try:
        while time.time() - t0 < a.seconds:
            time.sleep(3)
            if g.p.poll() is not None:
                with open(os.path.join(run, "run-exited.txt"), "w") as f:
                    f.write("QEMU ended by itself, exit %s\n" % g.p.returncode)
                break
            com = read(serial)
            if tick is None or time.time() - tick >= 60:
                # The heartbeat (5.5-R), from the run start: a screen a minute, QEMU's run state, the guest's last
                # ST BEAT line and its clock (TIME's line), and the sizes of COM1 and port 0xE9's logs.
                tick, ticks = time.time(), ticks + 1
                try:
                    g.shot(os.path.join(run, "run-%s-%02d.png" % ("pulled" if state >= 1 else "beat", ticks)))
                    st = g.q.cmd("human-monitor-command", **{"command-line": "info status"})
                except Exception as e:
                    st = "error %s" % e
                beats = [l for l in com.splitlines() if l.startswith("ST BEAT")]
                clock = [l for l in com.splitlines() if "time is" in l.lower()]
                where = "after the pull" if state >= 1 else "before the pull"
                ww.say(run, "beat %d %s: qemu %s; %d ST BEAT line(s), last %r; guest clock %r; "
                       "COM1 %d bytes, 0xE9 %d bytes" % (ticks, where, str(st).strip(), len(beats),
                                                       beats[-1] if beats else None,
                                                       clock[-1].strip() if clock else None, len(com),
                                                       os.path.getsize(debug) if os.path.exists(debug) else -1))
            if late_plug and not plugged and "ST BEGIN" in com and depth1_hub_ready(read(debug)):
                try:
                    w95_plug_stick(g.q.cmd, mbus, mport)
                except Exception as e:
                    ww.say(run, "late stick insertion failed: %s" % e)
                    break
                plugged = True
                ww.say(run, "depth-one stick plugged after the root hub started and registered")
            if state == 0 and "ST PULL-WAIT" in com and W95_CONTROL[0] == "nopull":
                ww.say(run, "control nopull: the stick left in place at ST PULL-WAIT")
                cut, state = {"pulled": False, "control": "nopull"}, 3
            if state == 0 and "ST PULL-WAIT" in com:
                pull_line = read(debug).count("\n") if a.case == "msc-r55-order" else None
                try:
                    g.q.cmd("device_del", id="dev1")
                    time.sleep(5)
                    cut = {"pulled": "dev1" not in g.q.cmd("human-monitor-command", **{"command-line": "info usb"})}
                except Exception as e:
                    cut = {"pulled": False, "error": str(e)}
                if pull_line is not None:
                    cut["pull_line"] = pull_line
                ww.say(run, "cut: %s" % cut)
                state = 1
            elif state == 1 and "ST PLUG-WAIT" in com:
                if a.case == "msc-r55-order":
                    cut["replug_line"] = read(debug).count("\n")
                try:
                    w95_plug_stick(g.q.cmd, mbus, mport)
                    cut["replugged"] = True
                    ww.say(run, "stick plugged again")
                except Exception as e:
                    cut["replugged"] = False
                    ww.say(run, "stick not plugged again: %s" % e)
                state = 2
            if "ST END" in com:
                finished = True
                time.sleep(10)
                break
        g.shot(os.path.join(run, "run-final.png"))
    finally:
        g.quit()
    ww.say(run, "run boot: %.0f s, %s" % (time.time() - t0, "ST END seen" if finished else "limit reached"))
    want = w95_data_files(a.case)["RAND.BIN"]
    try:
        got = qemuguest().fat_read_file(qimg, stick, "RAND1.BIN", run)
        rb = {"equal": got == want, "bytes": None if got is None else len(got)}
    except Exception as e:
        rb = {"equal": None, "error": str(e)}
    with open(os.path.join(run, "readback.json"), "w") as f:
        result = {"readback": rb, "cut": cut, "copy_only": late_plug or a.case == "msc-r55-release" or W95_CONTROL[0] == "copy-only"}
        if late_plug:
            result["late_plug"] = plugged
        json.dump(result, f, indent=1)
    if W95[a.case].get("uas"):
        raw = os.path.join(run, "w95-status.raw")
        try:
            subprocess.run([qimg, "convert", "-O", "raw", disk, raw], check=True, capture_output=True)
            status = w95_sj_status(raw)
        except (OSError, ValueError, subprocess.CalledProcessError) as e:
            status = {"outcome": "status-read-failed", "error": str(e)}
        finally:
            if os.path.exists(raw):
                os.remove(raw)
        with open(os.path.join(run, "st95-status.json"), "w") as f:
            json.dump(status, f, indent=1)
        ww.say(run, "StoreJet probe: %s" % status)
        if os.path.exists(os.path.join(run, "run-exited.txt")):
            return 3
        if status["outcome"] in ("helper-no-entry", "invalid-helper-status", "helper-failed", "status-read-failed",
                                 "com1-open-failed", "com1-write-failed", "com1-short-write"):
            return 1
        if status["outcome"] != "ok":
            return 2
    if not finished:
        return 3 if os.path.exists(os.path.join(run, "run-exited.txt")) else 2
    return 0


# ---------------------------------------------------------------- Windows 95 started from a USB disk

# Design record 0049's U1 (section 8): Windows 95 started from a USB disk on qemu-xhci, SeaBIOS booting it.
# usbboot-base installs nothing (the firmware's path alone, C: on the real mode mapper); usbboot-xhci takes
# the msc-stick case's set-up start as it is (WINWDM.386, rdcuxhci.sys, rdcumsc.sys, rdcumsio.pdr and their
# registry, from the IDE disk with the boot floppies), then starts the same disk from usb-storage. Each is an
# observation, not a check: what was seen is written to result.json, and a person reads U1's answer from it.
USBBOOT = {"usbboot-base": {"setup": None}, "usbboot-xhci": {"setup": "msc-stick"}}
USBBOOT_CASES = tuple(sorted(USBBOOT))
USBBOOT_SECONDS = 600
USBBOOT_SHOTS = (4, 10)           # the firmware's screens, then one every USBBOOT_EVERY seconds
USBBOOT_EVERY = 20
USBBOOT_STOPPED = ("shutdown", "guest-panicked", "internal-error", "io-error")


def usbboot_run_args(ww, disk, run):
    """The run start: run_wwusbd.py's Windows 95 machine with the installed disk's overlay given to QEMU
    only as usb-storage on qemu-xhci, bootindex 0, over a -blockdev node, and no IDE disk, so that SeaBIOS
    boots it from USB (as rdc-usb-dos's tests/dos-host/readrun.py does). The serial string is the one the
    msc-stick case's devnode names, so that usbboot-xhci starts no New Hardware wizard. SeaBIOS's own log
    (port 0x402) is kept beside the debug console (port 0xE9) and COM1."""
    return list(ww.W95_ARGS) + [
        "-blockdev", "driver=qcow2,node-name=boot,file.driver=file,file.filename=%s" % disk,
        "-device", "qemu-xhci,id=x1,addr=0x5",
        "-device", "usb-storage,id=dev1,bus=x1.0,port=1,drive=boot,bootindex=0,serial=%s" % STICK_SERIAL,
        "-chardev", "file,id=seabios,path=%s" % os.path.join(run, "run-seabios.log"),
        "-device", "isa-debugcon,iobase=0x402,chardev=seabios",
        "-serial", "file:" + os.path.join(run, "run-serial.log"),
        "-debugcon", "file:" + os.path.join(run, "run-debugcon.log")]


def usbboot_shot(g, run, label):
    path = os.path.join(run, "%s.png" % label)
    g.shot(path)
    time.sleep(1)
    size = png_size(path) if os.path.isfile(path) else None
    with open(os.path.join(run, "shots.txt"), "a") as f:
        f.write("%s %s\n" % (label, "%dx%d" % size if size else "none"))


def usbboot_run(ww, a, run, disk):
    """The run start for a fixed time (--seconds): screens at 4 and 10 s and every 20 s, and at the end.
    2 is not returned here; 3 when QEMU ended by itself or the guest stopped (shut down, panicked)."""
    for n in ("run-serial.log", "run-debugcon.log", "run-seabios.log"):
        open(os.path.join(run, n), "wb").close()
    g = ww.Guest(a.qemu, usbboot_run_args(ww, disk, run), run, a.port, "run")
    t0, rc, status = time.time(), 0, None
    due = list(USBBOOT_SHOTS) + list(range(USBBOOT_EVERY, a.seconds, USBBOOT_EVERY))
    try:
        while True:
            el = time.time() - t0
            if g.p.poll() is not None:
                with open(os.path.join(run, "run-exited.txt"), "w") as f:
                    f.write("QEMU ended by itself, exit %s\n" % g.p.returncode)
                rc = 3
                break
            if due and el >= due[0]:
                due.pop(0)
                usbboot_shot(g, run, "run-%04ds" % int(el))
                status = g.status()
                if status in USBBOOT_STOPPED:
                    ww.say(run, "the guest stopped: %s" % status)
                    rc = 3
                    break
            if el >= a.seconds:
                break
            time.sleep(1)
        if g.p.poll() is None:
            status = g.status()
            usbboot_shot(g, run, "run-final")
    finally:
        g.quit()
    with open(os.path.join(run, "run-status.txt"), "w") as f:
        f.write("%s\n" % status)
    ww.say(run, "run start: %.0f s, QEMU status %s at the end" % (time.time() - t0, status))
    return rc


def usbboot_go(ww, fl, a):
    run = os.path.abspath(a.run)
    os.makedirs(run, exist_ok=True)
    disk = os.path.join(run, "disk.qcow2")
    ww.overlay(ww.qemu_img_for(a.qemu), a.base, disk)
    ww.say(run, "overlay on %s" % a.base)
    setup = USBBOOT[a.case]["setup"]
    try:
        ini = None
        if a.msbv:
            ini = msbv_ini(ww, a, run, disk)
            if ini is None:
                ww.say(run, "no %s on the installed disk: the VxD of --msbv cannot be installed" % MSBV_INI)
                return 4
        if setup or a.msbv:
            # usbboot-base has a set-up start only for the VxD of --msbv
            if setup:
                fa, fb = w95_media(ww, fl, a.pkg, a.boot, setup, run, a.msbv, ini,
                                   no_winwdm=a.no_winwdm)
            else:
                fa, fb = msbv_media(ww, fl, a.boot, run, a.msbv, ini)
            drive = ["-drive", "file=%s,format=qcow2,if=ide,index=0" % disk]
            if not ww.w95_boot(a, run, "setup", drive + ["-drive", "file=%s,format=raw,if=floppy,index=0" % fa,
                                                        "-drive", "file=%s,format=raw,if=floppy,index=1" % fb,
                                                        "-boot", "a"], 600, lambda s, d: b"##DONE##" in s):
                ww.say(run, "the set-up start did not end with ##DONE##")
                return 2
        if a.msbv:
            msbv_snapshot(ww, a, run, disk)
        return usbboot_run(ww, a, run, disk)
    finally:
        try:
            os.remove(disk)
        except OSError:
            pass


BIOS_RE = re.compile(r"USB MSC|xhci|Searching bootorder|bootorder|drive 0x|LCHS|Booting from|Boot failed|"
                     r"No bootable|not a bootable|Returned|enter handle_19|fail", re.I)
XHCI_START_RE = re.compile(r"^WINWDM PnP: " + re.escape(XHCI + "\\") + r"[^:]*: (START_DEVICE|not started).*$",
                           re.M)
MSC_RE = re.compile(r"^WINWDM PnP: (loading \S*rdcumsc\.sys|rdcumsc\.sys: .*|"
                    r"USB\\VID_46F4&PID_0001\\\S*: .*)$", re.M | re.I)
WW_FAIL_RE = re.compile(r"fail|cannot|can't|unable|not found|not started|refused|error|missing import|"
                        r"imports, [1-9]\d* missing|map status (?!00000000)[0-9A-F]{8}", re.I)


def _lines(text):
    return [l.rstrip() for l in text.splitlines() if l.strip()]


def usbboot_observe(case, t, msbv=False):
    """What a usbboot run shows, from its logs (t: texts() of the run folder): no verdict. With msbv (the
    VxD of --msbv installed), or with any line of it in the debug console, its probe's summary as well."""
    bios, dbg, com = t.get("bios", ""), t.get("run-debugcon", ""), t.get("run-serial", "")
    bl = _lines(bios)
    ww = [l for l in _lines(dbg) if l.startswith("WINWDM")]
    o = {
        "seabios_lines": [l for l in bl if BIOS_RE.search(l)][:80],
        "seabios_usb_disk": any(re.search(r"USB MSC", l) for l in bl),
        "seabios_booting_hard_disk": any(l.startswith("Booting from Hard Disk") for l in bl),
        "seabios_handed_over": any(l.startswith("Booting from 0000:7c00") for l in bl),
        "seabios_boot_failed": [l for l in bl if re.search(r"Boot failed|No bootable|not a bootable", l, re.I)],
        "seabios_geometry": [l for l in bl if re.search(r"LCHS|translation", l)][:8],
        "winwdm_stage2": any(l.startswith("WINWDM: stage 2 started") for l in ww),
        "winwdm_controller": [m.group(0).rstrip() for m in XHCI_START_RE.finditer(dbg)],
        "winwdm_rdcumsc": [m.group(0).rstrip() for m in MSC_RE.finditer(dbg)][:40],
        "winwdm_failures": [l for l in ww if WW_FAIL_RE.search(l)][:40],
        "image_lines": stochecks.image_lines(dbg)[:200],
        "debugcon_last": (_lines(dbg) or [None])[-1],
        "debugcon_lines": len(_lines(dbg)),
        "com1_last": (_lines(com) or [None])[-1],
        "com1_st": [l.strip() for l in _lines(com) if l.startswith("ST ")],
        "shots": [l.split(" ", 1)[0] for l in _lines(t.get("shots", ""))],
        "qemu_status_end": (t.get("status") or "").strip() or None,
        "qemu_exited": (t.get("exited") or "").strip() or None,
    }
    if USBBOOT[case]["setup"]:
        o["desktop_marker"] = "ST BEGIN"
        o["desktop_marker_why"] = ("STRUN.BAT's first line on COM1, started from the Run key at the shell's "
                                   "start (the msc-stick set-up, as it is); it comes after C:\\ST\\DONE.TXT is "
                                   "written, and needs COMMAND.COM read from C:")
        o["desktop_reached"] = "ST BEGIN" in o["com1_st"]
    else:
        o["desktop_marker"] = None
        o["desktop_marker_why"] = "nothing of the rig is installed, so no marker: read the screens"
        o["desktop_reached"] = "not read"
    if msbv or "rdcumsbv: " in dbg:
        o["msbv"] = msbv_observe(dbg)
    return o


def usbboot_texts(run):
    t = texts(run)
    t["bios"] = read(os.path.join(run, "run-seabios.log"))
    t["status"] = read(os.path.join(run, "run-status.txt"))
    t["exited"] = read(os.path.join(run, "run-exited.txt"))
    return t


def usbboot_print(o):
    for k in sorted(o):
        v = o[k]
        print("OBSERVED  %s: %s" % (k, json.dumps(v) if not isinstance(v, list) or len(v) < 6 else
                                     "%d lines, last %s" % (len(v), json.dumps(v[-1]))))


def usbboot_finish(a, rc, hashes):
    run = os.path.abspath(a.run)
    texts_run = usbboot_texts(run)
    o = usbboot_observe(a.case, texts_run, bool(a.msbv))
    if a.msbv and "msbv" in o:
        o["msbv"]["read_compare"] = msbv_compare_run(run, texts_run.get("run-debugcon", ""))
    result = {"kind": "w95", "case": a.case, "system": a.system or "w95",
              "reading": "design record 0049, U1: an observation; the verdict is read from it by a person" +
                         ("; with --msbv, U2 and U3 from RDCUMSBV.VXD's probe (observed.msbv)" if a.msbv else ""),
              "setup": USBBOOT[a.case]["setup"] or ("msbv" if a.msbv else None),
              "msbv_file": msbv_file(a), "no_winwdm": bool(getattr(a, "no_winwdm", False)),
              "seconds": a.seconds, "base": a.base,
              "base_sha256": sha256(a.base) if a.hash_base else "not read", "package": hashes,
              "harness_exit": rc, "exit": rc, "observed": o}
    with open(os.path.join(run, "result.json"), "w") as f:
        json.dump(result, f, indent=1)
    usbboot_print(o)
    print("exit %d" % rc)
    return rc


# ---------------------------------------------------------------- RDCUMSBV.VXD's probe (--msbv)

# Design record 0049, section 8, U2 and U3: RDCUMSBV.VXD's probe build (scripts/build-msbv.ps1), given with
# --msbv to the usbboot cases and the msc-stick case. The set-up start copies it to C:\WINDOWS\SYSTEM and puts
# device=rdcumsbv.vxd in SYSTEM.INI's [386Enh]: the real-mode tools of the boot floppy cannot edit a file, so the
# rig reads the installed SYSTEM.INI from the run's overlay on the host, adds the line, and the set-up start copies
# the edited file over the old one. usbboot-base, which has no set-up start of its own, gets one that installs the
# VxD alone. Every line of the VxD is on the debug console, "rdcumsbv: ...".
MSBV_CASES = ("usbboot-base", "usbboot-xhci", "msc-stick")
MSBV_NAME = "RDCUMSBV.VXD"
MSBV_LINE = "device=rdcumsbv.vxd"
MSBV_INI = "WINDOWS/SYSTEM.INI"


def msbv_allowed(case):
    return case in MSBV_CASES


def fat_find(f, path):
    """The bytes of path (components joined by "/", 8.3 names) in the first FAT12, FAT16 or FAT32 volume of the
    raw disk image open as f (a partition of the MBR's first entry, else the whole image), or None."""
    f.seek(0)
    mbr = f.read(512)
    start = 0
    if len(mbr) == 512 and mbr[510:512] == b"\x55\xaa" and mbr[0x1c2] in (0x01, 0x04, 0x06, 0x0b, 0x0c, 0x0e):
        start = struct.unpack_from("<I", mbr, 0x1c6)[0] * 512
    f.seek(start)
    bs = f.read(512)
    if len(bs) < 512:
        return None
    bps, spc, rsv, nfat, nroot = struct.unpack_from("<HBHBH", bs, 11)
    tot = struct.unpack_from("<H", bs, 19)[0] or struct.unpack_from("<I", bs, 32)[0]
    spf = struct.unpack_from("<H", bs, 22)[0] or struct.unpack_from("<I", bs, 36)[0]
    if not bps or not spc or not nfat:
        return None
    root_secs = (nroot * 32 + bps - 1) // bps
    data_sec = rsv + nfat * spf + root_secs
    clusters = (tot - data_sec) // spc
    kind = 12 if clusters < 4085 else 16 if clusters < 65525 else 32
    fat_off, data_off, csize = start + rsv * bps, start + data_sec * bps, spc * bps
    end = {12: 0xff8, 16: 0xfff8, 32: 0x0ffffff8}[kind]

    def nxt(c):
        if kind == 12:
            f.seek(fat_off + c + c // 2)
            v = struct.unpack("<H", f.read(2))[0]
            return v >> 4 if c & 1 else v & 0xfff
        f.seek(fat_off + c * (kind // 8))
        return struct.unpack("<H", f.read(2))[0] if kind == 16 else struct.unpack("<I", f.read(4))[0] & 0x0fffffff

    def chain(c, limit):
        out = bytearray()
        seen = 0
        while 2 <= c < end and seen < 65536 and len(out) < limit:
            f.seek(data_off + (c - 2) * csize)
            out += f.read(csize)
            c = nxt(c)
            seen += 1
        return bytes(out)
    if kind == 32:
        here = chain(struct.unpack_from("<I", bs, 44)[0], 1 << 22)
    else:
        f.seek(fat_off + nfat * spf * bps)
        here = f.read(nroot * 32)
    parts = [p.upper() for p in path.split("/") if p]
    for i, want in enumerate(parts):
        found = None
        for k in range(0, len(here) - 31, 32):
            e = here[k:k + 32]
            if e[0] == 0:
                break
            if e[0] == 0xe5 or e[11] == 0x0f or e[11] & 0x08:
                continue
            n = e[0:8].decode("ascii", "replace").rstrip()
            x = e[8:11].decode("ascii", "replace").rstrip()
            if (n + ("." + x if x else "")).upper() == want:
                found = e
                break
        if found is None:
            return None
        clus = struct.unpack_from("<H", found, 26)[0] | ((struct.unpack_from("<H", found, 20)[0] << 16)
                                                        if kind == 32 else 0)
        last = i == len(parts) - 1
        if bool(found[11] & 0x10) == last:
            return None
        if last:
            size = struct.unpack_from("<I", found, 28)[0]
            return chain(clus, size)[:size]
        here = chain(clus, 1 << 22)
    return None


def disk_file(qimg, disk, path, work):
    """A file of the installed system's disk (its qcow2 overlay, only read), through a raw copy made in work and
    removed after; None when it is not there."""
    raw = os.path.join(work, "msbv-disk.raw")
    subprocess.run([qimg, "convert", "-O", "raw", disk, raw], check=True, capture_output=True)
    try:
        with open(raw, "rb") as f:
            return fat_find(f, path)
    finally:
        try:
            os.remove(raw)
        except OSError:
            pass


def ini_add_device(text, line=MSBV_LINE, no_winwdm=False):
    """SYSTEM.INI with line added as the first line of its [386Enh] section (the section added at the end when
    there is none); unchanged when the section already holds it. With no_winwdm, remove its WINWDM.386
    device lines in the same edit (record 0049, R13). CRLF line ends."""
    rows = text.replace("\r\n", "\n").split("\n")
    if rows and rows[-1] == "":
        rows.pop()
    if no_winwdm:
        kept, sec = [], None
        for r in rows:
            s = r.strip()
            if s.startswith("["):
                sec = s.lower()
            elif sec == "[386enh]":
                m = re.match(r"device\s*=\s*(.*?)\s*$", s, re.I)
                if m and re.split(r"[\\/]", m.group(1).strip('"'))[-1].lower() == "winwdm.386":
                    continue
            kept.append(r)
        rows = kept
    want = line.lower().replace(" ", "")
    sec, at = None, None
    for i, r in enumerate(rows):
        s = r.strip()
        if s.startswith("["):
            sec = s.lower()
            if sec == "[386enh]" and at is None:
                at = i + 1
        elif sec == "[386enh]" and s.lower().replace(" ", "") == want:
            if no_winwdm and i != at:
                rows.insert(at, rows.pop(i))
            return "\r\n".join(rows) + "\r\n"
    if at is None:
        rows += ["[386Enh]", line]
    else:
        rows.insert(at, line)
    return "\r\n".join(rows) + "\r\n"


def msbv_autoexec_lines(vxd_drive="A:", ini_drive="B:"):
    """The set-up start's lines that install the VxD (its file and the edited SYSTEM.INI on the data floppy)."""
    return ["COPY %s\\%s C:\\WINDOWS\\SYSTEM\\%s" % (vxd_drive, MSBV_NAME, MSBV_NAME),
            "COPY %s\\SYSTEM.INI C:\\WINDOWS\\SYSTEM.INI" % ini_drive,
            "C:\\WINDOWS\\COMMAND\\FIND.EXE /I \"rdcumsbv\" C:\\WINDOWS\\SYSTEM.INI > COM1",
            "DIR C:\\WINDOWS\\SYSTEM\\%s > COM1" % MSBV_NAME]


def msbv_autoexec():
    """usbboot-base's set-up start with --msbv: the VxD alone."""
    lines = ["@ECHO OFF", "C:", "ECHO ##SETUP msbv## > COM1"] + msbv_autoexec_lines() + ["ECHO ##DONE## > COM1"]
    return "\n".join(lines) + "\n"


def msbv_media(ww, fl, boot, work, msbv, ini):
    """The boot floppy and the data floppy of the set-up start that installs the VxD alone."""
    fs = ww.Fat12(open(boot, "rb").read())
    for n in BOOT_DROP:
        fs.delete(n)
    fs.add("AUTOEXEC.BAT", crlf(msbv_autoexec()))
    fs.add("CONFIG.SYS", crlf("FILES=30\n"))
    msbv_boot(fs, msbv)
    os.makedirs(work, exist_ok=True)
    a = os.path.join(work, "boot-a.img")
    with open(a, "wb") as f:
        f.write(fs.img)
    stage = os.path.join(work, "floppy-files")
    os.makedirs(stage, exist_ok=True)
    files = msbv_stage(stage, msbv, ini)
    b = os.path.join(work, "data-b.img")
    fl.make(b, files, label="CLSWDM")
    return a, b


# The boot floppy's files the set-up start does not use (its CONFIG.SYS loads nothing, its AUTOEXEC.BAT runs
# the installed Windows's tools): dropped to make room for the VxD, which goes on the boot floppy, A:, since the
# -Own build (several hundred KB) does not fit on the data floppy beside msc-stick's package.
MSBV_BOOT_DROP = ["EBD.CAB", "EXTRACT.EXE", "FDISK.EXE", "ASPI2DOS.SYS", "ASPI4DOS.SYS", "ASPI8DOS.SYS",
                  "ASPI8U2.SYS", "ASPICD.SYS", "BTCDROM.SYS", "BTDOSM.SYS", "FLASHPT.SYS", "OAKCDROM.SYS",
                  "MSCDEX.EXE", "FINDCD.EXE"]


def msbv_boot(fs, msbv):
    """The VxD of --msbv put on the boot floppy (a Fat12), the unused files dropped first."""
    for n in MSBV_BOOT_DROP:
        fs.delete(n)
    with open(msbv, "rb") as f:
        fs.add(MSBV_NAME, f.read())


def msbv_stage(stage, msbv, ini):
    """The edited SYSTEM.INI put in the data floppy's folder (the VxD goes on the boot floppy, msbv_boot): its
    path."""
    with open(os.path.join(stage, "SYSTEM.INI"), "wb") as f:
        f.write(ini.encode("ascii", "replace"))
    return [os.path.join(stage, "SYSTEM.INI")]


def msbv_ini(ww, a, run, disk, qimg=None):
    """The installed SYSTEM.INI read from the overlay and edited, saved in the run folder as found and as
    written; None when the disk has none."""
    raw = disk_file(qimg or ww.qemu_img_for(a.qemu), disk, MSBV_INI, run)
    if raw is None:
        return None
    old = raw.decode("ascii", "replace")
    new = ini_add_device(old, no_winwdm=getattr(a, "no_winwdm", False))
    for n, t in (("system-ini-found.txt", old), ("system-ini-written.txt", new)):
        with open(os.path.join(run, n), "wb") as f:
            f.write(t.encode("ascii", "replace"))
    return new


MSBV_LINE_RE = re.compile(r"^rdcumsbv: (\S+)(.*)$")
MSBV_POLL_MS = 100                # the VxD's poll of VMM's init state (rdcumsbv.c, BV_POLL_MS)
INQUIRY_RE = re.compile(r"^rdcumsis: inquiry unit \d+ sysstate ([0-9a-fA-F]{8})")


def msbv_field(line, key):
    m = re.search(r"(?:^| )%s=(\S+)" % re.escape(key), line)
    return m.group(1) if m else None


def msbv_observe(dbg):
    """RDCUMSBV.VXD's probe, from the debug console's text: no verdict. U3: the blocking test's lines; U2: the
    VxD's init-state lines in their order against WINWDM.386's START_DEVICE of the controller and the storage
    side's inquiry line (rdcumsc.sys's probe build)."""
    rows = _lines(dbg)
    vx = [(i, l) for i, l in enumerate(rows) if l.startswith("rdcumsbv: ")]
    kinds = {}
    for _, l in vx:
        k = MSBV_LINE_RE.match(l).group(1)
        kinds[k] = kinds.get(k, 0) + 1
    order = []
    for i, l in enumerate(rows):
        m = MSBV_LINE_RE.match(l)
        k = None
        if m and m.group(1) in ("device-init", "init-complete", "sysstate", "vxdinit-completed", "first-event",
                                "system-exit", "sys-critical-exit"):
            k = "msbv-" + m.group(1)
        elif XHCI_START_RE.match(l):
            k = "winwdm-controller-start"
        elif INQUIRY_RE.match(l):
            k = "side-inquiry"
        if k:
            order.append({"at": i, "kind": k, "line": l})

    def first(kind):
        return next((e["at"] for e in order if e["kind"] == kind), None)

    def before(a, b):
        fa, fb = first(a), first(b)
        return None if fa is None or fb is None else fa < fb
    calls = [l for _, l in vx if l.startswith("rdcumsbv: i13 ")]
    rets = [l for _, l in vx if l.startswith("rdcumsbv: i13-ret ")]
    states = [INQUIRY_RE.match(e["line"]).group(1).lower() for e in order if e["kind"] == "side-inquiry"]
    held = [l for l in calls if msbv_field(l, "held") == "1"]
    blocks = [l for _, l in vx if re.match(r"rdcumsbv: block-(begin|end|skip) ", l)]
    ends = [l for l in blocks if l.startswith("rdcumsbv: block-end ")]
    return {
        "lines": len(vx),
        "kinds": kinds,
        "loaded": "device-init" in kinds,
        "hooked": [l for _, l in vx if l.startswith("rdcumsbv: hooked ")],
        "clock": [{"kind": MSBV_LINE_RE.match(l).group(1), "t": msbv_field(l, "t"), "line": l}
                  for _, l in vx if MSBV_LINE_RE.match(l).group(1) in
                  ("device-init", "init-complete", "hooked")],
        "spin": [{"pit-clocks": msbv_field(l, "pit-clocks"), "ms": msbv_field(l, "ms"), "line": l}
                 for _, l in vx if l.startswith("rdcumsbv: spin ")],
        "scan": [l for _, l in vx if re.match(r"rdcumsbv: (scan|scan-begin|dos) ", l)],
        "u3_block": blocks,
        "u3_returned": [{"slot": msbv_field(l, "slot"), "ms": msbv_field(l, "ms"), "by": msbv_field(l, "by"),
                         "ticks": msbv_field(l, "ticks"), "events": msbv_field(l, "events"),
                         "other_thread_events": msbv_field(l, "other-thread-events"),
                         "calls_during": msbv_field(l, "calls-during")} for l in ends],
        "u3_begun_not_ended": len([l for l in blocks if l.startswith("rdcumsbv: block-begin ")]) - len(ends),
        "u3_calls_while_held": held[:40],
        "calls_logged": len(calls),
        "calls_first": calls[:12],
        "calls_last": calls[-12:],
        "summaries": [l for _, l in vx if l.startswith("rdcumsbv: i13-summary ")][-8:],
        # the BIOS's answers to the calls logged in full (U1's direct evidence): AH, the carry, a read's CRC
        "returns": len(rets),
        # success is the carry clear for every function: 41h answers the extensions' version in AH, 15h the
        # drive's type, so AH alone tells nothing
        "returns_failed": [l for l in rets if msbv_field(l, "cf") != "0"][:40],
        "returns_first": rets[:12],
        "returns_last": rets[-12:],
        "u2_order": order[:200],
        "u2_side_inquiry_states": states,
        # the inquiry's own state decides (SYSSTATE_VXDINITCOMPLETED, 40000000h, or later); None with no inquiry
        "u2_inquiry_after_vxdinit_completed": (int(states[0], 16) >= 0x40000000) if states else None,
        "u2_side_inquiry_after_vxdinit_each": [int(s, 16) >= 0x40000000 for s in states],
        # Init_Complete, the controller's START_DEVICE and the inquiry are logged as they happen: their order holds
        "u2_controller_start_after_init_complete": before("msbv-init-complete", "winwdm-controller-start"),
        "u2_inquiry_after_controller_start": before("winwdm-controller-start", "side-inquiry"),
        # the VxD's vxdinit-completed line is the first poll (every 100 ms) or hook call that saw the state, so an
        # order against it is approximate, uncertain within 100 ms
        "u2_controller_start_after_vxdinit_completed_approx": before("msbv-vxdinit-completed",
                                                                     "winwdm-controller-start"),
        "u2_vxdinit_marker_timing": "approximate: the first poll (every %d ms) or hook call that saw "
                                    "SYSSTATE_VXDINITCOMPLETED; uncertain within that time" % MSBV_POLL_MS,
        "last": vx[-1][1] if vx else None,
    }


MSBV_PRERUN = "msbv-prerun.raw"
GEOM_RE = re.compile(r"^rdcumsbv: scan drive=([0-9a-f]{2}) geom=(\d+)/(\d+)/(\d+) ")


def msbv_snapshot(ww, a, run, disk):
    """The disk as the run start begins (after the set-up start), as raw, for the reads' compare."""
    subprocess.run([ww.qemu_img_for(a.qemu), "convert", "-O", "raw", disk, os.path.join(run, MSBV_PRERUN)],
                   check=True, capture_output=True)
    ww.say(run, "the disk kept as the run start begins: %s" % MSBV_PRERUN)


def msbv_lba(at, geom):
    """A call's first sector from its line's at= field: "lba:XXXXXXXX", or "chs:CCCC/HH" (CX and DH as the
    call gave them) by the drive's geometry (cylinders, heads, sectors per track) from the scan; None when it
    cannot be told."""
    if at is None:
        return None
    if at.startswith("lba:"):
        return int(at[4:], 16)
    m = re.match(r"chs:([0-9a-f]{4})/([0-9a-f]{2})$", at)
    if not m or not geom:
        return None
    cx, dh = int(m.group(1), 16), int(m.group(2), 16)
    cyl = ((cx >> 8) & 0xFF) | ((cx & 0xC0) << 2)
    sec = cx & 0x3F
    _, heads, spt = geom
    if sec == 0 or sec > spt or dh >= heads:
        return None
    return (cyl * heads + dh) * spt + sec - 1


def msbv_read_compare(dbg, sector):
    """Each read whose BIOS answer has a CRC (i13-ret, carry clear) compared with the CRC-32 (zlib's, the
    VxD's polynomial) of the same first sector of drive 80h read by sector(lba) from the disk as the run
    began: a sector a write logged before that answer touched is not compared ("written before"), nor a
    read of another drive or one whose sector cannot be told. Only writes logged in full are known: the
    sampling leaves later ones out (writes_known_only_when_logged)."""
    geom, calls, written = {}, {}, []
    out = {"match": 0, "mismatch": 0, "not_compared": 0, "first_mismatches": [], "not_compared_why": {},
           "writes_known_only_when_logged": True}

    def skip(why):
        out["not_compared"] += 1
        out["not_compared_why"][why] = out["not_compared_why"].get(why, 0) + 1
    for l in _lines(dbg):
        m = GEOM_RE.match(l)
        if m:
            geom[m.group(1)] = (int(m.group(2)), int(m.group(3)), int(m.group(4)))
            continue
        if l.startswith("rdcumsbv: i13 "):
            n, fn, drive = msbv_field(l, "n"), msbv_field(l, "fn"), msbv_field(l, "drive")
            lba = msbv_lba(msbv_field(l, "at"), geom.get(drive))
            count = int(msbv_field(l, "count") or 0)
            calls[n] = (fn, drive, lba)
            if fn in ("write", "ext-write") and lba is not None:
                written.append((drive, lba, max(count, 1)))
            continue
        if not l.startswith("rdcumsbv: i13-ret "):
            continue
        crc = msbv_field(l, "crc")
        if crc in (None, "-") or msbv_field(l, "cf") != "0":
            continue
        c = calls.get(msbv_field(l, "n"))
        if c is None:
            skip("no call line")
            continue
        fn, drive, lba = c
        if drive != "80":
            skip("another drive")
            continue
        if lba is None:
            skip("sector not told")
            continue
        if any(d == drive and s <= lba < s + k for d, s, k in written):
            skip("written before, not compared")
            continue
        data = sector(lba)
        if data is None or len(data) < 512:
            skip("past the disk")
            continue
        want = "%08x" % (zlib.crc32(data[:512]) & 0xFFFFFFFF)
        if want == crc:
            out["match"] += 1
        else:
            out["mismatch"] += 1
            if len(out["first_mismatches"]) < 20:
                out["first_mismatches"].append({"n": msbv_field(l, "n"), "fn": fn, "lba": lba, "bios": crc,
                                                "disk": want})
    return out


def msbv_compare_run(run, dbg):
    """msbv_read_compare over the run's kept disk, which is then removed; "not read" when none was kept."""
    raw = os.path.join(run, MSBV_PRERUN)
    if not os.path.isfile(raw):
        return "not read: no disk kept as the run start began"
    try:
        with open(raw, "rb") as f:
            def sector(lba):
                f.seek(lba * 512)
                return f.read(512)
            return msbv_read_compare(dbg, sector)
    finally:
        try:
            os.remove(raw)
        except OSError:
            pass


def msbv_file(a):
    """The VxD of --msbv as result.json names it, or None."""
    m = getattr(a, "msbv", None)
    return {"path": m, "sha256": sha256(m)} if m else None


def w95_combo_args(ww, case, run, p, stick, drive):
    """QEMU's arguments for the combined case's run start: the controller's devices, the stick and the FTDI
    adapter on it from power-on (the keyboard is plugged by QMP later), the adapter's echo socket and trace,
    COM1 and port 0xE9 to files."""
    mbus, mport, _, _ = w95_at(case, "msc")
    sbus, sport, _, _ = w95_at(case, "ser")
    args = ww.W95_ARGS + drive + ["-boot", "c"]
    for d in w95_devs(case):
        args += ["-device", d]
    args += stick_args(stick, mbus, mport)
    args += ["-chardev", "socket,id=ser0,host=127.0.0.1,port=%d,server=on,wait=off" % p["serial"],
             "-device", "usb-serial,id=ser1,bus=%s,port=%d,chardev=ser0" % (sbus, sport),
             "-trace", "usb_serial_*", "-D", os.path.join(run, "qtrace.log"),
             "-serial", "file:" + os.path.join(run, "run-serial.log"),
             "-debugcon", "file:" + os.path.join(run, "run-debugcon.log")]
    return args


def w95_combo_run(ww, a, run, drive):
    """The combined case's run start on Windows 95: the stick and the FTDI adapter on the controller from
    power-on; the keyboard plugged (QMP device_add) once STRUN.BAT has begun (ST BEGIN); the stick pulled at
    ST PULL-WAIT and put back at ST PLUG-WAIT, as w95_sto_run does; the adapter taken away at SR GONE-WAIT and
    put back, as Drive.tick does; the start ends at SR RUN-END (the serial session follows ST END in the
    same batch file) or the limit. Then the file the guest wrote is read back from the stick's image."""
    qimg = ww.qemu_img_for(a.qemu)
    stick = stick_image(qimg, a.case, run)
    p = ports(a.port)
    serial = os.path.join(run, "run-serial.log")
    debug = os.path.join(run, "run-debugcon.log")
    for f in (serial, debug):
        open(f, "wb").close()
    mbus, mport, _, _ = w95_at(a.case, "msc")
    sbus, sport, _, _ = w95_at(a.case, "ser")
    kbus, kport, _, kextra = w95_at(a.case, "hid")
    g = ww.Guest(a.qemu, w95_combo_args(ww, a.case, run, p, stick, drive), run, p["qmp"], "run")
    echo = Echo(p["serial"], os.path.join(run, "echo.log"))
    echo.start()
    t0, finished, cut = time.time(), False, None
    st, kbd, ser, t_ser, shots = 0, False, 0, time.time(), 0
    try:
        while time.time() - t0 < a.seconds:
            time.sleep(3)
            if g.p.poll() is not None:
                with open(os.path.join(run, "run-exited.txt"), "w") as f:
                    f.write("QEMU ended by itself, exit %s\n" % g.p.returncode)
                break
            com = read(serial)
            if not kbd and "ST BEGIN" in com:
                kbd = True
                try:
                    g.q.cmd("device_add", driver="usb-kbd", id="kbd1", bus=kbus, port=str(kport),
                            **({"usb_version": 1} if kextra else {}))
                    ww.say(run, "keyboard plugged on %s port %d" % (kbus, kport))
                except Exception as e:
                    ww.say(run, "keyboard not plugged: %s" % e)
            if st == 0 and "ST PULL-WAIT" in com:
                try:
                    g.q.cmd("device_del", id="dev1")
                    time.sleep(5)
                    cut = {"pulled": "dev1" not in g.q.cmd("human-monitor-command", **{"command-line": "info usb"})}
                except Exception as e:
                    cut = {"pulled": False, "error": str(e)}
                ww.say(run, "cut: %s" % cut)
                st = 1
            elif st == 1 and "ST PLUG-WAIT" in com:
                try:
                    g.q.cmd("device_add", driver="usb-storage", id="dev1", bus=mbus, drive="stk", removable=True,
                            serial=STICK_SERIAL, **({} if mport is None else {"port": str(mport)}))
                    ww.say(run, "stick plugged again")
                except Exception as e:
                    ww.say(run, "stick not plugged again: %s" % e)
                st = 2
            since = time.time() - t_ser
            if ser == 0 and "SR GONE-WAIT" in com:
                time.sleep(3)
                ww.say(run, "adapter taken away")
                try:
                    g.q.cmd("device_del", id="ser1")
                except Exception as e:
                    ww.say(run, "adapter not taken away: %s" % e)
                ser, t_ser = 1, time.time()
            elif ser == 1 and ("SR GONE-REOPEN-WAIT" in com and since > 10 or since > 60):
                ww.say(run, "adapter plugged again")
                try:
                    g.q.cmd("device_add", driver="usb-serial", id="ser1", bus=sbus, port=str(sport), chardev="ser0")
                    ser, t_ser = 2, time.time()
                except Exception as e:
                    ww.say(run, "adapter not plugged again: %s" % e)
                    if since > 90:
                        ser = 9
            if time.time() - t0 >= 300 * (shots + 1):
                shots += 1
                try:
                    g.shot(os.path.join(run, "run-%02d.png" % shots))
                except Exception as e:
                    ww.say(run, "screen not taken: %s" % e)
            if "SR RUN-END" in com:
                finished = True
                time.sleep(10)
                break
        g.shot(os.path.join(run, "run-final.png"))
    finally:
        g.quit()
        echo.stop = True
        echo.join(10)
    ww.say(run, "run boot: %.0f s, %s" % (time.time() - t0, "SR RUN-END seen" if finished else "limit reached"))
    want = data_files(a.case)["RAND.BIN"]
    try:
        got = qemuguest().fat_read_file(qimg, stick, "RAND1.BIN", run)
        rb = {"equal": got == want, "bytes": None if got is None else len(got)}
    except Exception as e:
        rb = {"equal": None, "error": str(e)}
    with open(os.path.join(run, "readback.json"), "w") as f:
        json.dump({"readback": rb, "cut": cut}, f, indent=1)
    if not finished:
        return 3 if os.path.exists(os.path.join(run, "run-exited.txt")) else 2
    return 0


# ---------------------------------------------------------------- checks

def _has(text, pattern):
    return re.search(pattern, text, re.I | re.M) is not None


def _count(text, pattern):
    return len(re.findall(pattern, text, re.I | re.M))


def ftdi_rate(qtrace, rate):
    """QEMU's FTDI model writes the rate the divisor it was sent gives, not
    the rate asked: 115200 is sent as divisor 26 of 3 MHz and written as
    115384 (the NT 4.0 reading's trace). A rate within 3 % of the one asked
    is taken as that rate, a margin this rig sets."""
    return any(abs(int(v) - rate) <= rate * 3 // 100
               for v in re.findall(r"usb_serial_set_baud\b.*?baud rate (\d+)", qtrace, re.I))


ESCAPES = ("setdtr", "setrts", "clrdtr", "clrrts", "setdtr2", "setrts2")   # rdcusrss.c's session, in order


def ftdi_lines(qtrace):
    """The (line, state) pairs QEMU's FTDI model was sent by SET_MODEM_CTRL
    (request 0x4001): value bit 8 says DTR is set by the request and bit 0
    its state, bit 9 RTS and bit 1 its state (FTDI's request; QEMU's trace
    writes "got control 0x4001, value 0x303")."""
    got = set()
    for v in re.findall(r"usb_serial_handle_control\b.*?0x4001\b.*?value (0x[0-9a-f]+)", qtrace, re.I):
        v = int(v, 16)
        if v & 0x100:
            got.add(("dtr", v & 1))
        if v & 0x200:
            got.add(("rts", (v >> 1) & 1))
    return got


def ftdi_line_seq(qtrace):
    """The (line, state) changes QEMU's FTDI model was sent by SET_MODEM_CTRL, in the order sent: each
    request gives DTR where its value's bit 8 is set and then RTS where bit 9 is (as ftdi_lines)."""
    seq = []
    for v in re.findall(r"usb_serial_handle_control\b.*?0x4001\b.*?value (0x[0-9a-f]+)", qtrace, re.I):
        v = int(v, 16)
        if v & 0x100:
            seq.append(("dtr", v & 1))
        if v & 0x200:
            seq.append(("rts", (v >> 1) & 1))
    return seq


def ftdi_line_states(qtrace):
    """The device's (DTR, RTS) after each SET_MODEM_CTRL request as a whole (a request changes the lines
    its mask names), a state the same as the one before left out. The session's six line requests come
    after the open raised both lines, so its setdtr and setrts change nothing on the device: what reaches
    it, in order, is both on, DTR off, both off, DTR on, both on."""
    d = r = None
    out = []
    for v in re.findall(r"usb_serial_handle_control\b.*?0x4001\b.*?value (0x[0-9a-f]+)", qtrace, re.I):
        v = int(v, 16)
        if v & 0x100:
            d = v & 1
        if v & 0x200:
            r = (v >> 1) & 1
        if not out or out[-1] != (d, r):
            out.append((d, r))
    return out


def _run_in(seq, want):
    """True when want appears in seq as consecutive items."""
    return any(seq[i:i + len(want)] == want for i in range(len(seq) - len(want) + 1))


def _after(text, first, second):
    m = re.search(first, text, re.I | re.M)
    return m is not None and re.search(second, text[m.end():], re.I | re.M) is not None


def hid_lines(log):
    return [("the minidriver's start: hid 0627:0001 interface 0: passed up whole, a report descriptor of N bytes",
             _has(log, r"^hid 0627:0001 interface 0: passed up whole, a report descriptor of \d+ bytes$")),
            ("the stand-in's start: hidclass 0627:0001: 1 collection(s) served",
             _has(log, r"^hidclass 0627:0001: 1 collection\(s\) served"))]


START_RE = r"^host: node (\d+) rdcuhdu start device -> 0$"


def replug_checks(log):
    """The checks of a replug run, over the lines the host and the minidriver
    log (an NT 4.0 run's debug console): the first start, then the removal
    of that node (its "surprise removal -> 0" and its "remove -> 0", in
    that order), then the whole start again, each of its lines after the
    removal. A run with no removal fails the removal checks, and a run with
    the removal but no start after it fails the start checks. The stand-in's
    "not connected, no more reads" line is not asked for: the host takes the
    surprise removal as a stop and the transport is closed before its read is
    cancelled, so the stand-in never logs it."""
    m = re.search(START_RE, log, re.I | re.M)
    node = m.group(1) if m else r"\d+"
    rest = log[m.end():] if m else ""
    s = re.search(r"^host: node %s surprise removal -> 0$" % node, rest, re.I | re.M)
    after_s = rest[s.end():] if s else ""
    r = re.search(r"^host: node %s remove -> 0$" % node, after_s, re.I | re.M)
    again = after_s[r.end():] if r else ""
    before = log[:m.end() + s.start()] if (m and s) else log
    return [("before the unplug: the minidriver's start line",
             _has(before, r"^hid 0627:0001 interface 0: passed up whole")),
            ("before the unplug: the stand-in's start line",
             _has(before, r"^hidclass 0627:0001: 1 collection\(s\) served")),
            ("after the unplug: host: node N surprise removal -> 0", s is not None),
            ("after the surprise removal: host: node N remove -> 0", r is not None),
            ("plugged again: the minidriver's start line again after the removal",
             _has(again, r"^hid 0627:0001 interface 0: passed up whole")),
            ("plugged again: the stand-in's start line again after the removal",
             _has(again, r"^hidclass 0627:0001: 1 collection\(s\) served")),
            ("plugged again: rdcuhdu start device -> 0 again after the removal",
             _has(again, r"^host: node \d+ rdcuhdu start device -> 0$"))]


SR16_STEPS = ("OPEN COM3", "BUILD-DCB", "SET-STATE", "ECHO blocks=4 bytes=256",
              "SETDTR", "CLRDTR", "SETRTS", "CLRRTS", "COMM-ERROR", "CLOSE")


def nt_snapshot(com, phase):
    values = re.findall(r"^SR SNAP %s (\\Device\\RdcuSerial\d+)=(COM[1-9]\d*)$" % phase, com, re.M)
    return values


# The sockets identify adapters even when their COM names are exchanged.
SERIAL_TWO_PORTS = {
    "keep": ((3,), (3, 4), (4,), (3, 4), (4,), (5, 4), (4,), (3, 4), (), (4,), (3, 4)),
    "lowest": ((3,), (3, 4), (4,), (3, 4), (4,), (3, 4), (4,), (3, 4), (), (3,), (4, 3)),
}
SERIAL_TWO_ADAPTERS = ("a", "ab", "b", "ab", "b", "cb", "b", "ab", "", "b", "ab")
SERIAL_TWO_ECHO = {"a": "echo", "b": "echo2", "c": "echo3"}


def serial_two_tokens(t):
    return {adapter: [(phase.decode("ascii"), port.decode("ascii"))
                      for phase, port in SERIAL_TOKEN.findall(t.get(key, "").encode("ascii"))]
            for adapter, key in SERIAL_TWO_ECHO.items()}


def nt_serial_two(t, expect):
    com = t["com1"]
    observed = []
    markers = re.findall(r"^SR (SNAP [^ ]+ ready|TWO-SESSIONS-END)$", com, re.M)
    expected = ["SNAP %s ready" % phase for phase, _, _, _ in SERIAL_TWO]
    expected.insert(2, "TWO-SESSIONS-END")
    checks = [("serial phase markers in order", markers == expected)]
    tokens = serial_two_tokens(t)
    for (phase, count, _, _), adapters, numbers in zip(
            SERIAL_TWO, SERIAL_TWO_ADAPTERS, SERIAL_TWO_PORTS[expect]):
        values = nt_snapshot(com, phase)
        ports = {port for _, port in values}
        want = ["COM%d" % n for n in numbers]
        checks.append(("SERIALCOMM snapshot %s complete" % phase,
                       _count(com, r"^SR SNAP %s ready$" % phase) == 1
                       and len(values) == len({name for name, _ in values}) == len(ports) == count))
        checks.append(("exact COM numbers in %s" % phase, ports == set(want)))
        for adapter, assigned in zip(adapters, want):
            seen = [port for step, port in tokens[adapter] if step == phase]
            checks.append(("adapter %s owns %s in %s" % (adapter, assigned, phase),
                           seen == [assigned]))
        checks.append(("only present adapters sent tokens in %s" % phase,
                       all(step != phase for adapter in tokens if adapter not in adapters
                           for step, _ in tokens[adapter])))
        observed.append(("SERIALCOMM " + phase, ", ".join("%s=%s" % pair for pair in values) or "(empty)"))
    return checks, observed


def nt_session_checks(com, port):
    return [("%s opened by name" % port, _has(com, r"^SR OPEN %s ok=1$" % port)),
            *[("%s at %d 8N1: 4,096 bytes echoed with equal sums" % (port, rate),
               _has(com, r"^SR ECHO baud=%d sent=4096 got=4096 sumsent=([0-9a-f]+) sumgot=\1 bad=0 .* ok$" % rate))
              for rate in (9600, 115200)],
            ("%s timed read ended with no bytes after about 2,000 ms" % port,
             _has(com, r"^SR TIMEOUT ok=1 got=0 ms=(1[5-9]\d\d|[2-9]\d\d\d)$")),
            ("%s closed" % port, _has(com, r"^SR CLOSE ok=1$")),
            ("%s six line requests answered" % port, all(_has(com, r"^SR ESCAPE %s ok=1$" % op) for op in ESCAPES)),
            ("%s modem status read after open and each line request" % port,
             all(_has(com, r"^SR MODEM after=%s read=1 " % op) for op in ("open",) + ESCAPES))]


def nt_checks(case, t, wow=True):
    """([(what, passed)], [(what, why not read)]) over an NT run's texts."""
    log, com = t["debugcon"], t["com1"]
    c = CASES[case]
    if c.get("native_serial"):
        return nt_session_checks(com, "COM2") + [
            ("COM2 Win32 session finished", _has(com, r"^SR SESS-END$")),
        ], []
    svc = ctl()["svc"]
    checks = [("the controller started: host: node N %s start device -> 0" % svc,
               _has(log, r"^host: node \d+ %s start device -> 0$" % svc))]
    not_read = []
    if c["kind"] == "combo":
        hk, hn = nt_checks("hid-kbd", t)
        sk, sn = nt_checks("ser-ftdi", t, wow=False)
        return checks + [("kbd: " + w, v) for w, v in hk[1:]] + [("ftdi: " + w, v) for w, v in sk[1:]], hn + sn
    if c.get("absent"):
        # no hidclass.sys anywhere: WDMHOST.SYS refuses the minidriver by its dependency's name
        # (rdc-winwdm src/host/hload.c, its "dependency %s not found" and "unresolved %s!%s" lines)
        checks += [("rdcuhdu.sys refused: host: rdcuhdu.sys: dependency hidclass.sys not found",
                    _has(log, r"^host: rdcuhdu\.sys: dependency hidclass\.sys not found")),
                   ("its import named: host: rdcuhdu.sys: unresolved hidclass.sys!HidRegisterMinidriver",
                    _has(log, r"^host: rdcuhdu\.sys: unresolved hidclass\.sys!HidRegisterMinidriver")),
                   ("no hidclass.sys mapped", not _has(log, r"host: mapped hidclass\.sys at ")),
                   ("the HID device not started: no rdcuhdu start device -> 0",
                    not _has(log, r"rdcuhdu start device -> 0"))]
        return checks, not_read
    checks.append(("no import unresolved", not _has(log, r"unresolved")))
    if c["kind"] == "hid":
        checks += [("hidclass.sys mapped as rdcuhdu.sys's dependency: host: mapped hidclass.sys at",
                    _has(log, r"^host: mapped hidclass\.sys at ")),
                   ("rdcuhdu.sys mapped: host: mapped rdcuhdu.sys at", _has(log, r"^host: mapped rdcuhdu\.sys at "))]
        checks += hid_lines(log)
        checks.append(("the HID device started: host: node N rdcuhdu start device -> 0",
                       _has(log, r"^host: node \d+ rdcuhdu start device -> 0$")))
        if c.get("replug"):
            checks += replug_checks(log)
        if c.get("status"):
            checks += [("the second minidriver mapped: host: mapped rdcupad.sys at",
                        _has(log, r"^host: mapped rdcupad\.sys at ")),
                       ("both minidrivers registered, rdcuhdu first (the registry's order): host: rdcuhdu "
                        "DriverEntry -> 0, then host: rdcupad DriverEntry -> 0",
                        _after(log, r"^host: rdcuhdu DriverEntry -> 0$", r"^host: rdcupad DriverEntry -> 0$"))]
            seed, seed_checks = hs_seed_of(t, case, "nt")
            want = hs_nt_path(log)
            checks += seed_checks + [("the host logged its registry path once: WINWDM host: <path> at <address>",
                                      want is not None)]
            checks += hs_checks(com, seed, "direct", want or "(no path logged)")
        if c.get("input"):
            not_read.append((c["input"], W5))
    else:
        rates = (9600, 115200)
        checks += [("rdcuser.sys mapped: host: mapped rdcuser.sys at", _has(log, r"^host: mapped rdcuser\.sys at ")),
                   ("DriverEntry: rdcusrwd: platform facts ..., upper side nt",
                    _has(log, r"^rdcusrwd: platform facts [0-9a-f]+, upper side nt$")),
                   ("the port: rdcusrnt: COM3 is a serial port", _has(log, r"^rdcusrnt: COM3 is a serial port$")),
                   ("the adapter started: host: node N rdcuser start device -> 0",
                    _has(log, r"^host: node \d+ rdcuser start device -> 0$"))]
        if c.get("two"):
            for port in ("COM3", "COM4"):
                session = re.search(r"^SR OPEN %s .*?(?=^SR OPEN |^SR TWO-SESSIONS-END|\Z)" % port, com, re.M | re.S)
                checks += nt_session_checks(session[0] if session else "", port)
            checks.append(("both serial sessions finished", _has(com, r"^SR TWO-SESSIONS-END$")))
        else:
            checks.append(("SERIALCOMM holds COM3", _has(com, r"^SR SERIALCOMM \\Device\\RdcuSerial\d+=COM3$")))
            checks += nt_session_checks(com, "COM3")
        if wow and c.get("wow"):
            steps = [line for line in t.get("sr16", "").splitlines()
                     if not line.startswith(("SR16 ECHO-FAIL ", "SR16 ECHO-LATE "))]
            checks.append(("WOW opened COM3, echoed four blocks, toggled both lines and closed",
                           steps == ["SR16 " + op + " ok=1" for op in SR16_STEPS]))
        if "chip" in c:
            ev = bridge_events(t["chip"])
            names = [(e.get("event"), e) for e in ev]
            rate = [i for i, (n, e) in enumerate(names) if n == "rate"]
            lines = [i for i, (n, e) in enumerate(names) if n == "line_state"]
            checks += [("the bridge set both rates (9600 and 115200)",
                        all(any(n == "rate" and e.get("rate") == r for n, e in names) for r in rates)),
                       ("the control lines after the line coding (chipemu.py: line_state after the first rate)",
                        bool(rate) and any(i > rate[0] for i in lines)),
                       ("DTR raised and dropped (chipemu.py: line_state dtr 1 and 0)",
                        any(n == "line_state" and e.get("dtr") == 1 for n, e in names) and
                        any(n == "line_state" and e.get("dtr") == 0 for n, e in names))]
            if c["chip"] == "cp2102":
                checks.append(("RTS raised and dropped on the bridge",
                               {e.get("rts") for n, e in names if n == "line_state"} >= {0, 1}))
        elif not c.get("acm"):
            q = t["qtrace"]
            checks += [("the FTDI module's rates on the device (QEMU usb_serial_set_baud 9600 and 115200, "
                        "within its divisor's 3 %)", all(ftdi_rate(q, r) for r in rates)),
                       ("DTR and RTS each raised and dropped on the device (QEMU usb_serial_handle_control, "
                        "FTDI SET_MODEM_CTRL)", ftdi_lines(q) >= {("dtr", 1), ("dtr", 0), ("rts", 1), ("rts", 0)})]
        if "chip" not in c:
            for key in (("echo", "echo2") if c.get("two") else ("echo",)):
                checks.append(("%s far end echoed at least 8,192 bytes" % key,
                               any(int(m) >= 8192 for m in re.findall(r"echoed (\d+) bytes", t.get(key, "")))))
        if c["gone"]:
            gone_snapshot = com.partition("SR GONE-CLOSE ")[0]
            checks += [("removed while open: the pending read ended",
                        _has(com, r"^SR GONE-READ ok=0 error=[1-9]\d* got=0 ")),
                       ("COM3 removed while the port was open",
                        _has(com, r"^SR GONE-LINK COM3 absent error=2$") or
                        (_has(com, r"^SR GONE-LINK COM3 absent error=120$") and
                         _has(gone_snapshot, r"^SR GONE-SERIALCOMM values=\d+$") and
                         not _has(gone_snapshot, r"^SR GONE-SERIALCOMM .*?=COM3$"))),
                       ("the close then succeeded", _has(com, r"^SR GONE-CLOSE ok=1$")),
                       ("plugged again: COM3 opened again", _has(com, r"^SR GONE-REOPEN ok=1 after=\d+$")),
                       ("plugged again: SERIALCOMM holds COM3 again",
                        _has(com, r"^SR REOPEN-SERIALCOMM \\Device\\RdcuSerial\d+=COM3$")),
                       ("plugged again: rdcusrnt: COM3 is a serial port a second time",
                        _count(log, r"^rdcusrnt: COM3 is a serial port$") >= 2)]
        if "chip" in c:
            checks.append(("a fresh bridge connection was made for replug",
                           bridge_connected(t.get("chip-replug", ""))))
    return checks, not_read


def bridge_events(log):
    try:
        return [json.loads(row) for row in log.splitlines() if row.strip().startswith("{")]
    except ValueError:
        return []


def bridge_connected(log):
    return any(e.get("event") == "connected" for e in bridge_events(log))


def w95_base(log):
    """What every Windows 95 case reads first: WINWDM.386, the controller, its root hub, every import."""
    out = [("WINWDM.386 loaded: WINWDM: stage 2 started", _has(log, r"^WINWDM: stage 2 started"))]
    keys = w95_ctls("combo") if W95_COMBO[0] else W95_LEG[CONTROLLER[0]]["ctl"]
    for k in keys:
        s = W95_PCI[k]
        one = len(keys) == 1
        same = len([x for x in keys if W95_PCI[x]["hub"] == s["hub"]]) > 1
        shared = len([y for y in keys if W95_PCI[y]["pci"] == s["pci"]]) > 1
        x = re.escape(s["pci"] + "\\" + (s["loc"] if shared else "")) + "[^:]*: START_DEVICE 00000000"
        out.append(("the controller started: START_DEVICE 00000000" if one else
                    "the controller %s\\%s started: START_DEVICE 00000000" % (s["pci"], s["loc"]),
                    _has(log, r"^WINWDM PnP: " + x)))
        # rdc-winwdm dev (wt/w95rh) names the root hub's instance by its parent on Windows 95 (<8 hex>&0)
        hub = re.escape(s["hub"] + "\\")
        ids = ("(%s)" if same else "(0|%s)") % root_hub_ids(k)[1].split("\\")[-1] if not one else "(0|[0-9A-F]{8}&0)"
        out.append(("the root hub started: %s\\(0|<parent>&0): START_DEVICE 00000000" % s["hub"] if one else
                    "the root hub of %s started: %s\\(0|%s): START_DEVICE 00000000" %
                    (s["loc"], s["hub"], root_hub_ids(k)[1].split("\\")[-1]),
                    _has(log, r"^WINWDM PnP: %s%s: START_DEVICE 00000000" % (hub, ids))))
    return out + [("no import missing (no 'missing import', every map line '..., 0 missing')",
                   not _has(log, r"missing import") and not _has(log, r"imports, [1-9]\d* missing"))]


def w95_hid_checks(case, log):
    """The start of a Windows 95 HID case. Under WINWDM.386 the stand-in's platform answer is VMM (the
    registry path WINWDM gives DriverEntry has no \\Registry\\ prefix: rdc-winwdm src/kernel/vxd_pnp.c), so
    since record 0035 hidclass.sys takes its Windows 95 side (rdcuhcwd.c, HcSetup and W95Setup), which logs
    nothing at VMM 4.00 or later where VMOUSE answers. A line 'no upper side' says the side was not taken."""
    d = re.escape("USB\\VID_0627&PID_0001\\")
    checks = w95_base(log)
    checks.append(("hidclass.sys loaded as a library: WINWDM loader: library hidclass.sys loaded (the rig's one "
                   "copy is in WINWDM's own folder)", _has(log, r"^WINWDM loader: library hidclass\.sys loaded")))
    checks += hid_lines(log)
    checks += [("the HID device started: USB\\VID_0627&PID_0001\\...: START_DEVICE 00000000",
                _has(log, r"^WINWDM PnP: %s\S*: START_DEVICE 00000000" % d)),
               ("the stand-in took its Windows 95 side (record 0035): no 'hidclass: ... no upper side' line",
                not _has(log, NO_UPPER))]
    if W95[case]["device"] != "usb-kbd":
        checks.append(("its pointer side on: no 'hidclass: VMOUSE does not answer' line", not _has(log, VMOUSE_OFF)))
    return checks


# ---- the rig's programs in a Windows 95 guest: rdcuhit.exe ("HT ...") and rdcuh16.com ("HD ..."), both on the
# debug console. A line of the drivers' may come before one of theirs on a console line, so each is found by its
# own words wherever it starts.

EV_RE = re.compile(r"(HT|HD) (START|HOTKEY|READY|FAIL|KD|KU|CH|LOCK|BD|BU|BTN|POS|ACT|CLIP|MARK|K|M0|M24|MS|END)"
                   r"((?: (?:[A-Z]\b(?!=)|[a-z0-9]+=[0-9a-fA-F-]+))*)")


class Ev:
    def __init__(self, src, tag, rest):
        self.src, self.tag = src, tag
        self.arg, self.f = None, {}
        for w in rest.split():
            if "=" in w:
                k, v = w.split("=", 1)
                self.f[k] = v
            else:
                self.arg = w

    def x(self, k):
        """A field as hex."""
        return int(self.f[k], 16)

    def d(self, k):
        """A field as decimal."""
        return int(self.f[k])

    def s16(self, k):
        """A field as a signed 16-bit hex word."""
        v = self.x(k)
        return v - 0x10000 if v >= 0x8000 else v


def events(log):
    return [Ev(m.group(1), m.group(2), m.group(3)) for m in EV_RE.finditer(log)]


def phases(evs):
    """{mark number: the events after that mark and before the next}; 0 before the first mark."""
    out, n = {0: []}, 0
    for e in evs:
        if e.src == "HT" and e.tag == "MARK":
            n = e.d("n")
            out[n] = []
            continue
        out.setdefault(n, []).append(e)
    return out


def _kd(evs, vk=None, sc=None, e=None):
    return [x for x in evs if x.tag == "KD" and (vk is None or x.x("vk") == vk) and
            (sc is None or x.x("sc") == sc) and (e is None or x.d("e") == e)]


def _order(seq, want):
    """True when the items of want appear in seq in that order."""
    i = 0
    for v in seq:
        if i < len(want) and v == want[i]:
            i += 1
    return i == len(want)


def _screen(evs):
    s = [e for e in evs if e.tag == "START" and e.src == "HT"]
    return (s[0].d("w"), s[0].d("h")) if s else (0, 0)


def _near(evs, screen, fx, fy):
    """A pointer position within 3 % of the screen's width (8 pixels at least) of a fraction of it."""
    w, h = screen
    tol = max(8, w * 3 // 100)
    return any(abs(e.d("x") - fx * w) <= tol and abs(e.d("y") - fy * h) <= tol
               for e in evs if e.tag == "POS")


def _btn(evs, tag, which):
    return [e for e in evs if e.tag == tag and e.arg == which]


def _shots(text):
    out = {}
    for line in text.splitlines():
        p = line.split()
        if len(p) == 2 and re.match(r"^\d+x\d+$", p[1]):
            out[p[0]] = tuple(int(v) for v in p[1].split("x"))
    return out


def _text_mode(size):
    """A full-screen MS-DOS box shows a VGA text mode: 400 lines, 9 or 8 pixels a column."""
    return size is not None and size[1] == 400 and size[0] in (640, 720)


def _dos(evs, start):
    """The DOS program's events from its start line on."""
    for i, e in enumerate(evs):
        if e.src == "HD" and e.tag == "START" and e.arg == start:
            return evs[i + 1:]
    return None


def _dos_keys(evs):
    return [(e.x("sc"), e.x("ch")) for e in evs if e.src == "HD" and e.tag == "K"]


def _split_at(keys, key):
    """(before, after) the first key, or (keys, None) when it is not there."""
    if key in keys:
        i = keys.index(key)
        return keys[:i], keys[i + 1:]
    return keys, None


def _ended(evs):
    """Esc read (scan 01), then the program's end line."""
    for i, e in enumerate(evs):
        if e.src == "HD" and e.tag == "K" and e.x("sc") == 0x01:
            return any(x.src == "HD" and x.tag == "END" for x in evs[i + 1:])
    return False


def set_report_seen(trace):
    """A control request's setup stage in QEMU's xHCI trace (usb_xhci_fetch_trb, TR_SETUP; its parameter
    holds the 8 setup bytes): bmRequestType 21h, SET_REPORT (09h), the report type output (02h) in wValue's
    high byte (HID 1.11, section 7.2.2)."""
    for v in re.findall(r"TR_SETUP, p 0x([0-9a-f]+)", trace, re.I):
        p = int(v, 16)
        if p & 0xFFFF == 0x0921 and (p >> 24) & 0xFF == 0x02:
            return True
    return False


def _locks(evs):
    return [(e.d("caps"), e.d("num")) for e in evs if e.tag == "LOCK"]


def _program(evs):
    return ("the rig's program started: HT READY, its mark key registered (HT HOTKEY ok=1)",
            any(e.tag == "READY" for e in evs) and any(e.tag == "HOTKEY" and e.d("ok") == 1 for e in evs))


CAD_SHOTS = ("cad-before", "cad-usb", "cad-ps2-before", "cad-ps2")


def close_program_seen(shots):
    """The USB chord brought up the same screen as the PS/2 control."""
    before, usb, ps2_before, ps2 = (shots.get(label) for label in CAD_SHOTS)
    return bool(before and ps2_before and usb and usb == ps2 and usb != before and ps2 != ps2_before)


def keys_checks(evs, shots, trace, cad_shots):
    """V1 over rdcuhit.exe's and rdcuh16.com's lines, the screens' sizes and the light's trace."""
    ph = phases(evs)
    p = lambda n: ph.get(n, [])  # noqa: E731
    chars = [e.x("c") for e in p(1) if e.tag == "CH"]
    checks = [_program(evs),
              ("V1 letters: a, b, c and Shift+A on the USB keyboard reach a Windows program as WM_CHAR 61 62 63 41 "
               "(mark 1)", _order(chars, [0x61, 0x62, 0x63, 0x41])),
              ("V1 the letters' scan codes 1e 30 2e, no E0 (mark 1)",
               all(_kd(p(1), vk, sc, 0) for vk, sc in ((0x41, 0x1E), (0x42, 0x30), (0x43, 0x2E)))),
              ("V6 the side's VxD calls ran: a forced key arrived at all (a WM_KEYDOWN at mark 1)", bool(_kd(p(1))))]
    for name, vk, sc in (("up", 0x26, 0x48), ("down", 0x28, 0x50), ("left", 0x25, 0x4B), ("right", 0x27, 0x4D),
                         ("Insert", 0x2D, 0x52), ("keypad Enter", 0x0D, 0x1C), ("keypad /", 0x6F, 0x35)):
        checks.append(("V1 the E0 key %s: WM_KEYDOWN vk %02x scan %02x with the extended bit (mark 2)" % (name, vk, sc),
                       bool(_kd(p(2), vk, sc, 1))))
    reps = [e for e in _kd(p(6), 0x58) if e.d("p") == 1]
    states = _locks(p(7))
    checks += [("V1 Pause: WM_KEYDOWN VK_PAUSE (13) (mark 3)", bool(_kd(p(3), 0x13))),
               ("V1 Ctrl+Pause: WM_KEYDOWN VK_CANCEL (03), the Break, scan 46 with E0 (mark 3)",
                bool(_kd(p(3), 0x03, 0x46, 1))),
               ("V1 Print Screen: a bitmap put on the clipboard (mark 4)",
                any(e.tag == "CLIP" and e.d("bitmap") == 1 for e in p(4))),
               ("V1 Alt+Print Screen: a bitmap put on the clipboard (mark 5)",
                any(e.tag == "CLIP" and e.d("bitmap") == 1 for e in p(5))),
               ("V1 X held 3 s repeats: 5 or more WM_KEYDOWN of X with the previous-state bit, then its WM_KEYUP "
                "(mark 6)", len(reps) >= 5 and any(e.tag == "KU" and e.x("vk") == 0x58 for e in p(6))),
               ("V1 Caps Lock twice, then Num Lock: Windows' lock states caps on, caps off, then Num Lock changed "
                "(mark 7)", any(_order(states, [(1, n), (0, n), (0, 1 - n)]) for n in (0, 1))),
               ("V1 the light: a SET_REPORT of an output report sent to the keyboard after the lock keys (QEMU's "
                "xHCI trace, a TR_SETUP 21 09 with 02 in wValue's high byte)", set_report_seen(trace)),
               ("V1 Ctrl+Esc through forced keys: the program deactivated, WM_ACTIVATEAPP 0 (mark 8)",
                any(e.tag == "ACT" and e.d("a") == 0 for e in p(8))),
               ("V1 Alt+Tab through forced keys: the program deactivated (mark 9)",
                any(e.tag == "ACT" and e.d("a") == 0 for e in p(9))),
               ("V1 Ctrl+Alt+Del through forced keys: Close Program matches the PS/2 control (marks 10, 13)",
                10 in ph and 13 in ph and close_program_seen(cad_shots)),
               ("V1 a PS/2 keyboard typing beside it: Q (PS/2) and W (USB, held) both reach the program (mark 11)",
                bool(_kd(p(11), 0x51)) and bool(_kd(p(11), 0x57)))]
    dos = _dos(p(12), "K")
    keys = _dos_keys(dos or [])
    win, rest = _split_at(keys, (0x02, 0x31))
    mid, full = _split_at(rest or [], (0x03, 0x32))
    window = shots.get("dos-window")
    went_full = window is not None and not _text_mode(window) and _text_mode(shots.get("dos-full"))
    checks += [("V1 MS-DOS box: the rig's DOS program started (HD START K after mark 12)", dos is not None),
               ("V1 MS-DOS box, windowed: a, b, c reach INT 16h (scan 1e 30 2e, characters 61 62 63)",
                _order(win, [(0x1E, 0x61), (0x30, 0x62), (0x2E, 0x63)])),
               ("V1 MS-DOS box, windowed: the grey keys up and Insert reach INT 16h with E0 as the character "
                "(scan 48, 52)", (0x48, 0xE0) in win and (0x52, 0xE0) in win),
               ("V1 MS-DOS box, windowed: keypad Enter reaches INT 16h as scan e0, character 0d", (0xE0, 0x0D) in win),
               ("V1 MS-DOS box: the PS/2 keyboard typing beside it reaches INT 16h (1 and 2, scan 02 and 03)",
                rest is not None and full is not None),
               ("V1 MS-DOS box: USB Alt+Enter took it full screen (the screen in a text mode, 400 lines)",
                went_full),
               ("V1 MS-DOS box, full screen: d and right reach INT 16h (scan 20 character 64; scan 4d character e0)",
                went_full and full is not None and _order(full, [(0x20, 0x64), (0x4D, 0xE0)])),
               ("V1 MS-DOS box: USB Alt+Enter took it back to a window (the screen at its size before)",
                went_full and shots.get("dos-back") == window),
               ("V1 MS-DOS box: USB Esc ended the program (scan 01, then HD END)", _ended(dos or []))]
    observed = [("V1 the repeats of X held 3 s (WM_KEYDOWN with the previous-state bit)", str(len(reps))),
                ("V1 Windows' lock states at mark 7, in order (caps, num)", str(states))]
    not_read = [("V1 the keys typed into Notepad", "read in the rig's own window, which takes WM_KEYDOWN and WM_CHAR "
                 "from USER as Notepad does; Notepad's text is not read"),
                ("V1 the light's value on the keyboard", "QEMU's trace shows the SET_REPORT request, not the byte it "
                 "carries, and QEMU logs no USB keyboard light"),
                ("V1 no key before the gate (SYSSTATE_PREINITCOMPLETE)", "the rig sends no key before its program "
                 "has started"),
                ("V1 Pause, Ctrl+Pause and Print Screen in an MS-DOS box", "not sent there by the rig")]
    return checks, not_read, observed


def mouse_checks(evs, shots):
    """V2."""
    ph = phases(evs)
    p = lambda n: ph.get(n, [])  # noqa: E731

    def moved(n, sx, sy):
        pos = [(e.d("x"), e.d("y")) for e in p(n) if e.tag == "POS"]
        return len(pos) >= 2 and (pos[-1][0] - pos[0][0]) * sx >= 20 and (pos[-1][1] - pos[0][1]) * sy >= 20
    dos = _dos(p(4), "M") or []
    m0 = [e for e in dos if e.tag == "M0"]
    m24 = [e for e in dos if e.tag == "M24"]
    ms = [e for e in dos if e.tag == "MS"]
    pressed = [i for i, e in enumerate(ms) if e.x("b") & 1]
    checks = [_program(evs),
              ("V2 the USB mouse moves Windows' pointer right and down, 20 pixels or more each (mark 1)",
               moved(1, 1, 1)),
              ("V2 its left button: WM_LBUTTONDOWN and WM_LBUTTONUP (mark 2)",
               bool(_btn(p(2), "BD", "L")) and bool(_btn(p(2), "BU", "L"))),
              ("V2 its right button: WM_RBUTTONDOWN and WM_RBUTTONUP (mark 2)",
               bool(_btn(p(2), "BD", "R")) and bool(_btn(p(2), "BU", "R"))),
              ("V2 the PS/2 mouse beside it still moves the pointer, left and up (mark 3)", moved(3, -1, -1)),
              ("V2 MS-DOS box: INT 33h function 0 finds a driver (AX FFFF) with 2 or 3 buttons",
               any(e.x("ax") == 0xFFFF and e.x("bx") in (2, 3) for e in m0)),
              ("V2 MS-DOS box: INT 33h function 24h answered (CH, the type, 1 to 5)",
               any(1 <= (e.x("cx") >> 8) <= 5 for e in m24)),
              ("V2 MS-DOS box: full screen by PS/2 Alt+Enter (the screen in a text mode)",
               _text_mode(shots.get("dos-full"))),
              ("V2 MS-DOS box, full screen: the USB mouse's motion reaches INT 33h (function 0Bh's sums right and "
               "down)", any(e.s16("mx") > 0 and e.s16("my") > 0 for e in ms)),
              ("V2 MS-DOS box, full screen: the USB left button reaches INT 33h (function 3, bit 0 on, then off)",
               bool(pressed) and any(not (e.x("b") & 1) for e in ms[pressed[0] + 1:])),
              ("V2 MS-DOS box: PS/2 Esc ended the program (scan 01, then HD END)", _ended(dos))]
    observed = [("V2 INT 33h function 24h (BX the version, CH the type, CL the interrupt; the PS/2 mouse's data "
                 "as VMOUSE keeps them)", "; ".join("bx=%s cx=%s" % (e.f.get("bx"), e.f.get("cx")) for e in m24)),
                ("V2 INT 33h function 0 (AX, BX the buttons)",
                 "; ".join("ax=%s bx=%s" % (e.f.get("ax"), e.f.get("bx")) for e in m0))]
    not_read = [("V2 with the PS/2 mouse removed, and whether a pointer is shown when VMOUSE is told of a mouse "
                 "(question 680)", "QEMU's PC machine always has its PS/2 mouse and the rig has no step that "
                 "removes it from Windows; while VMOUSE holds the PS/2 mouse's data the side does not call "
                 "VMD_Set_Mouse_Data"),
                ("V2 Paint", "read in the rig's own window, which takes the mouse messages from USER as Paint does")]
    return checks, not_read, observed


def buttons_checks(evs):
    """V3: each press reaches USER and is let go; what USER makes of two held across each other is observed."""
    ph = phases(evs)
    checks = [_program(evs)]
    observed = []
    for n, first, second, words in ((1, "L", "R", "PS/2 left held, then USB right"),
                                    (2, "L", "R", "USB left held, then PS/2 right")):
        evs_n = ph.get(n, [])
        downs = [e.arg for e in evs_n if e.tag == "BD"]
        checks += [("V3 %s: both downs reach USER, left first (mark %d)" % (words, n), _order(downs, [first, second])),
                   ("V3 %s: each button let go (WM_LBUTTONUP and WM_RBUTTONUP, mark %d)" % (words, n),
                    bool(_btn(evs_n, "BU", "L")) and bool(_btn(evs_n, "BU", "R")))]
        observed.append(("V3 %s (mark %d): the messages and the MK_ flags USER gave" % (words, n),
                         " ".join("%s%s:%s" % (e.tag, e.arg, e.f.get("k")) for e in evs_n if e.tag in ("BD", "BU"))))
    last = [e for e in ph.get(2, []) if e.tag == "BTN"]
    checks.append(("V3 no button held at the end: USER's last button state none (HT BTN l=0 r=0 m=0, mark 2)",
                   bool(last) and last[-1].d("l") == 0 and last[-1].d("r") == 0 and last[-1].d("m") == 0))
    return checks, [], observed


def middle_checks(evs):
    """V4."""
    ph = phases(evs)
    checks = [_program(evs)]
    for n, b, words in ((1, "L", "left, the control"), (2, "R", "right, the control"),
                        (3, "M", "middle, with no VMD_Set_Middle_Button hook")):
        checks.append(("V4 the USB mouse's %s button reaches USER: WM_%sBUTTONDOWN and UP (mark %d)" % (words, b, n),
                       bool(_btn(ph.get(n, []), "BD", b)) and bool(_btn(ph.get(n, []), "BU", b))))
    return checks, [], []


def full_span(log, offsets):
    """The debug console's text between the rig's offsets full-begin and full-end, or "" without both."""
    at = {}
    for line in offsets.splitlines():
        p = line.split()
        if len(p) == 2 and p[1].isdigit():
            at[p[0]] = int(p[1])
    if "full-begin" in at and "full-end" in at and at["full-begin"] <= at["full-end"]:
        return log[at["full-begin"]:at["full-end"]]
    return ""


def tablet_checks(evs, shots, log="", offsets=""):
    """V5."""
    ph = phases(evs)
    scr = _screen(evs)
    p = lambda n: ph.get(n, [])  # noqa: E731
    w, h = scr
    tol = max(8, w * 3 // 100)
    clicks = [e for e in _btn(p(2), "BD", "L") if abs(e.d("x") - w // 2) <= tol and abs(e.d("y") - h // 2) <= tol]
    checks = [_program(evs),
              ("V5 the tablet puts the pointer a quarter across and a quarter down (within 3 %, mark 1)",
               _near(p(1), scr, 0.25, 0.25)),
              ("V5 ... and three quarters across, half down (mark 1)", _near(p(1), scr, 0.75, 0.5)),
              ("V5 the tablet's button: WM_LBUTTONDOWN at the screen's centre, and its WM_LBUTTONUP (mark 2)",
               bool(clicks) and bool(_btn(p(2), "BU", "L"))),
              ("V5 an MS-DOS box started (HD START M after mark 3)", _dos(p(3), "M") is not None),
              ("V5 the MS-DOS box windowed and in front: the pointer lands where the tablet says (0.3, 0.3; mark 3)",
               _near(p(3), scr, 0.3, 0.3)),
              ("V5 the MS-DOS box full screen by PS/2 Alt+Enter (the screen in a text mode)",
               _text_mode(shots.get("dos-full"))),
              ("V5 the MS-DOS box behind the rig's window: the pointer lands where the tablet says (0.4, 0.7; mark 4)",
               _near(p(4), scr, 0.4, 0.7))]
    full = events(full_span(log, offsets))
    pos = [e for e in full if e.tag == "POS"]
    observed = [("V5 the MS-DOS box full screen, the tablet at 0.6, 0.6: whether Windows' pointer went there "
                 "(the program's positions between the rig's offsets full-begin and full-end)",
                 "not observed (no position written then)" if not pos else
                 ("yes" if _near(pos, scr, 0.6, 0.6) else "no: " + " ".join("%s,%s" % (e.f["x"], e.f["y"])
                                                                           for e in pos)[:200])),
                ("V5 INT 33h while the box was full screen (function 3's buttons and position)",
                 "; ".join("b=%s x=%s y=%s" % (e.f.get("b"), e.f.get("x"), e.f.get("y"))
                           for e in full if e.tag == "MS")[:400] or "not observed")]
    not_read = [("V5 the buttons with a usb-mouse beside the tablet, ending with both held",
                 "QEMU gives one console's button events to one device: the rig cannot hold a button on two USB "
                 "pointers at once")]
    return checks, not_read, observed


def w95_ser_checks(t):
    """S4: the VCOMM side on Windows 95 (record 0038, section 10, and section 6's V1 to V3)."""
    log, com = t["debugcon"], t["com1"]
    d = re.escape("USB\\VID_0403&PID_6001\\")
    checks = w95_base(log) + [
        ("rdcuser.sys's DriverEntry returned 0", _has(log, r"^WINWDM PnP: rdcuser\.sys: DriverEntry returned 00000000")),
        ("DriverEntry: rdcusrwd: platform facts ..., upper side vcomm",
         _has(log, r"^rdcusrwd: platform facts [0-9a-f]+, upper side vcomm$")),
        ("the switch read: no 'RdcUsbSerialVcomm ...: the VCOMM side stays off' line",
         not _has(log, r"the VCOMM side stays off")),
        ("V1 registered with VCOMM, the reference data given by its DriverControl call from inside the "
         "registration: rdcusrvp: _VCOMM_Register_Port_Driver (not 0), reference data given",
         _has(log, r"^rdcusrvp: _VCOMM_Register_Port_Driver (?!00000000)[0-9a-f]{8}, reference data given ")),
        ("COM3 added to VCOMM once: rdcusrvp: COM3 added to VCOMM: (not 0), and no other add",
         _count(log, r"^rdcusrvp: COM3 added to VCOMM: (?!00000000)[0-9a-f]{8}$") == 1 and
         _count(log, r"added to VCOMM") == 1),
        ("the adapter started: USB\\VID_0403&PID_6001\\...: START_DEVICE 00000000",
         _has(log, r"^WINWDM PnP: %s\S*: START_DEVICE 00000000" % d)),
        ("the session program found COM3: SR WAIT COM3 ok=1", _has(com, r"^SR WAIT COM3 ok=1 ")),
        ("V3 the port opened by name, with no child devnode: SR OPEN COM3 ok=1", _has(com, r"^SR OPEN COM3 ok=1$"))]
    for r in (9600, 115200):
        checks.append(("%d 8N1: 4,096 bytes echoed, both sums equal" % r,
                       _has(com, r"^SR ECHO baud=%d sent=4096 got=4096 .* bad=0 .* ok$" % r)))
    q = t["qtrace"]
    checks += [("the timed read ended with no bytes after about 2,000 ms",
                _has(com, r"^SR TIMEOUT ok=1 got=0 ms=(1[5-9]\d\d|[2-9]\d\d\d)$")),
               ("the port closed", _has(com, r"^SR CLOSE ok=1$")),
               ("the six line requests answered (SR ESCAPE ok=1 each)",
                all(_has(com, r"^SR ESCAPE %s ok=1$" % op) for op in ESCAPES)),
               ("the modem status read after the open and each line request (SR MODEM read=1 each)",
                all(_has(com, r"^SR MODEM after=%s read=1 " % op) for op in ("open",) + ESCAPES)),
               ("the FTDI module's rates on the device (QEMU usb_serial_set_baud 9600 and 115200, within its "
                "divisor's 3 %)", all(ftdi_rate(q, r) for r in (9600, 115200))),
               ("DTR and RTS reaching the device in the session's order, one change after another: both on, DTR "
                "off, both off, DTR on, both on (QEMU usb_serial_handle_control, FTDI SET_MODEM_CTRL, each request's "
                "lines by its mask)",
                _run_in(ftdi_line_states(q), [(1, 1), (0, 1), (0, 0), (1, 0), (1, 1)])),
               ("the echo side echoed both rates' bytes (echo.log: 8,192 bytes or more)",
                any(int(m) >= 8192 for m in re.findall(r"echoed (\d+) bytes", t["echo"]))),
               ("the pending read ended (VCOMM: with an error or with nothing read)",
                stochecks.vcomm_gone_read(com.splitlines())),
               ("the close then succeeded", _has(com, r"^SR GONE-CLOSE ok=1$")),
               ("the name refused while the adapter was away: error 31 (S4)", _has(com, r"^SR GONE-REFUSED error=31$")),
               ("plugged again: COM3 opened again", _has(com, r"^SR GONE-REOPEN ok=1 after=\d+$")),
               ("plugged again: COM3 served again with no second add: rdcusrvp: COM3 served again",
                _has(log, r"^rdcusrvp: COM3 served again$")),
               ("the session ran to its end: SR RUN-END", _has(com, r"^SR RUN-END$"))]
    observed = [("V2 the side's global events ran under WINWDM.386 (read only as the echo and the line requests "
                 "working)", "yes" if _has(com, r"^SR ECHO baud=9600 .* ok$") else "no")]
    not_read = [("a write while the adapter is away, and the bytes a read gives that arrived before the removal",
                 "the session program writes nothing while the adapter is away and its read waits on no bytes"),
                ("no fault at Windows' shutdown", "the rig ends QEMU without shutting Windows 95 down")]
    return checks, not_read, observed


def w95_checks(case, t):
    """([(what, passed)], [(what, why not read)], [(what, read)]) over a Windows 95 run's texts."""
    log = t["debugcon"]
    c = W95[case]
    if c["kind"] == "ser":
        return w95_ser_checks(t)
    checks = w95_hid_checks(case, log)
    if c["kind"] == "hidst":
        # Under WINWDM.386 the path given to DriverEntry is the devnode's software key with no \Registry\
        # prefix (rdc-winwdm src/kernel/vxd_pnp.c).
        checks += [("both minidrivers registered, rdcuhdu.sys first (the keyboard's devnode): its DriverEntry "
                    "returned 00000000, then rdcupad.sys's",
                    _after(log, r"^WINWDM PnP: rdcuhdu\.sys: DriverEntry returned 00000000\s*$",
                           r"^WINWDM PnP: rdcupad\.sys: DriverEntry returned 00000000\s*$"))]
        seed, seed_checks = hs_seed_of(t, case, "w95")
        checks += seed_checks + hs_checks(t["com1"], seed, "gate", hs_w95_path(case))
        return checks, [("the keys and the pointer reaching Windows", "this case reads the start and the record; "
                         "hid-keys and hid-mouse read record 0035's V1 and V2")], []
    if c["kind"] == "hid":
        return checks, [("the keys, the pointer and the light", "this case reads the start alone; hid-keys, "
                         "hid-mouse, hid-buttons, hid-middle and hid-tablet read record 0035's V1 to V5")], []
    evs = events(log)
    shots = _shots(t["shots"])
    if c["reading"] == "V1":
        more = keys_checks(evs, shots, t["ltrace"], t.get("cad-shots", {}))
    elif c["reading"] == "V2":
        more = mouse_checks(evs, shots)
    elif c["reading"] == "V3":
        more = buttons_checks(evs)
    elif c["reading"] == "V4":
        more = middle_checks(evs)
    else:
        more = tablet_checks(evs, shots, log, t["offsets"])
    return checks + more[0], more[1], more[2]


def texts(run):
    names = {"debugcon": "debugcon.log", "com1": "com1.log", "qtrace": "qtrace.log", "echo": "echo.log",
             "chip": "chipemu.jsonl", "chip-replug": "chipemu-replug.jsonl",
             "sr16": os.path.join("floppy", "SR16.TXT"), "echo2": "echo2.log", "echo3": "echo3.log", "run-debugcon": "run-debugcon.log", "run-serial": "run-serial.log",
             "readback": "readback.json", "st95-status": "st95-status.json", "shots": "shots.txt",
             "ltrace": "ltrace.log", "offsets": "offsets.txt", "host-log": "host.log", "seed": "seed.txt"}
    t = {k: read(os.path.join(run, v)) for k, v in names.items()}
    t["cad-shots"] = {}
    for label in CAD_SHOTS:
        path = os.path.join(run, label + ".png")
        if png_size(path) is not None:
            t["cad-shots"][label] = sha256(path)
    return t


def w95_r55_binding(system, log, com, storage):
    def exported(name):
        blocks = re.findall(r"^ST R55-%s-BEGIN\s*$\n(.*?)^ST R55-%s-END\s*$" % (name, name),
                            com, re.M | re.S)
        if len(blocks) != 1 or not blocks[0].lstrip().startswith("REGEDIT4"):
            return {}
        return {key.lower(): {name.lower(): value.lower() for name, value in values.items()}
                for key, values in parse_reg(blocks[0]).items()}

    # Tie the Enum instance to WINWDM's live child, rather than a key left on disk.
    devices = set(re.findall(r"^WINWDM PnP: (RDCUMS\\GENDISK\\[^:\s]+): Create_DevNode 0, devnode [0-9a-f]+$",
                             log.lower(), re.I | re.M))
    enum = exported("ENUM")
    key = enum.get("hkey_local_machine\\enum\\" + next(iter(devices), ""), {}).get("driver")
    classes = exported("CLASS")
    prefix = R55_CLASS.lower() + "\\"
    bound = [("storage\\" + path[len(prefix):], values) for path, values in classes.items()
             if path.startswith(prefix) and re.fullmatch(r"[0-9]+", path[len(prefix):])
             and values.get("infsection") == "child" and values.get("devloader") == "*ios"
             and values.get("portdriver") == "rdcumsio.pdr"
             and values.get("infpath", "").rsplit("\\", 1)[-1] == "rdcumsio.inf"]
    class_key = bound[0][0] if len(bound) == 1 else None
    return [
        stochecks.yes("V8", "release-copy", system == "95osr2" and storage["copy_only"] and
                      not storage["probe"] and not stochecks.probe(stochecks.image_lines(log)),
                      "OSR2 copy with shipping storage images"),
        stochecks.yes("V8", "release-child-inf", class_key is not None,
                      "Storage class entries bound by rdcumsio.inf [Child]: %s" % [name for name, _ in bound]),
        stochecks.yes("V8", "driver-key-match", len(devices) == 1 and key is not None and key == class_key,
                      "GenDisk %s: Enum Driver %r, release class key %r" % (sorted(devices), key, class_key)),
    ]


def depth1_start_line(log):
    """Return the depth-one callback line after a deferred start publishes its disk."""
    prefix = "WINWDM PnP: "
    instance = w95_instance("msc-depth1")
    node = prefix + instance + ": "
    load = r"WINWDM PnP: loading .*\\rdcumsc\.sys"
    entry = "WINWDM PnP: rdcumsc.sys: DriverEntry "
    disk = r"WINWDM PnP: RDCUMS\\GENDISK\\[^:]+: "
    registrations = set()
    target = start = None
    step = 0
    for index, line in enumerate(log.splitlines(), 1):
        reg = re.fullmatch(r"WINWDM PnP: (.+): Register_Device_Driver (enter|leave) devnode "
                           r"([0-9a-f]+)(?: result ([0-9a-f]+))?", line, re.I)
        if reg:
            _, action, handle, _ = reg.groups()
            if action == "enter":
                if handle in registrations:
                    return None
                registrations.add(handle)
                if line.startswith(node):
                    if len(registrations) != 1 or target is not None:
                        return None
                    target = handle
            elif handle not in registrations:
                return None
            else:
                registrations.remove(handle)

        if start is None:
            if re.fullmatch(load, line, re.I) or line.startswith(entry) or line.startswith(node + "START_DEVICE"):
                return None
            callback = re.fullmatch(r"WINWDM PnP: config callback enter devnode ([0-9a-f]+) "
                                    r"function 1 subfunction [0-9a-f]+ flags [0-9a-f]+ pass 0 thread 0", line)
            if not callback or callback[1] != target:
                continue
            if registrations != {target}:
                return None
            start = index
            required = [
                re.escape(node) + r"start deferred for uncached image rdcumsc\.sys",
                re.escape(node) + "start request queue enter",
                re.escape(node) + "start request queue leave",
                prefix + "config callback leave devnode " + target + " function 1 result 0",
                re.escape(node) + "Register_Device_Driver leave devnode " + target + " result 0",
                load,
                r"WINWDM PnP: rdcumsc\.sys: map status 00000000, .* 0 missing",
                re.escape(entry) + r"with .+",
                re.escape(entry) + r"returned 00000000",
                re.escape(node) + "AddDevice 00000000",
                re.escape(node) + "START_DEVICE 00000000",
                re.escape(node) + "Reenumerate_DevNode enter parent " + target + " flags 0 pass 0 thread 0 irql 0",
                prefix + "enum callback parent " + target + ": owner " + re.escape(instance),
                "(" + disk + ")Create_DevNode enter parent " + target,
            ]
            continue
        elif match := re.fullmatch(required[step], line, re.I):
            if match.lastindex:
                required.append(re.escape(match[1]) + r"Create_DevNode returned 0, devnode [1-9a-f][0-9a-f]*")
            step += 1
            if step == len(required):
                return start
        elif (re.fullmatch(load, line, re.I) or line.startswith(entry) or
              re.match(re.escape(node) + r"sync request [19] ", line) or
              line.startswith(node + "START_DEVICE") or line.startswith(node + "AddDevice") or
              line.startswith(node + "Register_Device_Driver leave") or
              line.startswith(prefix + "config callback leave devnode " + target + " function 1 ")):
            return None
    return None


def w95_r55_order(log, storage):
    """Read the three teardown events for the same disk during the pull."""
    def verdict(ok, why):
        return stochecks.yes("V8", "pull-order", ok, why)

    cut = storage["host"]["cut"] or {}
    lines = log.split("\n")
    start, end = cut.get("pull_line"), cut.get("replug_line")
    if (storage["copy_only"] or not storage["native_b3"] or cut.get("pulled") is not True
            or cut.get("replugged") is not True or type(start) is not int or type(end) is not int
            or not 0 < start < end <= len(lines) - 1):
        return verdict(False, "missing the native pull and replug window in debugcon")

    before = "\n".join(lines[:start]).lower()
    parent = re.escape(w95_instance("msc-r55-order").lower())
    children = set(re.findall(r"^winwdm pnp: child (rdcums\\gendisk\\[^:\s]+) of " + parent +
                              r"(?:: hardware ids .+)?$", before, re.M))
    created = [(child, int(devnode, 16)) for child, devnode in re.findall(
        r"^winwdm pnp: (rdcums\\gendisk\\[^:\s]+): create_devnode 0, devnode ([0-9a-f]+)$", before, re.M)
               if child in children and int(devnode, 16)]
    if len(created) != 1:
        return verdict(False, "expected one live GenDisk devnode for the stick before the pull")
    child, devnode = created[0]
    probe = stochecks.probe(stochecks.image_lines(before))
    ddbs = {v["ptr"] for k, v in probe if k == "isp" and v.get("what") == "create-ddb"
            and v.get("result") == "0" and v.get("devnode") == "%08x" % devnode
            and v.get("ptr") not in (None, "00000000")}
    dcbs = {v["dcb"] for k, v in probe if k == "isp" and v.get("what") == "insert-calldown"
            and v.get("result") == "0" and v.get("ddb") in ddbs and v.get("dcb")}
    if not dcbs:
        return verdict(False, "no IOS DCB linked to the stick's GenDisk devnode before the pull")

    unconfigured, removed, subtree = [], [], []
    prefix = "winwdm pnp: " + child + ": "
    for number, line in enumerate(lines[start:end], start + 1):
        line = line.lower().strip()
        match = re.fullmatch(r"rdcumsis: unit \d+: its dcb ([0-9a-f]{8}) unconfigured", line)
        if match and match[1] in dcbs:
            unconfigured.append(number)
        if line == prefix + "remove_device 00000000":
            removed.append(number)
        match = re.fullmatch(re.escape(prefix) + r"cm_remove_subtree devnode ([0-9a-f]+) result 0", line)
        if match and int(match[1], 16) == devnode:
            subtree.append(number)

    if not len(unconfigured) == len(removed) == len(subtree) == 1:
        return verdict(False, "expected one completion per event for %s, devnode %x; debugcon lines "
                       "DCB unconfiguration %s, REMOVE_DEVICE %s, CM_Remove_SubTree success %s"
                       % (child, devnode, unconfigured, removed, subtree))
    # V8 reads the IOS event's position. Section 2.12 allows the
    # DCB and child ends to arrive in either order.
    events = sorted(zip((unconfigured[0], removed[0], subtree[0]),
                        ("DCB unconfiguration", "REMOVE_DEVICE", "CM_Remove_SubTree success")))
    return verdict(removed[0] < subtree[0], "%s, devnode %x: %s" %
                   (child, devnode, " -> ".join("%s (line %d)" % (event, n) for n, event in events)))


def sto_evaluate(kind, case, system, rc, t):
    """A storage case's checks (stochecks.py) over the run's texts."""
    if kind == "nt":
        s = {"debugcon": t["debugcon"], "com": t["com1"].splitlines(), "rc": rc,
             "host-log": t.get("host-log", "")}
        if CASES.get(case, {}).get("winusb"):
            checks = stochecks.nt_winusb_checks(case, s)
        else:
            checks = (stochecks.sj_checks(kind, CONTROLLER[0], dict(s, trace=t.get("qtrace", "")))
                      if CASES[case].get("uas") else stochecks.nt_msc_checks(system, case, s, CONTROLLER[0]))
        log, com = t["debugcon"], t["com1"]
    else:
        try:
            rb = json.loads(t.get("readback") or "{}")
        except ValueError:
            rb = {}
        s = {"debugcon": t["run-debugcon"], "com": t["run-serial"].splitlines(), "rc": rc,
             "host": {"readback": rb.get("readback"), "cut": rb.get("cut")}, "probe": t.get("probe"),
             "copy_only": rb.get("copy_only") is True, "native_b3": t.get("native_b3", False)}
        checks = (stochecks.sj_checks(kind, CONTROLLER[0], dict(s, trace=t.get("qtrace", "")))
                  if W95[case].get("uas") else
                  stochecks.w95_winusb_checks(s) if WINUSB95[0] else stochecks.w95_msc_checks(system, s))
        if W95[case].get("uas") and t.get("st95-status"):
            try:
                outcome = json.loads(t["st95-status"])["outcome"]
            except (ValueError, TypeError, KeyError):
                outcome = "invalid-status-report"
            checks.append(stochecks.yes("uas-sj", "probe-outcome", outcome == "ok", outcome))
        log, com = t["run-debugcon"], t["run-serial"]
        if case == "msc-r55-release":
            checks += w95_r55_binding(system, log, com, s)
        if case == "msc-r55-order":
            checks.append(w95_r55_order(log, s))
        if case == "msc-depth1":
            line = depth1_start_line(log)
            checks += [
                stochecks.yes("depth1", "late-plug", rb.get("late_plug") is True and depth1_hub_ready(log),
                              "QMP inserted the stick after the root hub started and registered"),
                stochecks.yes("depth1", "deferred-fresh-start", line is not None,
                              "depth-one START deferred the first rdcumsc.sys load and published its disk, debugcon line %s" % line),
            ]
    keep = stochecks.image_lines(log) + [l for l in log.splitlines() if l.startswith("host: ") or "WINWDM PnP" in l]
    keep += [l.strip() for l in com.splitlines() if l.startswith("ST ")]
    return {"checks": [{"what": "%s %s: %s" % (c["job"], c["check"], c["why"]), "passed": c["verdict"] == "pass"}
                       for c in checks if c["verdict"] != "not_read"],
            "not_read": [{"what": "%s %s" % (c["job"], c["check"]), "why": c["why"]}
                         for c in checks if c["verdict"] == "not_read"],
            "observed": [], "passed": all(c["verdict"] != "fail" for c in checks), "lines": keep[:600]}


def check_case(kind, case):
    """The case `check` takes on its platform: an NT case on nt, a Windows 95 case on w95 (exit code 4 otherwise)."""
    return (kind == "nt" and case in CASES) or (kind == "w95" and (case in W95 or case in USBBOOT))


def run_record(folder):
    """(result.json's object, the harness exit it holds). A file that is missing, not JSON or not an object is an
    empty record; an exit that is not an integer (false among them) is 2: never taken as a success."""
    try:
        with open(os.path.join(folder, "result.json")) as f:
            rec = json.load(f)
    except (OSError, ValueError):
        rec = {}
    if not isinstance(rec, dict):
        rec = {}
    rc = rec.get("harness_exit")
    return rec, (rc if type(rc) is int else 2)


def evaluate(kind, case, t, system=None, rc=0):
    if kind == "w95" and case == "ser-ports":
        return serports.evaluate(t, rc, system == "98fe")
    if kind == "nt" and case in CASES and CASES[case]["kind"] == "combo":
        system = system or "nt40"
        storage_case = "msc-boot" if combo_boot(system, CONTROLLER[0]) else "msc-stick"
        sto = sto_evaluate(kind, storage_case, system, rc, t)
        rest = evaluate(kind, "combo-parts", t, system, rc)
        return {"checks": [dict(c, what="stick: " + c["what"]) for c in sto["checks"]] + rest["checks"],
                "not_read": [dict(c, what="stick: " + c["what"]) for c in sto["not_read"]] + rest["not_read"],
                "observed": rest["observed"], "passed": sto["passed"] and rest["passed"],
                "lines": sto["lines"] + rest["lines"]}
    if kind == "w95" and case == "combo":
        # the three cases' own checks over the one run: msc-stick's (stochecks), hid-kbd's and ser-ftdi's
        W95_COMBO[0] = True
        try:
            parts = [("stick", sto_evaluate(kind, "msc-stick", system or "95osr2", rc, t)),
                     ("kbd", evaluate(kind, "hid-kbd", t, system, rc)),
                     ("ftdi", evaluate(kind, "ser-ftdi", t, system, rc))]
        finally:
            W95_COMBO[0] = False
        out = {"checks": [], "not_read": [], "observed": [], "passed": True, "lines": []}
        for tag, r in parts:
            out["checks"] += [dict(c, what="%s: %s" % (tag, c["what"])) for c in r["checks"]]
            out["not_read"] += [dict(c, what="%s: %s" % (tag, c["what"])) for c in r["not_read"]]
            out["observed"] += [dict(c, what="%s: %s" % (tag, c["what"])) for c in r["observed"]]
            out["passed"] = out["passed"] and r["passed"]
            out["lines"] += r["lines"]
        return out
    if case == "combo-parts":
        case = "combo"
    if (kind == "w95" and case in ("msc-depth1", "msc-r55-release", "msc-r55-order")) or (
            case in CASES and CASES[case]["kind"] == "msc"):
        return sto_evaluate(kind, case, system or ("nt40" if kind == "nt" else "95rtm"), rc, t)
    t = dict({k: "" for k in ("debugcon", "com1", "qtrace", "echo", "chip", "run-debugcon", "run-serial", "shots",
                              "ltrace", "offsets")}, **t)
    if kind == "nt":
        checks, not_read = nt_checks(case, t)
        observed = []
        if CASES[case].get("two"):
            more, observed = nt_serial_two(t, t.get("expect", "keep"))
            checks += more
        if CASES[case].get("native_serial"):
            wow_lines = t.get("sr16", "").splitlines()
            echo16 = [line for line in wow_lines if line.startswith(("SR16 ECHO ", "SR16 ECHO-"))]
            opened = [line for line in wow_lines if line.startswith("SR16 OPEN ")]
            wow_read = " | ".join(echo16) or "No SR16 ECHO line"
            if opened:
                wow_read = " | ".join(opened + [wow_read])
            echo32 = [line for line in t["com1"].splitlines() if line.startswith("SR ECHO ")]
            observed = [("Win16 COM2 echo", wow_read),
                        ("Win32 COM2 echo", " | ".join(echo32) or "No SR ECHO line")]
        if case in ("ser-wow-ms", "ser-ftdi"):
            ovl = [line for line in t["com1"].splitlines() if line.startswith("SR OVL ")]
            observed.append(("Overlapped serial read", " | ".join(ovl) or "No SR OVL line"))
            if t.get("ovl_expect") == "sync":
                checks.append(("64 echoed bytes matched in a synchronous overlapped read",
                               stochecks.serial_overlapped_sync(ovl)))
    else:
        t = dict(t, debugcon=t["run-debugcon"], com1=t["run-serial"])
        checks, not_read, observed = w95_checks(case, t)
    if (CASES if kind == "nt" else W95).get(case, {}).get("status"):
        checks.append(("the run ended as the rig drives it (harness exit 0, got %s)" % rc, rc == 0))
    log = t["debugcon"]
    keep = [l for l in log.splitlines()
            if re.search(r"rdcuhdu|hidclass|^hid |rdcuser|rdcusr|rdcuxhci start|START_DEVICE|not started|"
                         r"unresolved|missing import|dependency|library|mapped|stage 2|\bH[TD] ", l, re.I)]
    keep += [l for l in t["com1"].splitlines() if l.startswith(("SR ", "HS "))]
    keep += [l for l in t.get("sr16", "").splitlines() if l.startswith("SR16 ")]
    return {"checks": [{"what": w, "passed": bool(p)} for w, p in checks],
            "not_read": [{"what": w, "why": y} for w, y in not_read],
            "observed": [{"what": w, "read": r} for w, r in observed],
            "passed": all(p for _, p in checks), "lines": keep[:1500]}


def probe_image(pkg):
    """True when the package's rdcumsc.sys is a probe build (build-msfe.ps1
    -Probe): its file holds the probe's words."""
    try:
        with open(os.path.join(pkg, "rdcumsc.sys"), "rb") as f:
            return b"msprobe: " in f.read()
    except OSError:
        return False


def finish(kind, a, rc, hashes):
    run = os.path.abspath(a.run)
    t = texts(run)
    t["probe"] = probe_image(a.pkg)
    t["native_b3"] = kind == "w95" and w95_native_b3(a.case)
    if a.case == "ser-two":
        t["expect"] = a.expect
    t["ovl_expect"] = getattr(a, "ovl_expect", "any")
    ev = evaluate(kind, a.case, t, getattr(a, "system", None), rc)
    result = {"kind": kind, "case": a.case, "system": getattr(a, "system", "w95"), "base": a.base,
              "probe_image": t["probe"],
              "base_sha256": sha256(a.base) if a.hash_base else "not read", "package": hashes,
              "harness_exit": rc, "controller": CONTROLLER[0], "winusb": bool(WINUSB95[0])}
    if a.case == "ser-two":
        result["expect"] = a.expect
    if kind == "nt" and a.case in ("ser-wow-ms", "ser-ftdi"):
        result["ovl_expect"] = t["ovl_expect"]
    result.update(ev)
    if t["native_b3"]:
        result["native_b3"] = True
    if getattr(a, "wdm_approximate", False):
        result["wdm_approximate_requested"] = True
    if getattr(a, "msbv", None):
        result["msbv_file"] = msbv_file(a)
        result["msbv"] = msbv_observe(t["run-debugcon"])
        result["msbv"]["read_compare"] = msbv_compare_run(run, t["run-debugcon"])
    if rc == 0 and not ev["passed"]:
        rc = 1
    result["exit"] = rc
    with open(os.path.join(run, "result.json"), "w") as f:
        json.dump(result, f, indent=1)
    for c in ev["checks"]:
        print("%s  %s" % ("PASS" if c["passed"] else "FAIL", c["what"]))
    for c in ev["not_read"]:
        print("%s  %s: %s" % ("NOT_READ" if a.case == "ser-ports" else "NOT READ", c["what"], c["why"]))
    for c in ev["observed"]:
        print("OBSERVED  %s: %s" % (c["what"], c["read"]))
    print("exit %d" % rc)
    return rc


# ---------------------------------------------------------------- selftest

MADE_KEYS = [
    "HT HOTKEY ok=1", "HT READY",
    "HT MARK n=1", "HT KD vk=41 sc=1e e=0 p=0", "HT CH c=61", "HT KD vk=42 sc=30 e=0 p=0", "HT CH c=62",
    "HT KD vk=43 sc=2e e=0 p=0", "HT CH c=63", "HT CH c=41",
    "HT MARK n=2", "HT KD vk=26 sc=48 e=1 p=0", "HT KD vk=28 sc=50 e=1 p=0", "HT KD vk=25 sc=4b e=1 p=0",
    "HT KD vk=27 sc=4d e=1 p=0", "HT KD vk=2d sc=52 e=1 p=0", "HT KD vk=0d sc=1c e=1 p=0", "HT KD vk=6f sc=35 e=1 p=0",
    "HT MARK n=3", "HT KD vk=13 sc=45 e=0 p=0", "HT KD vk=03 sc=46 e=1 p=0",
    "HT MARK n=4", "HT CLIP bitmap=1",
    "HT MARK n=5", "HT CLIP bitmap=1",
    "HT MARK n=6"] + ["HT KD vk=58 sc=2d e=0 p=1"] * 5 + ["HT KU vk=58 sc=2d e=0",
    "HT MARK n=7", "HT LOCK caps=1 num=0 scroll=0", "HT LOCK caps=0 num=0 scroll=0", "HT LOCK caps=0 num=1 scroll=0",
    "HT MARK n=8", "HT ACT a=0",
    "HT MARK n=9", "HT ACT a=0",
    "HT MARK n=10",  # Close Program need not send WM_ACTIVATEAPP.
    "HT MARK n=11", "HT KD vk=57 sc=11 e=0 p=0", "HT KD vk=51 sc=10 e=0 p=0",
    "HT MARK n=12", "HD START K", "HD K sc=1e ch=61 f=0000", "HD K sc=30 ch=62 f=0000", "HD K sc=2e ch=63 f=0000",
    "HD K sc=48 ch=e0 f=0000", "HD K sc=52 ch=e0 f=0080", "HD K sc=e0 ch=0d f=0080", "HD K sc=02 ch=31 f=0080",
    "HD K sc=03 ch=32 f=0080", "HD K sc=20 ch=64 f=0080", "HD K sc=4d ch=e0 f=0080", "HD K sc=01 ch=1b f=0080",
    "HD END", "HT MARK n=13"]
MADE_SHOTS = {"hid-keys": "dos-window 640x480\ndos-full 720x400\ndos-back 640x480\n",
              "hid-mouse": "dos-full 720x400\n", "hid-tablet": "dos-full 720x400\n"}
MADE_TRB = "usb_xhci_fetch_trb addr 0x00000000012a3040, TR_SETUP, p 0x0001000002000921, s 0x00000008, c 0x00000841\n"
MADE_HID = {
    "hid-keys": MADE_KEYS,
    "hid-mouse": ["HT HOTKEY ok=1", "HT READY",
                  "HT MARK n=1", "HT POS x=320 y=240", "HT POS x=400 y=290",
                  "HT MARK n=2", "HT BD L x=320 y=240 k=01", "HT BU L x=320 y=240 k=00",
                  "HT BD R x=320 y=240 k=02", "HT BU R x=320 y=240 k=00",
                  "HT MARK n=3", "HT POS x=320 y=240", "HT POS x=240 y=190",
                  "HT MARK n=4", "HD START M", "HD M0 ax=ffff bx=0002", "HD M24 ax=0024 bx=0626 cx=0400",
                  "HD MS b=01 x=0140 y=0064 mx=0030 my=0018", "HD MS b=00 x=0140 y=0064 mx=0030 my=0018",
                  "HD K sc=01 ch=1b f=0000", "HD END"],
    "hid-buttons": ["HT HOTKEY ok=1", "HT READY",
                    "HT MARK n=1", "HT BD L x=320 y=240 k=01", "HT BD R x=320 y=240 k=03", "HT BU L x=320 y=240 k=02",
                    "HT BU R x=320 y=240 k=00",
                    "HT MARK n=2", "HT BD L x=320 y=240 k=01", "HT BD R x=320 y=240 k=03", "HT BU L x=320 y=240 k=02",
                    "HT BU R x=320 y=240 k=00", "HT BTN l=0 r=0 m=0"],
    "hid-middle": ["HT HOTKEY ok=1", "HT READY",
                   "HT MARK n=1", "HT BD L x=320 y=240 k=01", "HT BU L x=320 y=240 k=00",
                   "HT MARK n=2", "HT BD R x=320 y=240 k=02", "HT BU R x=320 y=240 k=00",
                   "HT MARK n=3", "HT BD M x=320 y=240 k=10", "HT BU M x=320 y=240 k=00"],
    "hid-tablet": ["HT START w=640 h=480", "HT HOTKEY ok=1", "HT READY",
                   "HT MARK n=1", "HT POS x=160 y=120", "HT POS x=480 y=240",
                   "HT MARK n=2", "HT BD L x=320 y=240 k=01", "HT BU L x=320 y=240 k=00",
                   "HT MARK n=3", "HD START M", "HT POS x=192 y=144",
                   "HT MARK n=4", "HT POS x=256 y=336"],
}


# the open's lines, then each escape alone: setdtr, setrts, clrdtr, clrrts, setdtr2, setrts2
W95_FTDI_LINES = (0x303, 0x101, 0x202, 0x100, 0x200, 0x101, 0x202)


def made_w95(case):
    """Texts of a Windows 95 run that passed every check of the case: every line needed by a check."""
    c = W95[case]
    inst = w95_instance(case)
    t = {}
    base = ["WINWDM: stage 2 started"]
    keys = W95_LEG[CONTROLLER[0]]["ctl"]
    for k in keys:
        s = W95_PCI[k]
        base += ["WINWDM PnP: %s\\%s: START_DEVICE 00000000" % (s["pci"], s["loc"]),
                 "WINWDM PnP: %s: START_DEVICE 00000000" % root_hub_ids(k)[0 if len(keys) == 1 else 1]]
    if c["kind"] == "ser":
        t["run-debugcon"] = "\n".join(base + [
            "WINWDM PnP: rdcuser.sys: DriverEntry returned 00000000",
            "rdcusrwd: platform facts 00280101, upper side vcomm",
            "rdcusrvp: _VCOMM_Register_Port_Driver 00000001, reference data given c1234560",
            "rdcusrvp: COM3 added to VCOMM: 00000001",
            "WINWDM PnP: %s: START_DEVICE 00000000" % inst,
            "rdcusrvp: COM3 served again"]) + "\n"
        com = ["SR WAIT COM3 ok=1 after=4", "SR OPEN COM3 ok=1",
               "SR ECHO baud=9600 sent=4096 got=4096 sumsent=0007f800 sumgot=0007f800 bad=0 ms=5000 ok",
               "SR ECHO baud=115200 sent=4096 got=4096 sumsent=0007f800 sumgot=0007f800 bad=0 ms=900 ok",
               "SR TIMEOUT ok=1 got=0 ms=2003", "SR CLOSE ok=1",
               "SR MODEM after=open read=1 status=000000b0 cts=1 dsr=1 ring=0 dcd=1"]
        for op in ESCAPES:
            com += ["SR ESCAPE %s ok=1" % op, "SR MODEM after=%s read=1 status=000000b0 cts=1 dsr=1 ring=0 dcd=1" % op]
        com += ["SR GONE-READ ok=0 error=31 got=0 ms=4000", "SR GONE-CLOSE ok=1", "SR GONE-REFUSED error=31",
                "SR GONE-REOPEN ok=1 after=12", "SR RUN-END"]
        t["run-serial"] = "\n".join(com) + "\n"
        t["qtrace"] = "\n".join(["usb_serial_set_baud dev 1:1 baud rate 9600",
                                 "usb_serial_set_baud dev 1:1 baud rate 115384"] +
                                ["usb_serial_handle_control dev 1:1 got control 0x4001, value 0x%x" % v
                                 for v in W95_FTDI_LINES]) + "\n"
        t["echo"] = "16:00:00 echoed 8192 bytes in all, sum 000ff000\n"
        return t
    hid = base + ["WINWDM loader: library HIDCLASS.SYS loaded, no DllInitialize",
                  "hid 0627:0001 interface 0: passed up whole, a report descriptor of 63 bytes",
                  "hidclass 0627:0001: 1 collection(s) served, any other's reports dropped",
                  "WINWDM PnP: %s: START_DEVICE 00000000" % inst]
    if c["kind"] == "hidst":
        hid += ["WINWDM PnP: rdcuhdu.sys: DriverEntry returned 00000000",
                "WINWDM PnP: rdcupad.sys: DriverEntry returned 00000000"]
        t["run-serial"] = made_hs(c["status"], "gate", hs_w95_path(case))
        t["seed"] = "%d\n" % c["status"]
    t["run-debugcon"] = "\n".join(hid + MADE_HID.get(case, [])) + "\n"
    t["shots"] = MADE_SHOTS.get(case, "")
    t["ltrace"] = MADE_TRB if case == "hid-keys" else ""
    if case == "hid-keys":
        t["cad-shots"] = dict(zip(CAD_SHOTS, ("probe", "dialog", "probe", "dialog")))
    return t


def made_hs(seed, how, path, other=HS_ERR["other"], short=HS_ERR["short"]):
    """rdcuhcrd.exe's lines for a record that passes: the seed stored, the interval in force, the path."""
    applied, used = hs_expect(seed)
    flags = HS_FLAGS["PATH"] | HS_FLAGS["KEY"] | HS_FLAGS["READ"] | HS_FLAGS["REGISTERED"] | \
        (HS_FLAGS["STORED_USED"] if used else 0)
    return "\n".join(["HS open %s after=0" % how, "HS answer 1 0 %d" % HS_SIZE, "HS Size %d" % HS_SIZE,
                      "HS Version %d" % HS_VERSION, "HS Flags %08x" % flags, "HS AppliedMs %d" % applied,
                      "HS StoredMs %d" % seed, "HS DefaultMs %d" % HS_POLL["DEFAULT"], "HS MinMs %d" % HS_POLL["MIN"],
                      "HS MaxMs %d" % HS_POLL["MAX"], "HS PathBytes %d" % (2 * len(path)), "HS Path " + path,
                      "HS other 0 %d" % other, "HS short 0 %d" % short, "HS END"]) + "\n"


def made_up(kind, case):
    """Texts of a run that passed every check of the case."""
    t = {k: "" for k in ("debugcon", "com1", "qtrace", "echo", "chip", "run-debugcon", "run-serial", "shots",
                         "ltrace")}
    if kind == "w95":
        t.update(made_w95(case))
        return t
    c = CASES[case]
    d = ["host: node 0 rdcuxhci start device -> 0"]
    if c.get("absent"):
        d += ["host: rdcuhdu.sys: dependency hidclass.sys not found",
              "host: rdcuhdu.sys: unresolved hidclass.sys!HidRegisterMinidriver"]
        t["debugcon"] = "\n".join(d) + "\n"
        return t
    if c["kind"] == "hid":
        one = ["host: mapped hidclass.sys at 80a00000", "host: mapped rdcuhdu.sys at 80a10000",
               "hid 0627:0001 interface 0: passed up whole, a report descriptor of 63 bytes",
               "hidclass 0627:0001: 1 collection(s) served, any other's reports dropped",
               "host: node 3 rdcuhdu start device -> 0"]
        d += one
        if c.get("replug"):
            d += ["host: node 3 surprise removal -> 0", "host: node 3 remove -> 0"] + one[2:]
        if c.get("status"):
            d = d[:1] + [HS_NT_HOST_LINE] + d[1:]
            d += ["host: rdcuhdu DriverEntry -> 0", "host: mapped rdcupad.sys at 80a20000",
                  "host: rdcupad DriverEntry -> 0"]
            t["com1"] = made_hs(c["status"], "direct", HS_NT_PATH)
            t["seed"] = "%d\n" % c["status"]
        t["debugcon"] = "\n".join(d) + "\n"
        return t
    d += ["host: mapped rdcuser.sys at 80a00000", "rdcusrwd: platform facts 00000400, upper side nt",
          "rdcusrnt: COM3 is a serial port", "host: node 3 rdcuser start device -> 0"]
    com = ["SR OPEN COM3 ok=1",
           "SR ECHO baud=9600 sent=4096 got=4096 sumsent=0007f800 sumgot=0007f800 bad=0 ms=5000 ok",
           "SR ECHO baud=115200 sent=4096 got=4096 sumsent=0007f800 sumgot=0007f800 bad=0 ms=900 ok",
           "SR TIMEOUT ok=1 got=0 ms=2003", "SR CLOSE ok=1", "SR SERIALCOMM \\Device\\RdcuSerial0=COM3",
           "SR MODEM after=open read=1 status=000000b0 cts=1 dsr=1 ring=0 dcd=1"]
    for op in ESCAPES:
        com += ["SR ESCAPE %s ok=1" % op, "SR MODEM after=%s read=1 status=000000b0 cts=1 dsr=1 ring=0 dcd=1" % op]
    if c["gone"]:
        d += ["rdcusrnt: COM3 is a serial port"]
        com += ["SR GONE-READ ok=0 error=1167 got=0 ms=4000", "SR GONE-LINK COM3 absent error=2",
                "SR GONE-CLOSE ok=1", "SR GONE-REOPEN ok=1 after=12", "SR REOPEN-SERIALCOMM \\Device\\RdcuSerial0=COM3"]
    if c.get("two"):
        position = com.index("SR SERIALCOMM \\Device\\RdcuSerial0=COM3")
        com.pop(position)
        # Snapshots bracket the two full sessions.
        a, b, new = (r"\Device\RdcuSerial%d=COM%d" % (i, j) for i, j in ((0, 3), (1, 4), (0, 5)))
        maps = [(a,), (a, b), (b,), (a, b), (b,), (new, b), (b,), (a, b), (), (b,), (a, b)]
        snaps = [[*(("SR SNAP %s %s" % (phase, row)) for row in rows), "SR SNAP %s ready" % phase]
                 for (phase, _, _, _), rows in zip(SERIAL_TWO, maps)]
        com = (snaps[0] + snaps[1] + com + [l.replace("OPEN COM3", "OPEN COM4") for l in com]
               + ["SR TWO-SESSIONS-END"] + [line for block in snaps[2:] for line in block])
        t["echo2"] = "echoed 8192 bytes\n"
        for (phase, _, _, _), adapters, numbers in zip(
                SERIAL_TWO, SERIAL_TWO_ADAPTERS, SERIAL_TWO_PORTS["keep"]):
            for adapter, number in zip(adapters, numbers):
                key = SERIAL_TWO_ECHO[adapter]
                t[key] = t.get(key, "") + "!RDC-SR:%s:COM%d!\n" % (phase, number)
    if c.get("wow"):
        t["sr16"] = "\n".join("SR16 %s ok=1" % op for op in SR16_STEPS) + "\n"
    t["debugcon"] = "\n".join(d) + "\n"
    t["com1"] = "\n".join(com) + "\n"
    if "chip" in c:
        t["chip"] = "\n".join(json.dumps(e) for e in [
            {"event": "connected"}, {"event": "rate", "rate": 9600}, {"event": "line_state", "dtr": 1, "rts": 1},
            {"event": "rate", "rate": 115200}, {"event": "line_state", "dtr": 0, "rts": 0}]) + "\n"
        t["chip-replug"] = '{"event": "connected"}\n'
    else:
        t["qtrace"] = "\n".join(["usb_serial_set_baud dev 1:1 baud rate 9600",
                                 "usb_serial_set_baud dev 1:1 baud rate 115384"] +
                                ["usb_serial_handle_control dev 1:1 got control 0x4001, value 0x%x" % v
                                 for v in (0x303, 0x302, 0x300, 0x301)]) + "\n"
        t["echo"] = t.get("echo", "") + "16:00:00 echoed 8192 bytes in all, sum 000ff000\n"
    return t


def contrary(kind, case):
    """Lines that, added to a passing run's texts, must fail a check: [(text key, line)]."""
    if kind == "nt":
        if CASES[case].get("absent"):
            return [("debugcon", "host: mapped hidclass.sys at 80a00000"),
                    ("debugcon", "host: node 3 rdcuhdu start device -> 0")]
        return [("debugcon", "host: rdcuhdu.sys: unresolved hidclass.sys!HidRegisterMinidriver")] + \
            ([("com1", "HS absent 2")] if CASES[case].get("status") else [])
    out = [("run-debugcon", "WINWDM PnP: missing import hidclass.sys!HidRegisterMinidriver"),
           ("run-debugcon", "WINWDM PnP: rdcuhdu.sys: map status 00000000, 49152 bytes at C0F1F000, 33 imports, 1 missing")]
    c = W95[case]
    if c["kind"] == "ser":
        out += [("run-debugcon", "rdcusrwd: no RdcUsbSerialVcomm: the VCOMM side stays off"),
                ("run-debugcon", "rdcusrvp: COM4 added to VCOMM: 00000001")]
    else:
        out += [("run-debugcon", "hidclass: no upper side on this system (platform 00280101): devices read, "
                                 "nothing given upward"),
                ("run-debugcon", "hidclass: VMM 3.10: no upper side below 4.00; devices read, nothing given upward")]
        if c["device"] != "usb-kbd":
            out.append(("run-debugcon", "hidclass: VMOUSE does not answer; the pointers' events are not given"))
        if c.get("status"):
            out.append(("run-serial", "HS absent 2"))
    return out


def selftest_wrong(ok):
    """Runs whose lines are all there but say the wrong thing: each must fail a check."""
    def fails(case, t, what):
        ok("w95 %s: %s fails a check" % (case, what), not evaluate("w95", case, t)["passed"])

    def sub(case, old, new):
        t = made_up("w95", case)
        assert old in t["run-debugcon"], old
        return dict(t, **{"run-debugcon": t["run-debugcon"].replace(old, new)})
    fails("hid-keys", sub("hid-keys", "HT KD vk=26 sc=48 e=1", "HT KD vk=26 sc=48 e=0"), "an E0 key with no extended bit")
    fails("hid-keys", sub("hid-keys", "HT MARK n=1\nHT KD vk=41", "HT KD vk=41"), "letters before the first mark")
    fails("hid-keys", sub("hid-keys", "HT CH c=61\nHT KD vk=42 sc=30 e=0 p=0\nHT CH c=62",
                          "HT CH c=62\nHT KD vk=42 sc=30 e=0 p=0\nHT CH c=61"), "the letters out of order")
    fails("hid-keys", sub("hid-keys", "HT KD vk=58 sc=2d e=0 p=1", "HT KD vk=58 sc=2d e=0 p=0"),
          "the held key's downs with no previous-state bit")
    fails("hid-keys", sub("hid-keys", "HD K sc=48 ch=e0", "HD K sc=48 ch=00"), "a DOS grey key with no E0")
    fails("hid-keys", sub("hid-keys", "HT LOCK caps=0 num=0 scroll=0", "HT LOCK caps=1 num=0 scroll=0"),
          "Caps Lock never off")
    t = made_up("w95", "hid-keys")
    fails("hid-keys", dict(t, ltrace=MADE_TRB.replace("0x0001000002000921", "0x00010000010001a1")),
          "a GET_REPORT in place of the SET_REPORT")
    fails("hid-keys", dict(t, ltrace=MADE_TRB.replace("0x0001000002000921", "0x0001000001000921")),
          "a SET_REPORT of an input report")

    def rejects_close_program(fixture, reason):
        checks = evaluate("w95", "hid-keys", fixture)["checks"]
        ok("w95 hid-keys: Close Program check fails with %s" % reason,
           any("Close Program matches the PS/2 control" in c["what"] and not c["passed"]
               for c in checks))

    rejects_close_program(dict(t, **{"cad-shots": {}}), "no Close Program screenshots")
    for mark in (10, 13):
        line = "HT MARK n=%d\n" % mark
        assert line in t["run-debugcon"]
        fixture = dict(t, **{"run-debugcon": t["run-debugcon"].replace(line, "", 1)})
        rejects_close_program(fixture, "missing mark %d" % mark)
    for frames, reason in (
        (("dialog", "dialog", "probe", "dialog"), "no change after USB Ctrl+Alt+Del"),
        (("probe", "dialog", "dialog", "dialog"), "no change after PS/2 Ctrl+Alt+Del"),
        ((None, "dialog", "probe", "dialog"), "missing pre-chord USB screenshot"),
        (("probe", "dialog", None, "dialog"), "missing pre-chord PS/2 screenshot"),
        (("probe", None, "probe", None), "no USB or PS/2 Close Program screenshot"),
        (("probe", "other", "probe", "dialog"), "USB Ctrl+Alt+Del differs from the PS/2 control"),
    ):
        captured = {label: frame for label, frame in zip(CAD_SHOTS, frames) if frame is not None}
        rejects_close_program(dict(t, **{"cad-shots": captured}), reason)
    for shots, reason in (
        ("dos-full 720x400\n", "missing window and return captures"),
        ("dos-window 720x400\ndos-full 720x400\ndos-back 720x400\n", "a full screen never began windowed"),
        ("dos-window 640x480\ndos-full 640x480\ndos-back 640x480\n", "never reached full screen"),
    ):
        checks = evaluate("w95", "hid-keys", dict(t, shots=shots))["checks"]
        for label in ("took it full screen", "full screen: d and right", "took it back to a window"):
            ok("w95 hid-keys: %s fails with %s" % (label, reason),
               any(label in c["what"] and not c["passed"] for c in checks))
    fails("hid-keys", dict(t, shots="dos-window 640x480\ndos-full 720x400\ndos-back 720x400\n"),
          "a full screen never left")
    fails("hid-mouse", sub("hid-mouse", "HT POS x=400 y=290", "HT POS x=330 y=290"), "the pointer moved 10 pixels across")
    fails("hid-mouse", sub("hid-mouse", "HD M0 ax=ffff", "HD M0 ax=0000"), "INT 33h finding no driver")
    fails("hid-mouse", dict(made_up("w95", "hid-mouse"), shots="dos-full 640x480\n"), "a full screen never reached")
    fails("hid-mouse", sub("hid-mouse", "mx=0030 my=0018", "mx=ffd0 my=0018"), "DOS motion to the left")
    fails("hid-buttons", sub("hid-buttons", "HT BTN l=0 r=0 m=0", "HT BTN l=1 r=0 m=0"), "a button left held")
    fails("hid-buttons", sub("hid-buttons", "HT MARK n=2\nHT BD L x=320 y=240 k=01\nHT BD R x=320 y=240 k=03",
                             "HT MARK n=2\nHT BD R x=320 y=240 k=02\nHT BD L x=320 y=240 k=03"),
          "the second press arriving first")
    fails("hid-middle", sub("hid-middle", "HT BD M", "HT BD L"), "a middle press read as the left")
    fails("hid-tablet", sub("hid-tablet", "HT POS x=160 y=120", "HT POS x=160 y=168"), "the pointer 10 % off the tablet")
    fails("hid-tablet", sub("hid-tablet", "HT POS x=256 y=336", "HT POS x=320 y=240"), "the pointer left at the centre")
    fails("hid-tablet", sub("hid-tablet", "HT BD L x=320 y=240", "HT BD L x=100 y=240"), "the click far from the centre")
    for kind, key in (("w95", "run-serial"), ("nt", "com1")):
        t = made_up(kind, "ser-ftdi")
        empty = re.sub(r"SR GONE-READ ok=0 error=[1-9]\d* got=0 ",
                       "SR GONE-READ ok=1 error=0 got=0 ", t[key])
        ok("%s ser-ftdi: an empty successful pending read passes only on VCOMM" % kind,
           evaluate(kind, "ser-ftdi", dict(t, **{key: empty}))["passed"] == (kind == "w95"))
        one = empty.replace("SR GONE-READ ok=1 error=0 got=0 ", "SR GONE-READ ok=1 error=0 got=1 ")
        ok("%s ser-ftdi: a pending read with one byte fails a check" % kind,
           not evaluate(kind, "ser-ftdi", dict(t, **{key: one}))["passed"])
    t = made_up("w95", "ser-ftdi")
    fails("ser-ftdi", dict(t, **{"run-debugcon": t["run-debugcon"] + "rdcusrvp: COM3 added to VCOMM: 00000001\n"}),
          "COM3 added a second time")
    fails("ser-ftdi", dict(t, **{"run-serial": t["run-serial"].replace("SR GONE-REFUSED error=31",
                                                                       "SR GONE-REFUSED error=2")}),
          "the name refused with another error")

    def lines(vals):
        return "".join("usb_serial_handle_control dev 1:1 got control 0x4001, value 0x%x\n" % v for v in vals)
    fails("ser-ftdi", dict(t, qtrace=re.sub(r"usb_serial_handle_control.*\n", "", t["qtrace"]) +
                           lines(reversed(W95_FTDI_LINES))), "the line requests reaching the device in reverse")
    fails("ser-ftdi", dict(t, qtrace=re.sub(r"usb_serial_handle_control.*\n", "", t["qtrace"]) +
                           lines(W95_FTDI_LINES[:-1])), "the last RTS raise missing on the device")
    fails("ser-ftdi", dict(t, qtrace=re.sub(r"usb_serial_handle_control.*\n", "", t["qtrace"]) +
                           lines((0x303, 0x101, 0x202, 0x200, 0x100, 0x101, 0x202))),
          "RTS dropped before DTR on the device")
    fails("ser-ftdi", dict(t, qtrace=re.sub(r"usb_serial_handle_control.*\n", "", t["qtrace"]) +
                           lines((0x303, 0x100, 0x200, 0x202, 0x101, 0x200, 0x202))),
          "RTS raised again before DTR on the device")
    fails("ser-ftdi", dict(t, qtrace=re.sub(r"usb_serial_handle_control.*\n", "", t["qtrace"]) +
                           lines((0x303, 0x300, 0x303))),
          "both lines dropped and raised together, with no DTR-only or RTS-only step")
    # V5's full-screen observation reads only between the rig's two offsets.
    t = made_up("w95", "hid-tablet")
    log = t["run-debugcon"]
    i = log.index("HT POS x=192 y=144")
    after = log[:i] + "HT POS x=200 y=150\n" + log[i:].replace("HT MARK n=4", "HT POS x=384 y=288\nHT MARK n=4")
    j = after.index("HT POS x=200 y=150")
    k = after.index("HT POS x=384 y=288")

    def seen(text, offs):
        r = evaluate("w95", "hid-tablet", dict(t, **{"run-debugcon": text, "offsets": offs}))
        return [o["read"] for o in r["observed"] if "0.6, 0.6" in o["what"]][0]
    ok("w95 hid-tablet: a position at 0.6, 0.6 written after full-end is not read as the full screen's",
       seen(after, "full-begin %d\nfull-end %d\n" % (j, k)).startswith("no"))
    ok("w95 hid-tablet: one written between full-begin and full-end is read as yes",
       seen(after, "full-begin %d\nfull-end %d\n" % (j, k + 20)) == "yes")
    ok("w95 hid-tablet: no position between the offsets is not observed",
       seen(after, "full-begin %d\nfull-end %d\n" % (j + 1, j + 2)).startswith("not observed"))
    # A driver's line ahead of the program's on one console line: the program's line is still read.
    glued = made_up("w95", "hid-middle")
    glued["run-debugcon"] = glued["run-debugcon"].replace("HT BD M", "hidclass 0627:0001: a lineHT BD M")
    ok("w95 hid-middle: a program line behind a driver's on one console line is read",
       evaluate("w95", "hid-middle", glued)["passed"])


def parse_reg(text):
    """A registry file's text as {section: {name: value text}} (a value on one line, as this rig writes them)."""
    out, cur = {}, None
    for line in text.splitlines():
        m = re.match(r"^\[(.*)\]$", line)
        if m:
            cur = out.setdefault(m.group(1), {})
        elif cur is not None and line.startswith('"'):
            n, _, v = line.partition("=")
            cur[n.strip('"')] = v.strip().strip('"').replace("\\\\", "\\")
    return out


def selftest_w95_controllers(ok, ww, fl, work, a):
    """The Windows 95 kind on each controller: the registry file (every controller and root hub devnode as the
    wizard leaves them, each with a key of its own, no xHCI node on the others, each device's devnode and key),
    the QEMU devices, the guest's batch file, and the made-up logs of the cases the other controllers are
    read with, the combined case's three cases' checks over one run included."""
    import test_stochecks as sts  # noqa: E402
    saved = CONTROLLER[0]
    cls_key = "HKEY_LOCAL_MACHINE\\System\\CurrentControlSet\\Services\\Class\\USB\\%04d"
    try:
        for name in sorted(W95_LEG):
            CONTROLLER[0] = name
            leg = W95_LEG[name]
            for case in W95_ON_OTHERS:
                tag = "w95 %s on %s" % (case, name)
                reg = w95_setup_reg(case)
                secs = parse_reg(reg)
                ctls = w95_ctls(case)
                image = ctl()["image"]
                ok("%s: the package names %s, the controller's own image, and not the other one" % (tag, image),
                   image in package_names("w95", case) and
                   ("rdcuxhci.sys" in package_names("w95", case)) == (name == "xhci"))
                ok("%s: SETUP.REG is ASCII and the controllers are %s" % (tag, ", ".join(ctls)),
                   all(ord(ch) < 128 for ch in reg) and len(ctls) == len(leg["ctl"]) +
                   (len(leg["more_ctl"]) if case == "combo" else 0))
                ok("%s: the QEMU devices of the controller are %d" % (tag, len(w95_devs(case))),
                   len(w95_devs(case)) == len(leg["dev"]) + (len(leg["more_dev"]) if case == "combo" else 0))
                for i, k in enumerate(ctls):
                    s = W95_PCI[k]
                    node = secs.get("HKEY_LOCAL_MACHINE\\Enum\\" + s["pci"] + "\\" + s["loc"])
                    ok("%s: the controller %s\\%s is a devnode of class USB with the key USB\\%04d, driver %s"
                       % (tag, s["pci"], s["loc"], 2 * i, image),
                       node is not None and node.get("Class") == "USB" and node.get("Driver") == "USB\\%04d" % (2 * i)
                       and secs.get(cls_key % (2 * i), {}).get("NTMPDriver") == image and
                       secs[cls_key % (2 * i)].get("DevLoader") == "*WDMKIT")
                    hubs = root_hub_ids(k)
                    alone = len([x for x in ctls if W95_PCI[x]["hub"] == s["hub"]]) > 1
                    ok("%s: its root hub %s is there under %s, keyed USB\\%04d" %
                       (tag, s["hub"], "the qualified id (more than one of its kind)" if alone else "both forms of its id",
                        2 * i + 1),
                       all(secs.get("HKEY_LOCAL_MACHINE\\Enum\\" + h, {}).get("Driver") == "USB\\%04d" % (2 * i + 1)
                           for h in hubs[1 if alone else 0:]) and
                       hubs[1].split("\\")[-1] == "%08X&0" % fnv1a(s["pci"] + "\\" + s["loc"]))
                    if name != "xhci":
                        ok("%s: the controller's key holds the INF's six settings" % tag,
                           all(v.split("=")[0].strip('"') in secs[cls_key % (2 * i)] for v in W95_EHCI_VALUES))
                ok("%s: %s" % (tag, "the xHCI controller's devnode is there" if name == "xhci" else
                               "no xHCI controller devnode or class entry (the leg has none)"),
                   (("VEN_1B36" in reg) == (name == "xhci")) and (("rdcuxhci" in reg) == (name == "xhci")))
                drivers = {}
                for part in w95_parts(case):
                    inst = w95_instance(case, part)
                    node = secs.get("HKEY_LOCAL_MACHINE\\Enum\\" + inst)
                    want = {"msc": "rdcumsc.sys", "hid": "rdcuhdu.sys", "ser": "rdcuser.sys"}[part]
                    key = node.get("Driver") if node else None
                    drivers[part] = key
                    ok("%s: the %s device's devnode %s has a key that names %s" % (tag, part, inst, want),
                       node is not None and key is not None and secs.get("HKEY_LOCAL_MACHINE\\System\\"
                       "CurrentControlSet\\Services\\Class\\" + key, {}).get("NTMPDriver") == want)
                ok("%s: each device has a key of its own, none a controller's" % tag,
                   len(set(drivers.values())) == len(drivers) and
                   not set(drivers.values()) & {"USB\\%04d" % n for n in range(2 * len(ctls))})
                ok("%s: the serial key holds RdcUsbSerialVcomm 1 only where the adapter is" % tag,
                   ("\"RdcUsbSerialVcomm\"=dword:00000001" in reg) == ("ser" in w95_parts(case)))
                if case in ("msc-stick", "combo"):
                    drive = ["-drive", "file=d.qcow2,format=qcow2,if=ide,index=0"]
                    stick = os.path.join(work, "stick.qcow2")
                    if case == "combo":
                        args = w95_combo_args(ww, case, work, ports_fn(47000), stick, drive)
                    else:
                        args = w95_sto_args(ww, case, work, drive, stick)
                    ok("%s: the run boot keeps the default CD-ROM, with IDE, VGA, COM1 and debugcon" % tag,
                       "-nodefaults" not in args and "-cdrom" not in args and args.count("-drive") == 1
                       and args[args.index("-drive") + 1] == drive[1] and args[args.index("-vga") + 1] == "std"
                       and "-serial" in args and "-debugcon" in args)
                if case == "combo":
                    kid = w95_at(case, "hid")
                    places = [(w95_at(case, p)[0], w95_at(case, p)[1]) for p in ("msc", "hid", "ser")]
                    ok("%s: the three devices are on three different ports (%s)" % (tag, places),
                       len(set(places)) == 3 and all(p is not None for _, p in places))
                    ok("%s: the keyboard's instance carries %s and its port %d" % (tag, kid[2], kid[1]),
                       w95_instance(case, "hid").endswith("-%s-%d" % (kid[2], kid[1])))
                    devs = [x for i, x in enumerate(args) if i and args[i - 1] == "-device"]
                    ok("%s: QEMU holds the controller's devices, the stick and the adapter on it, no keyboard" % tag,
                       all(d in devs for d in w95_devs(case)) and not any(x.startswith("usb-kbd") for x in devs) and
                       any(x.startswith("usb-storage,id=dev1,bus=%s" % w95_at(case, "msc")[0]) for x in devs) and
                       any(x.startswith("usb-serial,id=ser1,bus=%s,port=%d," % w95_at(case, "ser")[:2]) for x in devs))
                    srun = w95_strun(True)
                    lab = {x.lower() for x in re.findall(r"(?m)^:(\w+)", srun)}
                    got = {x.lower() for x in re.findall(r"(?i)\bgoto (\w+)", srun)}
                    ok("%s: STRUN.BAT goes on to the serial session after ST END, every goto has its label" % tag,
                       got <= lab and all(ord(ch) < 128 for ch in srun) and
                       _order([l.split("RDCUSRSS.EXE ")[-1].split()[0] for l in srun.splitlines()
                               if "RDCUSRSS.EXE" in l], ["note", "wait", "sess", "gone", "note"]) and
                       all(l.endswith(" >COM1") for l in srun.splitlines() if "RDCUSRSS.EXE" in l) and
                       "-o COM1" not in srun and
                       srun.index("echo ST END") < srun.index("RDCUSRSS.EXE") and
                       "RDCUSRSS.EXE" not in w95_strun(False))
                    ok("%s: the Run key starts STRUN.BAT alone, minimized" % tag,
                       reg.count("CurrentVersion\\Run]") == 1 and W95_STRUN_CMD.replace("\\", "\\\\") in reg
                       and "SRRUN.BAT" not in reg)
                    ok("%s: the files of the case are copied, RDCUSRSS.EXE to WINWDM, and ASCII" % tag,
                       all(("COPY B:\\%s " % n) in w95_autoexec(case) for n in w95_files(case)) and
                       "RDCUSRSS.EXE" in w95_files(case) and "SRRUN.BAT" not in w95_files(case))
                else:
                    part = w95_parts(case)[0]
                    if part != "msc":
                        args = (w95_run_args(ww, case, work, ports_fn(47000), os.path.join(work, "d.qcow2"))
                                if part == "ser" else w95_hid_devs(case))
                        devs = [x for i, x in enumerate(args) if i and args[i - 1] == "-device"]
                        b, pt, _, extra = w95_at(case, part)
                        want = "usb-%s,id=dev1,bus=%s,port=%d" % ("serial" if part == "ser" else "kbd", b, pt)
                        ok("%s: QEMU holds the controller's devices and the device on bus %s port %d" % (tag, b, pt),
                           all(d in devs for d in w95_devs(case)) and any(x.startswith(want) for x in devs))
        # the made-up logs, one set per controller: hid-kbd's and ser-ftdi's pass, and the combined case's three
        # cases' checks pass over one run holding the three, each failing when its own line is taken away
        for name in sorted(W95_LEG):
            CONTROLLER[0] = name
            tk, ts = made_up("w95", "hid-kbd"), made_up("w95", "ser-ftdi")
            for case in ("hid-kbd", "ser-ftdi"):
                ok("w95 %s on %s: every check passes over the made-up logs" % (case, name),
                   evaluate("w95", case, made_up("w95", case))["passed"])
            st = sts.w95("95osr2")
            keep = [l for l in st["debugcon"].splitlines() if not l.startswith("WINWDM")]
            stick_start = [l for l in st["debugcon"].splitlines() if l.startswith("WINWDM PnP: USB\\VID_46F4")]
            dbg = tk["run-debugcon"].splitlines() + [l for l in ts["run-debugcon"].splitlines()
                                                      if l not in tk["run-debugcon"].splitlines()]
            dbg += keep + stick_start
            if W95_LEG[name]["more_ctl"]:
                # two controllers with one root hub kind: the hubs are named by their parents; the first
                # controller's "0" hub line is taken for its qualified one
                dbg = [l for l in dbg if not l.startswith("WINWDM PnP: USB\\RDCUUHCI_ROOT_HUB\\0:")]
                dbg += ["WINWDM PnP: %s: START_DEVICE 00000000" % root_hub_ids(W95_LEG[name]["ctl"][0])[1]]
            for k in W95_LEG[name]["more_ctl"]:
                s2 = W95_PCI[k]
                dbg += ["WINWDM PnP: %s\\%s: START_DEVICE 00000000" % (s2["pci"], s2["loc"]),
                        "WINWDM PnP: %s: START_DEVICE 00000000" % root_hub_ids(k)[1]]
            tc = dict(ts, **{"run-debugcon": "\n".join(dbg) + "\n",
                             "run-serial": "\n".join(st["com"]) + "\n" + ts["run-serial"],
                             "readback": json.dumps({"readback": st["host"]["readback"], "cut": st["host"]["cut"]})})
            ev = evaluate("w95", "combo", tc, "95osr2", 0)
            tags = {w.split(": ")[0] for w in [c["what"] for c in ev["checks"]]}
            ok("w95 combo on %s: the stick's, the keyboard's and the adapter's checks pass over a run holding all "
               "three (%d checks)" % (name, len(ev["checks"])),
               ev["passed"] and {"stick", "kbd", "ftdi"} <= tags)
            for what, key, line in (("the keyboard's start", "run-debugcon",
                                     [l for l in tk["run-debugcon"].splitlines() if "VID_0627" in l and "START" in l][0]),
                                    ("the stick's ST READ line", "run-serial", "ST READ ok"),
                                    ("the adapter's echo", "run-serial", [l for l in ts["run-serial"].splitlines()
                                                                           if l.startswith("SR ECHO baud=9600")][0]),
                                    ("a root hub's start", "run-debugcon",
                                     [l for l in tc["run-debugcon"].splitlines() if "_ROOT_HUB" in l][0])):
                ok("w95 combo on %s: %s taken away fails a check" % (name, what),
                   not evaluate("w95", "combo", dict(tc, **{key: tc[key].replace(line + "\n", "", 1)}), "95osr2", 0)["passed"])
            # every controller's and every root hub's start is asked for, each alone
            starts = [l for l in tc["run-debugcon"].splitlines()
                      if l.startswith("WINWDM PnP: PCI\\") and "START_DEVICE" in l or
                      l.startswith("WINWDM PnP: USB\\RDCU") and "_ROOT_HUB" in l and "START_DEVICE" in l]
            for line in starts:
                ok("w95 combo on %s: %r taken away fails a check" % (name, line[12:60]),
                   not evaluate("w95", "combo", dict(tc, **{"run-debugcon": tc["run-debugcon"].replace(
                       line + "\n", "", 1)}), "95osr2", 0)["passed"])
            hubs = [l for l in starts if "UHCI_ROOT_HUB" in l]
            if len(hubs) > 1:
                text = tc["run-debugcon"]
                for l in hubs:
                    text = text.replace(l + "\n", "", 1)
                text += "WINWDM PnP: USB\\RDCUUHCI_ROOT_HUB\\0: START_DEVICE 00000000\n"
                ok("w95 combo on %s: one unqualified root hub line in place of each qualified one fails a check"
                   % name, not evaluate("w95", "combo", dict(tc, **{"run-debugcon": text}), "95osr2", 0)["passed"])
    finally:
        CONTROLLER[0] = saved


def ports_fn(base):
    return ports(base)


def made_sj(kind, controller):
    log = ["rdcumswd: UAS path bound",
           "rdcumswd: platform facts 00000095, upper side " + ("nt" if kind == "nt" else "ios")]
    if kind == "nt":
        log += ["host: node 3 rdcumsc start device -> 0", "msc 0 lun 0: slot 0, type 0, 'StoreJet Transcend'"]
    else:
        log += ["WINWDM PnP: USB\\VID_174C&PID_5106\\RDCSTOR0001: START_DEVICE 00000000"]
    trace = ["usb_set_interface dev 1, interface 0, altsetting 1, ret 0",
             "usb_uas_command dev 1, tag 0x1, lun 0, lun64 0x00000000-0x00000000",
             "usb_uas_sense dev 1, tag 0x1, status 0x0"]
    trace += (["usb_xhci_xfer_start 0x100: slotid 1, epid 7, streamid 1"] if controller == "xhci" else
              ["usb_uas_read_ready dev 1, tag 0x1", "usb_uas_write_ready dev 1, tag 0x2"])
    return {"debugcon": "\n".join(log) + "\n", "trace": "\n".join(trace) + "\n",
            "com": ["ST DRIVE D ok", "ST READ ok", "ST WRITE ok", "ST END"],
            "host": {"readback": {"equal": True}}, "rc": 0}


def made_depth1():
    from test_stochecks import w95

    storage = w95("95osr2")
    hub = "WINWDM PnP: " + root_hub_ids()[1] + ": "
    stick = "WINWDM PnP: " + w95_instance("msc-depth1") + ": "
    disk = r"WINWDM PnP: RDCUMS\GENDISK\C5B40EA4&0: "
    trace = [
        hub + "Register_Device_Driver enter devnode c1187ae4",
        hub + "START_DEVICE 00000000",
        hub + "Register_Device_Driver leave devnode c1187ae4 result 0",
        stick + "Register_Device_Driver enter devnode c1187ba4",
        "WINWDM PnP: config callback enter devnode c1187ba4 function 1 subfunction 1 flags 0 pass 0 thread 0",
        stick + "start deferred for uncached image rdcumsc.sys",
        stick + "start request queue enter",
        stick + "start request queue leave",
        "WINWDM PnP: config callback leave devnode c1187ba4 function 1 result 0",
        stick + "Register_Device_Driver leave devnode c1187ba4 result 0",
        r"WINWDM PnP: loading C:\WINDOWS\SYSTEM32\DRIVERS\rdcumsc.sys",
        "WINWDM PnP: rdcumsc.sys: map status 00000000, 155648 bytes at C0F1B000, 56 imports, 0 missing",
        r"WINWDM PnP: rdcumsc.sys: DriverEntry with System\CurrentControlSet\Services\Class\USB\0002",
        "WINWDM PnP: rdcumsc.sys: DriverEntry returned 00000000",
        stick + "AddDevice 00000000",
        stick + "START_DEVICE 00000000",
        stick + "Reenumerate_DevNode enter parent c1187ba4 flags 0 pass 0 thread 0 irql 0",
        "WINWDM PnP: enum callback parent c1187ba4: owner " + w95_instance("msc-depth1"),
        disk + "Create_DevNode enter parent c1187ba4",
        disk + "Create_DevNode returned 0, devnode c11e182c",
    ]
    # The successful function start occurs in the trace above.
    trace += [l for l in storage["debugcon"].splitlines() if l != stick + "START_DEVICE 00000000"]
    com = storage["com"][:5] + ["ST COPY ok", "ST READBACK ok", "ST END"]
    rb = dict(storage["host"], copy_only=True, late_plug=True)
    return {"run-debugcon": "\n".join(trace) + "\n", "run-serial": "\n".join(com) + "\n",
            "readback": json.dumps(rb)}


def made_r55():
    child = r"RDCUMS\GENDISK\C5B40EA4&0"
    enum = ['[%s\\C5B40EA4&0]' % R55_ENUM, r'"Driver"="Storage\\0004"']
    cls = ['[%s\\0004]' % R55_CLASS, r'"InfPath"="OTHER\\RDCUMSIO.INF"', '"InfSection"="Child"',
           '"DevLoader"="*IOS"', '"PortDriver"="RDCUMSIO.PDR"']
    com = ["ST DRIVE D ok", "ST R55-ENUM-BEGIN", "REGEDIT4"] + enum + ["ST R55-ENUM-END",
           "ST R55-CLASS-BEGIN", "REGEDIT4"] + cls + ["ST R55-CLASS-END", "ST DIR ok", "ST READ ok",
           "ST COPY ok", "ST READBACK ok", "ST WRITE ok", "ST END"]
    log = ["rdcumswd: platform facts 00000095, upper side ios",
           "WINWDM PnP: %s: START_DEVICE 00000000" % w95_instance("msc-r55-release"),
           "WINWDM PnP: %s: Create_DevNode 0, devnode c1189b5c" % child]
    rb = {"readback": {"equal": True, "bytes": W95_STICK_WRITE_BYTES}, "copy_only": True}
    return {"run-debugcon": "\n".join(log) + "\n", "run-serial": "\n".join(com) + "\n",
            "readback": json.dumps(rb), "probe": False}


def selftest_r55_order(ok, ww, fl, a, work):
    import test_stochecks

    case = "msc-r55-order"
    fixture = test_stochecks.w95("95osr2")
    usb = "WINWDM PnP: " + w95_instance(case) + ": "
    child = r"RDCUMS\GENDISK\C5B40EA4&0"
    prefix = "WINWDM PnP: " + child + ": "
    before = fixture["debugcon"].splitlines()[:-2] + [
        "WINWDM PnP: child %s of %s: hardware ids RDCUMS\\GenDisk" % (child, w95_instance(case)),
        prefix + "Create_DevNode 0, devnode c1882c60",
    ]
    unconfig = "rdcumsis: unit 0: its DCB c1600000 unconfigured"
    remove = prefix + "REMOVE_DEVICE 00000000"
    cm = prefix + "CM_Remove_SubTree devnode c1882c60 result 0"
    during = fixture["debugcon"].splitlines()[-2:] + [unconfig, remove, cm, usb + "REMOVE_DEVICE 00000000"]
    after = [usb + "START_DEVICE 00000000"]
    com = "\n".join(["ST B3 native" + " "] + fixture["com"]) + "\n"

    def evaluate_order(events, prior=before, later=after, **cut):
        host = dict(fixture["host"], cut=dict(
            {"pulled": True, "replugged": True, "pull_line": len(prior),
             "replug_line": len(prior) + len(events)}, **cut))
        t = {"run-debugcon": "\n".join(prior + events + later) + "\n",
             "run-serial": com, "readback": json.dumps(host), "probe": True, "native_b3": True}
        return evaluate("w95", case, t, "95osr2")

    def order_check(result):
        return next(c for c in result["checks"] if c["what"].startswith("V8 pull-order:"))

    good = evaluate_order(during)
    ok("V8 pull order passes and reports debugcon line numbers",
       good["passed"] and "DCB unconfiguration (line %d) -> REMOVE_DEVICE (line %d) -> "
       "CM_Remove_SubTree success (line %d)" % tuple(len(before) + n for n in (3, 4, 5))
       in order_check(good)["what"])
    ok("V8 pull order accepts DCB unconfiguration between child removal and CONFIGMG return",
       evaluate_order([remove if line == unconfig else unconfig if line == remove else line
                       for line in during])["passed"])
    ok("V8 pull order accepts DCB unconfiguration after CONFIGMG returns",
       evaluate_order([line for line in during if line != unconfig] + [unconfig])["passed"])
    for label, changed in (
            ("missing DCB", [line for line in during if line != unconfig]),
            ("missing child removal", [line for line in during if line != remove]),
            ("missing native removal", [line for line in during if line != cm]),
            ("failed native removal", [line.replace("result 0", "result 17") if line == cm else line
                                       for line in during]),
            ("wrong devnode", [line.replace("c1882c60", "c1882c61") for line in during]),
            ("wrong child", [line.replace(child, child + "1") if line == cm else line for line in during]),
            ("wrong DCB", [line.replace("c1600000", "c1600001") if line == unconfig else line for line in during]),
            ("native removal before child removal", [cm if line == remove else remove if line == cm else line
                                                     for line in during]),
            ("ambiguous native removal", during + [cm])):
        ok("V8 pull order rejects " + label, not order_check(evaluate_order(changed))["passed"])
    ok("V8 pull order rejects a native removal before pull",
       not order_check(evaluate_order([line for line in during if line != cm], prior=before + [cm]))["passed"])
    ok("V8 pull order rejects a native removal after replug",
       not order_check(evaluate_order([line for line in during if line != cm], later=[cm] + after))["passed"])
    ok("V8 pull order rejects a missing replug boundary",
       not order_check(evaluate_order(during, replug_line=None))["passed"])
    ok("V8 pull order rejects a DDB belonging to a different devnode",
       not order_check(evaluate_order(during, prior=[line.replace("devnode=c1882c60", "devnode=c1882c61")
                                                     for line in before]))["passed"])

    null_ddb = [line.replace("c1700000", "00000000") for line in before]
    ok("V8 pull order rejects a null DDB",
       not order_check(evaluate_order(during, prior=null_ddb))["passed"])

    if a.boot and a.pkg and not check_package(a.pkg, "w95", case)[1]:
        fa, fb = w95_media(ww, fl, a.pkg, a.boot, case, os.path.join(work, "r55-order-media"))
        boot_files = ww.Fat12(Path(fa).read_bytes())
        ok("V8 pull order setup copies the native pull program",
           b"COPY B:\\RST95.EXE C:\\WINDOWS\\WINWDM\\RST95.EXE" in boot_files.read("AUTOEXEC.BAT"))
        ok("V8 pull order media carry the exact probe INF and native pull program",
           fl.get(fb, "RDCUMSPC.INF") == Path(CHILD_INF).read_bytes()
           and fl.get(fb, "RST95.EXE") == Path(a.pkg, "RST95.EXE").read_bytes()
           and fl.get(fb, "STRUN.BAT") == crlf(w95_strun(native_b3=True))
           and fl.get(fb, "RAND.BIN") == w95_data_files(case)["RAND.BIN"])


def selftest_r55(ok, ww, fl, a, work):
    case = "msc-r55-release"
    good = made_r55()
    ok("V8 release binding and matching keys pass", evaluate("w95", case, good, "95osr2")["passed"])
    for channel, before, after, check in (
            ("run-serial", "RDCUMSIO.INF", "RDCUMSPC.INF", "release-child-inf"),
            ("run-serial", r"Storage\\0004", r"Storage\\0005", "driver-key-match"),
            ("run-serial", "ST R55-ENUM-END", "missing end", "driver-key-match"),
            ("run-serial", '"DevLoader"="*IOS"', '"DevLoader"="*WDMKIT"', "release-child-inf"),
            ("run-debugcon", "Create_DevNode 0,", "Create_DevNode 1,", "driver-key-match")):
        bad = dict(good, **{channel: good[channel].replace(before, after)})
        checks = evaluate("w95", case, bad, "95osr2")["checks"]
        ok("V8 %s rejects %r" % (check, after),
           any(c["what"].startswith("V8 " + check + ":") and not c["passed"] for c in checks))
    ok("V8 release evaluation rejects a probe image",
       not evaluate("w95", case, dict(good, probe=True), "95osr2")["passed"])
    if a.boot:
        pkg = Path(work, "r55-media-pkg")
        pkg.mkdir(exist_ok=True)
        for name in package_names("w95", case):
            (pkg / name).write_bytes(STAGE2 if name == "WINWDM.386" else name.encode("ascii"))
        (pkg / "rdcumsio.inf").write_bytes(crlf(time.strftime("DriverVer=%m/%d/%Y,0.1.0.0\n")))
        fa, fb = w95_media(ww, fl, pkg, a.boot, case, os.path.join(work, "r55-media"))
        names = {n for n, _, _, _ in fl.entries(fb)[1]}
        auto = ww.Fat12(Path(fa).read_bytes()).read("AUTOEXEC.BAT")
        bat = fl.get(fb, "STRUN.BAT")
        ok("V8 release media use the shipping INF and Windows destinations",
           "RDCUMSIO.INF" in names and "RDCUMSPC.INF" not in names and "RST95.EXE" not in names
           and rb"COPY B:\RDCUMSIO.INF C:\WINDOWS\INF\OTHER\RDCUMSIO.INF" in auto
           and rb"COPY B:\RDCUMSIO.PDR C:\WINDOWS\SYSTEM\IOSUBSYS\RDCUMSIO.PDR" in auto)
        ok("V8 release media export Enum and Class from the mounted guest before ending",
           _order(bat.decode("ascii").splitlines(), ["echo ST DRIVE %S% ok >COM1"] + w95_r55_exports() +
                  ["echo ST END >COM1"]) and b"ST PULL-WAIT" not in bat)
        ok("V8 package preflight accepts shipping media", not check_package(pkg, "w95", case)[1])
        for image in ("rdcumsc.sys", "rdcumsio.pdr"):
            path = pkg / image
            original = path.read_bytes()
            path.write_bytes(b"msprobe: ")
            ok("V8 package preflight refuses a probe %s" % image, bool(check_package(pkg, "w95", case)[1]))
            path.write_bytes(original)


def selftest_depth1(ok, ww, work):
    case = "msc-depth1"
    package = Path(work, "depth1-preflight")
    package.mkdir(exist_ok=True)
    for name in package_names("w95", case):
        (package / name).write_bytes(b"")
    image = package / "WINWDM.386"
    image.write_bytes(STAGE2)
    ok("w95 depth1: package requires the deferred start trace",
       check_package(package, "w95", case)[1] == ["WINWDM.386 with deferred start and CONFIGMG tracing"])
    image.write_bytes(b"\0".join((STAGE2,) + DEPTH1_TRACE))
    ok("w95 depth1: package with the required trace passes preflight",
       not check_package(package, "w95", case)[1])
    args = w95_sto_args(ww, case, ".", [], "stick.qcow2")
    ok("w95 depth1: xHCI and the backing node present at boot, without a USB device",
       w95_devs(case)[0] in args and any("node-name=stk," in x for x in args)
       and not any(x.startswith("usb-storage,") for x in args))
    requests = []
    bus, port, _, _ = w95_at(case, "msc")
    w95_plug_stick(lambda command, **args: requests.append((command, args)), bus, port)
    ok("w95 depth1: QMP asks xHCI to choose the port and attaches the named backing node and serial",
       requests == [("device_add", {"driver": "usb-storage", "id": "dev1", "bus": "x1.0",
                                    "drive": "stk", "removable": True, "serial": STICK_SERIAL})])
    t = made_depth1()

    def passed(sample):
        return evaluate("w95", case, sample, "95osr2")["passed"]

    ok("w95 depth1: complete synthetic trace and data compares pass", passed(t))
    lines = t["run-debugcon"].splitlines()
    for i, line in enumerate(lines[:20]):
        ok("w95 depth1: rejects missing trace line " + line,
           not passed(dict(t, **{"run-debugcon": "\n".join(lines[:i] + lines[i + 1:])})))
    for name, changed in (
            ("nested registration", lines[:2] + lines[3:10] + lines[2:3] + lines[10:]),
            ("image already loaded", [lines[10]] + lines),
            ("image load before registration returns", lines[:9] + [lines[10], lines[9]] + lines[11:]),
            ("callback inside scheduler pass", [l.replace("pass 0", "pass 1") for l in lines]),
            ("callback failure", [l.replace("function 1 result 0", "function 1 result 13") for l in lines]),
            ("synchronous wait", lines[:8] + [lines[5].split("start deferred")[0] + "sync request 9 wait enter"] + lines[8:]),
            ("immediate enumeration", [l.replace("flags 0 pass", "flags 1 pass") for l in lines]),
            ("unrelated child", [l.replace("Create_DevNode enter parent c1187ba4",
                                            "Create_DevNode enter parent c1187ae4") for l in lines])):
        ok("w95 depth1: rejects " + name, not passed(dict(t, **{"run-debugcon": "\n".join(changed)})))
    ok("w95 depth1: rejects missing QMP insertion",
       not passed(dict(t, readback=t["readback"].replace('"late_plug": true', '"late_plug": false'))))
    ok("w95 depth1: rejects failed read compare",
       not passed(dict(t, **{"run-serial": t["run-serial"].replace("ST READ ok", "ST READ fail")})))
    ok("w95 depth1: rejects failed host compare",
       not passed(dict(t, readback=t["readback"].replace('"equal": true', '"equal": false'))))


def selftest_sj(ok, fl, ntvm, ww, work):
    import ntboot
    saved = CONTROLLER[0]
    case = "uas-sj"
    try:
        for controller in ("xhci", "ehci"):
            CONTROLLER[0] = controller
            for kind, systems in (("nt", ("nt40", "nt351", "nt31")), ("w95", ("95osr2",))):
                for system in systems:
                    tag = "%s %s %s" % (case, system, controller)
                    sample = made_sj(kind, controller)
                    def evaluate_sj(sample):
                        t = {"debugcon": sample["debugcon"], "com1": "\n".join(sample["com"]),
                             "run-debugcon": sample["debugcon"], "run-serial": "\n".join(sample["com"]),
                             "qtrace": sample["trace"], "readback": json.dumps(sample["host"])}
                        return evaluate(kind, case, t, system, sample["rc"])["passed"]
                    ok(tag + ": complete made-up reading", evaluate_sj(sample))
                    for key in ("debugcon", "trace", "com"):
                        lines = sample[key] if key == "com" else sample[key].splitlines()
                        for i, line in enumerate(lines):
                            body = lines[:i] + lines[i + 1:]
                            changed = dict(sample, **{key: body if key == "com" else "\n".join(body) + "\n"})
                            ok(tag + ": removing " + line, not evaluate_sj(changed))
                    for key, bad in (("debugcon", "msc 174c:5106 interface 0: mass storage, subclass 06 protocol 50"),
                                     ("trace", "usb_msd_cmd_submit lun 0, tag 1")):
                        ok(tag + ": Bulk-Only rejected", not evaluate_sj(dict(sample, **{key: sample[key] + bad + "\n"})))
                    early = "usb_msd_cmd_submit lun 0, tag 0x3e7\n"
                    ok(tag + ": firmware BOT ignored", evaluate_sj(dict(sample, trace=early + sample["trace"])))
                    ok(tag + ": post-switch BOT rejected", not evaluate_sj(dict(sample, trace=early + sample["trace"] + early)))
                    ok(tag + ": failed run rejected", not evaluate_sj(dict(sample, rc=2)))
                    ok(tag + ": failed compare rejected", not evaluate_sj(dict(sample, com=["ST DRIVE D ok", "ST READ ok", "ST WRITE fail", "ST END"])))
                    if kind == "w95":
                        ok(tag + ": unequal host readback rejected", not evaluate_sj(dict(sample, host={"readback": {"equal": False}})))
                d = os.path.join(work, "sj-%s-%s" % (kind, controller))
                pkg = os.path.join(d, "pkg")
                os.makedirs(pkg, exist_ok=True)
                inf = "[RdcuMsc.AddReg]\r\n[Other]\r\n[RdcuMsc.AddReg.NT]\r\n"
                force = "1" if controller == "ehci" else "0"
                cinf = ("[Models]\n%E%=Ctl,PCI\\CC_0C0320\n%E%=Ctl,PCI\\VEN_8086&DEV_293A\n"
                        "[Settings]\nHKR,,RdcUsbForceBulkOnly,0x00010003," + force +
                        "\n[Settings95]\nHKR,,RdcUsbForceBulkOnly,3,0" + force + ",00,00,00\n")
                for name in package_names(kind, case):
                    body = (inf.encode("ascii") if name == "rdcumscw.inf" else
                            crlf(cinf) if name == uas_controller_name() else
                            PROVIDER + BOOT_MODULE_FALLBACK + b"".join(ntboot.BOOT_DISK_WAIT_MARKERS) if name == "WDMHOST.SYS" else
                            b"MZ " + STAGE2 if name == "WINWDM.386" else name.encode("ascii"))
                    with open(os.path.join(pkg, name), "wb") as f:
                        f.write(body)
                if controller == "xhci":
                    for old in ("0x00010003,0", "3,00,00,00,00"):
                        bad = cinf.replace(old, "0x00010003,1" if old.startswith("0x") else "3,01,00,00,00")
                        try:
                            uas_controller_inf(bad)
                            refused = False
                        except ValueError:
                            refused = True
                        ok(case + ": shipped xHCI force rejected " + old, refused)
                if kind == "nt":
                    with open(os.path.join(pkg, "rdcuboot.sys"), "ab") as f:
                        f.write(b"rdcumsc.sys" + ctl()["image"].encode("ascii"))
                    host_path = os.path.join(pkg, "WDMHOST.SYS")
                    host_body = open(host_path, "rb").read()
                    with open(host_path, "wb") as f:
                        f.write(PROVIDER)
                    ok(case + ": old boot host refused", check_package(pkg, kind, case)[0] is None)
                    with open(host_path, "wb") as f:
                        f.write(host_body)
                    ok(case + ": matching boot payload accepted", check_package(pkg, kind, case)[0] is not None)
                    img = os.path.join(d, "floppy.img")
                    nt_floppy(fl, pkg, case, img, d)
                    ok(case + ": storage INF shipped unchanged", fl.get(img, "RDCUMSCW.INF") == inf.encode("ascii"))
                    ok(case + ": boot RUN.CMD compares data without late install", "hostctl install" not in nt_run_cmd(case)
                       and "ST WRITE" in nt_run_cmd(case))
                    args = nt_qemu_args(ntvm, "nt40", case, "base.img", img, d, ports(47000), "stick.raw")
                    with open(os.path.join(pkg, "rdcumsc.sys"), "ab") as f:
                        f.write(b"changed")
                    ok(case + ": stale boot payload refused", check_package(pkg, kind, case)[0] is None)
                else:
                    reg = w95_setup_reg(case)
                    ok(case + ": controller allows UAS", '"RdcUsbForceBulkOnly"=hex:00,00,00,00' in reg)
                    ok(case + ": function advertises bus UAS choice", "Class_08&SubClass_06&Prot_62" in reg
                       and "VID_174C&PID_5106" in reg and "VID_46F4" not in reg)
                    bootimg = os.path.join(d, "boot.img")
                    fl.make(bootimg, [], label="BOOTTEST")
                    _, img = w95_media(ww, fl, pkg, bootimg, case, d)
                    ok(case + ": Windows 95 storage INF shipped unchanged", fl.get(img, "RDCUMSCW.INF") == inf.encode("ascii"))
                    batch = fl.get(img, "STRUN.BAT")
                    ok(case + ": Windows 95 compares without pull", b"RST95.EXE" in batch and b"ST PULL" not in batch)
                    commands = batch.decode("ascii").splitlines()
                    before = [":attempt", r"if exist C:\ST\STATUS.TXT del C:\ST\STATUS.TXT",
                              r"if exist C:\ST\PROBE.LOG del C:\ST\PROBE.LOG",
                              r"echo attempted>C:\ST\ATTEMPT.TXT"]
                    launch = r"C:\WINDOWS\COMMAND\START.EXE /W /M C:\WINDOWS\WINWDM\RST95.EXE"
                    after = [r'find "exit ok" C:\ST\STATUS.TXT >NUL', "if errorlevel 1 goto failed",
                             r"echo ok>C:\ST\RETURN.TXT", "goto relay", ":failed", r"echo failed>C:\ST\RETURN.TXT",
                             ":relay", r"if not exist C:\ST\PROBE.LOG goto end",
                             r'find "com1-dos-relay" C:\ST\STATUS.TXT >NUL', "if errorlevel 1 goto end",
                             r"type C:\ST\PROBE.LOG >COM1"]
                    expected = before + [launch] + after
                    ok(case + ": attempt and completion bracket a waited launch",
                       [line for line in commands if line in expected] == expected)
                    ok(case + ": only DOS relay opens COM1, after the waited launch",
                       [line for line in commands if re.search(r"(?i)(?<![\w-])COM1(?![\w-])", line)] == [after[-1]])
                    ok(case + ": only success skips a later attempt",
                       commands[1:4] == [r"if not exist C:\ST\RETURN.TXT goto attempt",
                                         r'find "ok" C:\ST\RETURN.TXT >NUL', "if not errorlevel 1 goto end"])
                    ok(case + ": IOS child prebound", "RDCUMS\\GENDISK\\7A2646F0&0" in reg and
                       '\"PortDriver\"=\"RDCUMSIO.PDR\"' in reg)
                    ok(case + ": SETUP.REG starts STRUN.BAT minimized at logon, critical errors failed (COMMAND.COM /F)",
                       parse_reg(reg)["HKEY_LOCAL_MACHINE\\Software\\Microsoft\\Windows\\CurrentVersion\\Run"]["RdcStorLeg"] ==
                       "C:\\WINDOWS\\COMMAND\\START.EXE /M C:\\WINDOWS\\COMMAND.COM /F /C C:\\ST\\STRUN.BAT")
                    ok(case + ": Win32 runner staged",
                       "COPY B:\\RST95.EXE C:\\WINDOWS\\WINWDM\\RST95.EXE" in w95_autoexec(case))
                    args = w95_sto_args(ww, case, d, [], "stick.raw")
                medium = fl.get(img, uas_controller_name().upper())
                ok(case + ": controller medium DWORD allows UAS", b"HKR,,RdcUsbForceBulkOnly,0x00010003,0" in medium)
                ok(case + ": controller medium binary allows UAS", b"HKR,,RdcUsbForceBulkOnly,3,00,00,00,00" in medium)
                ok(case + ": source controller INF untouched", read(os.path.join(pkg, uas_controller_name())) == cinf)
                if controller == "xhci":
                    ok(case + ": shipped xHCI INF kept", medium == crlf(cinf))
                ok(case + ": raw one-drive StoreJet on selected port", "driver=raw,node-name=stk,file.driver=file,file.filename=stick.raw" in args
                   and sum(x.startswith("usb-uas-storejet,") for x in args) == 1
                   and any(("port=3," if controller == "xhci" else "port=1,") in x for x in args))
                ok(case + ": SuperSpeed or EHCI controller",
                   ("qemu-xhci,id=x1,addr=0x5,p2=0,p3=4" in args) if controller == "xhci" else
                   any(x.startswith("ich9-usb-ehci1,") for x in args))
                ok(case + ": trace records interface, IUs and streams", all(x in args for x in ("usb_set_interface", "usb_uas_*", "usb_xhci_xfer_start", "usb_msd_*")))
        for outcome, attempt, status, returned in (
                ("not-attempted", None, None, None),
                ("launch-incomplete", b"attempted\r\n", None, None),
                ("helper-no-entry", b"attempted\r\n", None, b"failed\r\n"),
                ("helper-incomplete", b"attempted\r\n", b"entered\r\n", None),
                ("helper-incomplete", b"attempted\r\n", b"entered\r\ncom1-open-error=5\r\n", None),
                ("com1-open-failed", b"attempted\r\n", b"entered\r\ncom1-open-failed\r\nexit failed\r\n", b"failed\r\n"),
                ("com1-open-failed", b"attempted\r\n",
                 b"entered\r\ncom1-open-error=5\r\ncom1-open-last-error=2\r\ncom1-open-failed\r\nexit failed\r\n",
                 b"failed\r\n"),
                ("com1-write-failed", b"attempted\r\n", b"entered\r\ncom1-write-failed\r\nexit failed\r\n", b"failed\r\n"),
                ("com1-short-write", b"attempted\r\n", b"entered\r\ncom1-short-write\r\nexit failed\r\n", b"failed\r\n"),
                ("helper-failed", b"attempted\r\n", b"entered\r\nexit failed\r\n", b"failed\r\n"),
                ("batch-incomplete", b"attempted\r\n", b"entered\r\nexit ok\r\n", None),
                ("ok", b"attempted\r\n", b"entered\r\nexit ok\r\n", b"ok\r\n"),
                ("ok", b"attempted\r\n", b"entered\r\ncom1-open-error=5\r\nexit ok\r\n", b"ok\r\n"),
                ("ok", b"attempted\r\n",
                 b"entered\r\ncom1-open-error=5\r\ncom1-open-last-error=2\r\ncom1-dos-relay\r\nexit ok\r\n",
                 b"ok\r\n")):
            disk = os.path.join(work, "sj-status.img")
            ntboot.format_fat16(disk)
            fs = ntboot.Fat16(disk)
            try:
                if attempt is not None:
                    fs.add_folder("", "ST")
                    for name, data in zip(("ATTEMPT", "STATUS", "RETURN"), (attempt, status, returned)):
                        if data is not None:
                            fs.add_file("ST", name + ".TXT", data)
            finally:
                fs.close()
            recovered = w95_sj_status(disk)
            ok("uas-sj: recovers " + outcome + " with original status",
               recovered["outcome"] == outcome and recovered["status"] == (status or b"").decode("ascii").splitlines())
        for system in ("nt40", "nt351", "nt31"):
            disk = os.path.join(work, "sj-boot-" + system + ".img")
            ntboot.format_fat16(disk)
            root = ntboot.SYSROOT[system]
            fs = ntboot.Fat16(disk)
            for parent, name in (("", root), (root, "SYSTEM32"), (root + "\\SYSTEM32", "DRIVERS"),
                                 (root + "\\SYSTEM32", "CONFIG")):
                fs.add_folder(parent, name)
            fs.add_file(root + "\\SYSTEM32\\CONFIG", "SYSTEM", ntboot.tiny_hive())
            fs.close()
            copy = disk + ".copy"
            boot_disk(disk, copy, system, os.path.join(work, "sj-nt-ehci", "pkg"), "USB\\Class_08", uas=True)
            fs = ntboot.Fat16(copy, write=False)
            h = ntboot.Hive(fs.read_file(root + "\\SYSTEM32\\CONFIG\\SYSTEM"))
            for path, _ in uas_controller_keys(ntboot, os.path.join(work, "sj-nt-ehci", "pkg")):
                k = h.find(h.current_set() + "\\" + path)
                ok(case + " " + system + ": offline controller allows UAS " + path,
                   ntboot.named(h.values(k), "RdcUsbForceBulkOnly") == (ntboot.REG_DWORD, 0))
            fs.close()
    finally:
        CONTROLLER[0] = saved


def selftest_boot(ok, work, fl, ntvm, ww):
    from unittest.mock import patch
    from types import SimpleNamespace
    saved = CONTROLLER[0]
    try:
        for system in NT_SYSTEMS:
            for name in ("xhci", "ehci", "uhci", "ohci"):
                CONTROLLER[0] = name
                args = nt_qemu_args(ntvm, system, "msc-boot", "system.img", "case.img", work, ports(47000),
                                    "stick.qcow2")
                devices = [args[i + 1] for i, v in enumerate(args) if v == "-device"]
                ok("nt %s %s: controller and stick on its bus, system on raw IDE" % (system, name),
                   all(d in devices for d in NT_CTL[name]["dev"]) and len(devices) == len(NT_CTL[name]["dev"]) + 1 and
                   any(x.startswith("usb-storage,id=dev1,bus=x1.0,") for x in devices) and
                   "file=system.img,format=raw,if=ide,index=0" in args)
                if name == "ehci":
                    ok("nt %s ehci: three companions share the six ports and the stick is high speed" % system,
                       all(any(d.startswith("ich9-usb-uhci%d,masterbus=x1.0,firstport=%d," % (n + 1, 2 * n)) for d in devices)
                           for n in range(3)) and
                       devices[-1].endswith(",port=1"))
    finally:
        CONTROLLER[0] = saved
    import ntboot
    base, disk = os.path.join(work, "ntfs-base.img"), os.path.join(work, "ntfs-copy.img")
    with open(base, "wb") as f:
        f.write(b"NTFS raw base")
    with patch.object(ntboot, "prepare") as prepare:
        boot_disk(base, disk, "nt31", "unused", CASES["msc-boot"]["hwid"])
        with open(base, "rb") as f, open(disk, "rb") as g:
            ok("nt31 raw copy: bytes preserved and no offline preparation", f.read() == g.read() and not prepare.called)
    os.remove(base)
    os.remove(disk)
    pkg = os.path.join(work, "install-pkg")
    os.makedirs(pkg, exist_ok=True)
    payloads = {n: n.encode("ascii") for n in BOOT_INSTALL_FILES}
    payloads["RDCUBOOT.SYS"] = b"R" * 1443672
    payloads["WDMHOST.SYS"] = b"W" * 65536
    for n, data in payloads.items():
        with open(os.path.join(pkg, n), "wb") as f:
            f.write(data)
    img = os.path.join(work, "install-test.img")
    source = os.path.join(work, "source-test.img")
    boot_install_disk(pkg, source)
    fl.make(img, [], label="BOOTLOG")
    volume = ntboot.Fat16(source, write=False)
    try:
        names = [volume.name83(e) for _, e in volume.dir_slots(None) if e[0] not in (0, 0xE5)]
        ok("nt31 installation disk: exactly four 8.3 files, unchanged, beyond floppy capacity",
           sorted(names) == sorted(BOOT_INSTALL_FILES) and
           sum(map(len, payloads.values())) > FLOPPY_BYTES and
           all(volume.read_file(n) == data for n, data in payloads.items()))
    finally:
        volume.close()
    ok("nt31 installation floppy: empty for the log", not fl.entries(img)[1])
    args = boot_install_args(ntvm, "system.img", source, img, work)
    ok("nt31 phase zero: raw IDE system at 0, source at 1, log floppy, no USB device or QMP override",
       "file=system.img,format=raw,if=ide,index=0" in args and
       "file=%s,format=raw,if=ide,index=1" % source in args and
       "file=%s,format=raw,if=floppy,index=0" % img in args and "-device" not in args and "-qmp" not in args)
    for data in (b"", b"BOOTINST FAILED\r\n", b"BOOTINST OK\r\npartial", b"BOOTINST O", b"xBOOTINST OK"):
        ok("nt31 installation: incomplete or failed output refused %r" % data, not boot_install_ok(data))
    ok("nt31 installation: final success accepted", boot_install_ok(b"copy -> 0\r\nBOOTINST OK\r\n"))
    # Exercise the real phase and go methods with the process and waits replaced.
    cls = make_nt_run(ww, fl, ntvm)
    a = SimpleNamespace(system="nt31", case="msc-boot", controller="ohci", pkg=pkg, port=47000,
                        qemu="unused", base="unused", timeout=1, run=os.path.join(work, "phase-test"))
    events = []

    class Q:
        def key(self, name, *args):
            events.append(name)

        def type(self, text):
            events.append(text)

    class Guest:
        def __init__(self, *args):
            events.append("start-" + args[-1])
            if args[-1] == "install":
                phase = args[2]
                ok("nt31 phase zero guest: source IDE 1 and empty log floppy",
                   "file=%s,format=raw,if=ide,index=1" % os.path.join(phase, "source.img") in args[1] and
                   not fl.entries(os.path.join(phase, "install.img"))[1])
            self.q = Q()

        def quit(self):
            events.append("quit")

    def runner():
        r = cls(a)
        r.p = ports(a.port)
        r.g = None
        r.settle = lambda *args: events.append(args[0])
        r.dead = lambda *args: None
        r.shot = lambda *args: None
        r.collect = lambda *args: None
        return r

    with patch.object(ww, "Guest", Guest), patch.object(fl, "get", return_value=b"BOOTINST OK\r\n"):
        r = runner()
        ok("nt31 phase zero: logon, Program Manager Run, success, shutdown, quit in order",
           r.install_boot("system.img") and _order(events, ["start-install", "boot", "ctrl-alt-delete", "alt-u",
               "Administrator", "ret", "logon", "alt-f", "r", "d:\\bootinst d:\\\n", "ctrl-alt-delete", "alt-s",
               "ret", "shutdown-end", "quit"]) and r.g is None and r.run == os.path.abspath(a.run))
    class Typed(Exception):
        pass

    def typed(tag):
        if tag == "typed":
            raise Typed()

    for on_demand in ("msc-stick", "msc-cd-nocd"):
        for system in NT_SYSTEMS:
            a.system, a.case = system, on_demand
            events.clear()
            r = runner()
            r.g = SimpleNamespace(q=Q())
            r.shell = "progman"
            r.shot = typed
            try:
                r.steps()
            except Typed:
                pass
            ok("nt %s %s: typed command (ERRMODE.EXE on NT 3.1 alone)" % (system, on_demand),
               events[-1] == ("a:\\errmode a:\\run.cmd\n" if system == "nt31" else "a:\\run\n"))
    a.case = "msc-boot"
    for system in NT_SYSTEMS:
        a.system = system
        events.clear()
        r = runner()
        r.g = SimpleNamespace(q=Q())
        r.shell = "progman"
        r.shot = typed
        try:
            r.steps()
        except Typed:
            pass
        expected = "a:\\errmode a:\\run.cmd\n" if system == "nt31" else "a:\\run\n"
        ok("nt %s msc-boot: typed command" % system, events[-1] == expected)
        expected_names = ["HOSTCTL.EXE"] + (["ERRMODE.EXE"] if system == "nt31" else [])
        ok("nt %s msc-boot: floppy package names" % system,
           floppy_names("msc-boot", system) == expected_names)
        ok("nt %s msc-cd-nocd: the floppy carries ERRMODE.EXE on NT 3.1 alone, and RUN.CMD is typed under it there"
           % system, ("ERRMODE.EXE" in floppy_names("msc-cd-nocd", system)) == (system == "nt31") and
           errmode_case(system, "msc-cd-nocd") == (system == "nt31") and
           errmode_case(system, "msc-stick") == (system == "nt31") and not errmode_case(system, "msc-replug"))
        with open(os.path.join(pkg, "HOSTCTL.EXE"), "wb") as f:
            f.write(b"hostctl")
        with open(os.path.join(pkg, "ERRMODE.EXE"), "wb") as f:
            f.write(b"errmode")
        case_img = os.path.join(work, "case-%s.img" % system)
        nt_floppy(fl, pkg, "msc-boot", case_img, os.path.join(work, "case-" + system), system)
        names = [n for n, _, _, _ in fl.entries(case_img)[1]]
        ok("nt %s msc-boot: case floppy contents and unchanged RUN.CMD" % system,
           sorted(names) == sorted(expected_names + ["RUN.CMD", "TESTDATA.BIN", "RAND.BIN"]) and
           fl.get(case_img, "RUN.CMD") == crlf(nt_run_cmd("msc-boot")))
    a.system = "nt31"
    with open(os.path.join(pkg, "WDMHOST.SYS"), "wb") as f:
        f.write(PROVIDER + BOOT_MODULE_FALLBACK)
    os.remove(os.path.join(pkg, "ERRMODE.EXE"))
    hashes, missing = check_package(pkg, "nt", "msc-boot", "nt31")
    ok("nt31 msc-boot: missing ERRMODE.EXE refused", hashes is None and missing == ["ERRMODE.EXE"])
    with open(os.path.join(pkg, "ERRMODE.EXE"), "wb") as f:
        f.write(b"errmode")
    with open(os.path.join(pkg, "WDMHOST.SYS"), "wb") as f:
        f.write(PROVIDER)
    for system in ("nt31", "nt35", "nt351", "nt40"):
        hashes, missing = check_package(pkg, "nt", "msc-boot", system)
        ok("nt %s msc-boot: host without the boot module fallback refused" % system,
           hashes is None and missing == ["WDMHOST.SYS with the boot system-module fallback"])
    with open(os.path.join(pkg, "WDMHOST.SYS"), "ab") as f:
        f.write(BOOT_MODULE_FALLBACK)
    hashes, missing = check_package(pkg, "nt", "msc-boot", "nt40")
    ok("nt40 msc-boot: host without BootDiskWaitMs refused",
       hashes is None and missing == [ntboot.BOOT_DISK_WAIT_REQUIRED])
    with open(os.path.join(pkg, "WDMHOST.SYS"), "ab") as f:
        f.write(ntboot.BOOT_DISK_WAIT_KEY)
    hashes, missing = check_package(pkg, "nt", "msc-boot", "nt40")
    ok("nt40 msc-boot: host with only the BootDiskWaitMs key refused",
       hashes is None and missing == [ntboot.BOOT_DISK_WAIT_REQUIRED])
    with open(os.path.join(pkg, "WDMHOST.SYS"), "wb") as f:
        f.write(PROVIDER + BOOT_MODULE_FALLBACK + b"".join(ntboot.BOOT_DISK_WAIT_MARKERS))
    for system in ("nt31", "nt35", "nt351", "nt40"):
        ok("nt %s msc-boot: host with the boot module fallback and disk wait accepted" % system,
           check_package(pkg, "nt", "msc-boot", system)[0] is not None)
    hashes, missing = check_package(pkg, "nt", "msc-boot", "nt31")
    ok("nt31 msc-boot: launcher and installer hashed", not missing and hashes is not None and
       all(hashes[n] == sha256(os.path.join(pkg, n)) for n in ("ERRMODE.EXE",) + BOOT_INSTALL_FILES))
    for output in (b"BOOTINST OK\r\n", b"BOOTINST FAILED\r\n"):
        events.clear()
        with patch.object(ww, "Guest", Guest), patch.object(fl, "get", return_value=output), \
             patch(__name__ + ".nt_floppy"), patch(__name__ + ".boot_disk", return_value=[]), \
             patch(__name__ + ".stick_image", return_value="stick.qcow2"):
            r = runner()
            r.steps = lambda: events.append("case-steps") or 0
            rc = r.go()
        if boot_install_ok(output):
            ok("nt31 phase zero: installation shutdown and quit precede the case start",
               rc == 0 and _order(events, ["start-install", "shutdown-end", "quit", "start-nt", "case-steps", "quit"]))
        else:
            ok("nt31 phase zero: installation failure prevents the case start",
               rc == 2 and "start-install" in events and "start-nt" not in events)


def selftest_ide_only(ok, work, ntboot, ww, fl, ntvm):
    from types import SimpleNamespace
    from unittest.mock import patch

    case = "msc-ide-only"
    script = nt_run_cmd(case)
    positions = [script.index(line) for line in
                 ("hostctl install rdcumsc", "hostctl start", "hostctl hold NUL 30", "echo ST IDE-PLUG", "for %%d")]
    ok("nt IDE-only: RUN.CMD requests insertion after starting the host and before looking for the volume",
       positions == sorted(set(positions)))
    ok("nt IDE-only: RUN.CMD bypasses insertion and the volume search if WDMHOST fails to start",
       r"a:\hostctl start > a:\start.txt" + "\nif errorlevel 1 goto f1end\n" in script and
       script.index("\n:f1end\n") > positions[-1])
    for system, disk_class in ntboot.IDE_DISK_CLASS.items():
        root = ntboot.SYSROOT[system]
        sys32 = root + "\\SYSTEM32"
        base = os.path.join(work, system + "-ide-only-base.img")
        disk = os.path.join(work, system + "-ide-only-copy.img")
        ntboot.format_fat16(base)
        before = ntboot.Hive(ntboot.tiny_hive(default=2))
        for cs in ("ControlSet001", "ControlSet002"):
            services = before.find(cs + "\\Services")
            for driver, start in (("Atdisk", 4), ("Atapi", 0), (disk_class, 0)):
                key = before.add_key(services, driver)
                before.set_value(key, "Start", ntboot.REG_DWORD, start)
                before.set_value(key, "ErrorControl", ntboot.REG_DWORD, 1)
            control = before.add_key(before.find(cs), "Control")
            win = before.add_key(control, "Windows")
            before.set_value(win, "ErrorMode", ntboot.REG_DWORD, 0)
        fs = ntboot.Fat16(base)
        try:
            for parent, name in (("", root), (root, "SYSTEM32"), (sys32, "DRIVERS"), (sys32, "CONFIG")):
                fs.add_folder(parent, name)
            for driver in ("ATDISK", "ATAPI", disk_class):
                fs.add_file(sys32 + "\\DRIVERS", driver.upper() + ".SYS", b"fixture")
            fs.add_file(sys32 + "\\CONFIG", "SYSTEM", before.finish())
        finally:
            fs.close()

        before_hash = sha256(base)
        note = nt_ide_only_disk(base, disk, system)
        ok(system + " IDE-only: setup leaves the base byte-for-byte unchanged", sha256(base) == before_hash)
        fs = ntboot.Fat16(disk, write=False)
        try:
            after = ntboot.Hive(fs.read_file(sys32 + "\\CONFIG\\SYSTEM"))
        finally:
            fs.close()
        for cs, values in (("ControlSet001", (4, 0, 0, 1, 0)), ("ControlSet002", (0, 4, 0, 0, 2))):
            starts = [ntboot.named(after.values(after.find(cs + "\\Services\\" + d)), "Start")
                      for d in ("Atdisk", "Atapi", disk_class)]
            errors = ntboot.named(after.values(after.find(cs + "\\Services\\" + disk_class)), "ErrorControl")
            mode = ntboot.named(after.values(after.find(cs + "\\Control\\Windows")), "ErrorMode")
            ok("%s IDE-only: only the next boot's driver and error settings change (%s)" % (system, cs),
               starts + [errors, mode] == [(ntboot.REG_DWORD, v) for v in values] and
               disk_class + " Start 0" in note and "ControlSet002" in note)

    for system in ntboot.IDE_DISK_CLASS:
        folder = os.path.join(work, system + "-ide-serial")
        os.makedirs(folder, exist_ok=True)
        a = SimpleNamespace(system=system, case=case, run=folder)
        run = make_nt_run(ww, fl, ntvm)(a)
        run.state = 0
        run.t_state = time.time()
        com = os.path.join(folder, "com1.log")
        # Both guests put the same startup bytes and cmd echo padding on COM1.
        with patch.object(run, "qmp", side_effect=[False, True]) as qmp, patch.object(ww, "say") as say:
            with open(com, "wb") as f:
                f.write(b"DSsDSsDSsDSsST BEGIN \r\n")
            run.during()
            ok("%s IDE-only: no insertion before the guest requests it" % system, not qmp.called)
            with open(com, "ab") as f:
                f.write(b"ST IDE-PLUG \r\n")
            run.during()
            ok("%s IDE-only: a failed insertion remains pending" % system, run.state == 0 and not say.called)
            run.during()
            with open(com, "ab") as f:
                f.write(b"ST DRIVE none \r\nST END \r\n")
            run.during()
            ok("%s IDE-only: the COM1 request inserts the waiting stick once on xHCI port 1" % system,
               run.state == 1 and qmp.call_count == 2 and
               say.call_args_list == [((folder, "IDE-only stick plugged"), {})] and
               qmp.call_args.args == ("device_add",) and qmp.call_args.kwargs ==
               dict(driver="usb-storage", id="dev1", bus="x1.0", port="1",
                    drive="stk", removable=True, serial=STICK_SERIAL))
    os.remove(base)
    os.remove(disk)


def selftest_display_poll(ok, work):
    from itertools import chain, repeat
    from tempfile import TemporaryDirectory
    from unittest.mock import Mock, call, patch

    windowed, full = (640, 480), (720, 400)
    for name, wanted, captures, sizes, expected in (
        ("reaches full screen", True, [True] * 2, [windowed, full], "720x400"),
        ("returns to a window", False, [True] * 2, [full, windowed], "640x480"),
        ("times out on the wrong size", True, [True] * 31, [windowed] * 31, "640x480"),
        ("captures once without a mode request", None, [True], [windowed], "640x480"),
        ("retries a failed capture", True, [False, True], [full], "720x400"),
        ("times out without a capture", True, [False] * 31, [], "none"),
    ):
        elapsed = 0

        def pause(seconds):
            nonlocal elapsed
            elapsed += seconds

        with TemporaryDirectory(dir=work) as run:
            d = Mock(run=run)
            d.qmp.side_effect = chain(captures, repeat(True))
            d.pause.side_effect = pause
            with patch.object(sys.modules[__name__], "png_size", side_effect=chain(sizes, repeat(full))) as read_size, \
                 patch.object(time, "monotonic", side_effect=lambda: elapsed), \
                 patch.object(time, "sleep"):
                Drive.shot(d, "display", full_screen=wanted)
            with open(os.path.join(run, "shots.txt")) as f:
                ok("HID display capture %s" % name,
                   d.qmp.call_count == len(captures) and read_size.call_count == len(sizes)
                   and f.read() == "display %s\n" % expected)

    for steps, expected in (
        (steps_keys, [call("dos-full", full_screen=True), call("dos-back", full_screen=False)]),
        (steps_mouse, [call("dos-full", full_screen=True)]),
        (steps_tablet, [call("dos-full", full_screen=True)]),
    ):
        d = Mock()
        steps(d, 120)
        ok("%s waits for the DOS display transitions" % steps.__name__,
           [shot for shot in d.shot.call_args_list if shot.args[0] in ("dos-full", "dos-back")] == expected)

    d = Mock()
    steps_keys(d, 120)
    usb = call.tap("ctrl", "alt", "delete")
    ps2 = call.sendkey("ctrl-alt-delete")
    captures = [call.shot(label) for label in CAD_SHOTS]
    ok("steps_keys captures each screen before and after its Close Program chord",
       [action for action in d.method_calls if action in (usb, ps2) or action in captures] ==
       [call.shot("cad-before"), usb, call.shot("cad-usb"),
        call.shot("cad-ps2-before"), ps2, call.shot("cad-ps2")])


def selftest_nt_serial_control(ok, fl, ntvm, work):
    case = "ser-wow-ms"
    stage = Path(work) / case
    pkg = stage / "pkg"
    pkg.mkdir(parents=True, exist_ok=True)
    names = package_names("nt", case)
    for name in names:
        (pkg / name).write_bytes(name.encode("ascii"))
    hashes, missing = check_package(str(pkg), "nt", case)
    ok(case + ": serial package checked", not missing and set(hashes) == set(package_names("nt", "ser-ftdi")))
    floppy = str(stage / "serial.img")
    nt_floppy(fl, str(pkg), case, floppy, str(stage))
    batch = fl.get(floppy, "RUN.CMD").decode("ascii").splitlines()
    entries = {name.upper() for name, _, _, _ in fl.entries(floppy)[1]}
    ok(case + ": only the two probes go on the floppy",
       entries == {"RDCUSR16.EXE", "RDCUSRSS.EXE", "RUN.CMD"})
    ok(case + ": the probes run on COM2 without a hosted driver",
       batch[2:5] == [r"a:\rdcusr16.exe COM2", r"a:\rdcusrss sess COM2 >COM1", r"a:\rdcusrss ovl COM2 >COM1"] and
       not any("hostctl" in line.lower() or "rdcuser.sys" in line.lower() for line in batch))
    for system in NT_SYSTEMS:
        p = ports(47000)
        args = nt_qemu_args(ntvm, system, case, "disk.qcow2", floppy, str(stage), p)
        serial = [value for option, value in zip(args, args[1:]) if option == "-serial"]
        ok(case + " " + system + ": COM1 logs and COM2 echoes without USB",
           serial == ["file:" + str(stage / "com1.log"), "chardev:ser0"] and
           serial_socket("ser0", p["serial"]) in args and "-device" not in args and "-trace" not in args)

    fixture = made_up("nt", "ser-ftdi")
    session = fixture["com1"].partition("SR GONE-READ")[0].replace("COM3", "COM2")
    session += "SR SESS-END\n"
    good16 = "SR16 ECHO blocks=4 bytes=256 ok=1"
    bad16 = "SR16 ECHO-FAIL block=0 written=64 read=0 last=0 error=0 in=0 out=0 ms=10000 ok=0"
    for echo16, summary in ((good16, good16), (bad16, good16[:-1] + "0")):
        for win32 in (True, False):
            com = session if win32 else session.replace("sumgot=0007f800", "sumgot=0007f801", 1)
            sr16 = "SR16 OPEN COM2 ok=1\n" + "\n".join(dict.fromkeys((echo16, summary))) + "\n"
            ev = evaluate("nt", case, {"com1": com, "sr16": sr16})
            observed = {row["what"]: row["read"] for row in ev["observed"]}
            ok(case + ": Win32 %s with Win16 %s" % (
                "passes" if win32 else "fails", "echo" if echo16 == good16 else "echo failure"),
               ev["passed"] == win32 and echo16 in observed["Win16 COM2 echo"] and
               ("sumgot=0007f800" if win32 else "sumgot=0007f801") in observed["Win32 COM2 echo"])
    ev = evaluate("nt", case, {"com1": session})
    ok(case + ": missing Win16 echo is reported and Win32 passes",
       ev["passed"] and ev["observed"][0]["read"] == "No SR16 ECHO line")

    for probe_case in (case, "ser-ftdi"):
        base = {"com1": session} if probe_case == case else fixture
        sync = "SR OVL read ret=1 error=0 got=64 pending=0\nSR OVL payload match=1\n"
        pending = "SR OVL read ret=0 error=997 got=0 pending=1\nSR OVL after got=64\n"
        empty = "SR OVL empty ret=1 error=0 got=0\n" * 2
        for read, expected in ((sync, True), (pending, False), ("", False)):
            sample = dict(base, com1=base["com1"] + (read + empty if read else ""))
            result = evaluate("nt", probe_case, sample)
            ok(probe_case + ": overlapped probe is observational by default (%r)" % read.splitlines()[:1],
               result["passed"] and result["observed"][-1]["read"] ==
               (" | ".join((read + empty).splitlines()) if read else "No SR OVL line"))
            result = evaluate("nt", probe_case, dict(sample, ovl_expect="sync"))
            label = "synchronous" if expected else "pending" if read else "missing"
            ok(probe_case + ": sync expectation handles " + label + " overlap", result["passed"] == expected)
        short = dict(base, com1=base["com1"] + sync.replace("got=64", "got=63"), ovl_expect="sync")
        ok(probe_case + ": sync expectation rejects short overlap", not evaluate("nt", probe_case, short)["passed"])


def selftest_nt_serial(ok, fl, ntvm, work):
    for case in ("ser-ftdi", "ser-pl2303", "ser-cp210x", "ser-acm", "ser-two"):
        t = made_up("nt", case)
        c = CASES[case]
        stage = Path(work) / case
        pkg = stage / "pkg"
        pkg.mkdir(parents=True, exist_ok=True)
        names = package_names("nt", case)
        for name in names:
            (pkg / name).write_bytes(name.encode("ascii"))
        floppy = str(stage / "serial.img")
        nt_floppy(fl, str(pkg), case, floppy, str(stage), "nt31")
        ok(case + ": serial media holds the batch and package files",
           fl.get(floppy, "RUN.CMD") == crlf(nt_run_cmd(case)) and
           all(fl.get(floppy, name.upper()) == name.encode("ascii") for name in names))
        for system in NT_SYSTEMS:
            args = nt_qemu_args(ntvm, system, case, "disk.qcow2", floppy, str(stage), ports(47000))
            ok(case + " " + system + ": serial adapter attached", any(",id=dev1,bus=x1.0," in arg for arg in args))

        def rejects(key, body):
            return not evaluate("nt", case, dict(t, **{key: body}))["passed"]

        if c.get("wow"):
            for line in t["sr16"].splitlines():
                ok(case + ": missing WOW " + line, rejects("sr16", t["sr16"].replace(line + "\n", "")))
                ok(case + ": failed WOW " + line, rejects("sr16", t["sr16"].replace(line, line[:-1] + "0")))
            details = ("SR16 ECHO-FAIL block=0 written=64 read=0 last=0 error=0 in=0 out=64 ms=10000 ok=0\n"
                       "SR16 ECHO-LATE block=0 read=0 error=0 in=0 out=64 ms=2000 ok=0\n")
            echo_step = "SR16 ECHO blocks=4 bytes=256 ok="
            failed = evaluate("nt", case, dict(t, sr16=t["sr16"].replace(echo_step + "1", details + echo_step + "0")))
            ok(case + ": WOW echo failure details retained", not failed["passed"] and
               all(line in failed["lines"] for line in details.splitlines()))
            batch = nt_run_cmd(case)
            following = "sess COM4" if c.get("two") else "gone COM3"
            ok(case + ": WOW runs between sessions", batch.index("sess COM3") <
               batch.index("rdcusr16.exe") < batch.index(following))
        if case == "ser-ftdi":
            ok(case + ": overlapped probe runs between the Win32 session and removal",
               batch.index("sess COM3") < batch.index("ovl COM3 >COM1") < batch.index("gone COM3"))
        if "chip" in c:
            ok(case + ": missing bridge reconnect", rejects("chip-replug", ""))
            ok(case + ": missing bridge rate", rejects("chip", t["chip"].replace("115200", "115201")))
            ok(case + ": early line events", rejects("chip", "\n".join(sorted(t["chip"].splitlines()))))
            ok(case + ": DTR never cleared", rejects("chip", t["chip"].replace('"dtr": 0', '"dtr": 1')))
            if case == "ser-cp210x":
                ok(case + ": RTS never cleared", rejects("chip", t["chip"].replace('"rts": 0', '"rts": 1')))
        if c["gone"]:
            # On NT without QueryDosDeviceA, SERIALCOMM supplies the removal evidence.
            no_qdd = t["com1"].replace("absent error=2", "absent error=120")
            close = "SR GONE-CLOSE ok=1\n"
            absent = "SR GONE-SERIALCOMM Serial0=COM1\nSR GONE-SERIALCOMM values=1\n"
            present = "SR GONE-SERIALCOMM Serial0=COM3\nSR GONE-SERIALCOMM values=1\n"
            ok(case + ": removal evidence without QueryDosDeviceA",
               not rejects("com1", no_qdd.replace(close, absent + close)) and
               rejects("com1", no_qdd.replace(close, present + close)))
            ok(case + ": COM3 disappears only after close",
               rejects("com1", no_qdd.replace(close, present + close + absent)))
        if c.get("test_inf"):
            cp_inf = fl.get(floppy, "RDCUCPT.INF")
            ok(case + ": test INF binds CP2102 only",
               b"USB\\VID_10C4&PID_EA60" in cp_inf and b"USB\\VID_0403&PID_6001" not in cp_inf
               and "/inf a:\\rdcucpt.inf" in nt_run_cmd(case))
        if c.get("acm"):
            ok(case + ": bind through package INF",
               "/inf a:\\rdcuserw.inf" in nt_run_cmd(case) and "rdcuserw.inf" in package_names("nt", case)
               and nt_serial_device(case)["kind"] == "acm")
            ok(case + ": missing far-end echo", rejects("echo", ""))
        if c.get("two"):
            com = t["com1"]
            reordered = re.sub(r"((?:^SR SNAP B .*\n)+)((?:^SR SNAP A-BACK .*\n)+)",
                               r"\2\1", com, flags=re.M)
            ok(case + ": reordered phase markers", rejects("com1", reordered))
            for phase, old, new in (("A", "COM3", "COM5"), ("B", "COM4", "COM3"),
                                    ("A-BACK", "COM3", "COM5"), ("BC", "COM5", "COM3"),
                                    ("BA", "COM3", "COM5"), ("B-FIRST", "COM4", "COM3"),
                                    ("BA-LAST", "COM3", "COM5")):
                body = re.sub(r"(^SR SNAP %s .*?=)%s$" % (phase, old), r"\g<1>" + new, com, flags=re.M)
                checks, _ = nt_serial_two(dict(t, com1=body), "keep")
                ok(case + ": wrong number in " + phase, not dict(checks)["exact COM numbers in " + phase])

            lowest = dict(t, expect="lowest")
            for phase, old, new, key in (("BC", "COM5", "COM3", "echo3"),
                                          ("B-FIRST", "COM4", "COM3", "echo2"),
                                          ("BA-LAST", "COM3", "COM4", "echo"),
                                          ("BA-LAST", "COM4", "COM3", "echo2")):
                lowest[key] = lowest[key].replace(":%s:%s!" % (phase, old), ":%s:%s!" % (phase, new))
            lowest["com1"] = re.sub(
                r"(^SR SNAP (BC|B-FIRST|BA-LAST) .*?=)(COM[345])$",
                lambda m: m[1] + {("BC", "COM5"): "COM3", ("B-FIRST", "COM4"): "COM3",
                                 ("BA-LAST", "COM3"): "COM4", ("BA-LAST", "COM4"): "COM3"
                                 }.get((m[2], m[3]), m[3]), com, flags=re.M)
            ok(case + ": exact lowest-free sequence", evaluate("nt", case, lowest)["passed"])
            skipped = dict(lowest, com1=re.sub(r"(^SR SNAP BC .*?=)COM3$", r"\g<1>COM5",
                                               lowest["com1"], flags=re.M))
            skipped["echo3"] = skipped["echo3"].replace(":BC:COM3!", ":BC:COM5!")
            checks, _ = nt_serial_two(skipped, "lowest")
            ok(case + ": skipped free number", not dict(checks)["exact COM numbers in BC"])
            swapped = dict(t, echo=t["echo"].replace(":AB:COM3!", ":AB:COM4!"),
                           echo2=t["echo2"].replace(":AB:COM4!", ":AB:COM3!"))
            ok(case + ": swapped COM ownership", not evaluate("nt", case, swapped)["passed"])
            checks, _ = nt_checks(case, dict(t, echo2=""))
            ok(case + ": missing second far-end echo",
               dict(checks).get("echo2 far end echoed at least 8,192 bytes") is False)
            prefix, marker, tail = com.partition("SR OPEN COM4")
            ok(case + ": second session has its own echo evidence",
               rejects("com1", prefix + marker + tail.replace("sumgot=0007f800", "sumgot=0007f801", 1)))


def _no_raise(f):
    """f()'s value, or the exception it raised."""
    try:
        return f()
    except (Exception, SystemExit) as e:                    # noqa: BLE001
        return e


def selftest_status(ok):
    """The status cases (task 6.6-R): the guest's commands and files, and runs that say the wrong thing."""
    rc = nt_run_cmd("hid-status")
    ok("nt hid-status: RUN.CMD installs both minidrivers, imports POLL.REG, starts the host, then runs rdcuhcrd",
       _order([l for l in rc.splitlines()],
              ["a:\\hostctl install rdcuhdu a:\\rdcuhdu.sys \"USB\\VID_0627&PID_0001\" >> a:\\inst.txt",
               "a:\\hostctl install rdcupad a:\\rdcupad.sys \"%s\" >> a:\\inst.txt" % PAD_HWID,
               "start /wait regedit /s a:\\poll.reg", "a:\\hostctl start > a:\\start.txt",
               "echo. >COM1", "a:\\rdcuhcrd 60 >COM1"]))
    for case in ("hid-status", "hid-status-out"):
        auto, other = w95_autoexec(case, system="95rtm"), w95_autoexec(case, system="95osr2")
        ok("w95 %s: the first release's SETUP.REG is imported by the installed disk's DOS, OSR2's at once" % case,
           r"COPY B:\SETUP.REG \PORTSET.REG" in auto and r"COPY B:\PORTSET.BAT \P95START.BAT" in auto and
           "REGEDIT.EXE" not in auto and ":SETUPFAIL" in auto and "PORTSET" not in other and
           r"SYSTEM.DAT /R:C:\WINDOWS\USER.DAT B:\SETUP.REG" in other)
    # main's own refusal, before any file is opened: the exit is 4 and the line names --system.
    for case in ("hid-status", "hid-status-out"):
        said, argv, keep = io.StringIO(), sys.argv, (CONTROLLER[0], COMBO_BOOT[0], W95_CONTROL[0], WINUSB95[0], POLL_MS[0])
        sys.argv = ["run_clswdm.py", "w95", "--case", case, "--base", "none", "--boot", "none", "--pkg", "none",
                    "--run", "none", "--qemu", "none"]
        try:
            with contextlib.redirect_stdout(said):
                code = _no_raise(main)
        finally:
            sys.argv = argv
            CONTROLLER[0], COMBO_BOOT[0], W95_CONTROL[0], WINUSB95[0], POLL_MS[0] = keep
        ok("w95 %s: refused with no --system" % case,
           code == 4 and "need --system 95rtm or 95osr2" in said.getvalue())
    ok("nt hid-kbd: RUN.CMD installs no second minidriver and runs no rdcuhcrd",
       "rdcupad" not in nt_run_cmd("hid-kbd") and "rdcuhcrd" not in nt_run_cmd("hid-kbd"))
    for case, value in (("hid-status", "00000023"), ("hid-status-out", "00001388")):
        reg = parse_reg(nt_poll_reg(case))
        ok("nt %s: POLL.REG gives rdcuhdu's host key RdcUsbHidPollMs dword:%s" % (case, value),
           reg.get("HKEY_LOCAL_MACHINE\\System\\CurrentControlSet\\Services\\WDMHOST\\Drivers\\rdcuhdu", {}).get(
               "RdcUsbHidPollMs") == "dword:" + value)
        ok("nt %s: the package and the floppy carry rdcupad.sys and rdcuhcrd.exe" % case,
           {"rdcupad.sys", "rdcuhcrd.exe", "hidclass.sys"} <= set(floppy_names(case)))
        reg = parse_reg(w95_setup_reg(case))
        cls = "HKEY_LOCAL_MACHINE\\System\\CurrentControlSet\\Services\\Class\\USB\\%04d"
        ok("w95 %s: SETUP.REG gives the keyboard's key (USB\\%04d) rdcuhdu.sys and RdcUsbHidPollMs dword:%s, the "
           "pad's key rdcupad.sys and no poll value" % (case, w95_hid_class(case), value),
           reg[cls % w95_hid_class(case)].get("NTMPDriver") == "rdcuhdu.sys" and
           reg[cls % w95_hid_class(case)].get("RdcUsbHidPollMs") == "dword:" + value and
           reg[cls % w95_pad_class(case)].get("NTMPDriver") == "rdcupad.sys" and
           "RdcUsbHidPollMs" not in reg[cls % w95_pad_class(case)])
        ok("w95 %s: SETUP.REG binds the second devnode %s to the pad's key" % (case, w95_pad_instance(case)),
           reg["HKEY_LOCAL_MACHINE\\Enum\\" + w95_pad_instance(case)].get("Driver") ==
           "USB\\%04d" % w95_pad_class(case))
        ok("w95 %s: the Run key starts HSRUN.BAT, which sends rdcuhcrd.exe's lines to COM1" % case,
           "HSRUN.BAT" in reg["HKEY_LOCAL_MACHINE\\Software\\Microsoft\\Windows\\CurrentVersion\\Run"]["RdcuRig"]
           and w95_hsrun().splitlines()[-1].endswith("RDCUHCRD.EXE 240 >COM1") and
           "COPY B:\\HSRUN.BAT C:\\WINDOWS\\WINWDM\\HSRUN.BAT" in w95_autoexec(case) and
           "COPY B:\\RDCUPAD.SYS C:\\WINDOWS\\SYSTEM32\\DRIVERS\\RDCUPAD.SYS" in w95_autoexec(case))
        devs = w95_hid_devs(case)
        ok("w95 %s: the run start has the keyboard on port 1 and usb-mouse on port 2" % case,
           "usb-kbd,id=dev1,bus=x1.0,port=1" in devs and "usb-mouse,id=dev2,bus=x1.0,port=2" in devs)
    ok("hid-status: the record's layout as rdcuhcsr.h has it (556 bytes, version 1, six flags) and the bounds as "
       "rdcuhcsp.h has them (default 10, 1 to 1000)",
       HS_SIZE == 556 and HS_VERSION == 1 and len(HS_FLAGS) == 6 and
       (HS_POLL["DEFAULT"], HS_POLL["MIN"], HS_POLL["MAX"]) == (10, 1, 1000))
    for kind in ("nt", "w95"):
        key = "com1" if kind == "nt" else "run-serial"
        log = "debugcon" if kind == "nt" else "run-debugcon"

        def fails(case, t, what):
            ok("%s %s: %s fails a check" % (kind, case, what), not evaluate(kind, case, t)["passed"])

        def sub(case, k, old, new):
            t = made_up(kind, case)
            assert old in t[k], (case, old)
            return dict(t, **{k: t[k].replace(old, new)})
        out = made_up(kind, "hid-status-out")
        ok("%s hid-status-out: StoredMs 5000, AppliedMs 10 and STORED_USED clear pass" % kind,
           evaluate(kind, "hid-status-out", out)["passed"] and "HS AppliedMs 10\n" in out[key])
        fails("hid-status", sub("hid-status", key, "HS AppliedMs 35", "HS AppliedMs 10"), "the default in force")
        fails("hid-status", sub("hid-status", key, "HS StoredMs 35", "HS StoredMs 36"), "another stored number")
        fails("hid-status", sub("hid-status", key, "HS Flags 0000003d", "HS Flags 0000002d"), "STORED_USED clear")
        fails("hid-status", sub("hid-status", key, "HS Flags 0000003d", "HS Flags 0000001d"), "REGISTERED clear")
        fails("hid-status", sub("hid-status", key, "HS Flags 0000003d", "HS Flags 0000003f"), "PATH_CUT set")
        fails("hid-status-out", sub("hid-status-out", key, "HS Flags 0000002d", "HS Flags 0000003d"),
              "STORED_USED set for a number outside the bounds")
        fails("hid-status-out", sub("hid-status-out", key, "HS AppliedMs 10", "HS AppliedMs 1000"),
              "the number cut to the bound")
        fails("hid-status", sub("hid-status", key, "HS answer 1 0 556", "HS answer 1 0 36"), "a record cut short")
        fails("hid-status", sub("hid-status", key, "HS Version 1", "HS Version 2"), "another version")
        fails("hid-status", sub("hid-status", key, "HS other 0 ", "HS other 1 0 x"), "another code answered")
        fails("hid-status", sub("hid-status", key, "HS short 0 ", "HS short 1 0 x"), "a 7-byte output answered")
        fails("hid-status", dict(made_up(kind, "hid-status"), seed="36\n"), "seed.txt 36 and the record's 35")
        for what, seed in (("no seed.txt", ""), ("a malformed seed.txt", "35x\n"), ("two numbers in seed.txt", "35 36\n")):
            fails("hid-status", dict(made_up(kind, "hid-status"), seed=seed), what)
        fails("hid-status", dict(made_up(kind, "hid-status"), seed="5000\n"), "an out-of-range seed for hid-status")
        fails("hid-status-out", dict(made_up(kind, "hid-status-out"), seed="35\n"),
              "an in-range seed for hid-status-out")
        fails("hid-status-out", dict(made_up(kind, "hid-status-out"), seed=""), "hid-status-out with no seed.txt")
        fails("hid-status", made_up(kind, "hid-status-out"), "a whole consistent run of 5000 taken as hid-status")
        fails("hid-status-out", made_up(kind, "hid-status"), "a whole consistent run of 35 taken as hid-status-out")
        fails("hid-status", sub("hid-status", log, "rdcuhdu", "rdcuhdx"), "no rdcuhdu DriverEntry line")
        t = made_up(kind, "hid-status")
        a_line = [l for l in t[log].splitlines() if "rdcuhdu" in l and "DriverEntry" in l][0]
        b_line = [l for l in t[log].splitlines() if "rdcupad" in l and "DriverEntry" in l][0]
        fails("hid-status", dict(t, **{log: t[log].replace(a_line, "@").replace(b_line, a_line).replace("@", b_line)}),
              "the second minidriver's DriverEntry first")
        fails("hid-status", dict(t, **{log: t[log].replace(b_line, b_line + "BAD")}), "a DriverEntry status 00000000BAD"
              if kind == "w95" else "a DriverEntry status 0BAD")
        fails("hid-status", sub("hid-status", key, "HS other 0 1\n", "HS other 0 50\n"),
              "ERROR_INVALID_FUNCTION's place taken by another error")
        fails("hid-status", sub("hid-status", key, "HS short 0 122\n", "HS short 0 31\n"),
              "ERROR_INSUFFICIENT_BUFFER's place taken by another error")
        fails("hid-status", sub("hid-status", key, "HS other 0 1\n", "HS other 0 0\n"), "a refusal with error 0")
        fails("hid-status", sub("hid-status", key, "HS AppliedMs 35\n", "HS AppliedMs 35\nHS AppliedMs 10\n"),
              "a field given twice")
        fails("hid-status", dict(t, **{key: t[key] + t[key]}), "two transcripts")
        m = re.search(r"HS PathBytes (\d+)\n", t[key])
        fails("hid-status", dict(t, **{key: t[key].replace("HS Path ", "HS Path XX\\").replace(
            m.group(0), "HS PathBytes %d\n" % (int(m.group(1)) + 6))}), "the right key's path after a prefix of more")
        fails("hid-status", sub("hid-status", key, "HS open %s after=0" % ("direct" if kind == "nt" else "gate"),
                                "HS open %s" % ("gate" if kind == "nt" else "direct")), "the other way of opening")
    for kind in ("nt", "w95"):
        key = "com1" if kind == "nt" else "run-serial"
        t = made_up(kind, "hid-status")
        lines = t[key].splitlines()
        ok("%s hid-status: HS END moved first fails a check" % kind,
           not evaluate(kind, "hid-status", dict(t, **{key: "\n".join([lines[-1]] + lines[:-1]) + "\n"}))["passed"])
        ok("%s hid-status: two fields swapped fails a check" % kind,
           not evaluate(kind, "hid-status", dict(t, **{key: "\n".join(lines[:2] + [lines[3], lines[2]] + lines[4:]) +
                                                       "\n"}))["passed"])
        for extra in ("HS tried direct 2 gate 2", "HSX junk", "HS", "HS Flags"):
            ok("%s hid-status: an unknown or malformed line %r fails a check" % (kind, extra),
               not evaluate(kind, "hid-status", dict(t, **{key: t[key].replace("HS END", extra + "\nHS END")}))["passed"])
        ok("%s hid-status: a run the harness did not finish (exit 2) fails a check" % kind,
           not evaluate(kind, "hid-status", t, None, 2)["passed"] and evaluate(kind, "hid-status", t, None, 0)["passed"])
        ok("%s hid-status-out: a seed past the DWORD limit (4294967296) fails a check" % kind,
           not evaluate(kind, "hid-status-out", dict(made_up(kind, "hid-status-out"), seed="4294967296\n", **{
               key: made_up(kind, "hid-status-out")[key].replace("HS StoredMs 5000", "HS StoredMs 4294967296")}))["passed"])
        for digits in ("0" * 10 + "35", "9" * 5000):
            t = made_up(kind, "hid-status")
            ok("%s hid-status: a seed.txt of %d digits is no evidence and fails a check" % (kind, len(digits)),
               _no_raise(lambda: evaluate(kind, "hid-status", dict(t, seed=digits + "\n"))["passed"]) is False)
            ok("%s hid-status: a StoredMs of %d digits fails a check" % (kind, len(digits)),
               _no_raise(lambda: evaluate(kind, "hid-status", dict(t, **{key: re.sub(
                   r"HS StoredMs \d+", "HS StoredMs " + digits, t[key])}))["passed"]) is False)
    with tempfile.TemporaryDirectory() as d:
        ok("check: no result.json is an exit of 2", run_record(d) == ({}, 2))
        for text, want in (('{"harness_exit": 0}', 0), ('{"harness_exit": 4}', 4), ('{"harness_exit": false}', 2),
                           ('{"harness_exit": 0.0}', 2), ('{"harness_exit": "0"}', 2), ('{"harness_exit": null}', 2),
                           ("{}", 2), ("[]", 2), ("0", 2), ("{", 2)):
            with open(os.path.join(d, "result.json"), "w") as f:
                f.write(text)
            got = _no_raise(lambda: run_record(d)[1])
            ok("check: a result.json of %s is an exit of %d" % (text, want), type(got) is int and got == want)
    nt = made_up("nt", "hid-status")
    ok("nt hid-status: what NT's start left on COM1, ended as a line, passes; run into the reader's first line, fails",
       evaluate("nt", "hid-status", dict(nt, com1="DSsDSsDSsDSs \n" + nt["com1"]))["passed"] and
       not evaluate("nt", "hid-status", dict(nt, com1="DSsDSsDSsDSs" + nt["com1"]))["passed"])
    ok("nt hid-status: a path naming rdcupad's key fails a check",
       not evaluate("nt", "hid-status", dict(nt, com1=nt["com1"].replace("Drivers\\rdcuhdu", "Drivers\\rdcupad")))["passed"])
    ok("nt hid-status: a record naming CurrentControlSet where the host logged ControlSet001 fails a check",
       not evaluate("nt", "hid-status", dict(nt, com1=nt["com1"].replace("ControlSet001", "CurrentControlSet")))["passed"])
    ok("nt hid-status: the host's path and the record's both on ControlSet002 pass (the path the run logged)",
       evaluate("nt", "hid-status", dict(nt, com1=nt["com1"].replace("ControlSet001", "ControlSet002"),
                                         debugcon=nt["debugcon"].replace("ControlSet001", "ControlSet002")))["passed"])
    for was, now in (("\\REGISTRY\\Machine\\System\\ControlSet001", "\\other"),
                     ("\\REGISTRY\\Machine\\System\\ControlSet001", "\\REGISTRY\\Machine\\System\\Select")):
        com = nt["com1"].replace(was, now)
        com = re.sub(r"HS PathBytes \d+", "HS PathBytes %d" % (2 * len(HS_NT_PATH.replace(was, now))), com)
        ok("nt hid-status: the host's path and the record's both under %s fail a check (no control set's key)" % now,
           now in com and not evaluate("nt", "hid-status", dict(nt, com1=com,
                                                                debugcon=nt["debugcon"].replace(was, now)))["passed"])
    ok("nt hid-status: no host path line fails a check",
       not evaluate("nt", "hid-status", dict(nt, debugcon=nt["debugcon"].replace(HS_NT_HOST_LINE + "\n", "")))["passed"])
    ok("nt hid-status: the host's path line twice fails a check",
       not evaluate("nt", "hid-status", dict(nt, debugcon=nt["debugcon"] + HS_NT_HOST_LINE + "\n"))["passed"])
    ok("nt hid-status: the full path in other letter case passes (registry names are case-blind)",
       evaluate("nt", "hid-status", dict(nt, com1=nt["com1"].replace(HS_NT_PATH, HS_NT_PATH.lower())))["passed"])
    ok("nt hid-status: the keys reaching kbdclass not read, with hid-kbd's reason (W5)",
       any(x["why"] == W5 for x in evaluate("nt", "hid-status", nt)["not_read"]))
    w = made_up("w95", "hid-status")
    ok("w95 hid-status: a path naming the pad's key (USB\\%04d) fails a check" % w95_pad_class("hid-status"),
       not evaluate("w95", "hid-status", dict(w, **{"run-serial": w["run-serial"].replace(
           "USB\\%04d" % w95_hid_class("hid-status"), "USB\\%04d" % w95_pad_class("hid-status"))}))["passed"])
    ok("w95 hid-status: the path with a \\Registry\\Machine\\ prefix fails a check (WINWDM gives none)",
       not evaluate("w95", "hid-status", dict(w, **{"run-serial": w["run-serial"].replace(
           "HS Path System", "HS Path \\Registry\\Machine\\System")}))["passed"])


def selftest(a):
    import ntboot

    fails = []

    def ok(what, cond):
        print("%s  %s" % ("PASS" if cond else "FAIL", what))
        if not cond:
            fails.append(what)

    fl, ntvm, ww = load_windows(a.windows)
    work = os.path.abspath(a.work)
    os.makedirs(work, exist_ok=True)
    if CHIPEMU:
        ok("bridge simulator inputs present", os.path.isfile(CHIPEMU))
    else:
        ok("bridge simulator inputs present", all(chipemu_source(name) for name in CHIP_INPUTS))
    selftest_depth1(ok, ww, work)
    selftest_r55(ok, ww, fl, a, work)
    selftest_r55_order(ok, ww, fl, a, work)
    for kind, cases in (("nt", NT_CASES), ("w95", W95_CASES)):
        for case in cases:
            if case in ("msc-depth1", "msc-r55-release", "msc-r55-order", "ser-wow-ms", "ser-ports") or (
                    case in CASES and CASES[case]["kind"] in ("msc", "combo")):
                continue          # the storage checks' own test: test_stochecks.py; the combined case below
            t = made_up(kind, case)
            ev = evaluate(kind, case, t)
            ok("%s %s: every check passes over its made-up logs (%d checks)" % (kind, case, len(ev["checks"])),
               ev["passed"])
            keys = ("run-debugcon", "run-serial") if kind == "w95" else ("debugcon", "com1")
            src = [(k, l) for k in keys for l in t[k].splitlines() if l]
            for k, line in src:
                t2 = dict(t)
                t2[k] = t[k].replace(line + "\n", "", 1)
                ok("%s %s: taking away %r fails a check" % (kind, case, line[:70]), not evaluate(kind, case, t2)["passed"])
            for k, line in contrary(kind, case):
                t3 = dict(t)
                t3[k] = t[k] + line + "\n"
                ok("%s %s: the contrary line %r fails a check" % (kind, case, line[:60]),
                   not evaluate(kind, case, t3)["passed"])
            for label in _shots(t["shots"]):
                t4 = dict(t, shots="".join(l + "\n" for l in t["shots"].splitlines() if not l.startswith(label + " ")))
                ok("%s %s: no screen %s fails a check" % (kind, case, label), not evaluate(kind, case, t4)["passed"])
            if t["ltrace"]:
                ok("%s %s: no SET_REPORT in the light's trace fails a check" % (kind, case),
                   not evaluate(kind, case, dict(t, ltrace=""))["passed"])
    selftest_nt_serial(ok, fl, ntvm, work)
    selftest_nt_serial_control(ok, fl, ntvm, work)
    serports.selftest(ok)
    selftest_wrong(ok)
    selftest_status(ok)
    selftest_display_poll(ok, work)
    selftest_sj(ok, fl, ntvm, ww, work)
    # The combined case: its keyboard and FTDI checks are hid-kbd's and ser-ftdi's over one run's texts; each
    # controller gives its own device, image and service.
    tk, ts = made_up("nt", "hid-kbd"), made_up("nt", "ser-ftdi")
    tc = dict(ts, debugcon=tk["debugcon"] + "".join(l + "\n" for l in ts["debugcon"].splitlines()[1:]))
    ck, cn = nt_checks("combo", tc)
    ok("nt combo: the keyboard's and the FTDI adapter's checks pass over a run holding both (%d checks)" % len(ck),
       all(v for _, v in ck) and any(w.startswith("kbd: ") for w, _ in ck) and any(w.startswith("ftdi: ") for w, _ in ck))
    ok("nt combo: the keyboard's start line taken away fails a check",
       not all(v for _, v in nt_checks("combo", dict(tc, debugcon=tc["debugcon"].replace(
           "hid 0627:0001 interface 0: passed up whole", "x", 1)))[0]))
    ok("nt combo: the FTDI echo taken away fails a check",
       not all(v for _, v in nt_checks("combo", dict(tc, com1=tc["com1"].replace("SR ECHO baud=9600", "x", 1)))[0]))
    for name in sorted(NT_CTL):
        CONTROLLER[0] = name
        k = ctl()
        rc = nt_run_cmd("combo")
        args = nt_qemu_args(ntvm, "nt40", "combo", os.path.join(work, "d.qcow2"), os.path.join(work, "f.img"), work,
                            ports(47000))
        ok("nt combo on %s: RUN.CMD installs %s from %s, then the three drivers, the stick's ST lines and the "
           "serial session" % (name, k["image"], k["inf"]),
           ("hostctl install %s a:\\%s /inf a:\\%s" % (k["svc"], k["image"], k["inf"])) in rc and
           "rdcuhdu" in rc and "rdcuser" in rc and "rdcumsc" in rc and "ST BEGIN" in rc and "SR RUN-END" in rc)
        ok("nt combo on %s: QEMU arguments hold the controller's devices, the stick and the adapter, and no "
           "keyboard (plugged late)" % name,
           all(d in args for d in k["dev"]) and any(x.startswith("usb-storage,id=dev1,bus=x1.0") for x in args) and
           any(x.startswith("usb-serial,id=ser1,bus=x1.0") for x in args) and not any("usb-kbd" in x for x in args))
        ok("nt combo on %s: the package names %s and %s" % (name, k["image"], k["inf"]),
           k["image"] in package_names("nt", "combo") and k["inf"] in package_names("nt", "combo"))
        made = made_up("nt", "hid-kbd")
        ok("nt hid-kbd on %s: the controller's start line is %s's" % (name, k["svc"]),
           nt_checks("hid-kbd", dict(made, debugcon=made["debugcon"].replace("rdcuxhci", k["svc"])))[0][0][1])
    CONTROLLER[0] = "xhci"
    # `check` takes a case only for its own platform (exit code 4: a case this system does not have).
    for kind, own, other in (("nt", "hid-kbd", "hid-keys"), ("w95", "hid-kbd", "hid-replug")):
        ok("check %s %s: a case of this platform is taken" % (kind, own), check_case(kind, own))
        ok("check %s %s: the other platform's case is refused" % (kind, other), not check_case(kind, other))
    t = made_up("nt", "hid-replug")
    surprise, remove = "host: node 3 surprise removal -> 0\n", "host: node 3 remove -> 0\n"
    first, second = t["debugcon"].split(surprise)
    again = second.replace(remove, "", 1)

    def replug_fails(text):
        return not evaluate("nt", "hid-replug", dict(t, debugcon=text))["passed"]

    ok("nt hid-replug: the removal as the host logged it (NT 4.0) and the start again pass",
       evaluate("nt", "hid-replug", t)["passed"])
    ok("nt hid-replug: no removal at all fails a check", replug_fails(first + again))
    ok("nt hid-replug: the surprise removal alone, no remove line, fails a check",
       replug_fails(first + surprise + again))
    ok("nt hid-replug: the remove line alone, no surprise removal, fails a check",
       replug_fails(first + remove + again))
    ok("nt hid-replug: the removal but no start after it fails a check", replug_fails(first + surprise + remove))
    ok("nt hid-replug: the stand-in's 'not connected, no more reads' line is not asked for",
       "not connected" not in t["debugcon"] and evaluate("nt", "hid-replug", t)["passed"])
    for case in NT_CASES:
        rc = nt_run_cmd(case)
        ok("nt %s: RUN.CMD ends with DONE.TXT and ASCII" % case,
           rc.rstrip().endswith("echo DONE > a:\\done.txt") and all(ord(ch) < 128 for ch in rc))
        args = nt_qemu_args(ntvm, "nt40", case, os.path.join(work, "d.qcow2"), os.path.join(work, "f.img"), work,
                            ports(47000))
        on_bus = any(s.endswith("bus=x1.0") or "bus=x1.0," in s for s in args)
        if CASES[case]["kind"] == "combo":
            ok("nt %s: QEMU arguments hold qemu-xhci at 00:05.0, the stick and the adapter on it, no keyboard"
               % case, "qemu-xhci,id=x1,addr=0x5" in args and on_bus and not any("usb-kbd" in x for x in args))
        elif CASES[case].get("cd"):
            iso = "usbcd.iso"
            ok("nt %s: QEMU arguments hold qemu-xhci at 00:05.0 and a usb-bot on it with one read-only scsi-cd"
               % case, "qemu-xhci,id=x1,addr=0x5" in args and "usb-bot,id=dev1,bus=x1.0" in args and
               "scsi-cd,bus=dev1.0,scsi-id=0,lun=0,drive=usbcd" in args and
               "driver=raw,node-name=usbcd,read-only=on,file.driver=file,file.filename=%s" % iso in args and
               not any("usb-storage" in x for x in args) and
               sum("if=ide" in x for x in args) == (1 if CASES[case].get("ide_only") or
                                                    CASES[case].get("no_atapi_cd") else 2) and
               ("-nodefaults" in args) == bool(CASES[case].get("ide_only") or CASES[case].get("no_atapi_cd")) and
               any(x == "-vga" for x in args) and any(x == "-serial" for x in args))
            rc_cd = nt_run_cmd(case)
            medium = cd_image(case, os.path.join(work, "cd-" + case))
            with open(medium, "rb") as f:
                pvd = f.read()
            ok("nt %s: the optical medium is ISO 9660 with the label %s and the case's TESTDATA.BIN" % (case, USB_CD_LABEL),
               pvd[0x8001:0x8006] == b"CD001" and USB_CD_LABEL.encode("ascii") in pvd[0x8028:0x8048] and
               b"TESTDATA.BIN" in pvd and data_files(case)["TESTDATA.BIN"] in pvd and USB_CD_MARK.encode("ascii") in pvd)
            ok("nt %s: RUN.CMD finds the volume by the optical medium's mark, reads the known file, writes "
               "nothing to it and asks for no plug" % case,
               "if exist %%d:\\" + USB_CD_MARK + " set S=%%d" in rc_cd and "if exist %%d:\\TESTDATA.BIN" not in rc_cd and
               "ST READ" in rc_cd and "ST WRITE" not in rc_cd and "RAND1.BIN" not in rc_cd and "IDE-PLUG" not in rc_cd)
            ok("nt %s: RUN.CMD reads the ATAPI CD drive's mark %s" % (case, "after the USB drive" if atapi_cd(case) else
                                                                      "nowhere, there being no such drive"),
               ("ST ATAPI" in rc_cd and "type %S%:\\" + CD_MARK in rc_cd and
                rc_cd.index("ST READ ok") < rc_cd.index("ST ATAPI")) == atapi_cd(case) and
               ("ST ATAPI" in rc_cd) == atapi_cd(case))
            ok("nt %s: the Autorun cases alone set the value before the host starts and are traced" % case,
               ("autorun.reg" in rc_cd and rc_cd.index("autorun.reg") < rc_cd.index("hostctl start")) ==
               ("autorun" in CASES[case]) and ("scsi_req_parsed" in args) == ("autorun" in CASES[case]) and
               ("ST POLL-BEGIN" in rc_cd) == ("autorun" in CASES[case]))
        elif CASES[case].get("ide_only"):
            ok("nt msc-ide-only: the boot disk is the only IDE drive and the USB stick starts detached",
               "qemu-xhci,id=x1,addr=0x5" in args and not on_bus and
               any("node-name=stk" in x for x in args) and sum("if=ide" in x for x in args) == 1)
        elif CASES[case].get("native_serial"):
            pass  # Both UARTs and the absence of USB are checked in selftest_nt_serial_control.
        elif plugged_late(case):
            ok("nt %s: QEMU arguments hold qemu-xhci at 00:05.0 and no device on it (the keyboard plugged late)"
               % case, "qemu-xhci,id=x1,addr=0x5" in args and not on_bus)
        else:
            ok("nt %s: QEMU arguments hold qemu-xhci at 00:05.0 and the device on it" % case,
               any(x.startswith("qemu-xhci,id=x1,addr=0x5") for x in args) and on_bus)
        cd = [x for x in args if "media=cdrom" in x]
        if has(case, "msc") and not CASES[case].get("ide_only") and not CASES[case].get("no_atapi_cd"):
            iso = os.path.join(work, "cdmark.iso")
            head = b""
            if os.path.isfile(iso):
                with open(iso, "rb") as f:
                    head = f.read(0x8006)
            ok("nt %s: QEMU arguments hold a CD with a medium at IDE index 2, so no drive is empty for IF EXIST"
               % case, len(cd) == 1 and cd[0] == "file=%s,media=cdrom,if=ide,index=2,readonly=on" % iso and
               head[0x8001:0x8006] == b"CD001")
        else:
            ok("nt %s: QEMU arguments name no CD of the rig's" % case, not cd)
    saved_boot = COMBO_BOOT[0]
    try:
        COMBO_BOOT[0] = True
        pkg = os.path.join(work, "combo-package")
        os.makedirs(pkg, exist_ok=True)
        for name in package_names("nt", "combo"):
            with open(os.path.join(pkg, name), "wb") as f:
                f.write(PROVIDER + BOOT_MODULE_FALLBACK + b"".join(ntboot.BOOT_DISK_WAIT_MARKERS)
                        if name == "WDMHOST.SYS" else name.encode("ascii"))
        ok("nt combo boot: a provider without the serial image is refused",
           check_package(pkg, "nt", "combo")[0] is None)
        with open(os.path.join(pkg, "rdcuboot.sys"), "ab") as f:
            f.write(b"rdcuser.sys")
        ok("nt combo boot: a provider carrying the serial image is taken",
           check_package(pkg, "nt", "combo")[0] is not None)
        with open(os.path.join(pkg, "rdcuser.sys"), "wb") as f:
            f.write(b"different serial image")
        ok("nt combo boot: a provider carrying a different serial image is refused",
           check_package(pkg, "nt", "combo")[0] is None)
    finally:
        COMBO_BOOT[0] = saved_boot
    saved_controller = CONTROLLER[0]
    try:
        t = made_up("nt", "ser-ftdi")
        CONTROLLER[0] = "xhci"
        checks = evaluate("nt", "combo", t, "nt35")["checks"]
        stick = {c["what"].split()[2].rstrip(":"): c["passed"]
                 for c in checks if c["what"].startswith("stick: ")}
        ok("nt35 combo: the on-demand case requires file compares with no late-rescan assertion",
           "late-disk-rescan" not in stick and
           all(stick.get(name) is False for name in ("read-known-file", "write-read-back")))
        for system in ("nt351", "nt40"):
            for controller, required in (("ehci", "late-disk-rescan"), ("xhci", "boot-rdcuxhci")):
                CONTROLLER[0] = controller
                checks = evaluate("nt", "combo", t, system)["checks"]
                stick = {c["what"].split()[2].rstrip(":"): c["passed"]
                         for c in checks if c["what"].startswith("stick: ")}
                ok("nt %s combo %s: the stick retains its discovery and file checks" % (system, controller),
                   all(stick.get(name) is False for name in (required, "read-known-file", "write-read-back")) and
                   (controller != "xhci" or (stick.get("boot-disk-scan") is True and "late-disk-rescan" not in stick)))
    finally:
        CONTROLLER[0] = saved_controller
    ntboot.selftest(ok, work)
    selftest_ide_only(ok, work, ntboot, ww, fl, ntvm)
    selftest_boot(ok, work, fl, ntvm, ww)
    rc = nt_run_cmd("msc-boot")
    ok("nt msc-boot: RUN.CMD installs and starts nothing (the host and its drivers start with the system)",
       "hostctl install" not in rc and "hostctl start" not in rc and "echo ST BEGIN >COM1" in rc)
    rc = nt_run_cmd("msc-stick")
    install, start, begin = (rc.find(line) for line in ("hostctl install rdcumsc ", "hostctl start", "echo ST BEGIN >COM1"))
    ok("nt msc-stick: RUN.CMD starts the host on demand after staging storage and before looking for the volume",
       0 <= install < start < begin)
    t = made_up("nt", "ser-ftdi")
    t4 = dict(t, qtrace=re.sub(r"value 0x30[0-3]", "value 0x303", t["qtrace"]))
    ok("nt ser-ftdi: four SET_MODEM_CTRL requests all raising both lines fail a check",
       not evaluate("nt", "ser-ftdi", t4)["passed"])
    t5 = dict(t, com1=t["com1"].replace("SR ESCAPE clrrts ok=1", "SR ESCAPE clrrts ok=0 error=1"))
    ok("nt ser-ftdi: a line request that failed fails a check", not evaluate("nt", "ser-ftdi", t5)["passed"])
    for got, want in ((115384, True), (115200, True), (111600, False), (118900, False)):
        ok("ser-ftdi: QEMU's rate %d %s 115200" % (got, "taken as" if want else "not taken as"),
           ftdi_rate("usb_serial_set_baud dev 0:1 baud rate %d\n" % got, 115200) == want)
    for name, body, want in (("first-stage.386", b"MZ WINWDM: DriverEntry and control device ready", True),
                             ("stage2.386", b"MZ " + STAGE2 + b"\r\n", False)):
        p = os.path.join(work, name)
        with open(p, "wb") as f:
            f.write(body)
        ok("w95: a WINWDM.386 %s stage 2's line is %s" % ("without" if want else "with",
                                                          "refused" if want else "taken"), first_stage(p) == want)
    ok("nt hid-absent: RUN.CMD copies no hidclass.sys", "hidclass" not in nt_run_cmd("hid-absent").lower())
    for case in W95_CASES:
        c = W95[case]
        reg = w95_setup_reg(case)
        if c["kind"] == "combo":
            continue          # the combined case: selftest_w95_controllers
        image = "rdcumsc.sys" if c["kind"] == "msc" else ("rdcuser.sys" if c["kind"] == "ser" else "rdcuhdu.sys")
        ok("w95 %s: SETUP.REG names the device's instance %s and its driver %s" % (case, w95_instance(case), image),
           ("[HKEY_LOCAL_MACHINE\\Enum\\%s]" % w95_instance(case)) in reg and ("\"NTMPDriver\"=\"%s\"" % image) in reg)
        ok("w95 %s: SETUP.REG %s RdcUsbSerialVcomm 1" % (case, "holds" if c["kind"] == "ser" else "has no"),
           ("\"RdcUsbSerialVcomm\"=dword:00000001" in reg) == (c["kind"] == "ser"))
        want = {"hidin": "RDCUHIT.EXE", "ser": "SRRUN.BAT", "msc": "STRUN.BAT", "hidst": "HSRUN.BAT"}.get(c["kind"])
        ok("w95 %s: the Run key %s" % (case, "starts " + want if want else "is not written"),
           (want is not None and "CurrentVersion\\Run]" in reg and want in reg) or
           (want is None and "CurrentVersion\\Run]" not in reg))
        auto = w95_autoexec(case)
        ok("w95 %s: AUTOEXEC.BAT copies each file of the case (%s)" % (case, " ".join(w95_files(case))),
           all(("COPY B:\\%s " % n) in auto for n in w95_files(case)) and all(ord(ch) < 128 for ch in auto + reg))
        if c["kind"] not in ("hid", "msc", "hidst"):
            args = w95_run_args(ww, case, work, ports(47000), os.path.join(work, "d.qcow2"))
            dev = [s for s in args if s.startswith("usb-")]
            ok("w95 %s: the run start's VGA has the id vga0 and the device sits on port 1%s" %
               (case, ", bound to vga0" if c["kind"] == "hidin" and c["device"] != "usb-mouse" else ""),
               "VGA,id=vga0" in args and "std" not in args and len(dev) == 1 and ",port=1," in dev[0] + "," and
               ((",display=vga0" in dev[0]) == (c["kind"] == "hidin" and c["device"] != "usb-mouse")))
    srrun = w95_srrun()
    ok("w95 ser-ftdi: SRRUN.BAT writes COM1 through the program's redirected output alone, waits for COM3, then "
       "sess, gone, the end",
       _order([l.split("RDCUSRSS.EXE ")[-1].split()[0] for l in srrun.splitlines()[1:]],
              ["note", "wait", "sess", "gone", "note"]) and all(l.endswith(" >COM1") for l in srrun.splitlines()[1:])
       and "-o COM1" not in srrun and len(srrun.splitlines()) == 6)
    auto = w95_autoexec("msc-stick")
    ok("w95 msc-stick: AUTOEXEC.BAT puts RDCUMSIO.PDR in SYSTEM\\IOSUBSYS and RDCUMSPC.INF in the INF folder "
       "(record 0034, sections 2.12 and 2.16)",
       "COPY B:\\RDCUMSIO.PDR C:\\WINDOWS\\SYSTEM\\IOSUBSYS\\RDCUMSIO.PDR" in auto and
       "COPY B:\\RDCUMSPC.INF C:\\WINDOWS\\INF\\RDCUMSPC.INF" in auto and os.path.isfile(CHILD_INF))
    ok("w95: the root hub's qualified id as WINWDM.386 forms it (BA93C6D8&0, read on 95 OSR2)",
       root_hub_ids()[1] == ROOT_HUB + "\\BA93C6D8&0")
    reg = w95_setup_reg("msc-stick")
    ok("w95 msc-stick: SETUP.REG starts STRUN.BAT minimized at logon, critical errors failed (COMMAND.COM /F)",
       parse_reg(reg)["HKEY_LOCAL_MACHINE\\Software\\Microsoft\\Windows\\CurrentVersion\\Run"]["RdcStorLeg"] ==
       "C:\\WINDOWS\\COMMAND\\START.EXE /M C:\\WINDOWS\\COMMAND.COM /F /C C:\\ST\\STRUN.BAT")
    for controller in sorted(W95_LEG):
        for case in W95_CASES + USBBOOT_CASES:
            expected = USBBOOT_SECONDS if case in USBBOOT else (
                3900 if case in ("msc-stick", "combo") and controller != "xhci" else 900)
            ok("w95 %s on %s: default run limit %d" % (case, controller, expected),
               w95_seconds(case, controller) == expected)
    for name, text in (("nt msc-replug RUN.CMD", nt_run_cmd("msc-replug")), ("w95 STRUN.BAT", w95_strun())):
        labels = {x.lower() for x in re.findall(r"(?m)^:(\w+)", text)}
        gotos = {x.lower() for x in re.findall(r"(?i)\bgoto (\w+)", text)}
        ok("%s: every goto has its label (%s)" % (name, sorted(gotos - labels) or "none missing"), gotos <= labels)
        ok("%s: ASCII" % name, all(ord(ch) < 128 for ch in text))
        ok("%s: says ST END" % name, "echo ST END >COM1" in text)
    native = w95_strun(native_b3=True)
    b3 = native[native.index("echo ST B3 native"):]
    ok("w95 native B3 probes the old letter before replug and waits for a matching volume after it",
       "choice" not in b3.lower() and "if exist %L%:" not in b3 and
       _order(b3.splitlines(), ["echo ST PULL-WAIT >COM1",
              r"C:\WINDOWS\COMMAND\START.EXE /W /M C:\WINDOWS\WINWDM\RST95.EXE G %S%",
              "echo ST PLUG-WAIT >COM1",
              r"C:\WINDOWS\COMMAND\START.EXE /W /M C:\WINDOWS\WINWDM\RST95.EXE R %S%", "echo ST END >COM1"]))
    for case in ("msc-stick", "msc-r55-order"):
        missing_helper = check_package(work, "w95", case)[1]
        ok("w95 %s requires the native B3 helper in its package" % case, "RST95.EXE" in missing_helper)
    ok("w95 native B3 boot setup installs the helper",
       r"COPY B:\RST95.EXE C:\WINDOWS\WINWDM\RST95.EXE" in w95_autoexec("msc-stick", native_b3=True))
    original_controller = CONTROLLER[0]
    try:
        CONTROLLER[0] = "uhci"
        case = "ser-ports"
        for system in ("95rtm", "95osr2", "98fe"):
            native = system == "98fe"
            reg = w95_setup_reg(case, system=system)
            ok(system + " ser-ports: parent loader and no preinstalled child",
               w95_instance(case) in reg and "enum\\rdcuser" not in reg.lower() and
               "class\\ports" not in reg.lower() and "*vcomm" not in reg.lower() and
               (('"DevLoader"="*ntkern"' in reg and "WDMKIT" not in reg) if native else
                ('"DevLoader"="*WDMKIT"' in reg and "WINWDM.386" in reg)))
            auto = w95_autoexec(case, system=system)
            ok(system + " ser-ports: both INF locations, stub destination and source files",
               all(r"COPY B:\%s \WINDOWS\%s\%s" % (name, folder, name) in auto
                   for folder in ("INF", r"INF\OTHER")
                   for name in ("RDCUSER9.INF", "RDCUSRPD.VXD", "RDCUSER.SYS")
                   if (folder, name) != ("INF", "RDCUSER9.INF")) and
               r"COPY B:\RDCUSER9.INF C:\WINDOWS\INF\RDCUSER9.INF" in auto and
               r"COPY B:\RDCUSRPD.VXD C:\WINDOWS\SYSTEM\RDCUSRPD.VXD" in auto)
            if a.boot and a.pkg and not check_package(a.pkg, "w95", case, system)[1]:
                fa, fb = w95_media(ww, fl, a.pkg, a.boot, case, os.path.join(work, system + "-ser-ports"),
                                   system=system)
                ok(system + " ser-ports: boot and data floppies stage the shipped files",
                   fl.get(fb, "RDCUSER9.INF") == Path(a.pkg, "rdcuser9.inf").read_bytes() and
                   fl.get(fb, "RDCUSRPD.VXD") == Path(a.pkg, "rdcusrpd.vxd").read_bytes() and
                   fl.get(fb, "SRRUN.BAT") == crlf(serports.batch(native)) and
                   (system != "95rtm" or (r"COPY B:\SETUP.REG \PORTSET.REG" in auto and
                    rb"\WINDOWS\REGEDIT.EXE \PORTSET.REG" in fl.get(fb, "PORTSET.BAT"))) and
                   ww.Fat12(Path(fa).read_bytes()).read("AUTOEXEC.BAT") ==
                   crlf(w95_autoexec(case, system=system)))
    finally:
        CONTROLLER[0] = original_controller
    selftest_w95_controllers(ok, ww, fl, work, a)
    selftest_topology(ok, ntvm, work)
    stowdm.selftest(a.windows or os.path.join(REPO, "..", "rdc-usb-windows"), work, ok)
    d1, d2 = data_files("msc-stick"), data_files("msc-stick")
    ok("the storage data files are the same at every run and %d bytes each" % DATA_BYTES,
       d1 == d2 and all(len(v) == DATA_BYTES for v in d1.values()) and d1["RAND.BIN"] != d1["TESTDATA.BIN"])
    w95_data = w95_data_files("msc-stick")
    ok("w95 msc-stick writes a deterministic 256 KiB and keeps the initial read fixture",
       len(w95_data["RAND.BIN"]) == 256 * 1024 and w95_data["TESTDATA.BIN"] == d1["TESTDATA.BIN"]
       and w95_data == w95_data_files("msc-stick"))
    batch = w95_strun().splitlines()
    start = "echo ST COPY begin >COM1"
    copy_at = batch.index(start) if start in batch else -1
    ok("w95 msc-stick brackets the write before comparing the file",
       copy_at >= 0 and batch[copy_at + 1:copy_at + 3] == ["copy C:\\ST\\RAND.BIN %S%:\\RAND1.BIN >NUL",
                                          "echo ST COPY returned >COM1"]
       and any(line.startswith("fc /b C:\\ST\\RAND.BIN %S%:\\RAND1.BIN")
               for line in batch[copy_at + 3:]))
    copy_batch = w95_strun(copy_only=True)
    ok("w95 copy-only runs binary copy and local readback before ending",
       _order(copy_batch.splitlines(), [start, r"copy /b C:\ST\RAND.BIN %S%:\RAND1.BIN >NUL",
                                        "echo ST COPY ok >COM1",
                                        r"copy /b %S%:\RAND1.BIN C:\ST\READBACK.BIN >NUL",
                                        "echo ST READBACK ok >COM1", "echo ST WRITE ok >COM1", "echo ST END >COM1"])
       and "ST PULL-WAIT" not in copy_batch and "ST PLUG-WAIT" not in copy_batch)
    if a.boot:
        saved_ctl, saved_control = CONTROLLER[0], W95_CONTROL[0]
        try:
            CONTROLLER[0], W95_CONTROL[0] = "ehci", "copy-only"
            approx_pkg = os.path.join(work, "w95-approx-pkg")
            os.makedirs(approx_pkg, exist_ok=True)
            for name in package_names("w95", "msc-stick"):
                with open(os.path.join(approx_pkg, name), "wb") as f:
                    f.write(name.encode("ascii"))
            ok("w95 copy-only needs no native B3 helper",
               "RST95.EXE" not in check_package(approx_pkg, "w95", "msc-stick")[1])
            fa, fb = w95_media(ww, fl, approx_pkg, a.boot, "msc-stick", os.path.join(work, "w95-approx"),
                               wdm_approximate=True)
            boot_auto = ww.Fat12(open(fa, "rb").read()).read("AUTOEXEC.BAT").decode("ascii").splitlines()
            ok("w95 approximate setup appends its INI only on the overlay and checks both copies",
               fl.get(fb, "CAP.INI") == b"\r\n[WINWDM]\r\nWdmApproximate=1\r\n"
               and _order(boot_auto, [r"COPY /B C:\WINDOWS\SYSTEM.INI+B:\CAP.INI C:\WDMTEST.INI",
                                      "IF ERRORLEVEL 1 GOTO SETUPFAIL",
                                      r"COPY /B C:\WDMTEST.INI C:\WINDOWS\SYSTEM.INI",
                                      "IF ERRORLEVEL 1 GOTO SETUPFAIL", "ECHO ##DONE## > COM1",
                                      "ECHO ##SETUP-FAIL## > COM1"])
               and "CAP.INI" not in w95_autoexec("msc-stick"))
            ok("w95 EHCI copy-only media hold the EHCI driver and the 256 KiB binary copy fixture",
               fl.get(fb, "RDCUEHCI.SYS") == b"rdcuehci.sys"
               and fl.get(fb, "STRUN.BAT") == crlf(copy_batch)
               and fl.get(fb, "RAND.BIN") == w95_data["RAND.BIN"])
        finally:
            CONTROLLER[0], W95_CONTROL[0] = saved_ctl, saved_control
    args = stick_args("s.qcow2")
    ok("the stick over a -blockdev node (kept across a device_del) on qemu-xhci",
       any(x.startswith("driver=qcow2,node-name=stk,") for x in args) and
       any(x.startswith("usb-storage,id=dev1,bus=x1.0,drive=stk,") for x in args))
    def media95(case, tag, folder):
        native_b3 = w95_native_b3(case)
        fa, fb = w95_media(ww, fl, a.pkg, a.boot, case, folder)
        fs = ww.Fat12(open(fa, "rb").read())
        ok("%s: the boot floppy's AUTOEXEC.BAT is this rig's and JO.SYS is gone" % tag,
           fs.read("AUTOEXEC.BAT") == crlf(w95_autoexec(case, native_b3=native_b3)) and "JO.SYS" not in fs.names())
        names = [n for n, _, _, _ in fl.entries(fb)[1]]
        more = ["STRUN.BAT", "TESTDATA.BIN", "RAND.BIN", "RDCUMSPC.INF"] if W95[case]["kind"] in ("msc", "combo") else []
        ok("%s: the data floppy holds SETUP.REG and every file the set-up start copies" % tag,
           "SETUP.REG" in names and all(n in names for n in w95_files(case, native_b3=native_b3) + more))
        if case in ("msc-stick", "msc-depth1"):
            ok("%s: the floppy holds the full 256 KiB write payload and its batch" % tag,
               fl.get(fb, "RAND.BIN") == w95_data_files(case)["RAND.BIN"]
               and fl.get(fb, "STRUN.BAT") == crlf(w95_strun(native_b3=native_b3, copy_only=case == "msc-depth1")))
            if native_b3:
                with open(os.path.join(a.pkg, "RST95.EXE"), "rb") as helper:
                    ok("%s: native B3 helper is on the floppy" % tag, fl.get(fb, "RST95.EXE") == helper.read())
            staged_reg = (parse_reg(fl.get(fb, "SETUP.REG").decode("ascii"))
                          if "SETUP.REG" in names else {})
            run_key = r"HKEY_LOCAL_MACHINE\Software\Microsoft\Windows\CurrentVersion\Run"
            ok("%s: the data floppy launches the DOS scan minimized with critical errors failed" % tag,
               staged_reg.get(run_key, {}).get("RdcStorLeg") == W95_STRUN_CMD)
            with open(CHILD_INF, "rb") as inf:
                child_inf = inf.read()
            ok("%s: the disk child INF is staged without a preinstalled child" % tag,
               "SETUP.REG" in names and "RDCUMSPC.INF" in names
               and not any(key.upper().startswith(r"HKEY_LOCAL_MACHINE\ENUM\RDCUMS" + "\\")
                           for key in staged_reg)
               and fl.get(fb, "RDCUMSPC.INF") == child_inf)
        if W95[case]["kind"] == "combo":
            ok("%s: the floppy's SETUP.REG and STRUN.BAT are the ones made" % tag,
               "SETUP.REG" in names and "STRUN.BAT" in names
               and fl.get(fb, "SETUP.REG") == crlf(w95_setup_reg(case))
               and fl.get(fb, "STRUN.BAT") == crlf(w95_strun(True)))

    if a.pkg:
        for kind, case in (("nt", "hid-kbd"), ("nt", "hid-absent"), ("nt", "ser-ftdi"), ("nt", "msc-stick"),
                           ("w95", "hid-kbd"), ("w95", "hid-keys"), ("w95", "ser-ftdi"), ("w95", "msc-stick"),
                           ("w95", "msc-depth1")):
            hashes, missing = check_package(a.pkg, kind, case)
            if missing:
                print("SKIP  %s %s media: the package lacks %s" % (kind, case, ", ".join(missing)))
                continue
            if kind == "nt":
                img = os.path.join(work, "nt-%s.img" % case)
                nt_floppy(fl, a.pkg, case, img, os.path.join(work, case))
                names = [n for n, _, _, _ in fl.entries(img)[1]]
                ok("nt %s: the floppy holds RUN.CMD and every file of the package" % case,
                   "RUN.CMD" in names and all(n.upper() in names for n in package_names("nt", case)))
                back = fl.get(img, "RUN.CMD")
                ok("nt %s: RUN.CMD read back as written" % case, back == crlf(nt_run_cmd(case)))
                if CASES[case]["kind"] == "msc":
                    ok("nt msc: the floppy holds TESTDATA.BIN and RAND.BIN as made",
                       all(fl.get(img, n) == b for n, b in data_files(case).items()))
            elif a.boot:
                media95(case, "w95 " + case, os.path.join(work, "w95-" + case))
    # The usbboot cases (record 0049, U1): the run start's machine, the package each takes, what is observed.
    args = usbboot_run_args(ww, os.path.join(work, "d.qcow2"), work)
    dev = [x for x in args if x.startswith("usb-storage,")]
    ok("usbboot: the disk is usb-storage on qemu-xhci port 1 with bootindex 0 over a -blockdev node, and no "
       "-drive, no IDE disk, no -boot",
       len(dev) == 1 and "bus=x1.0,port=1,drive=boot,bootindex=0" in dev[0] and "qemu-xhci,id=x1,addr=0x5" in args
       and "-drive" not in args and "-boot" not in args and not any("if=ide" in x for x in args)
       and any(x.startswith("driver=qcow2,node-name=boot,") for x in args))
    ok("usbboot: the debug console (0xE9), COM1 and SeaBIOS's log (0x402) are kept",
       "-debugcon" in args and "-serial" in args and "isa-debugcon,iobase=0x402,chardev=seabios" in args)
    ok("usbboot: usbboot-base takes no package and usbboot-xhci msc-stick's",
       package_names("w95", "usbboot-base") == [] and
       package_names("w95", "usbboot-xhci") == package_names("w95", "msc-stick"))
    ok("check w95 usbboot-base: a case of this platform is taken", check_case("w95", "usbboot-base"))
    seen = {"bios": "Searching bootorder for: /pci@i0cf8/usb@5/storage@1/channel@0/lun@0\n"
                    "USB MSC vendor='QEMU' product='QEMU HARDDISK' rev='2.5+' type=0 removable=0\n"
                    "drive 0x000f6b60: PCHS=0/0/0 translation=lba LCHS=1015/16/63 s=1023120\n"
                    "Booting from Hard Disk...\nBooting from 0000:7c00\n",
            "run-debugcon": "WINWDM: stage 2 started\n"
                            "WINWDM PnP: PCI\\VEN_1B36&DEV_000D\\BUS_00&DEV_05&FUNC_00: START_DEVICE 00000000\n"
                            "WINWDM PnP: loading C:\\WINDOWS\\SYSTEM32\\DRIVERS\\rdcumsc.sys\n"
                            "WINWDM PnP: rdcumsc.sys: map status C0000034, 0 bytes at 00000000, 0 imports, 0 missing\n",
            "run-serial": "", "shots": "run-0004s 720x400\nrun-final 640x480\n"}
    o = usbboot_observe("usbboot-xhci", seen)
    ok("usbboot-xhci: SeaBIOS's USB disk, its boot and its geometry line are read from its log",
       o["seabios_usb_disk"] and o["seabios_booting_hard_disk"] and o["seabios_handed_over"]
       and not o["seabios_boot_failed"] and len(o["seabios_geometry"]) == 1)
    ok("usbboot-xhci: stage 2, the controller's START_DEVICE, the load of rdcumsc.sys and its failed map are read",
       o["winwdm_stage2"] and len(o["winwdm_controller"]) == 1 and len(o["winwdm_rdcumsc"]) == 2
       and o["winwdm_failures"] == [seen["run-debugcon"].splitlines()[-1]]
       and o["debugcon_last"] == seen["run-debugcon"].splitlines()[-1])
    ok("usbboot-xhci: no ST BEGIN on COM1 is no desktop; the screens are listed",
       o["desktop_reached"] is False and o["shots"] == ["run-0004s", "run-final"])
    o = usbboot_observe("usbboot-xhci", dict(seen, **{"run-serial": "ST BEGIN\nST DRIVE none\n"}))
    ok("usbboot-xhci: ST BEGIN on COM1 is the desktop reached", o["desktop_reached"] is True)
    o = usbboot_observe("usbboot-base", dict(seen, bios="Booting from Hard Disk...\nBoot failed: not a bootable "
                                             "disk\n", **{"run-debugcon": ""}))
    ok("usbboot-base: no marker, a failed boot and no WINWDM line are read as such",
       o["desktop_reached"] == "not read" and o["desktop_marker"] is None and len(o["seabios_boot_failed"]) == 1
       and not o["winwdm_stage2"] and o["debugcon_last"] is None)
    # --msbv (record 0049, U2 and U3): the cases it is for, SYSTEM.INI's line, the set-up start's lines and
    # floppies, the installed disk's file read, and the probe's lines summarised.
    ok("msbv: --msbv is taken for usbboot-base, usbboot-xhci and msc-stick and for no other case",
       all(msbv_allowed(c) for c in ("usbboot-base", "usbboot-xhci", "msc-stick")) and
       not any(msbv_allowed(c) for c in ("hid-kbd", "ser-ftdi", "msc-replug")))
    ini = "[boot]\r\nshell=Explorer.exe\r\n[386enh]\r\ndevice=*vshare\r\n[drivers]\r\nwave=mmsound.drv\r\n"
    new = ini_add_device(ini)
    ok("msbv: device=rdcumsbv.vxd is the first line of [386Enh] (any case), every other line kept, CRLF",
       new == "[boot]\r\nshell=Explorer.exe\r\n[386enh]\r\ndevice=rdcumsbv.vxd\r\ndevice=*vshare\r\n"
              "[drivers]\r\nwave=mmsound.drv\r\n")
    ok("msbv: SYSTEM.INI already holding the line is not changed", ini_add_device(new) == new)
    ok("msbv: a line of the same name in another section does not count, and a SYSTEM.INI with no [386Enh] gets "
       "one at its end",
       ini_add_device("[x]\ndevice=rdcumsbv.vxd\n").endswith("[386Enh]\r\ndevice=rdcumsbv.vxd\r\n") and
       ini_add_device("[boot]\n") == "[boot]\r\n[386Enh]\r\ndevice=rdcumsbv.vxd\r\n")
    for device in ("device=winwdm.386", r"DEVICE=C:\WINDOWS\SYSTEM\WINWDM.386",
                   r"  Device = C:\WINDOWS\WINWDM\WinWdm.386  ", "\tdevice = winwdm.386\t",
                   'device="C:/WINDOWS/SYSTEM/WINWDM.386"'):
        source = ini.replace("device=*vshare", device + "\r\n; keep this\r\ndevice=*vshare")
        expected = new.replace("device=*vshare", "; keep this\r\ndevice=*vshare")
        ok("no-winwdm: removes %s from [386Enh], keeps every other line and the VxD first, CRLF" % device,
           ini_add_device(source, no_winwdm=True) == expected and
           ini_add_device(source) == new.replace("device=*vshare", device + "\r\n; keep this\r\ndevice=*vshare"))
    ok("no-winwdm: without WINWDM.386 only the VxD line is added",
       ini_add_device(ini, no_winwdm=True) == new)
    ok("no-winwdm: an existing VxD line does not prevent removal of every WINWDM.386 line",
       ini_add_device(new.replace("device=*vshare", "device=winwdm.386\r\nDEVICE=SYSTEM/WINWDM.386\r\n"
                                               "device=*vshare"), no_winwdm=True) == new)
    ok("no-winwdm: a WINWDM.386 line in another section is kept",
       ini_add_device(ini + "device=winwdm.386\r\n", no_winwdm=True) == new + "device=winwdm.386\r\n")
    ok("no-winwdm: an existing VxD line later in [386Enh] is moved first",
       ini_add_device(ini.replace("device=*vshare", "device=winwdm.386\r\ndevice=*vshare\r\n" + MSBV_LINE),
                      no_winwdm=True) == new)
    for case, msbv, reason in (("usbboot-base", True, "--no-winwdm is for usbboot-xhci only"),
                               ("msc-stick", True, "--no-winwdm is for usbboot-xhci only"),
                               ("usbboot-xhci", False, "--no-winwdm needs --msbv")):
        args = [sys.executable, "-I", os.path.abspath(__file__), "w95", "--case", case,
                "--no-winwdm", "--base", "unused", "--boot", "unused", "--pkg", "unused", "--run", "unused"]
        if msbv:
            args += ["--msbv", "unused"]
        refused = subprocess.run(args, capture_output=True, text=True)
        ok("no-winwdm: %s %s refused with exit 4 and the reason" % (case, "with --msbv" if msbv else "without --msbv"),
           refused.returncode == 4 and refused.stdout.strip() == reason)
    auto = w95_autoexec("msc-stick", msbv=True)
    plain = w95_autoexec("msc-stick")
    want = "COPY A:\\RDCUMSBV.VXD C:\\WINDOWS\\SYSTEM\\RDCUMSBV.VXD"
    ok("msbv: msc-stick's set-up start with --msbv copies the VxD to SYSTEM and SYSTEM.INI over the old one "
       "before the registry is written; without it, neither",
       want in auto and "COPY B:\\SYSTEM.INI C:\\WINDOWS\\SYSTEM.INI" in auto and
       auto.index(want) < auto.index("REGEDIT.EXE") and want not in plain and "SYSTEM.INI" not in plain)
    # Fixed bytes of the normal set-up outputs, before the R13 loading changes.
    setup_hashes = {
        "hid-buttons": (
            "6b50f20c7c53ccacaf96a9fcc4c619705902b6d59cbe80b02088de448d042ca7",
            "c79c58dd1aa22f9f99224c430af4afe97ac27470ea26b6776e0f56afc3e1808c",
            "99a6ed09cadfea7ef3e098a250b01cc831a4acb7a2c0d5b6c9a2d2496953beb6",
        ),
        "hid-kbd": (
            "93e35ac1b5e1224dd3e135a16e153a61772e4f7cc51cfb5d916f47ca2ba6551c",
            "12ba249014c51309a855b7e0b59c5528055a8ccef2437f0d0e6f1e169b6a938e",
            "f2e7daf25793b98184f1d3d5c4cf84929bdba969527e3042b7e5d6fb27484d40",
        ),
        "hid-keys": (
            "73bcbac1f9a22396f464e0d928e3321c421d08eb22deb23fc9617b6563a0160e",
            "1ce707b52c075c2396331098b12d1e0f9b8af4cc5a26759e86772bca95c1eefe",
            "d039b0394ccb17f4b609394e4c436a67c0507f1fece4c335310d6044b913be23",
        ),
        "hid-middle": (
            "6b50f20c7c53ccacaf96a9fcc4c619705902b6d59cbe80b02088de448d042ca7",
            "a4b05533c142034928685f0d45c2329a6de6d177211b122aae3edb2a1f28bad4",
            "cb75d7a2d96bd2b0e838b811b2e4533a7a911fb192ba13f0dc0f37e2f2ded30e",
        ),
        "hid-mouse": (
            "6b50f20c7c53ccacaf96a9fcc4c619705902b6d59cbe80b02088de448d042ca7",
            "f8af93fde5dc3f9a3a6326577e2462ec2c1db57c576af841f9693f8a2d19739b",
            "5c4893745a9f1a8769492607b09164ab1e6d5b63015a3707227c0eb3be9e104a",
        ),
        "hid-tablet": (
            "43cee029a08e5a9c224a6f4182e1d30a4bd30457a0fe48134b7dda2950648496",
            "1a627f4293de72fd2c8718c27e622e5a581b2df1e462bcf09befe1eb2269075e",
            "9981e1c11b419a73d5f19bb1d66d3f080e10aa6e295bddebc7a67c9bcc727f00",
        ),
        "msc-stick": (
            "92a10aba613948bdd7818ad1e88865a76ecca69e5d948ab270a34f53ff1ee716",
            "a2f296fb77d35548599e0be2fadfa4f5377a6d8ad046ebec1ea53f1a5e2f9d63",
            "debe4931b8b837db5e937572c2b849bcba39b8ef7df31c906b3e4e86d7a0b896",
        ),
        "ser-ftdi": (
            "d06be5bc38e45bf8fe52c755668a910066117987185b1e97d1223d35804d00df",
            "b0aca9163a62f9de2447c7ff3d5e887e1782c763d36b9f2b8c05fb073b9372cd",
            "63373446836195133648ae753833fcf7d5c11f9cc2e45416a3cf57f894c04dfb",
        ),
    }
    for case, expected in setup_hashes.items():
        for label, body, explicit, digest in zip(
                ("SETUP.REG", "AUTOEXEC.BAT", "AUTOEXEC.BAT with --msbv"),
                (w95_setup_reg(case), w95_autoexec(case), w95_autoexec(case, msbv=True)),
                (w95_setup_reg(case, no_winwdm=False), w95_autoexec(case, no_winwdm=False),
                 w95_autoexec(case, msbv=True, no_winwdm=False)), expected):
            ok("w95 %s: normal %s is byte-identical with the option absent or false" % (case, label),
               crlf(body) == crlf(explicit) and hashlib.sha256(crlf(body)).hexdigest() == digest)
    reg_alone = w95_setup_reg("msc-stick", no_winwdm=True)
    auto_alone = w95_autoexec("msc-stick", msbv=True, no_winwdm=True)
    ok("no-winwdm: SETUP.REG has no static host registration or WDMKIT loader",
       "staticvxd" not in reg_alone.lower() and "wdmkit" not in reg_alone.lower()
       and "Services\\VxD\\" not in reg_alone)
    controller = "[HKEY_LOCAL_MACHINE\\Enum\\%s\\BUS_00&DEV_05&FUNC_00]" % XHCI
    driver = "[HKEY_LOCAL_MACHINE\\System\\CurrentControlSet\\Services\\Class\\USB\\0000]"
    ok("no-winwdm: the controller devnode still names USB 0000 and its driver key names rdcuxhci.sys",
       controller in reg_alone and '\"Driver\"=\"USB\\\\0000\"' in reg_alone.split(controller)[1].split("[")[0]
       and driver in reg_alone and '\"NTMPDriver\"=\"rdcuxhci.sys\"' in reg_alone.split(driver)[1].split("[")[0])
    omitted = ("WINWDM.386", "RDCUXHCI.SYS", "RDCUMSC.SYS", "RDCUMSIO.PDR", "RDCUMSPC.INF")
    ok("no-winwdm: AUTOEXEC.BAT copies no WDM image or bridge INF, but installs the VxD, INI and marker",
       w95_files("msc-stick", no_winwdm=True) == [] and all(n not in auto_alone.upper() for n in omitted)
       and want in auto_alone and "COPY B:\\SYSTEM.INI C:\\WINDOWS\\SYSTEM.INI" in auto_alone
       and "COPY B:\\STRUN.BAT C:\\ST\\STRUN.BAT" in auto_alone
       and W95_STRUN_CMD.replace("\\", "\\\\") in reg_alone)
    alone = msbv_autoexec()
    ok("msbv: usbboot-base's set-up start installs the VxD alone and ends with ##DONE##",
       want in alone and "REGEDIT" not in alone and alone.rstrip().endswith("ECHO ##DONE## > COM1"))
    fake = os.path.join(work, "RDCUMSBV.VXD")
    with open(fake, "wb") as f:
        f.write(b"MZ" + b"\0" * 62)
    if a.boot and os.path.isfile(a.boot):
        fa, fb = msbv_media(ww, fl, a.boot, os.path.join(work, "msbv-base"), fake, new)
        fs = ww.Fat12(open(fa, "rb").read())
        names = [n for n, _, _, _ in fl.entries(fb)[1]]
        ok("msbv: usbboot-base's floppies: this AUTOEXEC.BAT and the VxD on A:, SYSTEM.INI on B:",
           fs.read("AUTOEXEC.BAT") == crlf(msbv_autoexec()) and fs.read("RDCUMSBV.VXD") == open(fake, "rb").read()
           and "SYSTEM.INI" in names and "EBD.CAB" not in fs.names())
        big = os.path.join(work, "RDCUMSBB.VXD")
        with open(big, "wb") as f:
            f.write(b"MZ" + bytes(range(256)) * 1800)
        fa = msbv_media(ww, fl, a.boot, os.path.join(work, "msbv-big"), big, new)[0]
        ok("msbv: a VxD of 460,000 bytes (the -Own build's size) fits on the boot floppy, read back whole",
           ww.Fat12(open(fa, "rb").read()).read("RDCUMSBV.VXD") == open(big, "rb").read())
        if a.pkg and all(os.path.isfile(os.path.join(a.pkg, n)) for n in package_names("w95", "msc-stick")):
            fa, fb = w95_media(ww, fl, a.pkg, a.boot, "msc-stick", os.path.join(work, "msbv-stick"), big, new)
            names = [n for n, _, _, _ in fl.entries(fb)[1]]
            ok("msbv: msc-stick with --msbv and a VxD of the -Own build's size: its own files and SYSTEM.INI on "
               "B:, the VxD on A:",
               "RDCUMSBV.VXD" not in names and "SYSTEM.INI" in names and "RDCUMSC.SYS" in names and
               ww.Fat12(open(fa, "rb").read()).read("RDCUMSBV.VXD") == open(big, "rb").read())
        # Reuse a folder that held normal WDM files: none may enter the new floppy.
        source = ini.replace("device=*vshare", "device=WINWDM.386\r\ndevice=*vshare")
        edited = ini_add_device(source, no_winwdm=True)
        fa, fb = w95_media(ww, fl, a.pkg, a.boot, "msc-stick", os.path.join(work, "msbv-stick"),
                           fake, edited, no_winwdm=True)
        fs = ww.Fat12(open(fa, "rb").read())
        names = {n for n, _, _, _ in fl.entries(fb)[1]}
        ok("no-winwdm: the boot floppy runs only the reduced installation and holds the VxD",
           fs.read("AUTOEXEC.BAT") == crlf(auto_alone) and fs.read("RDCUMSBV.VXD") == open(fake, "rb").read())
        ok("no-winwdm: the data floppy holds only the registry, edited INI, marker and storage data",
           names == {"SETUP.REG", "SYSTEM.INI", "STRUN.BAT", "TESTDATA.BIN", "RAND.BIN"})
        ok("no-winwdm: the registry and INI read back from the floppy omit both host loading routes",
           {"SETUP.REG", "SYSTEM.INI", "STRUN.BAT"} <= names
           and fl.get(fb, "SETUP.REG") == crlf(reg_alone) and fl.get(fb, "SYSTEM.INI") == new.encode("ascii")
           and fl.get(fb, "STRUN.BAT") == crlf(w95_strun()))
    # A FAT16 volume made here, behind an MBR: WINDOWS\SYSTEM.INI in a directory of two clusters' chain.
    tot, spf = 4200, 17
    img = bytearray(512 * (tot + 1))
    img[0x1c2] = 0x06
    img[0x1c6:0x1ca] = (1).to_bytes(4, "little")
    img[510:512] = b"\x55\xaa"
    bs = 512
    struct.pack_into("<HBHBH", img, bs + 11, 512, 1, 1, 2, 16)
    struct.pack_into("<H", img, bs + 19, tot)
    struct.pack_into("<H", img, bs + 22, spf)
    root = bs + 512 * (1 + 2 * spf)
    data = root + 512
    for fo in (bs + 512, bs + 512 * (1 + spf)):
        struct.pack_into("<HHHHHH", img, fo, 0xfff8, 0xffff, 3, 0xffff, 5, 0xffff)
    img[root:root + 11] = b"WINDOWS    "
    img[root + 11] = 0x10
    struct.pack_into("<H", img, root + 26, 2)
    img[data:data + 32] = b"\xe5" + b"x" * 31
    img[data + 32:data + 43] = b"SYSTEM  INI"
    struct.pack_into("<HI", img, data + 32 + 26, 4, 600)
    blob = bytes((i * 7) & 0x7f for i in range(600))
    img[data + 512 * 2:data + 512 * 2 + 512] = blob[:512]
    img[data + 512 * 3:data + 512 * 3 + 88] = blob[512:]
    import io
    ok("msbv: the installed disk's WINDOWS\\SYSTEM.INI read through the MBR, a directory and a FAT16 chain",
       fat_find(io.BytesIO(bytes(img)), "WINDOWS/SYSTEM.INI") == blob)
    ok("msbv: a missing file, a file taken as a directory and a directory taken as a file read as none",
       fat_find(io.BytesIO(bytes(img)), "WINDOWS/WIN.INI") is None and
       fat_find(io.BytesIO(bytes(img)), "WINDOWS/SYSTEM.INI/X") is None and
       fat_find(io.BytesIO(bytes(img)), "WINDOWS") is None)
    dbg = ("rdcumsbv: sys-critical-init t=0 state=00000000\n"
           "rdcumsbv: device-init t=10 state=10000000 vm=c1000000 sysvm=c1000000 thr=c1001000\n"
           "rdcumsbv: sysstate t=10 state=10000000 from=device-init\n"
           "rdcumsbv: scan-begin t=10 state=10000000 disks=1 stack=0b00:0400 buffers=yes\n"
           "rdcumsbv: dos t=10 unit=80 drive=2 bps=512 at=0070:0100\n"
           "rdcumsbv: scan drive=80 geom=1015/16/63 ext=21/0001 info=1e sectors=00000000000f9c90 bps=512 "
           "path=none s0=42 crc=12345678 dos=1 letters=C\n"
           "rdcumsbv: hooked t=11 state=10000000 int13=yes semaphore=c2000000 poll=c3000000\n"
           "rdcumsbv: i13 t=20 state=10000000 n=1 fn=read ah=02 drive=80 count=1 held=0\n"
           "rdcumsbv: block-skip t=20 state=10000000 slot=init why=no-event-yet crit=0 pollevents=0\n"
           "rdcumsbv: init-complete t=900 state=20000000 calls=40 all=41 polls=8 pollevents=0\n"
           "rdcumsbv: i13 t=901 state=20000000 n=41 fn=ext-read ah=42 drive=80 count=8 held=0\n"
           "rdcumsbv: block-begin t=901 state=20000000 slot=after thr=c1001000\n"
           "rdcumsbv: i13 t=950 state=20000000 n=42 fn=read ah=02 drive=80 count=1 held=1\n"
           "rdcumsbv: block-end t=1101 state=20000000 slot=after returned=1 ms=200 ticks=20 events=20 "
           "other-thread-events=3 calls-during=1 by=event\n"
           "WINWDM PnP: PCI\\VEN_1B36&DEV_000D\\BUS_00&DEV_05&FUNC_00: START_DEVICE 00000000\n"
           "rdcumsbv: sysstate t=3000 state=40000000 from=poll\n"
           "rdcumsbv: vxdinit-completed t=3000 state=40000000 from=poll calls=90\n"
           "rdcumsis: inquiry unit 0 sysstate 40000000\n")
    m = msbv_observe(dbg)
    ok("msbv: the probe's lines counted by kind, its scan and its hook kept",
       m["loaded"] and m["lines"] == 16 and m["kinds"]["i13"] == 3 and len(m["scan"]) == 3 and len(m["hooked"]) == 1)
    ok("msbv: U3, the hold's lines, its answer read, the call during it, none begun and not ended",
       len(m["u3_block"]) == 3 and m["u3_returned"] == [{"slot": "after", "ms": "200", "by": "event", "ticks": "20",
                                                          "events": "20", "other_thread_events": "3",
                                                          "calls_during": "1"}]
       and m["u3_begun_not_ended"] == 0 and len(m["u3_calls_while_held"]) == 1)
    ok("msbv: U2, the order: Init_Complete, the controller's START_DEVICE, SYSSTATE_VXDINITCOMPLETED, the inquiry",
       [e["kind"] for e in m["u2_order"]] == ["msbv-device-init", "msbv-sysstate", "msbv-init-complete",
                                              "winwdm-controller-start", "msbv-sysstate", "msbv-vxdinit-completed",
                                              "side-inquiry"]
       and m["u2_controller_start_after_init_complete"] is True
       and m["u2_controller_start_after_vxdinit_completed_approx"] is False
       and m["u2_inquiry_after_vxdinit_completed"] is True and m["u2_inquiry_after_controller_start"] is True
       and m["u2_side_inquiry_states"] == ["40000000"] and "approximate" in m["u2_vxdinit_marker_timing"])
    inq = "rdcumsis: inquiry unit 0 sysstate 40000000\n"
    early = dbg.replace(inq, "").replace("rdcumsbv: sysstate t=3000", inq + "rdcumsbv: sysstate t=3000")
    m = msbv_observe(early)
    ok("msbv: U2, an inquiry that reports 40000000h is after VXDINITCOMPLETED though the poll's line comes later",
       m["u2_inquiry_after_vxdinit_completed"] is True and m["u2_side_inquiry_after_vxdinit_each"] == [True])
    m = msbv_observe(dbg + "rdcumsbv: i13-ret t=3001 state=40000000 n=1 fn=read ah=00 cf=0 crc=12345678 lost=0\n"
                           "rdcumsbv: i13-ret t=3002 state=40000000 n=2 fn=ext-read ah=80 cf=1 crc=- lost=0\n"
                           "rdcumsbv: i13-ret t=3003 state=40000000 n=3 fn=read ah=00 cf=1 crc=- lost=0\n"
                           "rdcumsbv: i13-ret t=3004 state=40000000 n=4 fn=ext-check ah=30 cf=0 crc=- lost=0\n"
                           "rdcumsbv: i13-ret t=3005 state=40000000 n=5 fn=type ah=03 cf=0 crc=- lost=0\n")
    ok("msbv: the BIOS's answers counted, the failed ones (carry set) listed, 41h's version and 15h's type in AH "
       "with the carry clear not failures",
       m["returns"] == 5 and len(m["returns_failed"]) == 2 and "ah=80" in m["returns_failed"][0]
       and " cf=1 " in m["returns_failed"][1])
    disk = {0: b"\x01" * 512, 5: b"\x05" * 512, 64: b"\x40" * 512, 9: b"\x09" * 512}

    def crc(b):
        return "%08x" % (zlib.crc32(b) & 0xFFFFFFFF)
    rc_dbg = ("rdcumsbv: scan drive=80 geom=1015/16/63 ext=none info=none path=none s0=02 crc=0 dos=1 letters=C\n"
              "rdcumsbv: i13 t=1 state=0 n=1 fn=read ah=02 drive=80 count=1 at=chs:0001/00 vm=sys held=0\n"
              "rdcumsbv: i13-ret t=1 state=0 n=1 fn=read ah=00 cf=0 crc=%s lost=0\n"
              "rdcumsbv: i13 t=2 state=0 n=2 fn=ext-read ah=42 drive=80 count=8 at=lba:00000040 vm=sys held=0\n"
              "rdcumsbv: i13-ret t=2 state=0 n=2 fn=ext-read ah=00 cf=0 crc=%s lost=0\n"
              "rdcumsbv: i13 t=3 state=0 n=3 fn=ext-write ah=43 drive=80 count=4 at=lba:00000003 vm=sys held=0\n"
              "rdcumsbv: i13-ret t=3 state=0 n=3 fn=ext-write ah=00 cf=0 crc=- lost=0\n"
              "rdcumsbv: i13 t=4 state=0 n=4 fn=read ah=02 drive=80 count=1 at=chs:0006/00 vm=sys held=0\n"
              "rdcumsbv: i13-ret t=4 state=0 n=4 fn=read ah=00 cf=0 crc=%s lost=0\n"
              "rdcumsbv: i13 t=5 state=0 n=5 fn=ext-read ah=42 drive=80 count=1 at=lba:00000009 vm=sys held=0\n"
              "rdcumsbv: i13-ret t=5 state=0 n=5 fn=ext-read ah=00 cf=0 crc=%s lost=0\n"
              "rdcumsbv: i13 t=6 state=0 n=6 fn=read ah=02 drive=81 count=1 at=chs:0001/00 vm=sys held=0\n"
              "rdcumsbv: i13-ret t=6 state=0 n=6 fn=read ah=00 cf=0 crc=12345678 lost=0\n"
              "rdcumsbv: i13 t=7 state=0 n=7 fn=read ah=02 drive=80 count=1 at=chs:0001/00 vm=sys held=0\n"
              "rdcumsbv: i13-ret t=7 state=0 n=7 fn=read ah=01 cf=1 crc=- lost=0\n") % (
                  crc(disk[0]), crc(disk[64]), crc(disk[5]), "deadbeef")
    rcmp = msbv_read_compare(rc_dbg, lambda lba: disk.get(lba, b"\0" * 512))
    ok("msbv: read compare, a CHS read and an LBA read matched against the disk's sectors by the VxD's CRC",
       rcmp["match"] == 2)
    ok("msbv: read compare, a sector a logged write touched before is not compared, nor another drive's read",
       rcmp["not_compared"] == 2 and rcmp["not_compared_why"] == {"written before, not compared": 1,
                                                                  "another drive": 1})
    ok("msbv: read compare, a CRC unlike the disk's listed as a mismatch with both CRCs; a failed read left out",
       rcmp["mismatch"] == 1 and rcmp["first_mismatches"] == [{"n": "5", "fn": "ext-read", "lba": 9,
                                                               "bios": "deadbeef", "disk": crc(disk[9])}])
    ok("msbv: CHS to LBA by the scan's geometry: cylinder bits 8-9 from CL, a sector 0 or past the track refused",
       msbv_lba("chs:01c1/02", (1015, 16, 63)) == ((0x01 | 0x300) * 16 + 2) * 63 and
       msbv_lba("chs:0000/00", (1015, 16, 63)) is None and msbv_lba("chs:0040/00", (1015, 16, 63)) is None and
       msbv_lba("chs:0001/10", (1015, 16, 63)) is None and msbv_lba("chs:0001/00", None) is None)
    m = msbv_observe(dbg.replace("sysstate 40000000", "sysstate 20000000"))
    ok("msbv: U2, an inquiry that reports 20000000h is before VXDINITCOMPLETED though it comes after the line",
       m["u2_inquiry_after_vxdinit_completed"] is False)
    m = msbv_observe(dbg.replace("rdcumsbv: block-end", "x rdcumsbv: block-end").replace("rdcumsis: inquiry", "x"))
    ok("msbv: a hold begun and never ended, and no inquiry, read as such",
       m["u3_begun_not_ended"] == 1 and m["u3_returned"] == [] and m["u2_inquiry_after_vxdinit_completed"] is None)
    ok("msbv: usbboot's observation carries the probe's summary when its lines are there, and not otherwise",
       "msbv" in usbboot_observe("usbboot-base", {"run-debugcon": dbg}) and
       "msbv" not in usbboot_observe("usbboot-base", {"run-debugcon": ""}) and
       "msbv" in usbboot_observe("usbboot-base", {"run-debugcon": ""}, True))
    if a.pkg and a.boot:
        # the Windows 95 kind's other controllers: the combined case and the three the others are read with
        saved = CONTROLLER[0]
        try:
            for name in sorted(W95_LEG):
                for case in W95_ON_OTHERS:
                    if case == "uas-sj" and name not in ("xhci", "ehci"):
                        continue
                    if name == "xhci" and case != "combo":
                        continue
                    CONTROLLER[0] = name
                    hashes, missing = check_package(a.pkg, "w95", case)
                    if missing:
                        print("SKIP  w95 %s on %s media: the package lacks %s" % (case, name, ", ".join(missing)))
                        continue
                    media95(case, "w95 %s on %s" % (case, name), os.path.join(work, "w95-%s-%s" % (name, case)))
        finally:
            CONTROLLER[0] = saved
    print("selftest: %d failed" % len(fails))
    return 1 if fails else 0


def selftest_topology(ok, ntvm, work):
    import hubtopo

    case = hubtopo.CASE
    original = CONTROLLER[0]
    previous_case = CASES.get(case)
    try:
        for controller, ports_expected in (("ehci", ["1", "1.1"]), ("xhci", ["1", "2", "1.1", "2.1", "3"])):
            CONTROLLER[0] = controller
            CASES[case] = {"kind": "msc", "topology": hubtopo.layout(controller, False)}
            args = nt_qemu_args(ntvm, "nt40", case, "disk.img", "floppy.img", work, ports(47200))
            devices = [value for flag, value in zip(args, args[1:]) if flag == "-device"]
            attached = [d for d in devices if ",bus=x1.0,port=" in d]
            ok("NT topology %s: hub and disk port paths" % controller,
               [d.split(",port=", 1)[1].split(",", 1)[0] for d in attached] == ports_expected)
            expected = ["qemu-xhci,id=x1,addr=0x5,p2=4,p3=4"] if controller == "xhci" else NT_CTL["ehci"]["dev"]
            ok("NT topology %s: host controller arguments" % controller, devices == expected + attached)
    finally:
        if previous_case is None:
            CASES.pop(case, None)
        else:
            CASES[case] = previous_case
        CONTROLLER[0] = original


# ---------------------------------------------------------------- main

def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    sub = ap.add_subparsers(dest="cmd", required=True)
    for kind in ("nt", "w95"):
        p = sub.add_parser(kind)
        if kind == "nt":
            p.add_argument("--system", required=True, choices=NT_SYSTEMS)
            p.add_argument("--case", required=True, choices=NT_CASES)
            p.add_argument("--timeout", type=int, default=900)
            p.add_argument("--ovl-expect", choices=("sync", "any"), default="any",
                           help="require synchronous completion in ser-ftdi or ser-wow-ms")
            p.add_argument("--expect", choices=("keep", "lowest"), default="keep", help="COM numbering for ser-two")
            p.add_argument("--controller", choices=sorted(NT_CTL), default="xhci",
                           help="the controller (NT_CTL): xhci by default, uhci, ohci or ehci (ICH9's set)")
        else:
            p.add_argument("--case", required=True, choices=W95_CASES + USBBOOT_CASES)
            p.add_argument("--system", choices=W95_SYSTEMS + ("98fe",), help="95rtm, 95osr2 or 98fe for ser-ports (the storage case's checks "
                           "name A1-A5 or B1-B5 by it)")
            p.add_argument("--boot", required=True)
            p.add_argument("--seconds", type=int, default=None, help="the run start's limit: 3900 for msc-stick and combo "
                           "on uhci/ohci/ehci, 900 otherwise; a usbboot case has fixed time %d" % USBBOOT_SECONDS)
            p.add_argument("--control", choices=sorted(W95_CONTROL_DROP), default="none",
                           help="msc-stick's controls: copy-only, nopull, nostorage (no storage image), "
                           "winwdm (no hosted driver)")
            p.add_argument("--wdm-approximate", action="store_true",
                           help="opt in to WINWDM's approximate WDM level on the guest overlay")
            p.add_argument("--winusb", help="WINUSB control mode: the release's bin\\WIN9X folder (the --pkg folder "
                           "then holds its files: WINUSB.VXD, WIN4G.VXD, WINUSB.PDR and the INF files)")
            p.add_argument("--controller", choices=sorted(W95_LEG), default="xhci",
                           help="the controller (W95_LEG): xhci by default, uhci, ohci or ehci (ICH9's set), "
                           "for hid-kbd, ser-ftdi, msc-stick and combo")
        p.add_argument("--base", required=True)
        p.add_argument("--pkg", required=True)
        p.add_argument("--run", required=True)
        p.add_argument("--qemu", default="qemu-system-i386")
        p.add_argument("--port", type=int, default=0)
        p.add_argument("--windows", default="")
        p.add_argument("--hash-base", action="store_true", help="the base's SHA-256 in result.json")
        p.add_argument("--poll-ms", type=int, default=None,
                       help="hid-status and hid-status-out: the RdcUsbHidPollMs seeded in the first minidriver's key "
                       "(else 35 and 5000), within the bounds for hid-status and outside them for hid-status-out")
        if kind == "w95":
            p.add_argument("--msbv", default=None, help="RDCUMSBV.VXD's probe build (build-msbv.ps1), installed "
                           "by the set-up start for the cases %s (design record 0049, U2 and U3)" %
                           ", ".join(MSBV_CASES))
            p.add_argument("--no-winwdm", action="store_true", help="with --msbv and usbboot-xhci, omit "
                           "the WDM host, drivers and loader registrations (record 0049, R13)")
    h = sub.add_parser("topology", help="external USB hubs and checked storage on the hosted stack")
    h.add_argument("--system", required=True, choices=["nt40", "95osr2"])
    h.add_argument("--controller", required=True, choices=["xhci", "ehci"])
    h.add_argument("--base", required=True)
    h.add_argument("--pkg", required=True)
    h.add_argument("--run", required=True)
    h.add_argument("--qemu", required=True)
    h.add_argument("--windows", required=True)
    h.add_argument("--boot", help="boot floppy image for Windows 95 OSR2")
    h.add_argument("--port", type=int, default=0)
    h.add_argument("--timeout", type=int, default=900)
    h.add_argument("--seconds", type=int, default=1200)
    h.add_argument("--with-uas", action="store_true", help="Windows 95 xHCI with a newer UAS-capable IOS package")
    h.add_argument("--log-e9", action="store_true", help="the storage image was built with build-msfe.ps1 -LogE9")
    w = sub.add_parser("wdm")
    w.add_argument("--system", required=True, choices=SYSTEMS_WDM)
    w.add_argument("--controller", required=True, choices=sorted(CONTROLLERS_WDM))
    w.add_argument("--case", required=True, choices=sorted(CASES_WDM))
    w.add_argument("--base", required=True, help="the installed system, only read")
    w.add_argument("--pkg", required=True, help="the case's image and INF (RDCUMSC.SYS and RDCUMST.INF, or "
                   "RDCUAS.SYS and RDCUAS.INF; add RDCUASIO.PDR and RDCUASIO.INF for uasbig on 9x). "
                   "The physical StoreJet force leg uses the inbox storage driver")
    w.add_argument("--e0cm", required=True, help="rdc-usb-windows's E0CM.EXE")
    w.add_argument("--rdcudev", help="x86 RDCUDEV.EXE for Windows 7 StoreJet (default: beside E0CM.EXE)")
    w.add_argument("--run", required=True, help="an empty folder")
    w.add_argument("--windows", required=True, help="a checkout of rdc-usb-windows (only read)")
    w.add_argument("--winpkg", help="controller package (RDCUINST or INSTALL.BAT), required for xhci")
    w.add_argument("--winusb", help="WINUSB control mode: the release's bin\\NT folder, installed with usbinst /install "
                   "in place of this project's driver (a real device on 2000 or XP)")
    w.add_argument("--winusb-options", default="", help="usbinst options after /install (/ehci, /all)")
    w.add_argument("--winusb-dword", default="", help="a winusbnt Parameters DWORD set after the install, NAME=VALUE (UseUas=0)")
    w.add_argument("--qemu", default=shutil.which("qemu-system-i386") or "qemu-system-i386")
    w.add_argument("--port", type=int, help="QMP port (VNC on the next); else GUESTQ_PORTBASE")
    w.add_argument("--msbv", help="RDCUMSBV.VXD's probe installed before the next cold start (98 SE and ME)")
    w.add_argument("--device", choices=sorted(stowdm.REAL_DEVICES),
                   help="real StoreJet (2000, XP and 7 x86, EHCI or xHCI) or "
                        "real read-only Bulk-Only storage for msc")
    w.add_argument("--leg", choices=sorted(stowdm.uasburn.LEGS), help="optical writer reading for uasburn")
    w.add_argument("--qemu-bios", help="firmware directory of the writer-enabled emulator")
    w.add_argument("--qemu-source-id", help="source commit of the writer-enabled emulator")
    w.add_argument("--dry-run", action="store_true", help="print the uasburn plan and commands without starting anything")
    w.add_argument("--fail-before", action="store_true", help="check for the shipped driver's CLOSE timeout or blocked sibling during High Speed BLANK")
    w.add_argument("--expect-bytes", type=int, help="expected RdcUsbUasCommandBytes for case uasbig")
    w.add_argument("--uas-bus-kb", type=int, help="set and read back RdcUsbMaxTransferKB on the RDC xHCI controller")
    w.add_argument("--uas-device-bytes", type=int, help="set MaximumTransferLength on the emulated UAS device")
    w.add_argument("--storejet-policy", choices=["stream", "force", "nostream"],
                   help="dual-alt StoreJet on XP with the RDC xHCI package, or force for BOT with "
                        "--device storejet on 2000, XP and 7 x86")
    w.add_argument("--log-e9", action="store_true", help="the image was built to copy its log to port 0xE9 "
                   "(build-msfe.ps1 or build-uasfe.ps1 -LogE9): a missing log fails the checks that read it")
    c = sub.add_parser("check")
    c.add_argument("kind", choices=["nt", "w95", "wdm"])
    c.add_argument("case", help="the case (any word for wdm: result.json names it)")
    c.add_argument("dir")
    c.add_argument("--system", help="system of the recorded run, including 98fe for ser-ports")
    c.add_argument("--ovl-expect", choices=("sync", "any"), help="override the NT run's overlapped expectation")
    c.add_argument("--controller", choices=sorted(NT_CTL), help="the nt run's controller (else result.json's)")
    s = sub.add_parser("selftest")
    s.add_argument("--pkg", default="")
    s.add_argument("--boot", default="")
    s.add_argument("--work", required=True)
    s.add_argument("--windows", default="")
    a = ap.parse_args()
    if getattr(a, "winusb_dword", ""):
        if not getattr(a, "winusb", None):
            print("--winusb-dword is for the WINUSB control mode (--winusb)")
            return 4
        stowdm.winusb_dword_parts(a.winusb_dword)
    if a.cmd == "topology":
        import hubtopo
        return hubtopo.run(sys.modules[__name__], a)
    if a.cmd == "selftest":
        return selftest(a)
    if a.cmd == "wdm":
        return stowdm.cmd_leg(a)
    if a.cmd == "check" and a.kind == "wdm":
        return stowdm.cmd_check(a)
    if a.cmd == "check":
        if not check_case(a.kind, a.case):
            print("unknown case %s" % a.case)
            return 4
        if a.case in USBBOOT:
            usbboot_print(usbboot_observe(a.case, usbboot_texts(os.path.abspath(a.dir))))
            return 0
        # The run's own outcome from its result.json: never taken as a success when it is not there.
        rec, rc = run_record(a.dir)
        t = texts(os.path.abspath(a.dir))
        t["expect"] = rec.get("expect", "keep")
        t["ovl_expect"] = a.ovl_expect or rec.get("ovl_expect", "any")
        t["probe"] = bool(rec.get("probe_image"))
        t["native_b3"] = rec.get("native_b3") is True
        CONTROLLER[0] = a.controller or rec.get("controller") or "xhci"
        WINUSB95[0] = "result" if rec.get("winusb") else None
        system = a.system or (rec.get("system") if rec.get("system") != "w95" else None)
        ev = evaluate(a.kind, a.case, t, system, rc)
        for x in ev["checks"]:
            print("%s  %s" % ("PASS" if x["passed"] else "FAIL", x["what"]))
        for x in ev["not_read"]:
            print("NOT READ  %s: %s" % (x["what"], x["why"]))
        for x in ev["observed"]:
            print("OBSERVED  %s: %s" % (x["what"], x["read"]))
        return 0 if ev["passed"] else 1
    CONTROLLER[0] = getattr(a, "controller", "xhci") or "xhci"
    COMBO_BOOT[0] = bool(a.cmd == "nt" and a.case == "combo" and combo_boot(a.system, CONTROLLER[0]))
    if a.cmd == "w95":
        W95_CONTROL[0] = getattr(a, "control", "none") or "none"
    if a.cmd == "w95":
        WINUSB95[0] = getattr(a, "winusb", None)
        if WINUSB95[0] and (a.case != "msc-stick" or a.controller != "xhci"):
            print("--winusb on Windows 95 is for the case msc-stick on xhci only")
            return 4
    if a.cmd in ("nt", "w95") and a.poll_ms is not None:
        own = (CASES if a.cmd == "nt" else W95).get(a.case, {}).get("status")
        if own is None or not 0 <= a.poll_ms <= 0xFFFFFFFF or hs_expect(a.poll_ms)[1] != hs_expect(own)[1]:
            print("--poll-ms is for hid-status (a number within %d to %d) and hid-status-out (a number outside "
                  "them, at most 4294967295)" % (HS_POLL["MIN"], HS_POLL["MAX"]))
            return 4
        POLL_MS[0] = a.poll_ms
    if a.cmd == "nt" and CASES[a.case].get("status") and a.system != "nt40":
        print("the status cases on NT are for NT 4.0 (--system nt40): POLL.REG is imported by its REGEDIT /S")
        return 4
    if a.cmd == "nt" and CASES[a.case].get("ide_only") and (a.system not in ("nt351", "nt40") or a.controller != "xhci"):
        print("%s requires NT 3.51 or 4.0 and xHCI" % a.case)
        return 4
    if a.cmd == "nt" and CASES[a.case].get("cd") and a.controller != "xhci":
        print("%s requires xHCI" % a.case)
        return 4
    if a.cmd == "nt" and CASES[a.case].get("winusb") and a.system != "nt40":
        print("the WINUSB control cases are for NT 4.0 (--system nt40) only")
        return 4
    if getattr(a, "no_winwdm", False):
        if a.case != "usbboot-xhci":
            print("--no-winwdm is for usbboot-xhci only")
            return 4
        if not a.msbv:
            print("--no-winwdm needs --msbv")
            return 4
    if not a.port:
        a.port = int(os.environ.get("GUESTQ_PORTBASE") or 0) or 47200
    if a.cmd == "w95" and a.case == "msc-r55-order" and (
            a.system != "95osr2" or a.controller != "xhci" or a.control != "none"
            or a.msbv or a.wdm_approximate or a.winusb):
        ap.error("msc-r55-order requires hosted OSR2 on xHCI with the IOS probe package")
    if a.cmd == "w95" and a.case == "msc-r55-release" and (
            a.system != "95osr2" or a.controller != "xhci" or a.control != "none" or a.msbv or a.wdm_approximate):
        ap.error("msc-r55-release requires hosted OSR2 on xHCI with the shipping storage package")
    if a.cmd == "w95" and (a.wdm_approximate or a.control == "copy-only"):
        if a.case != "msc-stick" or a.winusb or a.msbv or a.control not in ("none", "nopull", "copy-only"):
            ap.error("--wdm-approximate and --control copy-only require hosted msc-stick with its storage driver")
    if a.cmd == "w95" and a.case == "ser-ports":
        if not a.system or a.controller != "uhci" or a.control != "none" or a.winusb:
            ap.error("ser-ports requires 95rtm, 95osr2 or 98fe on UHCI with the shipped Ports INF")
    elif a.cmd == "w95" and a.system == "98fe":
        ap.error("98fe in w95 mode is for ser-ports")
    if a.cmd == "w95" and a.seconds is None:
        a.seconds = w95_seconds(a.case, a.controller)
    if a.cmd == "w95" and a.case == "msc-depth1" and (
            a.system != "95osr2" or a.controller != "xhci" or a.control != "none"):
        ap.error("msc-depth1 requires hosted OSR2 on xHCI with CONFIGMG tracing")
    if a.cmd == "w95" and a.case in W95 and W95[a.case]["kind"] in ("msc", "combo") and not a.system:
        print("the storage and combined cases on Windows 95 need --system 95rtm or 95osr2")
        return 4
    if a.cmd == "w95" and w95_needs_system(a.case) and a.system not in W95_SYSTEMS:
        print("the status cases on Windows 95 need --system 95rtm or 95osr2 (the registry file's import differs)")
        return 4
    if a.cmd == "w95" and a.controller != "xhci" and a.case not in W95_ON_OTHERS:
        print("the case %s is read on xhci only on Windows 95 (%s on the others)" % (a.case, ", ".join(W95_ON_OTHERS)))
        return 4
    if a.case == "uas-sj" and (a.controller not in ("xhci", "ehci") or
                                  (a.cmd == "w95" and a.system != "95osr2")):
        print("uas-sj needs xhci or ehci, and 95osr2 on Windows 95")
        return 4
    if a.cmd == "nt" and "autorun" in CASES[a.case] and a.system != "nt40":
        print("the Autorun cases are for NT 4.0: Scsicdrm has no such value")
        return 4
    if a.cmd == "nt" and a.case not in ("msc-boot", "msc-stick", "uas-sj") and not CASES[a.case].get("cd") and \
            CASES[a.case]["kind"] != "ser" and a.system == "nt31":
        print("NT 3.1 applies to msc-boot, msc-stick, uas-sj, the optical and the serial cases")
        return 4
    if getattr(a, "msbv", None):
        if not msbv_allowed(a.case):
            print("--msbv is for the cases %s, not %s" % (", ".join(MSBV_CASES), a.case))
            return 4
        if not os.path.isfile(a.msbv):
            print("no file %s (--msbv)" % a.msbv)
            return 4
        a.msbv = os.path.abspath(a.msbv)
    hashes, missing = check_package(a.pkg, a.cmd, a.case, a.system)
    if missing:
        print("the package %s lacks %s" % (a.pkg, ", ".join(missing)))
        return 4
    if os.path.exists(a.run) and os.listdir(a.run):
        print("the run folder %s is not empty" % a.run)
        return 4
    fl, ntvm, ww = load_windows(a.windows)
    a.leg = a.case
    if a.cmd == "nt":
        rc = make_nt_run(ww, fl, ntvm)(a).go()
    elif a.case in USBBOOT:
        return usbboot_finish(a, usbboot_go(ww, fl, a), hashes)
    else:
        rc = w95_go(ww, fl, a)
    return finish(a.cmd, a, rc, hashes)


if __name__ == "__main__":
    sys.exit(main())
