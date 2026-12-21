#!/usr/bin/env python3
# check-cdcinf.py - the CDC serial INFs' model lines, and which devices they
# bind, read from the descriptors of CDC-ACM ports, of networking devices
# whose control interface is also class 02 (RNDIS 02/02/FF, ECM 02/06, NCM
# 02/0D) or RNDIS's other classes (E0/01/03, EF/04/01), and of a vendor-class
# serial bridge:
#
#   src/class/serial/rdcuser9.inf     98 first edition, SE and ME: rdcuser.sys
#   src/class/serial/rdcuser2.inf     2000 and XP: rdcuser.sys bridge models
#   src/class/inf/rdcucdc.inf         2000 and later: Windows' usbser.sys
#   src/manufacturer/inf/rdcucdcm.inf 2000: composite boards whole
#
#   python -B scripts/check-cdcinf.py               check the INFs
#   python -B scripts/check-cdcinf.py --self-test   check them, then each
#                                                   altered copy, each of
#                                                   which must be caught
#   python -B scripts/check-cdcinf.py --root DIR    check another tree's INFs
#
# Each device's ids are made from its descriptors by the model of
# scripts/check-rndisinf.py (record 0100, sections 2 and 4), its ids_of
# imported, five ways: windows (Windows' own hub and usbccgp.sys, a single
# node of a shape not read in a guest tried both ways, its device class and
# its first interface), xhci and ehci (rdcuxhci.sys and rdcuehci.sys before
# rdc-usb-windows's bus-id change, the base ids), and busids-xhci and
# busids-ehci (with that change, rdc-usb-windows 8ec88e9b9, rdcu_usbid.c:
# on the NT family a whole class-02 device whose configuration read is
# sound and whose first interface descriptor is of class 02 is named by
# it, and rdcuehci.sys gives a composite's USB\COMPOSITE only for one
# configuration). The buses' function split does not depend on the count of
# configurations. rdcuxhci.sys reads physical configuration index 0;
# rdcuehci.sys reads the configuration it enumerated the device in (a
# fixture's ehci_index, index 0 unless rdc-usb-core selected a later vendor
# configuration). A section 98 and ME read (rdcuser9.inf) is held under the
# bus-id change with the NT rules off, which leaves the base ids; the other
# sections with them on. A configuration whose header or descriptor chain is
# not sound gives the base ids before the model is asked; bytes past
# wTotalLength are left out. This branch is merged after rdc-usb-windows's
# change and after record 0100's (design record 0101).
#
# The rules:
#   1. Every class line of a model section is the ACM subclass with a
#      protocol an ACM port uses, USB\Class_02&SubClass_02&Prot_00 to _06
#      and _FE (none, the AT command sets, and commands named by a Command
#      Set descriptor; CDC 1.2, table 5), and each section that has class
#      lines has all eight: no line without a protocol, no protocol FF
#      (RNDIS, and vendors' own), no other subclass, class or composite
#      parent id.
#   2. A networking device is bound by no line of any section, every way
#      and every alternative of a way, but where its fixture records a gap:
#      a device whose device descriptor names ACM (02/02/00) is bound by
#      the Prot_00 line alone under the base ids (and on 98 and ME with the
#      bus-id change), and may be under Windows' unread naming.
#   3. An ACM port is bound by a class line in every section that has class
#      lines, Windows' way (where read) and with the bus-id change on NT,
#      and the base ways as its fixture records.
#   4. A vendor-class bridge or a vendor-protocol port is bound by no class
#      line any way.
#   5. The ids the model gives a set of devices are the ones written down
#      (ID_CASES), so the model itself is held.
#
# Exit 0 when every check passes; 1 otherwise.
#
# Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.

import argparse
import os
import re
import sys

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
INFS = (
    ("src/class/serial/rdcuser9.inf", "RDCUSER"),
    ("src/class/serial/rdcuser2.inf", "RDCUSER"),
    ("src/class/inf/rdcucdc.inf", "ACM"),
    ("src/manufacturer/inf/rdcucdcm.inf", "ACM"),
)
# The model sections that carry the class lines.
CLASS_SECTIONS = (
    ("rdcuser9.inf", "Models"),
    ("rdcucdc.inf", "Models"),
    ("rdcucdc.inf", "Models.NTx86"),
    ("rdcucdc.inf", "Models.NTamd64"),
)
ACM_PROTOCOLS = (0, 1, 2, 3, 4, 5, 6, 0xFE)
ACM_IDS = tuple("USB\\CLASS_02&SUBCLASS_02&PROT_%02X" % p for p in ACM_PROTOCOLS)
SCHEMES = ("windows", "xhci", "ehci", "busids-xhci", "busids-ehci")
PROT00 = "USB\\Class_02&SubClass_02&Prot_00"
# What a section's binding of a device may be, by kind and way, unless its
# fixture says otherwise: "unbound", "id" (by id lines alone), "prot00" (by
# the Prot_00 line alone) or "class" (by other class lines).
BOUND = frozenset(["class", "prot00"])
EXPECT = {
    "net": dict((w, frozenset(["unbound"])) for w in SCHEMES),
    # The base ways name a class-02 board by its device class, so a listed
    # board is bound there by its id line alone.
    "acm": {"windows": BOUND, "xhci": BOUND | {"id"}, "ehci": BOUND | {"id"},
            "busids-xhci": BOUND, "busids-ehci": BOUND},
    "vendor": dict((w, frozenset(["unbound", "id"])) for w in SCHEMES),
}
# The sections 98 and ME read: the bus-id change keeps the base ids there.
NINE_X = frozenset(["rdcuser9.inf"])

def device(cls, sub, proto, vid, pid, rev=0, configs=1):
    return bytes([18, 1, 0x00, 0x02, cls, sub, proto, 64,
                  vid & 0xFF, vid >> 8, pid & 0xFF, pid >> 8,
                  rev & 0xFF, rev >> 8, 1, 2, 3, configs])


def config(*descs, value=1):
    """A configuration of bConfigurationValue `value` (1 or more; distinct
    within a device)."""
    body = b"".join(bytes(d) for d in descs)
    total = 9 + len(body)
    count = len({d[2] for d in descs if d[1] == 4})
    return bytes([9, 2, total & 0xFF, total >> 8, count, value, 0, 0xC0, 0x32]) + body


def iface(num, alt, eps, cls, sub, proto):
    return [9, 4, num, alt, eps, cls, sub, proto, 0]


def iad(first, count, cls, sub, proto):
    return [8, 0x0B, first, count, cls, sub, proto, 0]


# Header, Call Management, ACM and Union: an ACM port's, and RNDIS's too
# (with no ACM capabilities).
ACM_FUNC = ([5, 0x24, 0x00, 0x10, 0x01], [5, 0x24, 0x01, 0, 1],
            [4, 0x24, 0x02, 0x02], [5, 0x24, 0x06, 0, 1])
RNDIS_FUNC = ([5, 0x24, 0x00, 0x10, 0x01], [5, 0x24, 0x01, 0, 1],
              [4, 0x24, 0x02, 0x00], [5, 0x24, 0x06, 0, 1])
ECM_FUNC = ([5, 0x24, 0x00, 0x10, 0x01], [5, 0x24, 0x06, 0, 1],
            [13, 0x24, 0x0F, 3, 0, 0, 0, 0, 0xEA, 0x05, 0, 0, 0])
NCM_FUNC = ([5, 0x24, 0x00, 0x10, 0x01], [5, 0x24, 0x06, 0, 1],
            [13, 0x24, 0x0F, 3, 0, 0, 0, 0, 0xEA, 0x05, 0, 0, 0],
            [6, 0x24, 0x1A, 0x00, 0x01, 0x00])
EP_INT = [7, 5, 0x81, 3, 16, 0, 32]
EP_IN = [7, 5, 0x82, 2, 64, 0, 0]
EP_OUT = [7, 5, 0x02, 2, 64, 0, 0]


def data_iface(num):
    return [iface(num, 0, 2, 0x0A, 0, 0), EP_IN, EP_OUT]


def comm(num, cls, sub, proto, func=ACM_FUNC):
    return [iface(num, 0, 1, cls, sub, proto)] + list(func) + [EP_INT]


def single(cls, sub, proto, func=ACM_FUNC, value=1):
    return config(*(comm(0, cls, sub, proto, func) + data_iface(1)), value=value)


def in_iad(cls, sub, proto, func=ACM_FUNC, value=1):
    return config(iad(0, 2, cls, sub, proto),
                  *(comm(0, cls, sub, proto, func) + data_iface(1)), value=value)


# (name, device descriptor, its configuration or its configurations in
# index order, kind, departures) kind: "net" (rule 2), "acm" (rule 3) or
# "vendor" (rule 4). The last field gives, by way, the bindings a fixture
# may have where they depart from its kind's (EXPECT), and "ehci_index",
# the configuration rdcuehci.sys enumerated it in.
UNBOUND = frozenset(["unbound"])
# A class 02/02/00 device: the Prot_00 line under the base ids; under
# Windows' naming, unread for this shape, by its device class or not.
GAP_0202 = {"windows": frozenset(["unbound", "prot00"]),
            "xhci": frozenset(["prot00"]), "ehci": frozenset(["prot00"])}
# An ACM port the base ids name by its device class 02/00/00.
BASE_UNBOUND = {"xhci": UNBOUND, "ehci": UNBOUND}
FIXTURES = [
    # RNDIS: QEMU hw/usb/dev-network.c's RNDIS configuration, which the
    # Linux Ethernet gadget shares (0525:A4A2, device class 02).
    ("QEMU usb-net, RNDIS", device(0x02, 0, 0, 0x0525, 0xA4A2, configs=2),
     [single(0x02, 0x02, 0xFF, RNDIS_FUNC),
      single(0x02, 0x06, 0x00, ECM_FUNC, value=2)],
     "net", {}),
    ("Linux Ethernet gadget, RNDIS", device(0x02, 0, 0, 0x0525, 0xA4A2, 0x0400),
     single(0x02, 0x02, 0xFF, RNDIS_FUNC), "net", {}),
    ("RNDIS, device class 0, two interfaces", device(0, 0, 0, 0x1234, 0x0010),
     single(0x02, 0x02, 0xFF, RNDIS_FUNC), "net", {}),
    ("RNDIS, association 02/02/FF", device(0xEF, 0x02, 0x01, 0x1234, 0x0011),
     in_iad(0x02, 0x02, 0xFF, RNDIS_FUNC), "net", {}),
    ("phone tethering, association E0/01/03", device(0xEF, 0x02, 0x01, 0x18D1, 0x4EE3),
     in_iad(0xE0, 0x01, 0x03, RNDIS_FUNC), "net", {}),
    ("RNDIS, device class E0/01/03", device(0xE0, 0x01, 0x03, 0x1234, 0x0012),
     single(0xE0, 0x01, 0x03, RNDIS_FUNC), "net", {}),
    ("composite, association EF/04/01", device(0xEF, 0x02, 0x01, 0x1234, 0x0013),
     in_iad(0xEF, 0x04, 0x01, RNDIS_FUNC), "net", {}),
    # A device whose device descriptor names ACM: the base ids name it by
    # that, so the Prot_00 line reaches it there (98 and ME under busids);
    # busids names it by its first interface on NT, with one configuration
    # or two.
    ("RNDIS, device class 02/02/00", device(0x02, 0x02, 0x00, 0x1234, 0x0014),
     single(0x02, 0x02, 0xFF, RNDIS_FUNC), "net", GAP_0202),
    ("RNDIS, device class 02/02/00, two configurations",
     device(0x02, 0x02, 0x00, 0x1234, 0x0018, configs=2),
     [single(0x02, 0x02, 0xFF, RNDIS_FUNC),
      single(0x02, 0x06, 0x00, ECM_FUNC, value=2)],
     "net", GAP_0202),
    # ECM: QEMU's CDC configuration and the Linux gadget's 0525:A4A1.
    ("Linux Ethernet gadget, CDC-ECM", device(0x02, 0, 0, 0x0525, 0xA4A1),
     config(*(comm(0, 0x02, 0x06, 0x00, ECM_FUNC) +
              [iface(1, 0, 0, 0x0A, 0, 0), iface(1, 1, 2, 0x0A, 0, 0),
               EP_IN, EP_OUT])), "net", {}),
    ("composite, ECM association 02/06/00", device(0xEF, 0x02, 0x01, 0x1234, 0x0015),
     in_iad(0x02, 0x06, 0x00, ECM_FUNC), "net", {}),
    # NCM: 02/0D/00, single and in an association.
    ("CDC-NCM, device class 02", device(0x02, 0, 0, 0x1234, 0x0016),
     single(0x02, 0x0D, 0x00, NCM_FUNC), "net", {}),
    ("composite, NCM association 02/0D/00", device(0xEF, 0x02, 0x01, 0x1234, 0x0017),
     in_iad(0x02, 0x0D, 0x00, NCM_FUNC), "net", {}),
    # ACM ports. Arduino Uno's 16U2: device class 02, ACM 02/02/01.
    ("Arduino Uno, CDC-ACM", device(0x02, 0, 0, 0x2341, 0x0043),
     single(0x02, 0x02, 0x01), "acm", {}),
    # STM32 virtual COM port: device class 02/02/00, ACM 02/02/01.
    ("STM32 virtual COM port", device(0x02, 0x02, 0x00, 0x0483, 0x5740),
     single(0x02, 0x02, 0x01), "acm", {}),
    # Pico SDK: an IAD composite, ACM 02/02/00, a vendor reset interface.
    ("Pico SDK serial", device(0xEF, 0x02, 0x01, 0x2E8A, 0x000A),
     config(iad(0, 2, 0x02, 0x02, 0x00),
            *(comm(0, 0x02, 0x02, 0x00) + data_iface(1) +
              [iface(2, 0, 0, 0xFF, 0x00, 0x01)])), "acm", {}),
    # An ACM port of no listed id, device class 02/00/00: rdc's bus names it
    # by its device class, which no class line names.
    ("unlisted ACM port, device class 02", device(0x02, 0, 0, 0x1234, 0x0020),
     single(0x02, 0x02, 0x01), "acm", BASE_UNBOUND),
    ("unlisted ACM port, device class 02, two configurations",
     device(0x02, 0, 0, 0x1234, 0x0021, configs=2),
     [single(0x02, 0x02, 0x01), single(0x02, 0x02, 0x01, value=2)], "acm", BASE_UNBOUND),
    # An ACM pair in a device of class 0 with two configurations: the
    # buses split it whatever the count; Windows does not (unread whole).
    ("unlisted ACM pair, device class 0, two configurations",
     device(0, 0, 0, 0x1234, 0x0022, configs=2),
     [single(0x02, 0x02, 0x01), single(0x02, 0x02, 0x01, value=2)], "acm", {}),
    # An ACM pair at interfaces 32 and 33 in a device of class 0: the buses'
    # split refuses it. With one configuration rdcuehci.sys names it
    # composite either way; with two, the bus-id change names it by its
    # first interface there on NT; rdcuxhci.sys gives 00/00/00.
    ("ACM pair split refused (interface 32), one configuration",
     device(0, 0, 0, 0x1234, 0x0023),
     config(*(comm(32, 0x02, 0x02, 0x01) + data_iface(33))), "acm",
     {"xhci": UNBOUND, "ehci": UNBOUND, "busids-xhci": UNBOUND,
      "busids-ehci": UNBOUND}),
    ("ACM pair split refused (interface 32), two configurations",
     device(0, 0, 0, 0x1234, 0x0024, configs=2),
     [config(*(comm(32, 0x02, 0x02, 0x01) + data_iface(33))),
      config(*(comm(32, 0x02, 0x02, 0x01) + data_iface(33)), value=2)], "acm",
     {"xhci": UNBOUND, "ehci": UNBOUND, "busids-xhci": UNBOUND}),
    # ECM at index 0 and a vendor configuration (first interface FF) that
    # rdc-usb-core selected and rdcuehci.sys enumerated it in.
    ("ECM at index 0, vendor configuration enumerated on EHCI",
     device(0x02, 0, 0, 0x1234, 0x0025, configs=2),
     [single(0x02, 0x06, 0x00, ECM_FUNC),
      config(iface(0, 0, 2, 0xFF, 0x00, 0x00), EP_IN, EP_OUT, value=2)], "net",
     {"ehci_index": 1}),
    # A vendor-class bridge (CP210x-style: one FF/00/00 interface).
    ("CP210x-style bridge", device(0, 0, 0, 0x10C4, 0xEA60),
     config(iface(0, 0, 2, 0xFF, 0x00, 0x00), EP_IN, EP_OUT), "vendor", {}),
    # A CH340-style bridge, device class FF.
    ("CH340-style bridge", device(0xFF, 0, 0, 0x1A86, 0x7523),
     config(iface(0, 0, 3, 0xFF, 0x01, 0x02), EP_IN, EP_OUT, EP_INT),
     "vendor", {}),
]
# Unlisted ACM ports of every protocol the INFs name, in an association
# (TinyUSB's shape), and in a device of class 0 with two interfaces; FE's
# with its Command Set functional descriptor (WMC 1.1, 8.1.2.2: 22 bytes,
# subtype 16h, iCommandSet, bcdVersion and a 16-byte UUID).
CMD_SET = [22, 0x24, 0x16, 0, 0x00, 0x01] + [0x5A] * 16
for _p in ACM_PROTOCOLS:
    _func = ACM_FUNC + (CMD_SET,) if _p == 0xFE else ACM_FUNC
    FIXTURES.append(("unlisted ACM port in an association, protocol %02X" % _p,
                     device(0xEF, 0x02, 0x01, 0xCAFE, 0x4000 + _p),
                     in_iad(0x02, 0x02, _p, _func), "acm", {}))
    FIXTURES.append(("unlisted ACM port, device class 0, protocol %02X" % _p,
                     device(0, 0, 0, 0xCAFE, 0x4100 + _p),
                     single(0x02, 0x02, _p, _func), "acm", {}))
# An ACM port of a vendor's protocol, FF (the Nokia 6120 classic's PC Suite
# channel, 0421:002F, by a single function's shape): no class line names
# it, as no class line can tell it from legacy RNDIS; it is reached by hand.
FIXTURES.append(("vendor-protocol ACM port, protocol FF",
                 device(0, 0, 0, 0x0421, 0x002F),
                 single(0x02, 0x02, 0xFF, ([5, 0x24, 0x00, 0x10, 0x01],
                                           [5, 0x24, 0x06, 0, 1])),
                 "vendor", {}))

# Devices held for their ids alone (rule 5).
EXTRA_DEVICES = {
    # Device class 02, one configuration, whose first interface descriptor
    # in wire order is the data interface 1: Windows takes that one, busids
    # keeps the base ids.
    "data interface first, device class 02": (
        device(0x02, 0, 0, 0x1234, 0x0030),
        config(*(data_iface(1) + comm(0, 0x02, 0x02, 0x01)))),
    # A whole device that is not CDC: class FF with one configuration.
    "vendor device, device class FF": (
        device(0xFF, 0x00, 0x00, 0x1234, 0x0031),
        config(iface(0, 0, 2, 0xFF, 0x01, 0x02), EP_IN, EP_OUT)),
    # Device class 02 whose configuration is not sound for the NT naming:
    # an interface numbered 32, and a bNumInterfaces that says 3.
    "interface 32, device class 02": (
        device(0x02, 0, 0, 0x1234, 0x0032),
        config(*(comm(32, 0x02, 0x02, 0x01) + data_iface(33)))),
    "bNumInterfaces 3, device class 02": (
        device(0x02, 0, 0, 0x1234, 0x0033),
        bytes(bytearray(config(*(comm(0, 0x02, 0x02, 0x01) + data_iface(1))))[:4]) +
        bytes([3]) + config(*(comm(0, 0x02, 0x02, 0x01) + data_iface(1)))[5:]),
    # Device class 02 whose interface 0 has two alternate-0 descriptors.
    "duplicate alternate 0, device class 02": (
        device(0x02, 0, 0, 0x1234, 0x0035),
        config(*(comm(0, 0x02, 0x02, 0x01) + [iface(0, 0, 0, 0x02, 0x02, 0x01)] +
                 data_iface(1)))),
    # Device class 02 whose first interface is a vendor one (FF), as a
    # vendor configuration run in place of ECM is presented.
    "vendor interface first, device class 02": (
        device(0x02, 0, 0, 0x1234, 0x0036),
        config(iface(0, 0, 2, 0xFF, 0x00, 0x00), EP_IN, EP_OUT)),
    # Configurations that are not sound: a header of type 3, a chain whose
    # last descriptor runs past wTotalLength, and a sound one followed by
    # bytes past wTotalLength (left out).
    "configuration header of type 3, device class 02": (
        device(0x02, 0, 0, 0x1234, 0x0037),
        bytes([9, 3]) + single(0x02, 0x02, 0x01)[2:]),
    "chain past wTotalLength, device class 02": (
        device(0x02, 0, 0, 0x1234, 0x0038),
        bytes([9, 2, 0x13, 0, 1, 1, 0, 0xC0, 0x32]) +
        bytes(iface(0, 0, 1, 0x02, 0x02, 0x01)) + bytes([7, 5, 0x81])),
    "bytes past wTotalLength, device class 02": (
        device(0x02, 0, 0, 0x1234, 0x0039),
        single(0x02, 0x02, 0x01) + bytes([0, 0, 0])),
    # Device class 02/02/00 whose configuration holds a 7-byte association
    # (a length that fits the chain; RdcuUsbIdCdc reads only interface
    # descriptors) before its first interface, RNDIS's 02/02/FF.
    "7-byte association, RNDIS first, device class 02/02/00": (
        device(0x02, 0x02, 0x00, 0x1234, 0x003A),
        config([7, 0x0B, 0, 2, 0xE0, 0x01, 0x03],
               *(comm(0, 0x02, 0x02, 0xFF, RNDIS_FUNC) + data_iface(1)))),
    # Device class 02 with no configuration counted.
    "no configuration counted, device class 02": (
        device(0x02, 0, 0, 0x1234, 0x0034, configs=0),
        config(*(comm(0, 0x02, 0x02, 0x01) + data_iface(1)))),
}
# (device, way, the NT family, the first compatible id the model gives it)
ID_CASES = (
    ("unlisted ACM port, device class 02", "busids-xhci", True, "USB\\Class_02&SubClass_02&Prot_01"),
    ("unlisted ACM port, device class 02", "busids-ehci", True, "USB\\Class_02&SubClass_02&Prot_01"),
    ("unlisted ACM port, device class 02", "busids-xhci", False, "USB\\Class_02&SubClass_00&Prot_00"),
    ("unlisted ACM port, device class 02", "xhci", True, "USB\\Class_02&SubClass_00&Prot_00"),
    ("unlisted ACM port, device class 02, two configurations", "busids-xhci", True,
     "USB\\Class_02&SubClass_02&Prot_01"),
    ("unlisted ACM port, device class 02, two configurations", "busids-ehci", False,
     "USB\\Class_02&SubClass_00&Prot_00"),
    ("RNDIS, device class 02/02/00", "busids-xhci", True, "USB\\Class_02&SubClass_02&Prot_FF"),
    ("RNDIS, device class 02/02/00", "busids-ehci", False, "USB\\Class_02&SubClass_02&Prot_00"),
    ("RNDIS, device class 02/02/00, two configurations", "busids-ehci", True,
     "USB\\Class_02&SubClass_02&Prot_FF"),
    ("QEMU usb-net, RNDIS", "windows", True, "USB\\Class_02&SubClass_02&Prot_FF"),
    ("QEMU usb-net, RNDIS", "busids-xhci", True, "USB\\Class_02&SubClass_02&Prot_FF"),
    ("QEMU usb-net, RNDIS", "busids-xhci", False, "USB\\Class_02&SubClass_00&Prot_00"),
    ("data interface first, device class 02", "busids-xhci", True, "USB\\Class_02&SubClass_00&Prot_00"),
    ("duplicate alternate 0, device class 02", "busids-xhci", True, "USB\\Class_02&SubClass_00&Prot_00"),
    ("vendor interface first, device class 02", "busids-xhci", True, "USB\\Class_02&SubClass_00&Prot_00"),
    ("interface 32, device class 02", "busids-xhci", True, "USB\\Class_02&SubClass_00&Prot_00"),
    ("bNumInterfaces 3, device class 02", "busids-xhci", True, "USB\\Class_02&SubClass_00&Prot_00"),
    ("no configuration counted, device class 02", "busids-xhci", True,
     "USB\\Class_02&SubClass_00&Prot_00"),
    ("vendor device, device class FF", "busids-xhci", True, "USB\\Class_FF&SubClass_00&Prot_00"),
    ("CH340-style bridge", "busids-ehci", True, "USB\\Class_FF&SubClass_00&Prot_00"),
    ("RNDIS, device class E0/01/03", "busids-xhci", True, "USB\\Class_E0&SubClass_01&Prot_03"),
    ("unlisted ACM pair, device class 0, two configurations", "busids-ehci", True,
     "USB\\Class_02&SubClass_02&Prot_01"),
    ("unlisted ACM pair, device class 0, two configurations", "xhci", True,
     "USB\\Class_02&SubClass_02&Prot_01"),
    ("ACM pair split refused (interface 32), one configuration", "ehci", True,
     "USB\\DevClass_00&SubClass_00&Prot_00"),
    ("ACM pair split refused (interface 32), one configuration", "busids-ehci", True,
     "USB\\DevClass_00&SubClass_00&Prot_00"),
    ("ACM pair split refused (interface 32), two configurations", "busids-ehci", True,
     "USB\\Class_02&SubClass_02&Prot_01"),
    ("ACM pair split refused (interface 32), two configurations", "busids-ehci", False,
     "USB\\DevClass_00&SubClass_00&Prot_00"),
    ("ACM pair split refused (interface 32), two configurations", "busids-xhci", True,
     "USB\\Class_00&SubClass_00&Prot_00"),
    ("ECM at index 0, vendor configuration enumerated on EHCI", "busids-ehci", True,
     "USB\\Class_02&SubClass_00&Prot_00"),
    ("ECM at index 0, vendor configuration enumerated on EHCI", "busids-xhci", True,
     "USB\\Class_02&SubClass_06&Prot_00"),
    ("configuration header of type 3, device class 02", "busids-xhci", True,
     "USB\\Class_02&SubClass_00&Prot_00"),
    ("chain past wTotalLength, device class 02", "busids-xhci", True,
     "USB\\Class_02&SubClass_00&Prot_00"),
    ("7-byte association, RNDIS first, device class 02/02/00", "busids-xhci", True,
     "USB\\Class_02&SubClass_02&Prot_FF"),
    ("7-byte association, RNDIS first, device class 02/02/00", "busids-ehci", False,
     "USB\\Class_02&SubClass_02&Prot_00"),
    ("7-byte association, RNDIS first, device class 02/02/00", "busids-ehci", True,
     "USB\\Class_02&SubClass_02&Prot_FF"),
    ("7-byte association, RNDIS first, device class 02/02/00", "busids-xhci", False,
     "USB\\Class_02&SubClass_02&Prot_00"),
    ("bytes past wTotalLength, device class 02", "busids-xhci", True,
     "USB\\Class_02&SubClass_02&Prot_01"),
)

# (device, way, the NT family, the exact nodes the model gives it, each
# "kind | hardware ids | compatible ids"): both buses split an ACM pair in a
# class-0 device of two configurations into functions under a composite
# parent; a pair their split refuses (interfaces 32 and 33) is one node,
# named whole without &MI_.
NODE_CASES = (
    ('unlisted ACM pair, device class 0, two configurations', 'busids-ehci', True, (
        'parent | USB\\RDCUEHCI_COMPOSITE&VID_1234&PID_0022&REV_0000;USB\\RDCUEHCI_COMPOSITE&VID_1234&PID_0022;USB\\RDCUEHCI_COMPOSITE | ',
        'function | USB\\VID_1234&PID_0022&REV_0000&MI_00;USB\\VID_1234&PID_0022&MI_00 | USB\\Class_02&SubClass_02&Prot_01;USB\\Class_02&SubClass_02;USB\\Class_02',
        'function | USB\\VID_1234&PID_0022&REV_0000&MI_01;USB\\VID_1234&PID_0022&MI_01 | USB\\Class_0A&SubClass_00&Prot_00;USB\\Class_0A&SubClass_00;USB\\Class_0A',
    )),
    ('unlisted ACM pair, device class 0, two configurations', 'busids-xhci', True, (
        'parent | USB\\RDCUXHCI_COMPOSITE&VID_1234&PID_0022&REV_0000;USB\\RDCUXHCI_COMPOSITE&VID_1234&PID_0022;USB\\RDCUXHCI_COMPOSITE | ',
        'function | USB\\VID_1234&PID_0022&REV_0000&MI_00;USB\\VID_1234&PID_0022&MI_00 | USB\\Class_02&SubClass_02&Prot_01;USB\\Class_02&SubClass_02;USB\\Class_02',
        'function | USB\\VID_1234&PID_0022&REV_0000&MI_01;USB\\VID_1234&PID_0022&MI_01 | USB\\Class_0A&SubClass_00&Prot_00;USB\\Class_0A&SubClass_00;USB\\Class_0A',
    )),
    ('ACM pair split refused (interface 32), one configuration', 'busids-ehci', True, (
        'device | USB\\VID_1234&PID_0023&REV_0000;USB\\VID_1234&PID_0023 | USB\\DevClass_00&SubClass_00&Prot_00;USB\\DevClass_00&SubClass_00;USB\\DevClass_00;USB\\COMPOSITE',
    )),
    ('ACM pair split refused (interface 32), one configuration', 'busids-xhci', True, (
        'device | USB\\VID_1234&PID_0023&REV_0000;USB\\VID_1234&PID_0023 | USB\\Class_00&SubClass_00&Prot_00;USB\\Class_00&SubClass_00;USB\\Class_00',
    )),
    ('ACM pair split refused (interface 32), two configurations', 'busids-ehci', True, (
        'device | USB\\VID_1234&PID_0024&REV_0000;USB\\VID_1234&PID_0024 | USB\\Class_02&SubClass_02&Prot_01;USB\\Class_02&SubClass_02;USB\\Class_02',
    )),
    ('ACM pair split refused (interface 32), two configurations', 'busids-ehci', False, (
        'device | USB\\VID_1234&PID_0024&REV_0000;USB\\VID_1234&PID_0024 | USB\\DevClass_00&SubClass_00&Prot_00;USB\\DevClass_00&SubClass_00;USB\\DevClass_00;USB\\COMPOSITE',
    )),
    ('ACM pair split refused (interface 32), two configurations', 'busids-xhci', True, (
        'device | USB\\VID_1234&PID_0024&REV_0000;USB\\VID_1234&PID_0024 | USB\\Class_00&SubClass_00&Prot_00;USB\\Class_00&SubClass_00;USB\\Class_00',
    )),
)


def load_model():
    """check-rndisinf.py, record 0100's model of the buses, beside this one."""
    import importlib.util
    path = os.path.join(os.path.dirname(os.path.abspath(__file__)),
                        "check-rndisinf.py")
    spec = importlib.util.spec_from_file_location("rdcu_rndisinf", path)
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


R = load_model()


def sound(cfg):
    """The configuration up to wTotalLength if its header and chain are
    sound (as rdcu_usbid.c reads them), else None."""
    if len(cfg) < 9 or cfg[0] < 9 or cfg[1] != 2:
        return None
    total = cfg[2] | (cfg[3] << 8)
    if total > len(cfg) or cfg[0] > total:
        return None
    at = cfg[0]
    while at < total:
        n = cfg[at]
        if total - at < 2 or n < 2 or n > total - at or \
                (cfg[at + 1] == 4 and n < 9) or (cfg[at + 1] == 0x0B and n < 8):
            return None
        at += n
    return bytes(cfg[:total])


def bus_nodes(dev, cfgs, scheme, nt=True, ehci_index=0):
    """The model's nodes (a list, or {"unread": [nodes, nodes]}); for the rdc
    buses, the base ids for a configuration read that is not sound. Windows'
    way is asked as it is: no fixture of it has a configuration not sound."""
    if scheme != "windows" and dev[4] == 0x02:
        # A class-02 device is never split: whole, named as RdcuUsbIdCdc
        # (cdc_triple, shared with check-rndisinf.py) says with the bus-id
        # change, else by its device class.
        at = ehci_index if scheme.endswith("ehci") else 0
        cdc = R.cdc_triple(nt, dev, cfgs[at]) if scheme.startswith("busids") else None
        return R.whole(dev, cdc if cdc is not None else tuple(dev[4:7]))
    if scheme != "windows":
        at = ehci_index if scheme.endswith("ehci") else 0
        cfg = sound(cfgs[at])
        if cfg is None:
            dev_c = tuple(dev[4:7])
            return R.whole(dev, dev_c if dev_c[0] else (0, 0, 0))
        cfgs = list(cfgs)
        cfgs[at] = cfg
    return R.ids_of(dev, cfgs, scheme, nt, ehci_index)


def first_compat(nodes):
    for node in nodes:
        compat = R.parse(node)[2]
        if compat:
            return compat[0]
    return None


def sections_of(text):
    """{section name: [its lines, comments and blanks left out]}."""
    sections = {}
    current = None
    for raw in text.split("\r\n"):
        line = raw.split(";", 1)[0].strip()
        if not line:
            continue
        m = re.fullmatch(r"\[([^\]]+)\]", line)
        if m:
            current = m.group(1)
            sections.setdefault(current, [])
            continue
        if current is not None:
            sections[current].append(line)
    return sections


def model_sections(sections):
    """The model sections [Manufacturer] names: {name: [upper-case ids]}."""
    out = {}
    for line in sections.get("Manufacturer", []):
        parts = [p.strip() for p in line.split("=", 1)[-1].split(",")]
        base = parts[0]
        for name in [base] + ["%s.%s" % (base, d) for d in parts[1:]]:
            ids = []
            for model in sections.get(name, []):
                fields = [f.strip() for f in model.split("=", 1)[-1].split(",")]
                ids.extend(f.upper() for f in fields[1:] if f)
            out[name] = ids
    return out


def is_class_id(i):
    return i.startswith("USB\\CLASS_") or i.startswith("USB\\DEVCLASS_") or \
        i == "USB\\COMPOSITE"


def check_texts(texts):
    """texts: {file name: bytes}. Returns (checks made, failures)."""
    checks = [0]
    fails = []

    def want(condition, message):
        checks[0] += 1
        if not condition:
            fails.append(message)

    models = {}
    for name, data in sorted(texts.items()):
        try:
            text = data.decode("ascii")
        except UnicodeDecodeError:
            want(False, "%s: the text is ASCII" % name)
            continue
        want("\n" not in text.replace("\r\n", "") and
             "\r" not in text.replace("\r\n", ""),
             "%s: CRLF line ends" % name)
        for sec, ids in model_sections(sections_of(text)).items():
            models[(name, sec)] = ids

    # Rule 1.
    for key in CLASS_SECTIONS:
        want(key in models, "%s: [%s] is a model section" % key)
    for (name, sec), ids in sorted(models.items()):
        cls = [i for i in ids if is_class_id(i)]
        for i in cls:
            want(i in ACM_IDS, "%s [%s]: %s is not an ACM class id with a "
                 "protocol an ACM port uses (00 to 06)" % (name, sec, i))
        for i in ACM_IDS:
            if (name, sec) in CLASS_SECTIONS:
                want(cls.count(i) == 1, "%s [%s]: %s listed once"
                     % (name, sec, i))
        if (name, sec) not in CLASS_SECTIONS:
            want(not cls, "%s [%s]: no class line where none is held"
                 % (name, sec))

    # Rules 2 to 4.
    for fname, dev, cfg, kind, special in FIXTURES:
        cfgs = cfg if isinstance(cfg, list) else [cfg]
        ehci_index = special.get("ehci_index", 0)
        for scheme in SCHEMES:
            for (name, sec), ids in sorted(models.items()):
                nt = name not in NINE_X
                way = scheme
                if scheme.startswith("busids") and not nt:
                    way = scheme.split("-", 1)[1]   # the base ids stay
                allowed = special.get(way, EXPECT[kind][way])
                got = bus_nodes(dev, cfgs, scheme, nt, ehci_index)
                unread = isinstance(got, dict)
                listed = set(ids)
                held = (name, sec) in CLASS_SECTIONS
                where = "%s [%s]" % (name, sec)
                for nodes in R.variants(got):
                    hits = [i for node in nodes for part in R.parse(node)[1:]
                            for i in part if i.upper() in listed]
                    class_hits = [i for i in hits if is_class_id(i.upper())]
                    if not hits:
                        outcome = "unbound"
                    elif class_hits == [PROT00] and hits == class_hits:
                        outcome = "prot00"
                    elif class_hits:
                        outcome = "class"
                    else:
                        outcome = "id"
                    label = "%s ids%s%s" % (scheme, " (98)" if way != scheme else "",
                                            " (unread)" if unread else "")
                    if kind == "vendor":
                        want(not class_hits, "%s binds %s by a class line "
                             "under %s: %s" % (where, fname, label, class_hits))
                    elif kind == "net" and not held:
                        want(not hits, "%s binds %s under %s by %s"
                             % (where, fname, label, hits))
                    elif kind == "acm" and (not held or unread):
                        continue
                    else:
                        want(outcome in allowed, "%s: %s under %s is %s (by "
                             "%s), not %s" % (where, fname, label, outcome,
                                              hits, "/".join(sorted(allowed))))

    # Rule 5.
    byname = dict((f[0], f) for f in FIXTURES)
    for fname, scheme, nt, want_id in ID_CASES:
        if fname in byname:
            dev, cfg, special = byname[fname][1], byname[fname][2], byname[fname][4]
        else:
            (dev, cfg), special = EXTRA_DEVICES[fname], {}
        cfgs = cfg if isinstance(cfg, list) else [cfg]
        got = bus_nodes(dev, cfgs, scheme, nt, special.get("ehci_index", 0))
        have = None if isinstance(got, dict) else first_compat(got)
        want(have == want_id, "the model names %s under %s ids%s %s, not %s"
             % (fname, scheme, "" if nt else " (98)", have, want_id))
    # Rule 6: the exact nodes of the devices whose class ids alone do not
    # tell a split from a whole device.
    for fname, scheme, nt, nodes_want in NODE_CASES:
        dev, cfg, special = byname[fname][1], byname[fname][2], byname[fname][4]
        cfgs = cfg if isinstance(cfg, list) else [cfg]
        got = bus_nodes(dev, cfgs, scheme, nt, special.get("ehci_index", 0))
        want(got == list(nodes_want), "the model gives %s under %s ids%s the "
             "nodes %s, not %s" % (fname, scheme, "" if nt else " (98)", got,
                                   list(nodes_want)))
    return checks[0], fails


def read_tree(root):
    texts = {}
    for rel, _ in INFS:
        with open(os.path.join(root, rel), "rb") as handle:
            texts[os.path.basename(rel)] = handle.read()
    return texts


def add_line(name, section, line):
    def mutate(texts):
        head = ("[%s]\r\n" % section).encode("ascii")
        if head not in texts[name]:
            raise ValueError("no [%s] in %s" % (section, name))
        out = dict(texts)
        out[name] = texts[name].replace(head, head + line.encode("ascii") +
                                        b"\r\n", 1)
        return out
    return mutate


def replace(name, old, new):
    def mutate(texts):
        if texts[name].count(old.encode("ascii")) != 1:
            raise ValueError("%r not found once in %s" % (old, name))
        out = dict(texts)
        out[name] = texts[name].replace(old.encode("ascii"),
                                        new.encode("ascii"), 1)
        return out
    return mutate


def drop_line(name, section, ident):
    def mutate(texts):
        text = texts[name].decode("ascii")
        head = "[%s]\r\n" % section
        if head not in text:
            raise ValueError("no [%s] in %s" % (section, name))
        at = text.index(head) + len(head)
        end = text.find("\r\n[", at)
        end = len(text) if end < 0 else end
        lines = text[at:end].split("\r\n")
        hit = [l for l in lines if l.endswith("," + ident)]
        if len(hit) != 1:
            raise ValueError("%s not found once in [%s]" % (ident, section))
        lines.remove(hit[0])
        out = dict(texts)
        out[name] = (text[:at] + "\r\n".join(lines) + text[end:]).encode("ascii")
        return out
    return mutate


S9 = "%Generic%=RDCUSER,"
SN = "%Generic%=ACM,"
ACM_LINE = "USB\\Class_02&SubClass_02&Prot_%02X"
# (name, the change, a text the failures must include: caught for its reason)
MUTANTS = (
    ("98: the line without a protocol", add_line(
        "rdcuser9.inf", "Models", S9 + "USB\\Class_02&SubClass_02"),
     "rdcuser9.inf [Models]: RNDIS, device class 0, two interfaces under"
     " busids-xhci ids (98) is class"),
    ("2000: the line without a protocol", add_line(
        "rdcucdc.inf", "Models", SN + "USB\\Class_02&SubClass_02"),
     "rdcucdc.inf [Models]: QEMU usb-net, RNDIS under busids-xhci ids is class"),
    ("XP x64: protocol FF", add_line(
        "rdcucdc.inf", "Models.NTamd64", SN + "USB\\Class_02&SubClass_02&Prot_FF"),
     "rdcucdc.inf [Models.NTamd64]: QEMU usb-net, RNDIS under busids-xhci"
     " ids is class"),
    ("XP: class 02 alone", add_line(
        "rdcucdc.inf", "Models.NTx86", SN + "USB\\Class_02"),
     "rdcucdc.inf [Models.NTx86]: QEMU usb-net, RNDIS under busids-xhci"
     " ids is class"),
    ("98: ECM", add_line(
        "rdcuser9.inf", "Models", S9 + "USB\\Class_02&SubClass_06&Prot_00"),
     "rdcuser9.inf [Models]: composite, ECM association 02/06/00 under"
     " busids-xhci ids (98) is class"),
    ("2000: NCM", add_line(
        "rdcucdc.inf", "Models", SN + "USB\\Class_02&SubClass_0D&Prot_00"),
     "rdcucdc.inf [Models]: CDC-NCM, device class 02 under busids-xhci ids"
     " is class"),
    ("XP: E0/01/03", add_line(
        "rdcucdc.inf", "Models.NTx86", SN + "USB\\Class_E0&SubClass_01&Prot_03"),
     "rdcucdc.inf [Models.NTx86]: phone tethering, association E0/01/03"
     " under busids-xhci ids is class"),
    ("98: the composite parent", add_line(
        "rdcuser9.inf", "Models", S9 + "USB\\COMPOSITE"),
     "rdcuser9.inf [Models]: ACM pair split refused (interface 32), one"
     " configuration under busids-ehci ids (98) is class"),
    ("98: the vendor class", add_line(
        "rdcuser9.inf", "Models", S9 + "USB\\Class_FF"),
     "rdcuser9.inf [Models] binds CP210x-style bridge by a class line"),
    ("2000 manual INF: a class line", add_line(
        "rdcuser2.inf", "Models", "%Manual%=RDCUSER," + ACM_LINE % 1),
     "rdcuser2.inf [Models]: no class line where none is held"),
    ("2000 composites: RNDIS by id", add_line(
        "rdcucdcm.inf", "Models", "%PicoWhole%=ACM,USB\\VID_0525&PID_A4A2"),
     "rdcucdcm.inf [Models] binds QEMU usb-net, RNDIS under windows ids"),
    ("98: protocol 00 gone", replace(
        "rdcuser9.inf", S9 + ACM_LINE % 0 + "\r\n", ""),
     "rdcuser9.inf [Models]: RNDIS, device class 02/02/00 under"
     " busids-xhci ids (98) is unbound"),
    ("x64: protocol 01 gone", drop_line(
        "rdcucdc.inf", "Models.NTamd64", ACM_LINE % 1),
     "rdcucdc.inf [Models.NTamd64]: Arduino Uno, CDC-ACM under busids-xhci"
     " ids is id"),
    ("98: protocol 06 gone", replace(
        "rdcuser9.inf", S9 + ACM_LINE % 6 + "\r\n", ""),
     "rdcuser9.inf [Models]: USB\\CLASS_02&SUBCLASS_02&PROT_06 listed once"),
    ("2000: protocol FE gone", drop_line(
        "rdcucdc.inf", "Models", ACM_LINE % 0xFE),
     "rdcucdc.inf [Models]: unlisted ACM port in an association, protocol"
     " FE under busids-xhci ids is unbound"),
    ("XP: protocol 01 gone", drop_line(
        "rdcucdc.inf", "Models.NTx86", ACM_LINE % 1),
     "rdcucdc.inf [Models.NTx86]: Arduino Uno, CDC-ACM under busids-xhci"
     " ids is id"),
    ("XP: a device class line 02/00/00", add_line(
        "rdcucdc.inf", "Models.NTx86", SN + "USB\\Class_02&SubClass_00&Prot_00"),
     "rdcucdc.inf [Models.NTx86]: ECM at index 0, vendor configuration"
     " enumerated on EHCI under busids-ehci ids is class"),
    ("98: the vendor protocol by class", add_line(
        "rdcuser9.inf", "Models", S9 + "USB\\Class_02&SubClass_02&Prot_FF"),
     "rdcuser9.inf [Models] binds vendor-protocol ACM port, protocol FF by"
     " a class line under windows ids"),
    ("2000: Uno's id gone", replace(
        "rdcucdc.inf", "[Models]\r\n%Uno%=ACM,USB\\VID_2341&PID_0043\r\n", "[Models]\r\n"),
     "rdcucdc.inf [Models]: Arduino Uno, CDC-ACM under xhci ids is unbound"),
    ("LF line end", replace("rdcuser9.inf", "[Strings]\r\n", "[Strings]\n"),
     "rdcuser9.inf: CRLF line ends"),
    ("CR line end", replace("rdcucdc.inf", "[Strings]\r\n", "[Strings]\r"),
     "rdcucdc.inf: CRLF line ends"),
)


def main(argv):
    parser = argparse.ArgumentParser(
        description="Check the CDC serial INFs' model lines and what they bind.")
    parser.add_argument("--root", default=ROOT, help="the tree to read")
    parser.add_argument("--self-test", action="store_true",
                        help="also check altered copies, each of which must "
                             "be caught")
    args = parser.parse_args(argv)

    try:
        texts = read_tree(os.path.normpath(args.root))
    except OSError as error:
        print("FAIL: cannot read an INF: %s" % error)
        return 1
    checks, fails = check_texts(texts)
    for failure in fails:
        print("FAIL: " + failure)
    if not args.self_test:
        if fails:
            print("check-cdcinf: %d checks, %d failures" % (checks, len(fails)))
            return 1
        print("OK: check-cdcinf: %d INFs, %d checks, %d devices, no failures"
              % (len(texts), checks, len(FIXTURES)))
        return 0

    bad = 1 if fails else 0
    caught = 0
    for name, mutate, reason in MUTANTS:
        try:
            altered = mutate(texts)
        except ValueError as error:
            print("FAIL: altered copy %r could not be made: %s" % (name, error))
            bad += 1
            continue
        found = check_texts(altered)[1]
        if any(reason in f for f in found):
            caught += 1
        elif found:
            print("FAIL: altered copy %r caught, but not by %r: %s"
                  % (name, reason, found[0]))
            bad += 1
        else:
            print("FAIL: altered copy %r passed the check" % name)
            bad += 1
    if bad:
        print("FAIL: check-cdcinf self-test: %d checks on the INFs, %d "
              "failures; %d of %d altered copies caught"
              % (checks, len(fails), caught, len(MUTANTS)))
        return 1
    print("OK: check-cdcinf self-test: %d checks on the INFs, no failures; "
          "%d of %d altered copies caught" % (checks, caught, len(MUTANTS)))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
