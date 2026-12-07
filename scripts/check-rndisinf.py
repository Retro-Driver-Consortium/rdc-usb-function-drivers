#!/usr/bin/env python3
# check-rndisinf.py - the RNDIS INF, src/class/inf/rdcurnds.inf: its model
# lines and install sections, and which device nodes the lines bind, made
# from the descriptors of RNDIS devices and of CDC-ACM and CDC-ECM devices
# that must stay unbound (design record 0100, roadmap task 11.2).
#
#   python -B scripts/check-rndisinf.py                 check the INF
#   python -B scripts/check-rndisinf.py --self-test     check it, then each
#                                                       altered copy of the INF,
#                                                       of the devices and of
#                                                       the id formatter, each
#                                                       of which must be caught
#                                                       for its reason
#   python -B scripts/check-rndisinf.py --inf FILE      check another copy
#   python -B scripts/check-rndisinf.py --write-fixtures DIR
#                                                       write each device as
#                                                       JSON and stop
#
# Each device is a device descriptor and its configurations in index order.
# Windows and rdcuxhci.sys read physical configuration index 0; rdcuehci.sys
# reads the configuration its PDO was enumerated in (EHCI_INDEX, index 0
# unless rdc-usb-core selected a later vendor configuration). Its nodes and
# ids are made five ways (record 0100, sections 2 and 4):
#
#   windows      Windows' own hub and usbccgp.sys, default enumeration only:
#                no CDC or WMCDC grouping by union descriptors and no vendor
#                callback (those paths are not modelled). A device with one
#                configuration, bNumInterfaces above 1 and the device class 0
#                or EF/02/01 is a composite parent (USB\DevClass_ ids and
#                USB\COMPOSITE) with a function per association, else per
#                interface. A single node is named by its interface for the
#                device class 0 with one interface (Microsoft's documented
#                rule), and by its first interface for the one shape read in
#                a guest, device class 02/00/00 with a first interface
#                02/02/FF (Windows 2000 and XP, QEMU's usb-net,
#                docs/testing/inf-packages.md), where the documented rule
#                would give the device's class. Any other single node is
#                unread: both the device's (documented) and the first
#                interface's class ids are tried; a device that must stay
#                unbound must stay unbound under both, and nothing is asserted
#                for a device that must be bound.
#   xhci         rdcuxhci.sys as it is: rdc-usb-core's XhciFuncSplit (two or
#                more alternate-0 interfaces, the device class 0 or EF/02/01,
#                any number of configurations, content security interfaces
#                dropped; refused for an interface number of 32 or more, or
#                more than 16 associations or functions), a
#                USB\RDCUXHCI_COMPOSITE parent with no compatible id and
#                functions with &MI_nn ids; a node not split has the device's
#                class ids when its device class is not 0, else its one
#                interface's, else 00/00/00 (rdcu_hcd_pdo.c, hcdClassTriple).
#   ehci         rdcuehci.sys as it is: the same split under a
#                USB\RDCUEHCI_COMPOSITE parent with no compatible id; a
#                whole node of the device class 0 or EF/02/01 with more than
#                one alternate-0 interface, the number of configurations not
#                read, has USB\DevClass_ ids and USB\COMPOSITE (Composite);
#                any other has the device's class ids when its device class
#                is neither 0 nor EF, else its first interface descriptor's
#                (ehci/usbdi.c, ClassOf).
#   busids-xhci  the buses with rdc-usb-windows's bus-id change
#   busids-ehci  (src/wdm/rdcu_usbid.c at fbae5f5a0 on wt/busids, record 0100,
#                section 4), on the NT family: as xhci and ehci, except that
#                a whole device of class 02 whose configuration read (index 0
#                on xhci, the enumerated one on ehci) is sound (its descriptor chain ends at wTotalLength, interface
#                descriptors 9 bytes or more and numbered below 32, no second
#                alternate-0 descriptor of one interface, as many interface
#                numbers as bNumInterfaces) and whose first interface
#                descriptor, any alternate, is itself of class 02 takes that
#                interface's class ids (RdcuUsbIdCdc); and that rdcuehci.sys
#                gives a composite's USB\DevClass_ ids and USB\COMPOSITE
#                only for one configuration (RdcuUsbIdCompositeIds). On
#                Windows 98 SE, ME and an unsure system the base ids stay;
#                the check holds that against the xhci and ehci ids.
#
# The ids each way are compared with the ids written down for each device, as
# literal strings, before any INF line is matched. An RNDIS device must be
# bound in every way that is read, except the declared gap (GAP_OF: the rdc
# buses as they are for a class-02 device, and any rdc bus for a composite
# its split refuses); an ACM or ECM device in none, under every alternative.
# Section names are compared without case and same-named sections merged, as
# Windows reads them; a section other than the INF's own, a decorated
# install section among them, fails. Interface collections of audio functions are not modelled:
# no device here has one.
#
# Exit 0 when every check passes; 1 otherwise.
#
# Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.

import argparse
import copy
import json
import os
import re
import sys

DEFAULT_INF = os.path.join(os.path.dirname(os.path.abspath(__file__)),
                           "..", "src", "class", "inf", "rdcurnds.inf")

DECORATIONS = ("NTx86.5.1", "NTx86.6.0", "NTx86.6.1",
               "NTamd64", "NTamd64.6.0", "NTamd64.6.1")
# The interface (or association) class ids of RNDIS, as Linux's rndis_host
# matches them: 02/02/FF, E0/01/03, EF/01/01 and EF/04/01.
CLASS_IDS = ("USB\\Class_02&SubClass_02&Prot_FF",
             "USB\\Class_E0&SubClass_01&Prot_03",
             "USB\\Class_EF&SubClass_01&Prot_01",
             "USB\\Class_EF&SubClass_04&Prot_01")
RNDIS_TRIPLES = ((0x02, 0x02, 0xFF), (0xE0, 0x01, 0x03), (0xEF, 0x01, 0x01),
                 (0xEF, 0x04, 0x01))
# Windows 7's rndiscmp.inf matches EF/04/01 itself.
SEVEN_LEAVES = "USB\\Class_EF&SubClass_04&Prot_01"
# Each install and service section: its directives, each exactly once.
INSTALL = {
    "Rndis5": ("Characteristics=0x84", "BusType=15", "Include=netrndis.inf",
               "Needs=usb_rndis.ndi"),
    "Rndis5.Services": ("Include=netrndis.inf", "Needs=usb_rndis.ndi.Services"),
    "Rndis6": ("Characteristics=0x84", "BusType=15", "Include=netrndis.inf",
               "Needs=usbrndis6.ndi", "*IfType=6", "*MediaType=0",
               "*PhysicalMediaType=14"),
    "Rndis6.Services": ("Include=netrndis.inf", "Needs=usbrndis6.ndi.Services"),
}
SCHEMES = ("windows", "xhci", "ehci", "busids-xhci", "busids-ehci")
# RNDIS devices left unbound, and where (record 0100, sections 2 and 4): a
# class-02 device the rdc buses name by its device class as they are, and a
# composite device their split refuses, named whole by the device's class.
GAP_OF = {
    "QEMU usb-net, RNDIS configuration first": ("xhci", "ehci"),
    "Linux Ethernet gadget, RNDIS configuration first": ("xhci", "ehci"),
    "split refused, one configuration (interface 32)":
        ("xhci", "ehci", "busids-xhci", "busids-ehci"),
    "split refused, two configurations (interface 32)":
        ("xhci", "ehci", "busids-xhci"),
    "RNDIS with a second alternate-0 descriptor":
        ("xhci", "ehci", "busids-xhci", "busids-ehci"),
}
RECORDED = ((0x02, 0x00, 0x00), (0x02, 0x02, 0xFF))
COMPOSITE_EF = (0xEF, 0x02, 0x01)
# Switches of the models, each set as the bus does it; the self-test turns
# them to show the ids written down would catch the change.
MODEL = {"ehci_composite": "alt0", "cdc_first_class": True,
         "cdc_device_header": True, "ehci_enum_index": True,
         "windows_sound_only": True,
         "cdc_dup_alt0": True, "cdc_nt_only": True, "composite_one_config": True}
# The id formatter of the models; the ids written down below do not use it.
FMT = {"vidpid": "USB\\VID_%04X&PID_%04X", "rev": "&REV_%04X",
       "mi": "&MI_%02X", "parent": "USB\\RDCUXHCI_COMPOSITE",
       "ehci_parent": "USB\\RDCUEHCI_COMPOSITE",
       "class": "USB\\%s_%02X&SubClass_%02X&Prot_%02X",
       "sub": "USB\\%s_%02X&SubClass_%02X", "bare": "USB\\%s_%02X",
       "composite": "USB\\COMPOSITE"}


# ---------------------------------------------------------------- descriptors

def device(cls, sub, proto, vid, pid, rev, configs):
    return [18, 1, 0x00, 0x02, cls, sub, proto, 64,
            vid & 0xFF, vid >> 8, pid & 0xFF, pid >> 8,
            rev & 0xFF, rev >> 8, 1, 2, 3, configs]


def config(value, *descs):
    body = [b for d in descs for b in d]
    total = 9 + len(body)
    count = len({d[2] for d in descs if d[1] == 4})
    return [9, 2, total & 0xFF, total >> 8, count, value, 0, 0x80, 0x32] + body


def iface(num, alt, eps, cls, sub, proto):
    return [9, 4, num, alt, eps, cls, sub, proto, 0]


def iad(first, count, cls, sub, proto):
    return [8, 0x0B, first, count, cls, sub, proto, 0]


def ep(addr, kind, size, interval):
    return [7, 5, addr, kind, size & 0xFF, size >> 8, interval]


def acm_head(comm, data):
    return [[5, 0x24, 0x00, 0x10, 0x01], [5, 0x24, 0x01, 0, data],
            [4, 0x24, 0x02, 0], [5, 0x24, 0x06, comm, data]]


def ecm_head(comm, data):
    return [[5, 0x24, 0x00, 0x10, 0x01], [5, 0x24, 0x06, comm, data],
            [13, 0x24, 0x0F, 3, 0, 0, 0, 0, 0xEA, 0x05, 0, 0, 0]]


def comm(num, cls, sub, proto, head=acm_head, dnum=None):
    return [iface(num, 0, 1, cls, sub, proto)] + \
        head(num, num + 1 if dnum is None else dnum) + [ep(0x81, 3, 16, 32)]


def data(num):
    return [iface(num, 0, 2, 0x0A, 0, 0), ep(0x82, 2, 64, 0), ep(0x02, 2, 64, 0)]


def ecm_data(num):
    return [iface(num, 0, 0, 0x0A, 0, 0), iface(num, 1, 2, 0x0A, 0, 0),
            ep(0x82, 2, 64, 0), ep(0x02, 2, 64, 0)]


# QEMU hw/usb/dev-network.c (desc_device_net): desc_iface_rndis in
# configuration value 2 at index 0, desc_iface_cdc in value 1 at index 1.
RNDIS_CFG = config(2, *(comm(0, 0x02, 0x02, 0xFF) + data(1)))
ECM_CFG = config(1, *(comm(0, 0x02, 0x06, 0x00, ecm_head) + ecm_data(1)))
# Linux's f_rndis.c puts an association (rndis_iad_descriptor, function class
# 02/06/00) before its 02/02/FF control interface.
LINUX_RNDIS_CFG = config(2, iad(0, 2, 0x02, 0x06, 0x00),
                         *(comm(0, 0x02, 0x02, 0xFF) + data(1)))

QEMU_DEV = device(0x02, 0, 0, 0x0525, 0xA4A2, 0x0000, 2)
# The class-02 rule's device header guards, read directly with QEMU's RNDIS
# configuration: its first interface's triple for QEMU's own device
# descriptor, nothing for a damaged one.
CDC_GUARDS = (
    ("QEMU's device descriptor and RNDIS configuration", QEMU_DEV, (0x02, 0x02, 0xFF)),
    ("a descriptor of type 2", QEMU_DEV[:1] + [2] + QEMU_DEV[2:], None),
    ("a bLength of 17", [17] + QEMU_DEV[1:], None),
    ("17 bytes read", QEMU_DEV[:17], None),
)
# The configuration index rdcuehci.sys enumerates a device in, where it is
# not 0.
EHCI_INDEX = {"ECM at index 0, vendor configuration selected on EHCI": 1}

# (name, RNDIS, device descriptor, configurations in index order). Revisions
# other than QEMU's 0000 are synthetic, and so are the ids 1234:xxxx.
DEVICES = [
    ("QEMU usb-net, RNDIS configuration first", True,
     device(0x02, 0, 0, 0x0525, 0xA4A2, 0x0000, 2), [RNDIS_CFG, ECM_CFG]),
    ("Linux Ethernet gadget, RNDIS configuration first", True,
     device(0x02, 0, 0, 0x0525, 0xA4A2, 0x0400, 2), [LINUX_RNDIS_CFG, ECM_CFG]),
    ("phone tethering, association E0/01/03", True,
     device(0xEF, 0x02, 0x01, 0x18D1, 0x4EE3, 0x0100, 1),
     [config(1, iad(0, 2, 0xE0, 0x01, 0x03),
             *(comm(0, 0xE0, 0x01, 0x03) + data(1)))]),
    ("composite, association EF/04/01", True,
     device(0xEF, 0x02, 0x01, 0x1234, 0x0001, 0x0100, 1),
     [config(1, iad(0, 2, 0xEF, 0x04, 0x01),
             *(comm(0, 0xEF, 0x04, 0x01) + data(1)))]),
    ("composite, interface EF/01/01", True,
     device(0x00, 0, 0, 0x1234, 0x0006, 0x0100, 1),
     [config(1, *(comm(0, 0xEF, 0x01, 0x01) + data(1)))]),
    ("composite, interface 02/02/FF and no association", True,
     device(0x00, 0, 0, 0x1234, 0x0002, 0x0100, 1),
     [config(1, *(comm(0, 0x02, 0x02, 0xFF) + data(1) +
                  [iface(2, 0, 2, 0x08, 0x06, 0x50), ep(0x84, 2, 64, 0),
                   ep(0x04, 2, 64, 0)]))]),
    ("class 0, two configurations, RNDIS first", True,
     device(0x00, 0, 0, 0x1234, 0x0005, 0x0100, 2), [RNDIS_CFG, ECM_CFG]),
    # Synthetic: interface 32 makes XhciFuncSplit refuse the split.
    ("split refused, one configuration (interface 32)", True,
     device(0x00, 0, 0, 0x1234, 0x0007, 0x0100, 1),
     [config(1, *(comm(0, 0x02, 0x02, 0xFF, dnum=32) + data(32)))]),
    ("split refused, two configurations (interface 32)", True,
     device(0x00, 0, 0, 0x1234, 0x0008, 0x0100, 2),
     [config(2, *(comm(0, 0x02, 0x02, 0xFF, dnum=32) + data(32))), ECM_CFG]),
    # Synthetic: alternate 1 (02/06/00) ahead of alternate 0 (02/02/FF). The
    # first interface descriptor names it, so it stays unbound.
    ("alternate 1 ahead of alternate 0", False,
     device(0x02, 0, 0, 0x1234, 0x0009, 0x0100, 1),
     [config(1, iface(0, 1, 1, 0x02, 0x06, 0x00), ep(0x81, 3, 16, 32),
             *(comm(0, 0x02, 0x02, 0xFF) + data(1)))]),
    # Synthetic: a class-02 device whose configuration index 0 begins with a
    # vendor interface (as when rdc-usb-core runs a vendor configuration in
    # place of index 0), or with a data interface: the bus-id change keeps
    # the base ids.
    ("class 02, vendor interface first", False,
     device(0x02, 0, 0, 0x1234, 0x000B, 0x0100, 1),
     [config(1, iface(0, 0, 2, 0xFF, 0xFF, 0x00), ep(0x82, 2, 64, 0),
             ep(0x02, 2, 64, 0))]),
    ("class 02, data interface first", False,
     device(0x02, 0, 0, 0x1234, 0x000C, 0x0100, 1),
     [config(1, *(data(0) + comm(1, 0x02, 0x02, 0xFF, dnum=0)))]),
    # Synthetic, malformed: interface 0 has a second alternate-0 descriptor.
    ("RNDIS with a second alternate-0 descriptor", True,
     device(0x02, 0, 0, 0x1234, 0x000D, 0x0100, 1),
     [config(1, *(comm(0, 0x02, 0x02, 0xFF) + [iface(0, 0, 0, 0x02, 0x02, 0xFF)] +
                  data(1)))]),
    # Synthetic: ECM at index 0 and a vendor configuration at index 1, which
    # rdc-usb-core selects (RdcUsbVendorConfig); rdcuehci.sys enumerates the
    # device in it and keeps the base ids, rdcuxhci.sys reads index 0.
    ("ECM at index 0, vendor configuration selected on EHCI", False,
     device(0x02, 0, 0, 0x1234, 0x000E, 0x0100, 2),
     [ECM_CFG, config(2, iface(0, 0, 2, 0xFF, 0xFF, 0x00), ep(0x82, 2, 64, 0),
                      ep(0x02, 2, 64, 0))]),
    ("Arduino Uno, CDC-ACM", False,
     device(0x02, 0, 0, 0x2341, 0x0043, 0x0001, 1),
     [config(1, *(comm(0, 0x02, 0x02, 0x01) + data(1)))]),
    ("STM32 virtual COM port, CDC-ACM", False,
     device(0x02, 0x02, 0x00, 0x0483, 0x5740, 0x0200, 1),
     [config(1, *(comm(0, 0x02, 0x02, 0x01) + data(1)))]),
    ("CDC-ACM, protocol 0", False,
     device(0x02, 0, 0, 0x1234, 0x0003, 0x0100, 1),
     [config(1, *(comm(0, 0x02, 0x02, 0x00) + data(1)))]),
    ("Linux Ethernet gadget, CDC-ECM", False,
     device(0x02, 0, 0, 0x0525, 0xA4A1, 0x0400, 1), [ECM_CFG]),
    # A configfs gadget can put ECM first under QEMU's RNDIS id.
    ("0525:A4A2 with ECM first", False,
     device(0x02, 0, 0, 0x0525, 0xA4A2, 0x0400, 2), [ECM_CFG, RNDIS_CFG]),
    ("composite, ECM association 02/06/00", False,
     device(0xEF, 0x02, 0x01, 0x1234, 0x0004, 0x0100, 1),
     [config(1, iad(0, 2, 0x02, 0x06, 0x00),
             *(comm(0, 0x02, 0x06, 0x00, ecm_head) + ecm_data(1)))]),
    ("composite, ACM association 02/02/01", False,
     device(0xEF, 0x02, 0x01, 0x2E8A, 0x000A, 0x0100, 1),
     [config(1, iad(0, 2, 0x02, 0x02, 0x01),
             *(comm(0, 0x02, 0x02, 0x01) + data(1)))]),
]


# ---------------------------------------------------------------- the models

def walk(cfg):
    """The descriptors of one configuration; malformed ones are refused."""
    if len(cfg) < 9 or cfg[1] != 2:
        raise ValueError("not a configuration descriptor")
    total = cfg[2] | (cfg[3] << 8)
    if total != len(cfg):
        raise ValueError("wTotalLength %d, %d bytes" % (total, len(cfg)))
    at = cfg[0]
    while at < total:
        n = cfg[at]
        if n < 2 or at + n > total or (cfg[at + 1] == 4 and n < 9) or \
                (cfg[at + 1] == 0x0B and n < 8):
            raise ValueError("descriptor at %d is malformed" % at)
        yield cfg[at:at + n]
        at += n


def check_fixture(dev, cfgs):
    """Faults of a device's descriptors, or []."""
    out = []
    if len(dev) != 18 or dev[0] != 18 or dev[1] != 1:
        out.append("not a device descriptor")
    elif dev[17] != len(cfgs):
        out.append("bNumConfigurations %d, %d configurations"
                   % (dev[17], len(cfgs)))
    values = []
    for cfg in cfgs:
        try:
            descs = list(walk(cfg))
        except ValueError as error:
            out.append(str(error))
            continue
        values.append(cfg[5])
        alts = {d[2] for d in descs if d[1] == 4}
        if cfg[4] != len(alts):
            out.append("bNumInterfaces %d, %d interfaces" % (cfg[4], len(alts)))
    if len(set(values)) != len(values):
        out.append("two configurations with one bConfigurationValue")
    return out


def iface0(cfg):
    return [d for d in walk(cfg) if d[1] == 4 and d[3] == 0]


def groups(cfg, present):
    """[(association, the interfaces it takes)], an overlapping one empty."""
    covered, out = set(), []
    for d in walk(cfg):
        if d[1] == 0x0B:
            members = {d[2] + j for j in range(d[3])} & present
            if members & covered:
                members = set()
            covered |= members
            out.append((d, members))
    return out


def rdc_split(dev, cfg):
    """[(first interface, class triple)] or None: XhciFuncSplit."""
    ifs = iface0(cfg)
    if any(d[2] >= 32 for d in ifs) or \
            sum(1 for d in walk(cfg) if d[1] == 0x0B) > 16:
        return None                         # XHCI_FUNC_NO_SPLIT
    if dev[17] == 0 or len(ifs) < 2 or \
            not (dev[4] == 0 or tuple(dev[4:7]) == COMPOSITE_EF):
        return None
    taken, funcs = set(), []
    assoc = groups(cfg, {d[2] for d in ifs})
    for d in ifs:
        if d[2] in taken:
            continue
        group = next(((a, m) for a, m in assoc if d[2] in m), None)
        if group is not None:
            a, m = group
            funcs.append((a[2] if a[2] in m else min(m), tuple(a[4:7])))
            taken |= m
        elif d[5] == 0x0D:
            taken.add(d[2])                 # content security: no function
        else:
            funcs.append((d[2], tuple(d[5:8])))
            taken.add(d[2])
    if len(funcs) > 16:
        return None                         # more than XHCI_FUNC_MAX
    return funcs or None


def windows_split(dev, cfg):
    """[(first interface, class triple)] or None: usbccgp.sys by default (no
    CDC or WMCDC grouping, no vendor callback, audio collections not
    modelled)."""
    if dev[17] != 1 or cfg[4] < 2 or \
            not (dev[4] == 0 or tuple(dev[4:7]) == COMPOSITE_EF):
        return None
    ifs = iface0(cfg)
    assoc = groups(cfg, {d[2] for d in ifs})
    taken, funcs = set(), []
    for d in ifs:
        if d[2] in taken:
            continue
        group = next(((a, m) for a, m in assoc if d[2] in m), None)
        if group is not None:
            a, m = group
            funcs.append((a[2] if a[2] in m else min(m), tuple(a[4:7])))
            taken |= m
        else:
            funcs.append((d[2], tuple(d[5:8])))
            taken.add(d[2])
    return funcs


def idlist(kind, c):
    return [FMT["class"] % ((kind,) + c), FMT["sub"] % ((kind,) + c[:2]),
            FMT["bare"] % (kind, c[0])]


def vp(dev, rev=True, mi=None):
    base = FMT["vidpid"] % (dev[8] | dev[9] << 8, dev[10] | dev[11] << 8)
    tail = "" if mi is None else FMT["mi"] % mi
    out = [base + tail]
    if rev:
        out.insert(0, base + FMT["rev"] % (dev[12] | dev[13] << 8) + tail)
    return out


def text(kind, hw, compat):
    return "%s | %s | %s" % (kind, ";".join(hw), ";".join(compat))


def whole(dev, c):
    return [text("device", vp(dev), idlist("Class", c))]


def funcs_of(dev, funcs):
    return [text("function", vp(dev, True, mi),
                 idlist("Class", c)) for mi, c in funcs]


def cdc_triple(nt, dev, cfg):
    """RdcuUsbIdCdc (rdcu_usbid.c): the first interface's triple for a whole
    class-02 device on the NT family, its device descriptor whole, when the
    configuration the caller passes (index 0 from rdcuxhci.sys, the enumerated
    one from rdcuehci.sys) is sound and its first interface descriptor is
    itself of class 02; else None."""
    if MODEL["cdc_nt_only"] and not nt:
        return None
    if MODEL["cdc_device_header"] and (len(dev) < 18 or dev[0] < 18 or
                                       dev[1] != 1):
        return None
    if dev[4] != 0x02 or dev[17] == 0:
        return None
    if len(cfg) < 9:
        return None
    total = cfg[2] | (cfg[3] << 8)
    if cfg[0] < 9 or cfg[1] != 2 or total > len(cfg) or cfg[0] > total:
        return None
    at, found, seen, alt0 = cfg[0], None, set(), set()
    while at < total:
        n = cfg[at]
        if total - at < 2 or n < 2 or n > total - at:
            return None
        if cfg[at + 1] == 4:
            if n < 9 or cfg[at + 2] >= 32:
                return None
            if cfg[at + 3] == 0:
                if cfg[at + 2] in alt0 and MODEL["cdc_dup_alt0"]:
                    return None
                alt0.add(cfg[at + 2])
            seen.add(cfg[at + 2])
            if found is None:
                found = at
        at += n
    if found is None or len(seen) != cfg[4]:
        return None
    if MODEL["cdc_first_class"] and cfg[found + 5] != 0x02:
        return None
    return tuple(cfg[found + 5:found + 8])


def dup_alt0(cfg):
    """Whether an interface has a second alternate-0 descriptor."""
    seen = [d[2] for d in walk(cfg) if d[1] == 4 and d[3] == 0]
    return len(seen) != len(set(seen))


def ids_of(dev, cfgs, scheme, nt=True, ehci_index=0):
    """A list of nodes, or {"unread": [nodes, nodes]}: what the bus gives,
    each node "kind | hardware ids | compatible ids", ";" between ids. `nt`:
    the NT family (the bus-id projection's rules apply only there).
    `ehci_index`: the configuration rdcuehci.sys enumerates the device in,
    index 0 unless rdc-usb-core selected a later vendor configuration
    (RdcUsbVendorConfig); Windows and rdcuxhci.sys read index 0."""
    cfg = cfgs[0]
    if scheme.endswith("ehci") and MODEL["ehci_enum_index"]:
        cfg = cfgs[ehci_index]
    dev_c = tuple(dev[4:7])
    anyif = [d for d in walk(cfg) if d[1] == 4]
    first = tuple(anyif[0][5:8]) if anyif else dev_c
    if scheme == "windows":
        funcs = windows_split(dev, cfg)
        if funcs is not None:
            return [text("parent", vp(dev), idlist("DevClass", dev_c) +
                         [FMT["composite"]])] + funcs_of(dev, funcs)
        if (dev_c[0] == 0 and cfg[4] == 1) or ((dev_c, first) == RECORDED and
                                              not (MODEL["windows_sound_only"]
                                                   and dup_alt0(cfg))):
            return whole(dev, first)
        return {"unread": [whole(dev, dev_c), whole(dev, first)]}
    xhci = scheme.endswith("xhci")
    busids = scheme.startswith("busids")
    funcs = rdc_split(dev, cfg)
    if funcs is not None:
        # Both buses put the functions under a composite parent with no
        # compatible id: rdcuxhci.sys's, and rdcuehci.sys's (rdcu_ehci_tree.c,
        # a RDCU_EHCI_KIND_COMP_PDO node; rdcu_ehci_pure.c, RdcuEhciNodeId).
        p = FMT["parent"] if xhci else FMT["ehci_parent"]
        hw = ["%s&VID_%s" % (p, h.split("VID_", 1)[1]) for h in vp(dev, True)]
        return [text("parent", hw + [p], [])] + funcs_of(dev, funcs)
    ifs = iface0(cfg)
    class_ok = dev_c[0] == 0 or dev_c == COMPOSITE_EF
    cdc = cdc_triple(nt, dev, cfg) if busids else None
    if xhci:
        if cdc is not None:
            return whole(dev, cdc)
        if dev_c[0] != 0:
            return whole(dev, dev_c)
        return whole(dev, tuple(ifs[0][5:8]) if len(ifs) == 1 else (0, 0, 0))
    # rdcuehci.sys's Composite: alternate-0 interfaces counted, the number of
    # configurations not read; with the bus-id change the composite ids are
    # given on the NT family only for one configuration
    # (RdcuUsbIdCompositeIds).
    if MODEL["ehci_composite"] == "alt0":
        ehci_composite = class_ok and len(ifs) > 1
    else:
        ehci_composite = class_ok and cfg[4] > 1 and dev[17] < 2
    if busids and nt and dev[17] != 1 and MODEL["composite_one_config"]:
        ehci_composite = False
    if ehci_composite:
        return [text("device", vp(dev), idlist("DevClass", dev_c) +
                     [FMT["composite"]])]
    if cdc is not None:
        return whole(dev, cdc)
    if dev_c[0] not in (0, 0xEF):
        return whole(dev, dev_c)
    return whole(dev, first)


def variants(ids):
    return ids["unread"] if isinstance(ids, dict) else [ids]


def parse(node):
    kind, hw, compat = [p.strip() for p in node.split("|")]
    return kind, [i for i in hw.split(";") if i], [i for i in compat.split(";") if i]


# The ids written down for each device, each way, as literal strings: what
# record 0100, section 5 lists. Hex digits upper case, as the rdc buses write
# them; Windows writes lower case and INF matching takes either.
EXPECT = {
    'QEMU usb-net, RNDIS configuration first': {
        'windows': [
            'device | USB\\VID_0525&PID_A4A2&REV_0000;USB\\VID_0525&PID_A4A2 | USB\\Class_02&SubClass_02&Prot_FF;USB\\Class_02&SubClass_02;USB\\Class_02',
        ],
        'xhci': [
            'device | USB\\VID_0525&PID_A4A2&REV_0000;USB\\VID_0525&PID_A4A2 | USB\\Class_02&SubClass_00&Prot_00;USB\\Class_02&SubClass_00;USB\\Class_02',
        ],
        'ehci': [
            'device | USB\\VID_0525&PID_A4A2&REV_0000;USB\\VID_0525&PID_A4A2 | USB\\Class_02&SubClass_00&Prot_00;USB\\Class_02&SubClass_00;USB\\Class_02',
        ],
        'busids-xhci': [
            'device | USB\\VID_0525&PID_A4A2&REV_0000;USB\\VID_0525&PID_A4A2 | USB\\Class_02&SubClass_02&Prot_FF;USB\\Class_02&SubClass_02;USB\\Class_02',
        ],
        'busids-ehci': [
            'device | USB\\VID_0525&PID_A4A2&REV_0000;USB\\VID_0525&PID_A4A2 | USB\\Class_02&SubClass_02&Prot_FF;USB\\Class_02&SubClass_02;USB\\Class_02',
        ],
    },
    'Linux Ethernet gadget, RNDIS configuration first': {
        'windows': [
            'device | USB\\VID_0525&PID_A4A2&REV_0400;USB\\VID_0525&PID_A4A2 | USB\\Class_02&SubClass_02&Prot_FF;USB\\Class_02&SubClass_02;USB\\Class_02',
        ],
        'xhci': [
            'device | USB\\VID_0525&PID_A4A2&REV_0400;USB\\VID_0525&PID_A4A2 | USB\\Class_02&SubClass_00&Prot_00;USB\\Class_02&SubClass_00;USB\\Class_02',
        ],
        'ehci': [
            'device | USB\\VID_0525&PID_A4A2&REV_0400;USB\\VID_0525&PID_A4A2 | USB\\Class_02&SubClass_00&Prot_00;USB\\Class_02&SubClass_00;USB\\Class_02',
        ],
        'busids-xhci': [
            'device | USB\\VID_0525&PID_A4A2&REV_0400;USB\\VID_0525&PID_A4A2 | USB\\Class_02&SubClass_02&Prot_FF;USB\\Class_02&SubClass_02;USB\\Class_02',
        ],
        'busids-ehci': [
            'device | USB\\VID_0525&PID_A4A2&REV_0400;USB\\VID_0525&PID_A4A2 | USB\\Class_02&SubClass_02&Prot_FF;USB\\Class_02&SubClass_02;USB\\Class_02',
        ],
    },
    'phone tethering, association E0/01/03': {
        'windows': [
            'parent | USB\\VID_18D1&PID_4EE3&REV_0100;USB\\VID_18D1&PID_4EE3 | USB\\DevClass_EF&SubClass_02&Prot_01;USB\\DevClass_EF&SubClass_02;USB\\DevClass_EF;USB\\COMPOSITE',
            'function | USB\\VID_18D1&PID_4EE3&REV_0100&MI_00;USB\\VID_18D1&PID_4EE3&MI_00 | USB\\Class_E0&SubClass_01&Prot_03;USB\\Class_E0&SubClass_01;USB\\Class_E0',
        ],
        'xhci': [
            'parent | USB\\RDCUXHCI_COMPOSITE&VID_18D1&PID_4EE3&REV_0100;USB\\RDCUXHCI_COMPOSITE&VID_18D1&PID_4EE3;USB\\RDCUXHCI_COMPOSITE | ',
            'function | USB\\VID_18D1&PID_4EE3&REV_0100&MI_00;USB\\VID_18D1&PID_4EE3&MI_00 | USB\\Class_E0&SubClass_01&Prot_03;USB\\Class_E0&SubClass_01;USB\\Class_E0',
        ],
        'ehci': [
            'parent | USB\\RDCUEHCI_COMPOSITE&VID_18D1&PID_4EE3&REV_0100;USB\\RDCUEHCI_COMPOSITE&VID_18D1&PID_4EE3;USB\\RDCUEHCI_COMPOSITE | ',
            'function | USB\\VID_18D1&PID_4EE3&REV_0100&MI_00;USB\\VID_18D1&PID_4EE3&MI_00 | USB\\Class_E0&SubClass_01&Prot_03;USB\\Class_E0&SubClass_01;USB\\Class_E0',
        ],
        'busids-xhci': [
            'parent | USB\\RDCUXHCI_COMPOSITE&VID_18D1&PID_4EE3&REV_0100;USB\\RDCUXHCI_COMPOSITE&VID_18D1&PID_4EE3;USB\\RDCUXHCI_COMPOSITE | ',
            'function | USB\\VID_18D1&PID_4EE3&REV_0100&MI_00;USB\\VID_18D1&PID_4EE3&MI_00 | USB\\Class_E0&SubClass_01&Prot_03;USB\\Class_E0&SubClass_01;USB\\Class_E0',
        ],
        'busids-ehci': [
            'parent | USB\\RDCUEHCI_COMPOSITE&VID_18D1&PID_4EE3&REV_0100;USB\\RDCUEHCI_COMPOSITE&VID_18D1&PID_4EE3;USB\\RDCUEHCI_COMPOSITE | ',
            'function | USB\\VID_18D1&PID_4EE3&REV_0100&MI_00;USB\\VID_18D1&PID_4EE3&MI_00 | USB\\Class_E0&SubClass_01&Prot_03;USB\\Class_E0&SubClass_01;USB\\Class_E0',
        ],
    },
    'composite, association EF/04/01': {
        'windows': [
            'parent | USB\\VID_1234&PID_0001&REV_0100;USB\\VID_1234&PID_0001 | USB\\DevClass_EF&SubClass_02&Prot_01;USB\\DevClass_EF&SubClass_02;USB\\DevClass_EF;USB\\COMPOSITE',
            'function | USB\\VID_1234&PID_0001&REV_0100&MI_00;USB\\VID_1234&PID_0001&MI_00 | USB\\Class_EF&SubClass_04&Prot_01;USB\\Class_EF&SubClass_04;USB\\Class_EF',
        ],
        'xhci': [
            'parent | USB\\RDCUXHCI_COMPOSITE&VID_1234&PID_0001&REV_0100;USB\\RDCUXHCI_COMPOSITE&VID_1234&PID_0001;USB\\RDCUXHCI_COMPOSITE | ',
            'function | USB\\VID_1234&PID_0001&REV_0100&MI_00;USB\\VID_1234&PID_0001&MI_00 | USB\\Class_EF&SubClass_04&Prot_01;USB\\Class_EF&SubClass_04;USB\\Class_EF',
        ],
        'ehci': [
            'parent | USB\\RDCUEHCI_COMPOSITE&VID_1234&PID_0001&REV_0100;USB\\RDCUEHCI_COMPOSITE&VID_1234&PID_0001;USB\\RDCUEHCI_COMPOSITE | ',
            'function | USB\\VID_1234&PID_0001&REV_0100&MI_00;USB\\VID_1234&PID_0001&MI_00 | USB\\Class_EF&SubClass_04&Prot_01;USB\\Class_EF&SubClass_04;USB\\Class_EF',
        ],
        'busids-xhci': [
            'parent | USB\\RDCUXHCI_COMPOSITE&VID_1234&PID_0001&REV_0100;USB\\RDCUXHCI_COMPOSITE&VID_1234&PID_0001;USB\\RDCUXHCI_COMPOSITE | ',
            'function | USB\\VID_1234&PID_0001&REV_0100&MI_00;USB\\VID_1234&PID_0001&MI_00 | USB\\Class_EF&SubClass_04&Prot_01;USB\\Class_EF&SubClass_04;USB\\Class_EF',
        ],
        'busids-ehci': [
            'parent | USB\\RDCUEHCI_COMPOSITE&VID_1234&PID_0001&REV_0100;USB\\RDCUEHCI_COMPOSITE&VID_1234&PID_0001;USB\\RDCUEHCI_COMPOSITE | ',
            'function | USB\\VID_1234&PID_0001&REV_0100&MI_00;USB\\VID_1234&PID_0001&MI_00 | USB\\Class_EF&SubClass_04&Prot_01;USB\\Class_EF&SubClass_04;USB\\Class_EF',
        ],
    },
    'composite, interface EF/01/01': {
        'windows': [
            'parent | USB\\VID_1234&PID_0006&REV_0100;USB\\VID_1234&PID_0006 | USB\\DevClass_00&SubClass_00&Prot_00;USB\\DevClass_00&SubClass_00;USB\\DevClass_00;USB\\COMPOSITE',
            'function | USB\\VID_1234&PID_0006&REV_0100&MI_00;USB\\VID_1234&PID_0006&MI_00 | USB\\Class_EF&SubClass_01&Prot_01;USB\\Class_EF&SubClass_01;USB\\Class_EF',
            'function | USB\\VID_1234&PID_0006&REV_0100&MI_01;USB\\VID_1234&PID_0006&MI_01 | USB\\Class_0A&SubClass_00&Prot_00;USB\\Class_0A&SubClass_00;USB\\Class_0A',
        ],
        'xhci': [
            'parent | USB\\RDCUXHCI_COMPOSITE&VID_1234&PID_0006&REV_0100;USB\\RDCUXHCI_COMPOSITE&VID_1234&PID_0006;USB\\RDCUXHCI_COMPOSITE | ',
            'function | USB\\VID_1234&PID_0006&REV_0100&MI_00;USB\\VID_1234&PID_0006&MI_00 | USB\\Class_EF&SubClass_01&Prot_01;USB\\Class_EF&SubClass_01;USB\\Class_EF',
            'function | USB\\VID_1234&PID_0006&REV_0100&MI_01;USB\\VID_1234&PID_0006&MI_01 | USB\\Class_0A&SubClass_00&Prot_00;USB\\Class_0A&SubClass_00;USB\\Class_0A',
        ],
        'ehci': [
            'parent | USB\\RDCUEHCI_COMPOSITE&VID_1234&PID_0006&REV_0100;USB\\RDCUEHCI_COMPOSITE&VID_1234&PID_0006;USB\\RDCUEHCI_COMPOSITE | ',
            'function | USB\\VID_1234&PID_0006&REV_0100&MI_00;USB\\VID_1234&PID_0006&MI_00 | USB\\Class_EF&SubClass_01&Prot_01;USB\\Class_EF&SubClass_01;USB\\Class_EF',
            'function | USB\\VID_1234&PID_0006&REV_0100&MI_01;USB\\VID_1234&PID_0006&MI_01 | USB\\Class_0A&SubClass_00&Prot_00;USB\\Class_0A&SubClass_00;USB\\Class_0A',
        ],
        'busids-xhci': [
            'parent | USB\\RDCUXHCI_COMPOSITE&VID_1234&PID_0006&REV_0100;USB\\RDCUXHCI_COMPOSITE&VID_1234&PID_0006;USB\\RDCUXHCI_COMPOSITE | ',
            'function | USB\\VID_1234&PID_0006&REV_0100&MI_00;USB\\VID_1234&PID_0006&MI_00 | USB\\Class_EF&SubClass_01&Prot_01;USB\\Class_EF&SubClass_01;USB\\Class_EF',
            'function | USB\\VID_1234&PID_0006&REV_0100&MI_01;USB\\VID_1234&PID_0006&MI_01 | USB\\Class_0A&SubClass_00&Prot_00;USB\\Class_0A&SubClass_00;USB\\Class_0A',
        ],
        'busids-ehci': [
            'parent | USB\\RDCUEHCI_COMPOSITE&VID_1234&PID_0006&REV_0100;USB\\RDCUEHCI_COMPOSITE&VID_1234&PID_0006;USB\\RDCUEHCI_COMPOSITE | ',
            'function | USB\\VID_1234&PID_0006&REV_0100&MI_00;USB\\VID_1234&PID_0006&MI_00 | USB\\Class_EF&SubClass_01&Prot_01;USB\\Class_EF&SubClass_01;USB\\Class_EF',
            'function | USB\\VID_1234&PID_0006&REV_0100&MI_01;USB\\VID_1234&PID_0006&MI_01 | USB\\Class_0A&SubClass_00&Prot_00;USB\\Class_0A&SubClass_00;USB\\Class_0A',
        ],
    },
    'composite, interface 02/02/FF and no association': {
        'windows': [
            'parent | USB\\VID_1234&PID_0002&REV_0100;USB\\VID_1234&PID_0002 | USB\\DevClass_00&SubClass_00&Prot_00;USB\\DevClass_00&SubClass_00;USB\\DevClass_00;USB\\COMPOSITE',
            'function | USB\\VID_1234&PID_0002&REV_0100&MI_00;USB\\VID_1234&PID_0002&MI_00 | USB\\Class_02&SubClass_02&Prot_FF;USB\\Class_02&SubClass_02;USB\\Class_02',
            'function | USB\\VID_1234&PID_0002&REV_0100&MI_01;USB\\VID_1234&PID_0002&MI_01 | USB\\Class_0A&SubClass_00&Prot_00;USB\\Class_0A&SubClass_00;USB\\Class_0A',
            'function | USB\\VID_1234&PID_0002&REV_0100&MI_02;USB\\VID_1234&PID_0002&MI_02 | USB\\Class_08&SubClass_06&Prot_50;USB\\Class_08&SubClass_06;USB\\Class_08',
        ],
        'xhci': [
            'parent | USB\\RDCUXHCI_COMPOSITE&VID_1234&PID_0002&REV_0100;USB\\RDCUXHCI_COMPOSITE&VID_1234&PID_0002;USB\\RDCUXHCI_COMPOSITE | ',
            'function | USB\\VID_1234&PID_0002&REV_0100&MI_00;USB\\VID_1234&PID_0002&MI_00 | USB\\Class_02&SubClass_02&Prot_FF;USB\\Class_02&SubClass_02;USB\\Class_02',
            'function | USB\\VID_1234&PID_0002&REV_0100&MI_01;USB\\VID_1234&PID_0002&MI_01 | USB\\Class_0A&SubClass_00&Prot_00;USB\\Class_0A&SubClass_00;USB\\Class_0A',
            'function | USB\\VID_1234&PID_0002&REV_0100&MI_02;USB\\VID_1234&PID_0002&MI_02 | USB\\Class_08&SubClass_06&Prot_50;USB\\Class_08&SubClass_06;USB\\Class_08',
        ],
        'ehci': [
            'parent | USB\\RDCUEHCI_COMPOSITE&VID_1234&PID_0002&REV_0100;USB\\RDCUEHCI_COMPOSITE&VID_1234&PID_0002;USB\\RDCUEHCI_COMPOSITE | ',
            'function | USB\\VID_1234&PID_0002&REV_0100&MI_00;USB\\VID_1234&PID_0002&MI_00 | USB\\Class_02&SubClass_02&Prot_FF;USB\\Class_02&SubClass_02;USB\\Class_02',
            'function | USB\\VID_1234&PID_0002&REV_0100&MI_01;USB\\VID_1234&PID_0002&MI_01 | USB\\Class_0A&SubClass_00&Prot_00;USB\\Class_0A&SubClass_00;USB\\Class_0A',
            'function | USB\\VID_1234&PID_0002&REV_0100&MI_02;USB\\VID_1234&PID_0002&MI_02 | USB\\Class_08&SubClass_06&Prot_50;USB\\Class_08&SubClass_06;USB\\Class_08',
        ],
        'busids-xhci': [
            'parent | USB\\RDCUXHCI_COMPOSITE&VID_1234&PID_0002&REV_0100;USB\\RDCUXHCI_COMPOSITE&VID_1234&PID_0002;USB\\RDCUXHCI_COMPOSITE | ',
            'function | USB\\VID_1234&PID_0002&REV_0100&MI_00;USB\\VID_1234&PID_0002&MI_00 | USB\\Class_02&SubClass_02&Prot_FF;USB\\Class_02&SubClass_02;USB\\Class_02',
            'function | USB\\VID_1234&PID_0002&REV_0100&MI_01;USB\\VID_1234&PID_0002&MI_01 | USB\\Class_0A&SubClass_00&Prot_00;USB\\Class_0A&SubClass_00;USB\\Class_0A',
            'function | USB\\VID_1234&PID_0002&REV_0100&MI_02;USB\\VID_1234&PID_0002&MI_02 | USB\\Class_08&SubClass_06&Prot_50;USB\\Class_08&SubClass_06;USB\\Class_08',
        ],
        'busids-ehci': [
            'parent | USB\\RDCUEHCI_COMPOSITE&VID_1234&PID_0002&REV_0100;USB\\RDCUEHCI_COMPOSITE&VID_1234&PID_0002;USB\\RDCUEHCI_COMPOSITE | ',
            'function | USB\\VID_1234&PID_0002&REV_0100&MI_00;USB\\VID_1234&PID_0002&MI_00 | USB\\Class_02&SubClass_02&Prot_FF;USB\\Class_02&SubClass_02;USB\\Class_02',
            'function | USB\\VID_1234&PID_0002&REV_0100&MI_01;USB\\VID_1234&PID_0002&MI_01 | USB\\Class_0A&SubClass_00&Prot_00;USB\\Class_0A&SubClass_00;USB\\Class_0A',
            'function | USB\\VID_1234&PID_0002&REV_0100&MI_02;USB\\VID_1234&PID_0002&MI_02 | USB\\Class_08&SubClass_06&Prot_50;USB\\Class_08&SubClass_06;USB\\Class_08',
        ],
    },
    'class 0, two configurations, RNDIS first': {
        'windows': {"unread": [
            ['device | USB\\VID_1234&PID_0005&REV_0100;USB\\VID_1234&PID_0005 | USB\\Class_00&SubClass_00&Prot_00;USB\\Class_00&SubClass_00;USB\\Class_00'],
            ['device | USB\\VID_1234&PID_0005&REV_0100;USB\\VID_1234&PID_0005 | USB\\Class_02&SubClass_02&Prot_FF;USB\\Class_02&SubClass_02;USB\\Class_02'],
        ]},
        'xhci': [
            'parent | USB\\RDCUXHCI_COMPOSITE&VID_1234&PID_0005&REV_0100;USB\\RDCUXHCI_COMPOSITE&VID_1234&PID_0005;USB\\RDCUXHCI_COMPOSITE | ',
            'function | USB\\VID_1234&PID_0005&REV_0100&MI_00;USB\\VID_1234&PID_0005&MI_00 | USB\\Class_02&SubClass_02&Prot_FF;USB\\Class_02&SubClass_02;USB\\Class_02',
            'function | USB\\VID_1234&PID_0005&REV_0100&MI_01;USB\\VID_1234&PID_0005&MI_01 | USB\\Class_0A&SubClass_00&Prot_00;USB\\Class_0A&SubClass_00;USB\\Class_0A',
        ],
        'ehci': [
            'parent | USB\\RDCUEHCI_COMPOSITE&VID_1234&PID_0005&REV_0100;USB\\RDCUEHCI_COMPOSITE&VID_1234&PID_0005;USB\\RDCUEHCI_COMPOSITE | ',
            'function | USB\\VID_1234&PID_0005&REV_0100&MI_00;USB\\VID_1234&PID_0005&MI_00 | USB\\Class_02&SubClass_02&Prot_FF;USB\\Class_02&SubClass_02;USB\\Class_02',
            'function | USB\\VID_1234&PID_0005&REV_0100&MI_01;USB\\VID_1234&PID_0005&MI_01 | USB\\Class_0A&SubClass_00&Prot_00;USB\\Class_0A&SubClass_00;USB\\Class_0A',
        ],
        'busids-xhci': [
            'parent | USB\\RDCUXHCI_COMPOSITE&VID_1234&PID_0005&REV_0100;USB\\RDCUXHCI_COMPOSITE&VID_1234&PID_0005;USB\\RDCUXHCI_COMPOSITE | ',
            'function | USB\\VID_1234&PID_0005&REV_0100&MI_00;USB\\VID_1234&PID_0005&MI_00 | USB\\Class_02&SubClass_02&Prot_FF;USB\\Class_02&SubClass_02;USB\\Class_02',
            'function | USB\\VID_1234&PID_0005&REV_0100&MI_01;USB\\VID_1234&PID_0005&MI_01 | USB\\Class_0A&SubClass_00&Prot_00;USB\\Class_0A&SubClass_00;USB\\Class_0A',
        ],
        'busids-ehci': [
            'parent | USB\\RDCUEHCI_COMPOSITE&VID_1234&PID_0005&REV_0100;USB\\RDCUEHCI_COMPOSITE&VID_1234&PID_0005;USB\\RDCUEHCI_COMPOSITE | ',
            'function | USB\\VID_1234&PID_0005&REV_0100&MI_00;USB\\VID_1234&PID_0005&MI_00 | USB\\Class_02&SubClass_02&Prot_FF;USB\\Class_02&SubClass_02;USB\\Class_02',
            'function | USB\\VID_1234&PID_0005&REV_0100&MI_01;USB\\VID_1234&PID_0005&MI_01 | USB\\Class_0A&SubClass_00&Prot_00;USB\\Class_0A&SubClass_00;USB\\Class_0A',
        ],
    },
    'Arduino Uno, CDC-ACM': {
        'windows': {"unread": [
            ['device | USB\\VID_2341&PID_0043&REV_0001;USB\\VID_2341&PID_0043 | USB\\Class_02&SubClass_00&Prot_00;USB\\Class_02&SubClass_00;USB\\Class_02'],
            ['device | USB\\VID_2341&PID_0043&REV_0001;USB\\VID_2341&PID_0043 | USB\\Class_02&SubClass_02&Prot_01;USB\\Class_02&SubClass_02;USB\\Class_02'],
        ]},
        'xhci': [
            'device | USB\\VID_2341&PID_0043&REV_0001;USB\\VID_2341&PID_0043 | USB\\Class_02&SubClass_00&Prot_00;USB\\Class_02&SubClass_00;USB\\Class_02',
        ],
        'ehci': [
            'device | USB\\VID_2341&PID_0043&REV_0001;USB\\VID_2341&PID_0043 | USB\\Class_02&SubClass_00&Prot_00;USB\\Class_02&SubClass_00;USB\\Class_02',
        ],
        'busids-xhci': [
            'device | USB\\VID_2341&PID_0043&REV_0001;USB\\VID_2341&PID_0043 | USB\\Class_02&SubClass_02&Prot_01;USB\\Class_02&SubClass_02;USB\\Class_02',
        ],
        'busids-ehci': [
            'device | USB\\VID_2341&PID_0043&REV_0001;USB\\VID_2341&PID_0043 | USB\\Class_02&SubClass_02&Prot_01;USB\\Class_02&SubClass_02;USB\\Class_02',
        ],
    },
    'STM32 virtual COM port, CDC-ACM': {
        'windows': {"unread": [
            ['device | USB\\VID_0483&PID_5740&REV_0200;USB\\VID_0483&PID_5740 | USB\\Class_02&SubClass_02&Prot_00;USB\\Class_02&SubClass_02;USB\\Class_02'],
            ['device | USB\\VID_0483&PID_5740&REV_0200;USB\\VID_0483&PID_5740 | USB\\Class_02&SubClass_02&Prot_01;USB\\Class_02&SubClass_02;USB\\Class_02'],
        ]},
        'xhci': [
            'device | USB\\VID_0483&PID_5740&REV_0200;USB\\VID_0483&PID_5740 | USB\\Class_02&SubClass_02&Prot_00;USB\\Class_02&SubClass_02;USB\\Class_02',
        ],
        'ehci': [
            'device | USB\\VID_0483&PID_5740&REV_0200;USB\\VID_0483&PID_5740 | USB\\Class_02&SubClass_02&Prot_00;USB\\Class_02&SubClass_02;USB\\Class_02',
        ],
        'busids-xhci': [
            'device | USB\\VID_0483&PID_5740&REV_0200;USB\\VID_0483&PID_5740 | USB\\Class_02&SubClass_02&Prot_01;USB\\Class_02&SubClass_02;USB\\Class_02',
        ],
        'busids-ehci': [
            'device | USB\\VID_0483&PID_5740&REV_0200;USB\\VID_0483&PID_5740 | USB\\Class_02&SubClass_02&Prot_01;USB\\Class_02&SubClass_02;USB\\Class_02',
        ],
    },
    'CDC-ACM, protocol 0': {
        'windows': {"unread": [
            ['device | USB\\VID_1234&PID_0003&REV_0100;USB\\VID_1234&PID_0003 | USB\\Class_02&SubClass_00&Prot_00;USB\\Class_02&SubClass_00;USB\\Class_02'],
            ['device | USB\\VID_1234&PID_0003&REV_0100;USB\\VID_1234&PID_0003 | USB\\Class_02&SubClass_02&Prot_00;USB\\Class_02&SubClass_02;USB\\Class_02'],
        ]},
        'xhci': [
            'device | USB\\VID_1234&PID_0003&REV_0100;USB\\VID_1234&PID_0003 | USB\\Class_02&SubClass_00&Prot_00;USB\\Class_02&SubClass_00;USB\\Class_02',
        ],
        'ehci': [
            'device | USB\\VID_1234&PID_0003&REV_0100;USB\\VID_1234&PID_0003 | USB\\Class_02&SubClass_00&Prot_00;USB\\Class_02&SubClass_00;USB\\Class_02',
        ],
        'busids-xhci': [
            'device | USB\\VID_1234&PID_0003&REV_0100;USB\\VID_1234&PID_0003 | USB\\Class_02&SubClass_02&Prot_00;USB\\Class_02&SubClass_02;USB\\Class_02',
        ],
        'busids-ehci': [
            'device | USB\\VID_1234&PID_0003&REV_0100;USB\\VID_1234&PID_0003 | USB\\Class_02&SubClass_02&Prot_00;USB\\Class_02&SubClass_02;USB\\Class_02',
        ],
    },
    'Linux Ethernet gadget, CDC-ECM': {
        'windows': {"unread": [
            ['device | USB\\VID_0525&PID_A4A1&REV_0400;USB\\VID_0525&PID_A4A1 | USB\\Class_02&SubClass_00&Prot_00;USB\\Class_02&SubClass_00;USB\\Class_02'],
            ['device | USB\\VID_0525&PID_A4A1&REV_0400;USB\\VID_0525&PID_A4A1 | USB\\Class_02&SubClass_06&Prot_00;USB\\Class_02&SubClass_06;USB\\Class_02'],
        ]},
        'xhci': [
            'device | USB\\VID_0525&PID_A4A1&REV_0400;USB\\VID_0525&PID_A4A1 | USB\\Class_02&SubClass_00&Prot_00;USB\\Class_02&SubClass_00;USB\\Class_02',
        ],
        'ehci': [
            'device | USB\\VID_0525&PID_A4A1&REV_0400;USB\\VID_0525&PID_A4A1 | USB\\Class_02&SubClass_00&Prot_00;USB\\Class_02&SubClass_00;USB\\Class_02',
        ],
        'busids-xhci': [
            'device | USB\\VID_0525&PID_A4A1&REV_0400;USB\\VID_0525&PID_A4A1 | USB\\Class_02&SubClass_06&Prot_00;USB\\Class_02&SubClass_06;USB\\Class_02',
        ],
        'busids-ehci': [
            'device | USB\\VID_0525&PID_A4A1&REV_0400;USB\\VID_0525&PID_A4A1 | USB\\Class_02&SubClass_06&Prot_00;USB\\Class_02&SubClass_06;USB\\Class_02',
        ],
    },
    '0525:A4A2 with ECM first': {
        'windows': {"unread": [
            ['device | USB\\VID_0525&PID_A4A2&REV_0400;USB\\VID_0525&PID_A4A2 | USB\\Class_02&SubClass_00&Prot_00;USB\\Class_02&SubClass_00;USB\\Class_02'],
            ['device | USB\\VID_0525&PID_A4A2&REV_0400;USB\\VID_0525&PID_A4A2 | USB\\Class_02&SubClass_06&Prot_00;USB\\Class_02&SubClass_06;USB\\Class_02'],
        ]},
        'xhci': [
            'device | USB\\VID_0525&PID_A4A2&REV_0400;USB\\VID_0525&PID_A4A2 | USB\\Class_02&SubClass_00&Prot_00;USB\\Class_02&SubClass_00;USB\\Class_02',
        ],
        'ehci': [
            'device | USB\\VID_0525&PID_A4A2&REV_0400;USB\\VID_0525&PID_A4A2 | USB\\Class_02&SubClass_00&Prot_00;USB\\Class_02&SubClass_00;USB\\Class_02',
        ],
        'busids-xhci': [
            'device | USB\\VID_0525&PID_A4A2&REV_0400;USB\\VID_0525&PID_A4A2 | USB\\Class_02&SubClass_06&Prot_00;USB\\Class_02&SubClass_06;USB\\Class_02',
        ],
        'busids-ehci': [
            'device | USB\\VID_0525&PID_A4A2&REV_0400;USB\\VID_0525&PID_A4A2 | USB\\Class_02&SubClass_06&Prot_00;USB\\Class_02&SubClass_06;USB\\Class_02',
        ],
    },
    'composite, ECM association 02/06/00': {
        'windows': [
            'parent | USB\\VID_1234&PID_0004&REV_0100;USB\\VID_1234&PID_0004 | USB\\DevClass_EF&SubClass_02&Prot_01;USB\\DevClass_EF&SubClass_02;USB\\DevClass_EF;USB\\COMPOSITE',
            'function | USB\\VID_1234&PID_0004&REV_0100&MI_00;USB\\VID_1234&PID_0004&MI_00 | USB\\Class_02&SubClass_06&Prot_00;USB\\Class_02&SubClass_06;USB\\Class_02',
        ],
        'xhci': [
            'parent | USB\\RDCUXHCI_COMPOSITE&VID_1234&PID_0004&REV_0100;USB\\RDCUXHCI_COMPOSITE&VID_1234&PID_0004;USB\\RDCUXHCI_COMPOSITE | ',
            'function | USB\\VID_1234&PID_0004&REV_0100&MI_00;USB\\VID_1234&PID_0004&MI_00 | USB\\Class_02&SubClass_06&Prot_00;USB\\Class_02&SubClass_06;USB\\Class_02',
        ],
        'ehci': [
            'parent | USB\\RDCUEHCI_COMPOSITE&VID_1234&PID_0004&REV_0100;USB\\RDCUEHCI_COMPOSITE&VID_1234&PID_0004;USB\\RDCUEHCI_COMPOSITE | ',
            'function | USB\\VID_1234&PID_0004&REV_0100&MI_00;USB\\VID_1234&PID_0004&MI_00 | USB\\Class_02&SubClass_06&Prot_00;USB\\Class_02&SubClass_06;USB\\Class_02',
        ],
        'busids-xhci': [
            'parent | USB\\RDCUXHCI_COMPOSITE&VID_1234&PID_0004&REV_0100;USB\\RDCUXHCI_COMPOSITE&VID_1234&PID_0004;USB\\RDCUXHCI_COMPOSITE | ',
            'function | USB\\VID_1234&PID_0004&REV_0100&MI_00;USB\\VID_1234&PID_0004&MI_00 | USB\\Class_02&SubClass_06&Prot_00;USB\\Class_02&SubClass_06;USB\\Class_02',
        ],
        'busids-ehci': [
            'parent | USB\\RDCUEHCI_COMPOSITE&VID_1234&PID_0004&REV_0100;USB\\RDCUEHCI_COMPOSITE&VID_1234&PID_0004;USB\\RDCUEHCI_COMPOSITE | ',
            'function | USB\\VID_1234&PID_0004&REV_0100&MI_00;USB\\VID_1234&PID_0004&MI_00 | USB\\Class_02&SubClass_06&Prot_00;USB\\Class_02&SubClass_06;USB\\Class_02',
        ],
    },
    'composite, ACM association 02/02/01': {
        'windows': [
            'parent | USB\\VID_2E8A&PID_000A&REV_0100;USB\\VID_2E8A&PID_000A | USB\\DevClass_EF&SubClass_02&Prot_01;USB\\DevClass_EF&SubClass_02;USB\\DevClass_EF;USB\\COMPOSITE',
            'function | USB\\VID_2E8A&PID_000A&REV_0100&MI_00;USB\\VID_2E8A&PID_000A&MI_00 | USB\\Class_02&SubClass_02&Prot_01;USB\\Class_02&SubClass_02;USB\\Class_02',
        ],
        'xhci': [
            'parent | USB\\RDCUXHCI_COMPOSITE&VID_2E8A&PID_000A&REV_0100;USB\\RDCUXHCI_COMPOSITE&VID_2E8A&PID_000A;USB\\RDCUXHCI_COMPOSITE | ',
            'function | USB\\VID_2E8A&PID_000A&REV_0100&MI_00;USB\\VID_2E8A&PID_000A&MI_00 | USB\\Class_02&SubClass_02&Prot_01;USB\\Class_02&SubClass_02;USB\\Class_02',
        ],
        'ehci': [
            'parent | USB\\RDCUEHCI_COMPOSITE&VID_2E8A&PID_000A&REV_0100;USB\\RDCUEHCI_COMPOSITE&VID_2E8A&PID_000A;USB\\RDCUEHCI_COMPOSITE | ',
            'function | USB\\VID_2E8A&PID_000A&REV_0100&MI_00;USB\\VID_2E8A&PID_000A&MI_00 | USB\\Class_02&SubClass_02&Prot_01;USB\\Class_02&SubClass_02;USB\\Class_02',
        ],
        'busids-xhci': [
            'parent | USB\\RDCUXHCI_COMPOSITE&VID_2E8A&PID_000A&REV_0100;USB\\RDCUXHCI_COMPOSITE&VID_2E8A&PID_000A;USB\\RDCUXHCI_COMPOSITE | ',
            'function | USB\\VID_2E8A&PID_000A&REV_0100&MI_00;USB\\VID_2E8A&PID_000A&MI_00 | USB\\Class_02&SubClass_02&Prot_01;USB\\Class_02&SubClass_02;USB\\Class_02',
        ],
        'busids-ehci': [
            'parent | USB\\RDCUEHCI_COMPOSITE&VID_2E8A&PID_000A&REV_0100;USB\\RDCUEHCI_COMPOSITE&VID_2E8A&PID_000A;USB\\RDCUEHCI_COMPOSITE | ',
            'function | USB\\VID_2E8A&PID_000A&REV_0100&MI_00;USB\\VID_2E8A&PID_000A&MI_00 | USB\\Class_02&SubClass_02&Prot_01;USB\\Class_02&SubClass_02;USB\\Class_02',
        ],
    },
    'split refused, one configuration (interface 32)': {
        'windows': [
            'parent | USB\\VID_1234&PID_0007&REV_0100;USB\\VID_1234&PID_0007 | USB\\DevClass_00&SubClass_00&Prot_00;USB\\DevClass_00&SubClass_00;USB\\DevClass_00;USB\\COMPOSITE',
            'function | USB\\VID_1234&PID_0007&REV_0100&MI_00;USB\\VID_1234&PID_0007&MI_00 | USB\\Class_02&SubClass_02&Prot_FF;USB\\Class_02&SubClass_02;USB\\Class_02',
            'function | USB\\VID_1234&PID_0007&REV_0100&MI_20;USB\\VID_1234&PID_0007&MI_20 | USB\\Class_0A&SubClass_00&Prot_00;USB\\Class_0A&SubClass_00;USB\\Class_0A',
        ],
        'xhci': [
            'device | USB\\VID_1234&PID_0007&REV_0100;USB\\VID_1234&PID_0007 | USB\\Class_00&SubClass_00&Prot_00;USB\\Class_00&SubClass_00;USB\\Class_00',
        ],
        'ehci': [
            'device | USB\\VID_1234&PID_0007&REV_0100;USB\\VID_1234&PID_0007 | USB\\DevClass_00&SubClass_00&Prot_00;USB\\DevClass_00&SubClass_00;USB\\DevClass_00;USB\\COMPOSITE',
        ],
        'busids-xhci': [
            'device | USB\\VID_1234&PID_0007&REV_0100;USB\\VID_1234&PID_0007 | USB\\Class_00&SubClass_00&Prot_00;USB\\Class_00&SubClass_00;USB\\Class_00',
        ],
        'busids-ehci': [
            'device | USB\\VID_1234&PID_0007&REV_0100;USB\\VID_1234&PID_0007 | USB\\DevClass_00&SubClass_00&Prot_00;USB\\DevClass_00&SubClass_00;USB\\DevClass_00;USB\\COMPOSITE',
        ],
    },
    'split refused, two configurations (interface 32)': {
        'windows': {"unread": [
            ['device | USB\\VID_1234&PID_0008&REV_0100;USB\\VID_1234&PID_0008 | USB\\Class_00&SubClass_00&Prot_00;USB\\Class_00&SubClass_00;USB\\Class_00'],
            ['device | USB\\VID_1234&PID_0008&REV_0100;USB\\VID_1234&PID_0008 | USB\\Class_02&SubClass_02&Prot_FF;USB\\Class_02&SubClass_02;USB\\Class_02'],
        ]},
        'xhci': [
            'device | USB\\VID_1234&PID_0008&REV_0100;USB\\VID_1234&PID_0008 | USB\\Class_00&SubClass_00&Prot_00;USB\\Class_00&SubClass_00;USB\\Class_00',
        ],
        'ehci': [
            'device | USB\\VID_1234&PID_0008&REV_0100;USB\\VID_1234&PID_0008 | USB\\DevClass_00&SubClass_00&Prot_00;USB\\DevClass_00&SubClass_00;USB\\DevClass_00;USB\\COMPOSITE',
        ],
        'busids-xhci': [
            'device | USB\\VID_1234&PID_0008&REV_0100;USB\\VID_1234&PID_0008 | USB\\Class_00&SubClass_00&Prot_00;USB\\Class_00&SubClass_00;USB\\Class_00',
        ],
        'busids-ehci': [
            'device | USB\\VID_1234&PID_0008&REV_0100;USB\\VID_1234&PID_0008 | USB\\Class_02&SubClass_02&Prot_FF;USB\\Class_02&SubClass_02;USB\\Class_02',
        ],
    },
    'alternate 1 ahead of alternate 0': {
        'windows': {"unread": [
            ['device | USB\\VID_1234&PID_0009&REV_0100;USB\\VID_1234&PID_0009 | USB\\Class_02&SubClass_00&Prot_00;USB\\Class_02&SubClass_00;USB\\Class_02'],
            ['device | USB\\VID_1234&PID_0009&REV_0100;USB\\VID_1234&PID_0009 | USB\\Class_02&SubClass_06&Prot_00;USB\\Class_02&SubClass_06;USB\\Class_02'],
        ]},
        'xhci': [
            'device | USB\\VID_1234&PID_0009&REV_0100;USB\\VID_1234&PID_0009 | USB\\Class_02&SubClass_00&Prot_00;USB\\Class_02&SubClass_00;USB\\Class_02',
        ],
        'ehci': [
            'device | USB\\VID_1234&PID_0009&REV_0100;USB\\VID_1234&PID_0009 | USB\\Class_02&SubClass_00&Prot_00;USB\\Class_02&SubClass_00;USB\\Class_02',
        ],
        'busids-xhci': [
            'device | USB\\VID_1234&PID_0009&REV_0100;USB\\VID_1234&PID_0009 | USB\\Class_02&SubClass_06&Prot_00;USB\\Class_02&SubClass_06;USB\\Class_02',
        ],
        'busids-ehci': [
            'device | USB\\VID_1234&PID_0009&REV_0100;USB\\VID_1234&PID_0009 | USB\\Class_02&SubClass_06&Prot_00;USB\\Class_02&SubClass_06;USB\\Class_02',
        ],
    },
    'class 02, vendor interface first': {
        'windows': {"unread": [
            ['device | USB\\VID_1234&PID_000B&REV_0100;USB\\VID_1234&PID_000B | USB\\Class_02&SubClass_00&Prot_00;USB\\Class_02&SubClass_00;USB\\Class_02'],
            ['device | USB\\VID_1234&PID_000B&REV_0100;USB\\VID_1234&PID_000B | USB\\Class_FF&SubClass_FF&Prot_00;USB\\Class_FF&SubClass_FF;USB\\Class_FF'],
        ]},
        'xhci': [
            'device | USB\\VID_1234&PID_000B&REV_0100;USB\\VID_1234&PID_000B | USB\\Class_02&SubClass_00&Prot_00;USB\\Class_02&SubClass_00;USB\\Class_02',
        ],
        'ehci': [
            'device | USB\\VID_1234&PID_000B&REV_0100;USB\\VID_1234&PID_000B | USB\\Class_02&SubClass_00&Prot_00;USB\\Class_02&SubClass_00;USB\\Class_02',
        ],
        'busids-xhci': [
            'device | USB\\VID_1234&PID_000B&REV_0100;USB\\VID_1234&PID_000B | USB\\Class_02&SubClass_00&Prot_00;USB\\Class_02&SubClass_00;USB\\Class_02',
        ],
        'busids-ehci': [
            'device | USB\\VID_1234&PID_000B&REV_0100;USB\\VID_1234&PID_000B | USB\\Class_02&SubClass_00&Prot_00;USB\\Class_02&SubClass_00;USB\\Class_02',
        ],
    },
    'class 02, data interface first': {
        'windows': {"unread": [
            ['device | USB\\VID_1234&PID_000C&REV_0100;USB\\VID_1234&PID_000C | USB\\Class_02&SubClass_00&Prot_00;USB\\Class_02&SubClass_00;USB\\Class_02'],
            ['device | USB\\VID_1234&PID_000C&REV_0100;USB\\VID_1234&PID_000C | USB\\Class_0A&SubClass_00&Prot_00;USB\\Class_0A&SubClass_00;USB\\Class_0A'],
        ]},
        'xhci': [
            'device | USB\\VID_1234&PID_000C&REV_0100;USB\\VID_1234&PID_000C | USB\\Class_02&SubClass_00&Prot_00;USB\\Class_02&SubClass_00;USB\\Class_02',
        ],
        'ehci': [
            'device | USB\\VID_1234&PID_000C&REV_0100;USB\\VID_1234&PID_000C | USB\\Class_02&SubClass_00&Prot_00;USB\\Class_02&SubClass_00;USB\\Class_02',
        ],
        'busids-xhci': [
            'device | USB\\VID_1234&PID_000C&REV_0100;USB\\VID_1234&PID_000C | USB\\Class_02&SubClass_00&Prot_00;USB\\Class_02&SubClass_00;USB\\Class_02',
        ],
        'busids-ehci': [
            'device | USB\\VID_1234&PID_000C&REV_0100;USB\\VID_1234&PID_000C | USB\\Class_02&SubClass_00&Prot_00;USB\\Class_02&SubClass_00;USB\\Class_02',
        ],
    },
    'RNDIS with a second alternate-0 descriptor': {
        'windows': {"unread": [
            ['device | USB\\VID_1234&PID_000D&REV_0100;USB\\VID_1234&PID_000D | USB\\Class_02&SubClass_00&Prot_00;USB\\Class_02&SubClass_00;USB\\Class_02'],
            ['device | USB\\VID_1234&PID_000D&REV_0100;USB\\VID_1234&PID_000D | USB\\Class_02&SubClass_02&Prot_FF;USB\\Class_02&SubClass_02;USB\\Class_02'],
        ]},
        'xhci': [
            'device | USB\\VID_1234&PID_000D&REV_0100;USB\\VID_1234&PID_000D | USB\\Class_02&SubClass_00&Prot_00;USB\\Class_02&SubClass_00;USB\\Class_02',
        ],
        'ehci': [
            'device | USB\\VID_1234&PID_000D&REV_0100;USB\\VID_1234&PID_000D | USB\\Class_02&SubClass_00&Prot_00;USB\\Class_02&SubClass_00;USB\\Class_02',
        ],
        'busids-xhci': [
            'device | USB\\VID_1234&PID_000D&REV_0100;USB\\VID_1234&PID_000D | USB\\Class_02&SubClass_00&Prot_00;USB\\Class_02&SubClass_00;USB\\Class_02',
        ],
        'busids-ehci': [
            'device | USB\\VID_1234&PID_000D&REV_0100;USB\\VID_1234&PID_000D | USB\\Class_02&SubClass_00&Prot_00;USB\\Class_02&SubClass_00;USB\\Class_02',
        ],
    },
    'ECM at index 0, vendor configuration selected on EHCI': {
        'windows': {"unread": [
            ['device | USB\\VID_1234&PID_000E&REV_0100;USB\\VID_1234&PID_000E | USB\\Class_02&SubClass_00&Prot_00;USB\\Class_02&SubClass_00;USB\\Class_02'],
            ['device | USB\\VID_1234&PID_000E&REV_0100;USB\\VID_1234&PID_000E | USB\\Class_02&SubClass_06&Prot_00;USB\\Class_02&SubClass_06;USB\\Class_02'],
        ]},
        'xhci': [
            'device | USB\\VID_1234&PID_000E&REV_0100;USB\\VID_1234&PID_000E | USB\\Class_02&SubClass_00&Prot_00;USB\\Class_02&SubClass_00;USB\\Class_02',
        ],
        'ehci': [
            'device | USB\\VID_1234&PID_000E&REV_0100;USB\\VID_1234&PID_000E | USB\\Class_02&SubClass_00&Prot_00;USB\\Class_02&SubClass_00;USB\\Class_02',
        ],
        'busids-xhci': [
            'device | USB\\VID_1234&PID_000E&REV_0100;USB\\VID_1234&PID_000E | USB\\Class_02&SubClass_06&Prot_00;USB\\Class_02&SubClass_06;USB\\Class_02',
        ],
        'busids-ehci': [
            'device | USB\\VID_1234&PID_000E&REV_0100;USB\\VID_1234&PID_000E | USB\\Class_02&SubClass_00&Prot_00;USB\\Class_02&SubClass_00;USB\\Class_02',
        ],
    },
}


# ---------------------------------------------------------------- the INF

def sections_of(text_):
    """{section name in lower case: [its lines, comments and blanks left
    out]}; sections of one name in any case merged, as Windows merges them."""
    sections, current = {}, None
    for raw in text_.split("\r\n"):
        line = raw.split(";", 1)[0].strip()
        if not line:
            continue
        m = re.fullmatch(r"\[([^\]]+)\]", line)
        if m:
            current = m.group(1).strip().lower()
            sections.setdefault(current, [])
        elif current is not None:
            sections[current].append(line)
    return sections


def check_bytes(data, label, devices=None, expect=None):
    """Returns (checks made, failures, gap lines) for one INF."""
    devices = DEVICES if devices is None else devices
    expect = EXPECT if expect is None else expect
    checks, fails, gaps = [0], [], []

    def want(condition, message):
        checks[0] += 1
        if not condition:
            fails.append("%s: %s" % (label, message))

    bad = None
    for i, b in enumerate(data):
        if b >= 0x80 or (b < 0x20 and b not in (0x09, 0x0A, 0x0D)) or b == 0x7F:
            bad = "offset %d: byte 0x%02x" % (i, b)
        elif b == 0x0D and data[i + 1:i + 2] != b"\n":
            bad = "offset %d: CR not followed by LF" % i
        elif b == 0x0A and (i == 0 or data[i - 1] != 0x0D):
            bad = "offset %d: LF not preceded by CR" % i
        if bad:
            break
    want(bad is None, "the text is ASCII with CRLF (%s)" % bad)
    if bad:
        return checks[0], fails, gaps

    # The class-02 rule's device header guards, as RdcuUsbIdCdc has them.
    for what, dev, want_ in CDC_GUARDS:
        try:
            got = cdc_triple(True, dev, RNDIS_CFG)
        except IndexError:
            got = "a read past the bytes"
        want(got == want_, "the class-02 rule on %s gives %s, not %s"
             % (what, got, want_))

    # The devices first: their descriptors, then their ids each way against
    # the ids written down.
    usable = []
    want(sorted(d[0] for d in devices) == sorted(expect),
         "every device has its ids written down, and only they")
    for name, rndis, dev, cfgs in devices:
        faults = check_fixture(dev, cfgs)
        want(not faults, "fixture %s: %s" % (name, faults))
        if faults or name not in expect:
            continue
        ok = True
        at = EHCI_INDEX.get(name, 0)
        for scheme in SCHEMES:
            got = ids_of(dev, cfgs, scheme, ehci_index=at)
            same = got == expect[name].get(scheme)
            want(same, "fixture %s: the %s ids are %s, written down %s"
                 % (name, scheme, got, expect[name].get(scheme)))
            ok = ok and same
        # On Windows 98 SE, ME and an unsure system the bus-id change keeps
        # the base ids: the ids written down for the buses as they are.
        for scheme, base in (("busids-xhci", "xhci"), ("busids-ehci", "ehci")):
            got = ids_of(dev, cfgs, scheme, nt=False, ehci_index=at)
            want(got == expect[name].get(base),
                 "fixture %s: the %s ids on 9x are %s, written down %s"
                 % (name, scheme, got, expect[name].get(base)))
        if ok:
            usable.append((name, rndis, dev, cfgs, expect[name]))

    sections = sections_of(data.decode("ascii"))
    wanted = {"version", "manufacturer", "controlflags", "strings"} | \
        {"models." + x.lower() for x in DECORATIONS} | \
        {x.lower() for x in INSTALL}
    for s in sorted(set(sections) - wanted):
        want(False, "[%s] is not one of the INF's own sections (a decorated "
             "install section would be chosen ahead of its base)" % s)
    want(sections.get("manufacturer") ==
         ["%Provider%=Models," + ",".join(DECORATIONS)],
         "[Manufacturer] is %Provider%=Models with the six decorations")
    want("models" not in sections,
         "no undecorated [Models]: no model for Windows 2000, and none "
         "binding the NDIS 5 section on 7")
    for inst, lines_ in sorted(INSTALL.items()):
        have = sections.get(inst.lower(), [])
        for line in lines_:
            want(have.count(line) == 1, "[%s] has %s exactly once" % (inst, line))
        for line in have:
            want(line in lines_,
                 "[%s]: %s is not one of its directives" % (inst, line))
    for deco in DECORATIONS:
        name = "Models." + deco
        seven = deco.endswith(".6.1")
        install = "Rndis6" if seven else "Rndis5"
        lines = sections.get(name.lower())
        want(lines is not None, "[%s] is present" % name)
        if lines is None:
            continue
        ids = []
        for line in lines:
            m = re.fullmatch(r"%Rndis%=([A-Za-z0-9]+),(\S+)", line)
            want(m is not None, "[%s]: %r is %%Rndis%%=<section>,<id>"
                 % (name, line))
            if m is None:
                continue
            want(m.group(1) == install, "[%s]: %r installs %s"
                 % (name, line, install))
            ids.append(m.group(2))
        allowed = [i for i in CLASS_IDS if not (seven and i == SEVEN_LEAVES)]
        for i in ids:
            want(i in allowed, "[%s]: %s is an RNDIS class id with its "
                 "protocol" % (name, i))
        for i in allowed:
            want(ids.count(i) == 1, "[%s]: %s listed once" % (name, i))

        listed = {i.upper() for i in ids}
        for fname, rndis, dev, cfgs, exp in usable:
            for scheme in SCHEMES:
                alts = variants(exp[scheme])
                hits = []
                for alt in alts:
                    h = []
                    for n in alt:
                        kind, hw, compat = parse(n)
                        h += [(kind, i) for i in hw + compat if i.upper() in listed]
                    hits.append(h)
                if not rndis:
                    for h in hits:
                        want(not h, "[%s] binds %s under %s ids by %s"
                             % (name, fname, scheme, h))
                    continue
                if len(alts) > 1:
                    continue            # unread: nothing asserted
                h = hits[0]
                want(all(kind != "parent" for kind, _ in h),
                     "[%s] binds the composite parent of %s under %s ids"
                     % (name, fname, scheme))
                if seven and "EF/04/01" in fname:
                    want(not h, "[%s] binds %s, left to rndiscmp.inf"
                         % (name, fname))
                elif scheme in GAP_OF.get(fname, ()):
                    want(not h, "[%s] binds %s under %s ids: the gap of "
                         "record 0100 has closed; update GAP_OF" % (name, fname, scheme))
                    if deco == DECORATIONS[0]:
                        gaps.append("%s under %s ids" % (fname, scheme))
                else:
                    want(bool(h), "[%s] does not bind %s under %s ids"
                         % (name, fname, scheme))
    return checks[0], fails, gaps


# ---------------------------------------------------------------- altered copies

def add_line(section, line):
    def mutate(data):
        head = ("[%s]\r\n" % section).encode("ascii")
        if head not in data:
            raise ValueError("no [%s]" % section)
        return data.replace(head, head + line.encode("ascii") + b"\r\n", 1)
    return mutate


def drop_line(section, ident):
    def mutate(data):
        text_ = data.decode("ascii")
        head = "[%s]\r\n" % section
        at = text_.index(head) + len(head)
        end = text_.find("\r\n[", at)
        end = len(text_) if end < 0 else end
        lines = text_[at:end].split("\r\n")
        lines.remove(next(l for l in lines if l.endswith(ident)))
        return (text_[:at] + "\r\n".join(lines) + text_[end:]).encode("ascii")
    return mutate


def append(block):
    def mutate(data):
        return data + b"\r\n" + block.encode("ascii") + b"\r\n"
    return mutate


def replace(old, new):
    def mutate(data):
        if old.encode("ascii") not in data:
            raise ValueError("%r not found" % old)
        return data.replace(old.encode("ascii"), new.encode("ascii"), 1)
    return mutate


R5 = "%Rndis%=Rndis5,"
# (name, the change, a text the failures must include: caught for its reason)
MUTANTS = (
    ("the hardware id 0525:A4A2", add_line(
        "Models.NTx86.5.1", R5 + "USB\\VID_0525&PID_A4A2"),
     "binds 0525:A4A2 with ECM first under windows ids"),
    ("device class line 02/00/00", add_line(
        "Models.NTx86.5.1", R5 + "USB\\Class_02&SubClass_00&Prot_00"),
     "binds Arduino Uno, CDC-ACM under xhci ids"),
    ("device class line 02/00", add_line(
        "Models.NTamd64", R5 + "USB\\Class_02&SubClass_00"),
     "binds Linux Ethernet gadget, CDC-ECM under ehci ids"),
    ("ACM class line without protocol", add_line(
        "Models.NTx86.6.0", R5 + "USB\\Class_02&SubClass_02"),
     "binds Arduino Uno, CDC-ACM under busids-xhci ids"),
    ("class 02 alone", add_line("Models.NTamd64.6.0", R5 + "USB\\Class_02"),
     "binds composite, ECM association 02/06/00 under windows ids"),
    ("ECM class line", add_line(
        "Models.NTx86.5.1", R5 + "USB\\Class_02&SubClass_06&Prot_00"),
     "binds 0525:A4A2 with ECM first under busids-ehci ids"),
    ("ACM class line", add_line(
        "Models.NTx86.5.1", R5 + "USB\\Class_02&SubClass_02&Prot_01"),
     "binds STM32 virtual COM port, CDC-ACM under busids-xhci ids"),
    ("composite parent class line", add_line(
        "Models.NTx86.5.1", R5 + "USB\\DevClass_EF&SubClass_02&Prot_01"),
     "binds composite, ACM association 02/02/01 under windows ids"),
    ("composite parent id", add_line(
        "Models.NTx86.5.1", R5 + "USB\\COMPOSITE"),
     "binds the composite parent of phone tethering"),
    ("RDC composite parent id", add_line(
        "Models.NTx86.5.1", R5 + "USB\\RDCUXHCI_COMPOSITE"),
     "binds the composite parent of phone tethering, association E0/01/03 "
     "under xhci ids"),
    ("02/02/FF gone from Vista x86", drop_line(
        "Models.NTx86.6.0", ",USB\\Class_02&SubClass_02&Prot_FF"),
     "does not bind QEMU usb-net, RNDIS configuration first under busids-xhci"),
    ("E0/01/03 gone from XP x64", drop_line(
        "Models.NTamd64", ",USB\\Class_E0&SubClass_01&Prot_03"),
     "does not bind phone tethering, association E0/01/03"),
    ("EF/01/01 gone from 7 x64", drop_line(
        "Models.NTamd64.6.1", ",USB\\Class_EF&SubClass_01&Prot_01"),
     "does not bind composite, interface EF/01/01 under windows ids"),
    ("EF/04/01 gone from XP x86", drop_line(
        "Models.NTx86.5.1", ",USB\\Class_EF&SubClass_04&Prot_01"),
     "does not bind composite, association EF/04/01"),
    ("EF/04/01 on 7 x86", add_line(
        "Models.NTx86.6.1", "%Rndis%=Rndis6,USB\\Class_EF&SubClass_04&Prot_01"),
     "binds composite, association EF/04/01, left to rndiscmp.inf"),
    ("EF/04/01 on 7 x64", add_line(
        "Models.NTamd64.6.1", "%Rndis%=Rndis6,USB\\Class_EF&SubClass_04&Prot_01"),
     "[Models.NTamd64.6.1] binds composite, association EF/04/01"),
    ("the NDIS 6 section on XP", replace(
        "[Models.NTx86.5.1]\r\n%Rndis%=Rndis5,USB\\Class_02&SubClass_02&Prot_FF",
        "[Models.NTx86.5.1]\r\n%Rndis%=Rndis6,USB\\Class_02&SubClass_02&Prot_FF"),
     "installs Rndis5"),
    ("undecorated Models", replace(
        "[ControlFlags]", "[Models]\r\n" + R5 + "USB\\Class_02&SubClass_02&Prot_FF"
        "\r\n\r\n[ControlFlags]"),
     "no undecorated [Models]"),
    ("Needs of the NDIS 6 section", replace(
        "Needs=usbrndis6.ndi\r\n", "Needs=usb_rndis.ndi\r\n"),
     "[Rndis6] has Needs=usbrndis6.ndi exactly once"),
    ("a second Needs in the NDIS 6 section", add_line(
        "Rndis6", "Needs=usb_rndis.ndi"),
     "[Rndis6]: Needs=usb_rndis.ndi is not one of its directives"),
    ("Include twice in a service section", add_line(
        "Rndis5.Services", "Include=netrndis.inf"),
     "[Rndis5.Services] has Include=netrndis.inf exactly once"),
    ("*IfType gone on 7", drop_line("Rndis6", "*IfType=6"),
     "[Rndis6] has *IfType=6 exactly once"),
    ("*PhysicalMediaType 99 on 7", replace(
        "*PhysicalMediaType=14", "*PhysicalMediaType=99"),
     "[Rndis6] has *PhysicalMediaType=14 exactly once"),
    ("*MediaType gone on 7", drop_line("Rndis6", "*MediaType=0"),
     "[Rndis6] has *MediaType=0 exactly once"),
    ("a second Needs in [rndis6] at the end", append(
        "[rndis6]\r\nNeeds=usb_rndis.ndi"),
     "[Rndis6]: Needs=usb_rndis.ndi is not one of its directives"),
    ("EF/04/01 in [models.ntamd64.6.1] at the end", append(
        "[models.ntamd64.6.1]\r\n%Rndis%=Rndis6,USB\\Class_EF&SubClass_04&Prot_01"),
     "[Models.NTamd64.6.1] binds composite, association EF/04/01"),
    ("[Rndis6.NTamd64] override", append(
        "[Rndis6.NTamd64]\r\nInclude=netrndis.inf\r\nNeeds=usb_rndis.ndi"),
     "[rndis6.ntamd64] is not one of the INF's own sections"),
    ("[Rndis5.Services.NTx86] override", append(
        "[Rndis5.Services.NTx86]\r\nInclude=netrndis.inf"),
     "[rndis5.services.ntx86] is not one of the INF's own sections"),
    ("LF line end", replace("[Strings]\r\n", "[Strings]\n"),
     "LF not preceded by CR"),
)


def named(devices, name):
    return next(d for d in devices if d[0] == name)


def swap_configs(devices, expect):
    named(devices, "QEMU usb-net, RNDIS configuration first")[3].reverse()


def one_config(devices, expect):
    d = named(devices, "class 0, two configurations, RNDIS first")
    d[2][17] = 1
    del d[3][1]


def short_total(devices, expect):
    named(devices, "Arduino Uno, CDC-ACM")[3][0][2] -= 1


def written_down(devices, expect):
    e = expect["phone tethering, association E0/01/03"]
    e["ehci"] = e["ehci"][1:]


def config_count(devices, expect):
    named(devices, "STM32 virtual COM port, CDC-ACM")[2][17] = 2


def model(key, value):
    def change(devices, expect):
        MODEL[key] = value
    return change


def formatter(key, value):
    def change(devices, expect):
        FMT[key] = value
    return change


# Changes to the devices, the ids written down, or the models' id formatter
# (restored after each run).
FIXTURE_MUTANTS = (
    ("QEMU's configurations in the other order", swap_configs,
     "fixture QEMU usb-net, RNDIS configuration first: the windows ids"),
    ("one configuration: Windows splits it", one_config,
     "fixture class 0, two configurations, RNDIS first: the windows ids"),
    ("wTotalLength one short", short_total,
     "fixture Arduino Uno, CDC-ACM: ['wTotalLength"),
    ("no parent written down for rdcuehci.sys", written_down,
     "fixture phone tethering, association E0/01/03: the ehci ids"),
    ("bNumConfigurations wrong", config_count,
     "bNumConfigurations 2, 1 configurations"),
    ("the CDC rule without its class-02 first interface test",
     model("cdc_first_class", False),
     "fixture class 02, vendor interface first: the busids-xhci ids"),
    ("the CDC rule taking a second alternate-0 descriptor",
     model("cdc_dup_alt0", False),
     "fixture RNDIS with a second alternate-0 descriptor: the busids-xhci ids"),
    ("the CDC rule on 9x too", model("cdc_nt_only", False),
     "fixture QEMU usb-net, RNDIS configuration first: the busids-xhci ids on 9x"),
    ("the class-02 rule without its device header guards",
     model("cdc_device_header", False),
     "the class-02 rule on a descriptor of type 2 gives"),
    ("rdcuehci.sys reading configuration index 0", model("ehci_enum_index", False),
     "fixture ECM at index 0, vendor configuration selected on EHCI: the busids-ehci ids"),
    ("Windows' observed shape on a malformed configuration",
     model("windows_sound_only", False),
     "fixture RNDIS with a second alternate-0 descriptor: the windows ids"),
    ("composite ids on NT for two configurations",
     model("composite_one_config", False),
     "fixture split refused, two configurations (interface 32): the busids-ehci ids"),
    ("rdcuehci.sys with the busids composite test", model("ehci_composite", "header"),
     "fixture split refused, two configurations (interface 32): the ehci ids"),
    ("formatter: three-digit MI", formatter("mi", "&MI_%03X"),
     "fixture phone tethering, association E0/01/03: the windows ids"),
    ("formatter: REVV", formatter("rev", "&REVV_%04X"),
     "fixture QEMU usb-net, RNDIS configuration first: the xhci ids"),
    ("formatter: lower-case class hex", formatter(
        "class", "USB\\%s_%02x&SubClass_%02x&Prot_%02x"),
     "fixture composite, association EF/04/01: the windows ids"),
    ("formatter: no RDC parent stem", formatter("parent", "USB\\COMPOSITE"),
     "fixture composite, ACM association 02/02/01: the busids-xhci ids"),
)


def write_fixtures(folder):
    os.makedirs(folder, exist_ok=True)
    for i, (name, rndis, dev, cfgs) in enumerate(DEVICES):
        doc = {"format": 2, "name": name, "rndis": rndis,
               "device": " ".join("%02X" % b for b in dev),
               "configurations": [" ".join("%02X" % b for b in c) for c in cfgs],
               "ehci_index": EHCI_INDEX.get(name, 0),
               "ids": EXPECT[name]}
        path = os.path.join(folder, "%02d-%s.json" % (
            i + 1, re.sub(r"[^a-z0-9]+", "-", name.lower()).strip("-")))
        with open(path, "w", newline="\r\n") as handle:
            json.dump(doc, handle, indent=1)
            handle.write("\n")
    print("wrote %d fixtures to %s" % (len(DEVICES), folder))
    return 0


def replay(folder):
    """Failures of the fixtures written to `folder`, each device's ids made
    again from its exported bytes and configuration index, against its
    exported ids."""
    fails = []
    names = sorted(n for n in os.listdir(folder) if n.endswith(".json"))
    if len(names) != len(DEVICES):
        fails.append("%d fixtures in %s, %d devices" % (len(names), folder,
                                                       len(DEVICES)))
    for n in names:
        with open(os.path.join(folder, n)) as handle:
            doc = json.load(handle)
        dev = [int(b, 16) for b in doc["device"].split()]
        cfgs = [[int(b, 16) for b in c.split()] for c in doc["configurations"]]
        for scheme in SCHEMES:
            got = ids_of(dev, cfgs, scheme, ehci_index=doc.get("ehci_index", 0))
            if got != doc["ids"][scheme]:
                fails.append("replay %s: the %s ids differ" % (n, scheme))
    return fails


def replay_roundtrip(drop_index=False):
    """Write the fixtures to a temporary folder and replay them."""
    import tempfile
    with tempfile.TemporaryDirectory() as folder:
        with open(os.devnull, "w") as quiet:
            saved, sys.stdout = sys.stdout, quiet
            try:
                write_fixtures(folder)
            finally:
                sys.stdout = saved
        if drop_index:
            for n in os.listdir(folder):
                path = os.path.join(folder, n)
                with open(path) as handle:
                    doc = json.load(handle)
                doc.pop("ehci_index", None)
                with open(path, "w") as handle:
                    json.dump(doc, handle)
        return replay(folder)


def main(argv):
    parser = argparse.ArgumentParser(
        description="Check the RNDIS INF's model lines and what they bind.")
    parser.add_argument("--inf", default=DEFAULT_INF, help="the INF to check")
    parser.add_argument("--self-test", action="store_true",
                        help="also check altered copies, each of which must "
                             "be caught")
    parser.add_argument("--write-fixtures", metavar="DIR",
                        help="write the devices as JSON and stop")
    parser.add_argument("--replay", metavar="DIR",
                        help="replay fixtures written by --write-fixtures")
    args = parser.parse_args(argv)
    if args.write_fixtures:
        return write_fixtures(args.write_fixtures)
    if args.replay:
        fails = replay(args.replay)
        for f in fails:
            print("FAIL: " + f)
        print(("FAIL" if fails else "OK") + ": check-rndisinf replay: %s, %d "
              "failures" % (args.replay, len(fails)))
        return 1 if fails else 0

    path = os.path.normpath(args.inf)
    try:
        with open(path, "rb") as handle:
            data = handle.read()
    except OSError as error:
        print("FAIL: cannot read %s: %s" % (path, error))
        return 1
    label = os.path.basename(path)
    checks, fails, gaps = check_bytes(data, label)
    for failure in fails:
        print("FAIL: " + failure)
    for gap in gaps:
        print("gap (record 0100, section 2): unbound: " + gap)
    if not args.self_test:
        if fails:
            print("check-rndisinf: %d checks, %d failures" % (checks, len(fails)))
            return 1
        print("OK: check-rndisinf: %s, %d checks, %d devices, no failures"
              % (label, checks, len(DEVICES)))
        return 0

    bad = 1 if fails else 0
    # The exported fixtures replay to the same ids, and not without their
    # EHCI configuration index.
    for f in replay_roundtrip():
        print("FAIL: " + f)
        bad += 1
    if not any("busids-ehci" in f for f in replay_roundtrip(drop_index=True)):
        print("FAIL: fixtures exported without ehci_index replay unchanged")
        bad += 1
    caught = 0
    cases = [(n, m, r, None) for n, m, r in MUTANTS] + \
        [(n, None, r, f) for n, f, r in FIXTURE_MUTANTS]
    saved, saved_model = dict(FMT), dict(MODEL)
    for name, mutate, reason, fix in cases:
        devices, expect = DEVICES, EXPECT
        try:
            altered = mutate(data) if mutate else data
            if fix:
                devices, expect = copy.deepcopy(DEVICES), copy.deepcopy(EXPECT)
                fix(devices, expect)
            found = check_bytes(altered, "altered copy: " + name, devices,
                                expect)[1]
        except (ValueError, StopIteration) as error:
            print("FAIL: altered copy %r could not be made: %s" % (name, error))
            bad += 1
            continue
        finally:
            FMT.clear()
            FMT.update(saved)
            MODEL.clear()
            MODEL.update(saved_model)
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
        print("FAIL: check-rndisinf self-test: %d checks on the INF, %d "
              "failures; %d of %d altered copies caught"
              % (checks, len(fails), caught, len(cases)))
        return 1
    print("OK: check-rndisinf self-test: %d checks on the INF, no failures; "
          "%d of %d altered copies caught (%d of the INF, %d of the devices, "
          "the switches and the formatter)" % (checks, caught, len(cases), len(MUTANTS),
                                  len(FIXTURE_MUTANTS)))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
