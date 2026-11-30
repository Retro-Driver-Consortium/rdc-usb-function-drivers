"""Host tests for the physical storage rig. No guest or QMP connection.

Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
"""

import io
from pathlib import Path
import struct
from types import SimpleNamespace
import unittest
from unittest.mock import Mock, patch

import realmsc as ro
import stochecks as sc
import stowdm


BOT = (0, 0, 8, 6, 80)
UAS = (0, 1, 8, 6, 98)
CONFIG = bytes((9, 2, 27, 0, 1, 1, 0, 128, 50,
                9, 4, 0, 0, 0, 8, 6, 80, 0,
                9, 4, 0, 1, 0, 8, 6, 98, 0))


def reading(device, system="xp", controller="ehci"):
    vid, pid, _ = ro.DEVICES[device]
    units = ro.UNIT_TYPES[device]
    lines = []
    for target, kind in enumerate(units):
        lines.append("RO inquiry %d %02x" % (target, kind))
        if kind == 5:
            lines.append("RO no-medium %d" % target)
        else:
            lines += ["RO capacity %d 000000000000ffff 512" % target, "RO read %d 2 1024" % target]
    com = ["E0 CHECK install-sys PASS", "E0 CHECK install-inf PASS", "E0 CHECK real-usbstor PASS",
           "E0 CHECK real-hcd PASS " + ro.HCD[system][controller]]
    if (system, controller) == ("2000", "ehci"):
        com.insert(0, "E0 CHECK ehci-usbd PASS")
    return {
        "host": {"device": device, "real_attach": "Port 1, Speed 480 Mb/s, ID: stdev",
                 "interfaces": [BOT, UAS]},
        "com": com,
        "debugcon": "msc %04x:%04x interface 0: mass storage, subclass 06 protocol 50, %d LUN(s), 64 KB per command"
                    % (vid, pid, len(units)),
        "tree": {"tree-st1": "3 | status=0180600A | problem=0 | USB\\VID_%04X&PID_%04X\\TEST | storage" % (vid, pid)},
        "logs": {"realmsc": "\n".join(lines)},
    }


def verdict(t, system="xp", controller="ehci"):
    return sc.verdict(stowdm.evaluate(system, controller, "msc", t), True)


def capture(order, data, status=0, request=2, link=220):
    header = struct.pack(order + "IHHIIII", 0xa1b2c3d4, 2, 4, 0, 0, 65536, link)
    submit, complete = bytearray(64), bytearray(64)
    submit[8:11], complete[8:11] = b"S\x02\x80", b"C\x02\x80"
    submit[40:48] = bytes((128, 6, 0, request, 0, 0, len(data), 0))
    struct.pack_into(order + "i", complete, 28, status)
    return (header + struct.pack(order + "IIII", 0, 0, 64, 64) + submit +
            struct.pack(order + "IIII", 0, 0, 64 + len(data), 64 + len(data)) + complete + data)


class BootReading:
    def __init__(self, a):
        self.a = a
        self.dir = "unused"
        self.qmp = 7


def boot_rig(q, base=BootReading, system="2000", device="sdu3"):
    reading_type = stowdm.make_reading(SimpleNamespace(Reading=base), q)
    return reading_type(SimpleNamespace(case="msc", controller="ehci", guest=system, device=device))


class RealStorageTest(unittest.TestCase):
    def test_all_18_legs(self):
        for system, controllers in ro.HCD.items():
            for controller, hcd in controllers.items():
                with self.subTest(system=system, controller=controller):
                    winpkg = "rdcu" if controller == "ehci" else False
                    cmd = stowdm.leg_text("nt", "msc", system, winpkg=winpkg, real_hcd=hcd)
                    self.assertEqual("RDCUINST.EXE" in cmd, bool(winpkg))
                    self.assertEqual('if not "%WRC%"=="0" if not "%WRC%"=="3" goto fail' in cmd, bool(winpkg))
                    self.assertEqual(cmd.count("E0 WANT plug "), 1)
                    self.assertNotIn("RAND1.BIN", cmd)
                    self.assertNotIn("TESTDATA.BIN", cmd)
                    self.assertEqual(cmd.count("\nif errorlevel 1 goto fail\n"), 5)
                    stage, probe = cmd.split("\n:read\n")
                    self.assertLess(stage.index("E0STRO.VBS disable"), stage.index("E0 EXIT install 0"))
                    self.assertLess(probe.index("E0STRO.VBS"), probe.index("E0HCD.VBS " + hcd))
                    self.assertLess(probe.index("E0 CHECK real-hcd PASS " + hcd), probe.index("E0 WANT plug realmsc"))
                    self.assertLess(probe.index("E0 WANT plug realmsc"), probe.index("RDCUMRO.EXE"))
                    for device in ro.DEVICES:
                        with self.subTest(device=device):
                            self.assertEqual(verdict(reading(device, system, controller), system, controller), 0)

    def test_required_evidence(self):
        t = reading("sdu3")
        for field, bad in (("com", t["com"][:-1]),
                           ("com", t["com"][:-1] + ["E0 CHECK real-hcd PASS usbuhci"]),
                           ("com", [line for line in t["com"] if "real-usbstor" not in line]),
                           ("debugcon", t["debugcon"].replace("5408", "55ab")),
                           ("debugcon", t["debugcon"].replace("protocol 50", "protocol 62")),
                           ("debugcon", t["debugcon"].replace("1 LUN", "2 LUN")),
                           ("tree", {"tree-st1": t["tree"]["tree-st1"].replace("problem=0", "problem=10")}),
                           ("logs", {"realmsc": t["logs"]["realmsc"].replace("2 1024", "2 1023")}),
                           ("logs", {"realmsc": t["logs"]["realmsc"].replace("RO inquiry 0 00\n", "")})):
            with self.subTest(field=field, bad=bad):
                changed = dict(t, **{field: bad})
                self.assertEqual(verdict(changed), 1)

    def test_2000_ehci_requires_usbd_repair(self):
        t = reading("sdu3", "2000", "ehci")
        t["com"].remove("E0 CHECK ehci-usbd PASS")
        self.assertEqual(verdict(t, "2000", "ehci"), 1)

    def test_2000_ehci_boot_requires_setup_pass(self):
        q = Mock()
        base = type("Reading", (BootReading,), {"start": Mock()})
        rig = boot_rig(q, base)
        for lines in (["E0 SETUP OK nt"],
                      ["E0 CHECK ehci-usbd PASS", "E0 CHECK ehci-usbd FAIL missing"]):
            q.serial_lines.return_value = lines
            with self.assertRaisesRegex(RuntimeError, "ehci-usbd PASS"):
                rig.start("b1")
        base.start.assert_not_called()
        with patch.object(stowdm.threading, "Thread"):
            rig.start("setup")
            q.serial_lines.return_value = ["E0 CHECK ehci-usbd PASS", "E0 SETUP OK nt"]
            rig.start("b1")
        self.assertEqual([call.args[-1] for call in base.start.call_args_list], ["setup", "b1"])

    def test_xp_ehci_boot_skips_usbd_gate(self):
        q = Mock()
        base = type("Reading", (BootReading,), {"start": Mock()})
        rig = boot_rig(q, base, system="xp")
        with patch.object(stowdm.threading, "Thread"):
            self.assertIs(rig.start("b1"), base.start.return_value)
        base.start.assert_called_once_with(rig, "b1")
        q.serial_lines.assert_not_called()

    def test_constructor_selects_storage_silence_limit(self):
        for device in ro.DEVICES:
            with self.subTest(device=device):
                rig = boot_rig(Mock(), device=device)
                self.assertTrue(rig.real_storage)
                self.assertEqual(rig.quiet_limit, 300)
        for device in (None, "model", "storejet"):
            with self.subTest(device=device):
                rig = boot_rig(Mock(), device=device)
                self.assertFalse(rig.real_storage)
                self.assertEqual(rig.quiet_limit, 1200)

    def test_real_storage_silence_stops_boot_and_prevents_retry(self):
        q = Mock()
        rig = boot_rig(q)
        rig.note, rig.shot = Mock(), Mock()
        boot = ["E0 BOOT nt"]
        progress = boot + ["E0 WANT plug realmsc"]
        q.serial_lines.side_effect = [[], [], [], boot, progress, progress, progress]
        proc = Mock()
        proc.poll.return_value = None
        clocks = [0, 15, 300, 1200, 1485, 1500, 1799, 1800]
        with patch.object(stowdm.time, "sleep"), patch.object(stowdm.time, "monotonic", side_effect=clocks):
            rig.watch(proc, "b1")
        self.assertEqual(rig.silent, {"boot": "b1", "after": progress[-1], "seconds": 300})
        rig.shot.assert_called_once_with("b1-silent")
        q.stop_qemu.assert_called_once_with(proc, rig.qmp)
        with self.assertRaisesRegex(RuntimeError, "no further start"):
            rig.start("b2")

    def test_extra_inquiry_target_fails(self):
        for device in ro.DEVICES:
            with self.subTest(device=device):
                t = reading(device)
                t["logs"]["realmsc"] += "\nRO inquiry 1 00"
                self.assertEqual(verdict(t), 1)

    def test_optical_medium_and_toc(self):
        t = reading("vbd")
        log = "RO inquiry 0 05\nRO capacity 0 000000000002ffff 2048\nRO read 0 2 4096"
        t["logs"]["realmsc"] = log
        self.assertEqual(verdict(t), 1)
        t["logs"]["realmsc"] += "\nRO toc 0 1 1 20"
        self.assertEqual(verdict(t), 0)
        t["logs"]["realmsc"] = log + "\nRO toc 0 1 1 3"
        self.assertEqual(verdict(t), 1)

    def test_speed_refusal_absence_and_libusb(self):
        t = reading("vbd")
        t["host"]["real_attach"] = None
        t["host"]["real_attach_error"] = "device not found"
        self.assertEqual(verdict(t), 1)
        t["host"]["speed_refused"] = "Warning: speed mismatch trying to attach"
        t["logs"] = {}
        rows = stowdm.evaluate("xp", "ehci", "msc", t)
        self.assertEqual(sc.verdict(rows, True), 0)
        self.assertIn(("storage", "not_read"), [(r["check"], r["verdict"]) for r in rows])
        t["host"]["libusb_other"] = ["b2: libusb I/O error"]
        self.assertEqual(verdict(t), 1)

    def test_reports_both_descriptor_outcomes(self):
        t = reading("sd32")
        for interfaces, word in (([BOT, UAS], "UAS interface/alternate"),
                                 ([BOT], "no UAS interface"), (None, "no complete configuration")):
            with self.subTest(interfaces=interfaces):
                t["host"]["interfaces"] = interfaces
                row = next(r for r in ro.checks("xp", "ehci", "sd32", t) if r["check"] == "uas-descriptor")
                self.assertEqual(row["verdict"], "pass" if interfaces else "fail")
                self.assertIn(word, row["why"])

    def test_configuration_capture(self):
        for order in ("<", ">"):
            for data, status, request, link, trim, want in (
                    (CONFIG, 0, 2, 220, 0, [BOT, UAS]),
                    (CONFIG[:9], 0, 2, 220, 0, None),
                    (CONFIG, -121, 2, 220, 0, None),
                    (CONFIG, 0, 1, 220, 0, None),
                    (CONFIG, 0, 2, 1, 0, None),
                    (CONFIG, 0, 2, 220, 1, None)):
                with self.subTest(order=order, data=data, status=status, link=link, trim=trim):
                    raw = capture(order, data, status, request, link)
                    with patch("builtins.open", return_value=io.BytesIO(raw[:-trim] if trim else raw)):
                        self.assertEqual(ro.capture_interfaces("usbhost.pcap"), want)
        self.assertIsNone(ro.descriptor_interfaces(CONFIG[:9] + b"\x00" + CONFIG[10:]))
        self.assertIsNone(ro.descriptor_interfaces(CONFIG[:18] + b"\x08" + CONFIG[19:]))

    def test_inf_only_binds_selected_id(self):
        template = Path(stowdm.TEST_INF).read_bytes().decode("ascii")
        package = ro.hardware_inf(template, ro.DEVICES)
        self.assertEqual(package.count("%Stor%=Stor,"), 3)
        for device, (vid, pid, _) in ro.DEVICES.items():
            with self.subTest(device=device):
                narrowed = ro.hardware_inf(package, [device])
                self.assertEqual(narrowed.count("%Stor%=Stor,"), 1)
                self.assertIn("%%Stor%%=Stor,USB\\VID_%04X&PID_%04X\r\n" % (vid, pid), narrowed)
        with self.assertRaises(ValueError):
            ro.hardware_inf("[Version]\r\n", ro.DEVICES)

    def test_attach_refuses_unverified_boot_and_runs_once(self):
        q = Mock()
        q.qmp.return_value = {}
        q.hmp.return_value = reading("sdu3")["host"]["real_attach"]
        reading_type = stowdm.make_reading(SimpleNamespace(Reading=object), q)
        rig = object.__new__(reading_type)
        rig.a = SimpleNamespace(guest="2000")
        rig.controller, rig.device = "ohci", "sdu3"
        rig.dir, rig.boots = "unused", ["b2"]
        rig.real_capture, rig.real_attach, rig.libusb_stopped = None, {}, False
        rig.installed, rig.note, rig.libusb_count = Mock(return_value=True), Mock(), Mock(return_value={"other": []})
        rig.qmp = 7
        q.serial_lines.return_value = ["E0 CHECK real-hcd PASS openhci"]
        with self.assertRaisesRegex(RuntimeError, "refusing real storage"):
            rig.attach_real_storage()
        q.qmp.assert_not_called()
        q.serial_lines.return_value.append("E0 CHECK real-usbstor PASS")
        rig.attach_real_storage()
        rig.attach_real_storage()
        q.qmp.assert_called_once_with(7, "device_add", {"driver": "usb-host", "id": "stdev", "bus": "xh.0",
                                      "port": "1", "vendorid": 0x0781, "productid": 0x5408,
                                      "pcap": rig.real_capture}, allow_error=True)
        self.assertIn("ID: stdev", rig.real_attach["device"])


if __name__ == "__main__":
    unittest.main()
