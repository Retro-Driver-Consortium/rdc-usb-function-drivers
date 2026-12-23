"""Host-only checks for StoreJet, hosted hub topology and UAS optical burning."""

# Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.

import argparse
import json
import os
import re
import shutil
import struct
import subprocess
import sys
from contextlib import redirect_stdout
from io import StringIO
from pathlib import Path
from hashlib import sha256, shake_256
from types import SimpleNamespace
from uuid import uuid4
from unittest.mock import Mock, call, patch

import hubtopo as h
import run_clswdm as cls
import serinf
import stochecks as sc
import stowdm as sw
import uasburn as burn


def storejet():
    for policy, stage in (("stream", "st1"), ("force", "st1"), ("force", "st2"), ("nostream", "st1")):
        values = sw.policy_values(policy, stage)
        uas = policy == "stream"
        serial = sw.SERIAL
        suffix = "&BOT" if not uas and values["RdcUsbBulkOnlyOwnId"] else ""
        device = "USB\\VID_174C&PID_5106\\" + serial + suffix
        service = "rdcuas" if uas else "usbstor"
        regs = "\n".join("    %s    REG_DWORD    0x%x" % entry for entry in values.items())
        binding = "HKEY_LOCAL_MACHINE\\System\\CurrentControlSet\\Enum\\" + device
        logs = {"policy-" + stage: regs, "hcd-" + stage: "SERVICE_NAME: rdcuxhci\nSTATE : 4 RUNNING",
                "tree-" + stage: "3 | status=0180600A | problem=0 | " + device + " | StoreJet",
                "bind-" + stage: binding + "\n    Service    REG_SZ    " + service}
        events = ["usb_set_config dev 1, config 1, ret 0"]
        if uas:
            events += ["usb_set_interface dev 1, interface 0, altsetting 1, ret 0",
                       "usb_uas_command dev 1, tag 0x1, lun 0, TEST_UNIT_READY",
                       "usb_xhci_xfer_start 00000001: slotid 1, epid 3, streamid 1"]
        else:
            events += ["usb_msd_cmd_submit lun 0, tag 0x1, flags 0x80, len 31, data-len 64",
                       "usb_msd_send_status status 0, tag 0x1, len 13"]
        boot = {"usb": "Device 0.0, Port 1, Speed 5000 Mb/s, Product StoreJet, ID: stdev"}
        rec = {"rand_sha256": "expected", "stick_readback_sha256": {"RAND%s.BIN" % stage[-1]: "expected"}}
        t = {"logs": logs, "com": ["E0 CHECK " + stage + "-read PASS", "E0 CHECK " + stage + "-write PASS"]}

        def result(trace):
            return {check["check"]: check["verdict"]
                    for check in sc.storejet_checks(policy, stage, values, serial, boot, trace, rec, t)}

        assert set(result("\n".join(events)).values()) == {"pass"}
        assert result("\n".join(events[:-1]))[stage + ("-streams" if uas else "-bot")] == "fail"
        logs["bind-" + stage] = logs["bind-" + stage].replace(device, device + "&OTHER")
        assert result("\n".join(events))[stage + "-service"] == "fail"
        logs["tree-" + stage] = logs["tree-" + stage].replace("problem=0", "problem=10")
        assert result("\n".join(events))[stage + "-instance"] == "fail"
        boot["usb"] = boot["usb"].replace("5000", "480")
        assert result("\n".join(events))[stage + "-superspeed"] == "fail"
    base = sw.leg_text("nt", "uas", "xp", "rdcu")
    for policy, force, streams in (("stream", 0, 0), ("force", 1, 0), ("nostream", 0, 2)):
        leg = sw.storejet_leg(base, policy)
        settings = ("RdcUsbForceBulkOnly", "RdcUsbBulkOnlyOwnId", "RdcUsbXhciStreamsOff")
        plug = leg.index("E0 WANT plug storejet-st1")
        for key, value in zip(settings, (force, 1, streams)):
            assert leg.index("/v %s /t REG_DWORD /d %d" % (key, value)) < plug
        assert ("RdcUsbBulkOnlyOwnId /t REG_DWORD /d 0" in leg) == bool(force)
        assert "ren " not in leg.lower() and "usbstor.inf" not in leg.lower()
        assert leg.count("echo E0 END>COM1") == 1
        if force:
            assert r"if exist %XL%\P4.ON goto again" + "\n" + r"if exist %XL%\P3.ON goto second" in leg
            assert plug < leg.index("RdcUsbBulkOnlyOwnId /t REG_DWORD /d 0") < leg.index("\n:second\n")
            assert "goto off\n:second\n" in leg
            assert leg.index(r"echo x>%XL%\P4.ON") < leg.index("E0 WANT plug storejet-st2")
            assert leg.index("call :stick st2 300 RAND2.BIN") < leg.index("echo E0 END>COM1")
            assert "call :snap st2" in leg
        else:
            assert "\n:second\n" not in leg and "storejet-st2" not in leg
    try:
        sw.storejet_leg(base.replace(r"if exist %XL%\P3.ON goto again", ""), "force")
    except ValueError:
        pass
    else:
        raise AssertionError("force must reject a missing reboot branch in the base leg")


def topology():
    reading = h.layout("xhci", False)
    root, hubs, disks = reading
    pci = cls.W95_PCI["xhci"]["pci"]
    hs, ss = (hub[1] for hub in hubs)
    nt = (
        "0 started rdcuxhci %s \\Device\\HCD\n"
        "  1 started rdcuxhci %s [0] \\Device\\RootHub\n"
        "    2 started rdcuxhci %s [HUBHS] \\Device\\HubHS\n"
        "      3 started rdcumsc upper:sample %s [%s] \\Device\\Disk1\n"
        "    4 started rdcuxhci %s [HUBSS] \\Device\\HubSS\n"
        "      5 started rdcumsc %s [%s] \\Device\\Disk2\n"
        "    6 started rdcumsc %s [%s] \\Device\\Disk3\n"
    ) % (pci, root, hs, h.BOT_ID, h.disk_serial("HS"), ss, h.BOT_ID, h.disk_serial("SS"), h.BOT_ID,
         h.disk_serial("ROOT"))
    entries = h.nt_tree(nt)
    assert entries[3] == ((pci, root, hs, h.BOT_ID), h.disk_serial("HS"), True, "rdcumsc")
    assert not h.nt_tree(nt.replace("    2", "       2"))
    w95 = (
        "WINWDM PnP: child {root}\\0 of {pci}\\BUS: hardware ids {root}\n"
        "WINWDM PnP: child {hs}\\HUBHS of {root}\\0: hardware ids {hs}\n"
        "WINWDM PnP: child {bot}\\{serial} of {hs}\\HUBHS: hardware ids {bot}\n"
        "WINWDM PnP: {bot}\\{serial}: START_DEVICE 00000000\n"
    ).format(root=root, pci=pci, hs=hs, bot=h.BOT_ID, serial=h.disk_serial("HS"))
    assert h.w95_tree(w95) == [((pci, root, hs, h.BOT_ID), h.disk_serial("HS"), True, None)]
    cycle = "WINWDM PnP: child {root}\\0 of {hs}\\HUBHS: hardware ids {root}\n".format(root=root, hs=hs)
    assert not h.w95_tree(w95 + cycle)
    script = h.guest_lines(cls, reading, nt=True)
    for name, *_rest in disks:
        assert "if exist %%d:\\" + name + ".BIN set S=%%d" in script
        assert "ST %s-WRITE ok" % name in script
    assert "HOSTCTL tree" in script
    script95 = h.guest_lines(cls, h.layout("xhci", True), nt=False)
    labels = {line[1:] for line in script95.splitlines() if line.startswith(":")}
    assert all(len(label) <= 8 for label in labels)
    assert {line.rsplit(" goto ", 1)[1] for line in script95.splitlines() if " goto " in line} <= labels
    with patch.dict(cls.W95, {h.CASE: dict(cls.W95["msc-stick"], topology=h.layout("xhci", True))}):
        registry = cls.w95_setup_reg(h.CASE)
    assert "[HKEY_LOCAL_MACHINE\\Enum\\" + hs + "\\RDCHUB2001]" in registry
    assert "[HKEY_LOCAL_MACHINE\\Enum\\" + ss + "\\RDCHUB3001]" in registry
    assert "[HKEY_LOCAL_MACHINE\\Enum\\" + h.UAS_ID + "\\" + h.disk_serial("UAS") + "]" in registry
    assert r"[HKEY_LOCAL_MACHINE\Enum\RDCUMS\GENDISK\03EC60E8&0]" in registry
    assert r'"Driver"="Storage\\0000"' in registry
    assert '"PortDriver"="RDCUMSIO.PDR"' in registry
    assert '"RdcUsbXhciStreamsOff"=hex:00,00,00,00' in registry
    usb = usb_log(reading)
    com = "\n".join(["ST %s-%s ok" % (name, action)
                      for name, *_rest in disks for action in ("DRIVE", "READ", "WRITE")] + ["ST END"])
    logs = {"TREE.TXT": nt, "usb-topology.txt": usb, "com1.log": com}
    a = SimpleNamespace(run="fixture", system="nt40", controller="xhci", with_uas=False)
    q = SimpleNamespace(fat_read_file=lambda *_args: cls.data_files(h.CASE)["RAND.BIN"])
    with (patch.object(cls, "qemuguest", return_value=q),
          patch.object(cls, "read", side_effect=lambda path: logs.get(Path(path).name, "")),
          patch.object(Path, "write_text") as save, redirect_stdout(StringIO())):
        assert h.verdict(cls, a, "nt", reading, 0, {}, "unused") == 0
        result = json.loads(save.call_args.args[0])
        assert result["reused_uas"] == h.NT4_UAS and result["ended"]
        assert all(not check["check"].startswith("uas-") for check in result["checks"])
        logs["TREE.TXT"] = nt.replace("      3 started", "    3 started")
        assert h.verdict(cls, a, "nt", reading, 0, {}, "unused") == 1
        logs["TREE.TXT"] = nt.replace("2 started rdcuxhci", "2 started other")
        assert h.verdict(cls, a, "nt", reading, 0, {}, "unused") == 1
        logs["TREE.TXT"] = nt
        logs["usb-topology.txt"] = usb.replace("5000 Mb/s, Product model, ID: disk-ROOT",
                                              "480 Mb/s, Product model, ID: disk-ROOT")
        assert h.verdict(cls, a, "nt", reading, 0, {}, "unused") == 1


def usb_log(reading):
    _, hubs, disks = reading
    devices = [(ident, port, speed) for ident, _, port, speed, _ in hubs]
    devices += [("disk-" + name, port, speed) for name, port, speed, _, _ in disks]
    return "\n".join("Device 0.0, Port %s, Speed %d Mb/s, Product model, ID: %s" % (port, speed, ident)
                     for ident, port, speed in devices)


def w95_verdicts(run, controller, with_uas):
    reading = h.layout(controller, with_uas)
    root, hubs, disks = reading
    pci = cls.W95_PCI[controller]["pci"]
    starts = "WINWDM PnP: %s: START_DEVICE 00000000\n"
    edge = "WINWDM PnP: child %s of %s: hardware ids %s\n"
    mapping = "WINWDM PnP: rdcu%s.sys: map status 00000000, 77 imports, 0 missing\n" % controller
    keys = {root: root + r"\0"}
    debug = mapping + starts % (pci + r"\BUS") + starts % keys[root] + edge % (keys[root], pci + r"\BUS", root)
    for ident, hwid, _, _, parent in hubs:
        keys[hwid] = hwid + "\\" + h.HUB_SERIAL[ident]
        debug += edge % (keys[hwid], keys[parent], hwid) + starts % keys[hwid]
    for name, _, _, parent, hwid in disks:
        key = hwid + "\\" + h.disk_serial(name)
        debug += edge % (key, keys[parent], hwid) + starts % key
    serial = "\n".join(["ST %s-%s ok" % (name, step) for name, *_ in disks
                        for step in ("DRIVE", "READ", "WRITE")] + ["ST END"])
    logs = {"run-debugcon.log": debug, "run-serial.log": serial, "usb-topology.txt": usb_log(reading)}
    uas_checks = (
        ("uas-binding", "run-debugcon.log", "rdcumswd: UAS path bound", "rdcumswd: Bulk-Only path bound"),
        ("uas-ios", "run-debugcon.log", "rdcumswd: platform facts 00010000, upper side ios",
         "rdcumswd: platform facts 00010000, upper side nt"),
        ("uas-alt", "uas-trace.log", "usb_set_interface dev 1, interface 0, altsetting 1, ret 0",
         "usb_set_interface dev 1, interface 0, altsetting 1, ret -1"),
        ("uas-command", "uas-trace.log", "usb_uas_command dev 1, tag 0x1, lun 0, READ_10", ""),
        ("uas-streams", "uas-trace.log", "usb_xhci_xfer_start 00000001: slotid 4, epid 7, streamid 1",
         "usb_xhci_xfer_start 00000001: slotid 4, epid 7, streamid 0"),
    )
    if with_uas:
        for _, file, line, _ in uas_checks:
            logs[file] = logs.get(file, "") + "\n" + line
    a = SimpleNamespace(run=str(run), system="95osr2", controller=controller, with_uas=with_uas)
    data = cls.data_files(h.CASE)["RAND.BIN"]
    readback = Mock(return_value=data)

    def verdict(code, failed=None):
        assert h.verdict(cls, a, "w95", reading, 0, {"storage": "test"}, "img") == code
        result = json.loads((run / "result.json").read_text(encoding="ascii"))
        assert result["exit"] == code and result["package_sha256"] == {"storage": "test"}
        by_name = {check["check"]: check for check in result["checks"]}
        if failed:
            assert by_name[failed]["verdict"] == "fail"
        return by_name

    hs = keys[hubs[0][1]]
    with (patch.object(cls, "qemuguest", return_value=SimpleNamespace(fat_read_file=readback)),
          patch.object(cls, "read", side_effect=lambda path: logs.get(Path(path).name, "")),
          redirect_stdout(StringIO())):
        checks = verdict(0)
        assert "per-node driver identity is unread" in checks["hs-hub-node"]["why"]
        assert ("uas-streams" in checks) == with_uas
        assert readback.call_args_list == [call("img", str(run / (name + ".qcow2")), "RAND1.BIN", str(run))
                                           for name, *_ in disks]
        wrong = (
            ("controller", "run-debugcon.log", pci, r"PCI\VEN_0000&DEV_0000"),
            ("controller", "run-debugcon.log", starts % (pci + r"\BUS"), ""),
            ("controller", "run-debugcon.log", mapping, mapping.replace("0 missing", "1 missing")),
            ("hs-hub-node", "run-debugcon.log", starts % hs, (starts % hs).replace("00000000", "C0000001")),
            ("HS-node", "run-debugcon.log", "of %s: hardware ids %s" % (hs, h.BOT_ID),
             "of %s: hardware ids %s" % (keys[root], h.BOT_ID)),
            ("HS-speed", "usb-topology.txt", "Port 1.1, Speed 480", "Port 1.1, Speed 12"),
            ("HS-io", "run-serial.log", "ST HS-WRITE ok", "ST HS-WRITE fail"),
        )
        if with_uas:
            ss = keys[hubs[1][1]]
            wrong += uas_checks + (
                ("ss-hub-node", "run-debugcon.log", starts % ss, ""),
                ("UAS-io", "run-serial.log", "ST UAS-READ ok", ""),
            )
        for check, file, line, replacement in wrong:
            original = logs[file]
            assert line in original
            logs[file] = original.replace(line, replacement)
            verdict(1, check)
            logs[file] = original
        readback.return_value = b"wrong bytes"
        verdict(1, "HS-compare")
        readback.side_effect = struct.error("short FAT header")
        checks = verdict(2)
        assert checks["HS-compare"]["verdict"] == "not read"
        assert "short FAT header" in checks["HS-compare"]["why"]
        readback.side_effect = None
        readback.return_value = data
        logs["run-serial.log"] = serial.replace("ST END", "")
        verdict(2, "completed")


def topology_launch(run):
    ehci, xhci, uas = (h.layout(*args) for args in (("ehci", False), ("xhci", False), ("xhci", True)))
    expected_hs = "usb-hub,tt=single,id=hs-hub,bus=x1.0,port=1,serial=RDCHUB2001"
    expected_ss = "usb-hub3,id=ss-hub,bus=x1.0,port=2,serial=RDCHUB3001"
    expected_trace = ["-trace", "usb_set_interface", "-trace", "usb_uas_*",
                      "-trace", "usb_xhci_xfer_start", "-D", str(run / "uas-trace.log")]
    for reading, devices, names in ((ehci, [expected_hs], ["HS"]),
                                    (xhci, [expected_hs, expected_ss], ["HS", "SS", "ROOT"]),
                                    (uas, [expected_hs, expected_ss], ["HS", "SS", "ROOT", "UAS"])):
        args = h.device_args(run, reading)
        assert args[:2 * len(devices)] == [arg for dev in devices for arg in ("-device", dev)]
        ports = {"HS": "1.1", "SS": "2.1", "ROOT": "3", "UAS": "4"}
        tail = args[2 * len(devices):]
        for name in names:
            model = "usb-uas-storejet" if name == "UAS" else "usb-storage,removable=on"
            assert tail[:4] == [
                "-drive", "if=none,id=d%s,format=qcow2,file=%s" % (name, run / (name + ".qcow2")),
                "-device", "%s,id=disk-%s,bus=x1.0,port=%s,drive=d%s,serial=RDCHUB%s0001"
                % (model, name, ports[name], name, name),
            ]
            tail = tail[4:]
        assert tail == (expected_trace if "UAS" in names else [])
    controllers = ["ich9-usb-ehci1,id=x1", "ich9-usb-uhci1,masterbus=x1.0",
                   "qemu-xhci,id=x2,addr=0x5"]
    assert h.controller_devices(controllers) == controllers[:2] + [controllers[-1] + ",p2=4,p3=4"]
    assert h.controller_devices(cls.NT_CTL["ehci"]["dev"]) == cls.NT_CTL["ehci"]["dev"]

    q = Mock()
    with patch.object(cls, "qemuguest", return_value=q), patch.object(h, "set_disk_signature") as signature:
        h.prepare_media(cls, "img", run, uas)
    names = ("HS", "SS", "ROOT", "UAS")
    assert q.make_fat_image.call_args_list == [call("img", str(run / ("stick-" + name)),
                                                   str(run / (name + ".qcow2"))) for name in names]
    assert signature.call_args_list == [call("img", str(run / (name + ".qcow2")), h.LUN_SIGNATURE + index)
                                        for index, name in enumerate(names)]
    for name in names:
        source = run / ("stick-" + name)
        assert [f.name for f in source.iterdir()] == [name + ".BIN"]
        assert (source / (name + ".BIN")).read_bytes() == cls.data_files(h.CASE)["TESTDATA.BIN"]


def w95_launch(run):
    a = SimpleNamespace(qemu="qemu", seconds=10, port=47200)
    for controller, with_uas in (("ehci", False), ("xhci", True)):
        reading = h.layout(controller, with_uas)
        guest = Mock()
        guest.p.poll.return_value = None
        guest.q.cmd.return_value = usb_log(reading)
        ww = SimpleNamespace(W95_ARGS=["-machine", "pc"], Guest=Mock(return_value=guest))
        with (patch.object(cls, "nt_cd_image", return_value="helper.iso"),
              patch.dict(cls.W95, {h.CASE: cls.W95["msc-stick"]}),
              patch.object(cls, "CONTROLLER", [controller]), patch.dict("sys.modules", {"ntvm": Mock()}),
              patch.object(cls, "read", return_value="ST END") as read,
              patch.object(h.time, "sleep"), patch.object(h.time, "monotonic", return_value=0)):
            assert h.w95_run(cls, ww, a, str(run), ["-drive", "overlay"], reading) == 0
            assert (run / "usb-topology.txt").read_text(encoding="ascii") == usb_log(reading)
            read.assert_called_once_with(str(run / "run-serial.log"))
            guest.q.cmd.assert_called_once_with("human-monitor-command", **{"command-line": "info usb"})
            guest.shot.assert_called_once_with(str(run / "run-final.png"))
            guest.quit.assert_called_once_with()
            run_args = ww.Guest.call_args.args[1]
            assert run_args[:6] == ["-machine", "pc", "-drive", "overlay", "-boot", "c"]
            assert run_args[6:12] == [
                "-serial", "file:" + str(run / "run-serial.log"), "-debugcon", "file:" + str(run / "run-debugcon.log"),
                "-drive", "file=helper.iso,media=cdrom,if=ide,index=2,readonly=on",
            ]
            controllers = ["qemu-xhci,id=x1,addr=0x5,p2=4,p3=4"] if with_uas else cls.W95_LEG["ehci"]["dev"]
            assert run_args[12:] == [arg for dev in controllers for arg in ("-device", dev)] + h.device_args(run, reading)
            guest.reset_mock()
            guest.q.cmd.side_effect = OSError("QMP socket closed")
            try:
                h.w95_run(cls, ww, a, str(run), ["-drive", "overlay"], reading)
            except OSError:
                pass
            else:
                raise AssertionError("a lost QMP connection must reach the topology runner")
            guest.quit.assert_called_once_with()
            guest.q.cmd.side_effect = None
            read.return_value = ""
            with patch.object(h.time, "monotonic", side_effect=[0, 11]):
                assert h.w95_run(cls, ww, a, str(run), ["-drive", "overlay"], reading) == 2
            assert guest.quit.call_count == 2


def run_errors(run):
    pkg = run / "package"
    pkg.mkdir()
    (pkg / "rdcumsc.sys").write_bytes(b"storage")
    (pkg / "rdcuehci.sys").write_bytes(b"controller")
    (pkg / "rdcuboot.sys").write_bytes(b"storage controller")
    a = SimpleNamespace(system="95osr2", controller="xhci", with_uas=True, boot="boot", log_e9=False,
                        port=47200, run=str(run / "guest"), pkg=str(pkg), qemu="qemu", windows="windows")
    q = SimpleNamespace(fat_read_file=Mock(return_value=None))
    ww = SimpleNamespace(qemu_img_for=Mock(return_value="img"))
    with (patch.object(cls, "CASES", cls.CASES.copy()), patch.object(cls, "W95", cls.W95.copy()),
          patch.object(cls, "CONTROLLER", ["xhci"]), patch.object(cls, "check_package", return_value=({}, [])),
          patch.object(cls, "load_windows", return_value=(None, None, ww)) as load,
          patch.object(cls, "qemuguest", return_value=q), patch.object(h, "prepare_media"),
          patch.object(cls, "w95_go", side_effect=OSError("QMP socket closed")) as w95,
          patch.object(cls, "make_nt_run", side_effect=RuntimeError("QMP connection closed")),
          redirect_stdout(StringIO()) as stdout):
        assert h.run(cls, a) == 4 and "-LogE9" in stdout.getvalue()
        a.log_e9 = True
        assert h.run(cls, a) == 4 and "newer hosted storage package" in stdout.getvalue()
        load.assert_not_called()
        (pkg / "rdcumsc.sys").write_bytes(b"UAS path bound")
        assert h.run(cls, a) == 2
        w95.assert_called_once()
        result = json.loads((Path(a.run) / "result.json").read_text(encoding="ascii"))
        assert result["exit"] == 2 and not result["ended"] and result["reused_uas"] is None
        assert "QMP socket closed" in result["checks"][-1]["why"]
        assert sw.cmd_check(SimpleNamespace(dir=a.run)) == 4
        (pkg / "rdcumsc.sys").write_bytes(b"storage")
        a.system, a.controller, a.with_uas, a.run = "nt40", "ehci", False, str(run / "nt-guest")
        assert h.run(cls, a) == 2
        result = json.loads((Path(a.run) / "result.json").read_text(encoding="ascii"))
        assert "QMP connection closed" in result["checks"][-1]["why"]


def storejet_prepare_error(run):
    a = SimpleNamespace(windows="windows", port=47200, case="uas", system="xp", controller="xhci",
                        base="base", pkg="storage", e0cm="e0cm", winpkg="controller", winusb=None,
                        storejet_policy="force", expect_bytes=None, run=str(run / "storejet"))
    directory = Path(a.run) / "xp"
    image = directory / "disc.raw"
    reading = Mock(dir=str(directory), cleanup_proc=None)

    def prepare_error():
        directory.mkdir()
        image.touch()
        raise ValueError("StoreJet leg text changed")

    class Parent:
        def prepare(self):
            directory.mkdir()
            image.write_bytes(b"another reading")
            raise SystemExit("%s exists already: a reading starts from a new folder" % self.dir)

    cls = sw.make_reading(SimpleNamespace(Reading=Parent), None)
    collision = cls.__new__(cls)
    collision.dir = str(directory)

    exists = os.path.exists
    with (patch.object(sw, "load_windows", return_value=(None, None)),
          patch.object(sw, "winpkg_kind", return_value="rdcu"),
          patch.object(sw, "make_reading", return_value=Mock(return_value=reading)),
          patch.object(sw.os.path, "exists", side_effect=lambda path: exists(path) if Path(path).is_absolute() else True),
          patch.object(sw.time, "sleep"), redirect_stdout(StringIO()) as stdout):
        reading.prepare.side_effect = prepare_error
        remove = os.remove

        def busy_once(path):
            if Path(path) == image and not busy_once.retried:
                busy_once.retried = True
                raise PermissionError("fixture file still open")
            remove(path)

        busy_once.retried = False
        with patch.object(sw.os, "remove", side_effect=busy_once):
            assert sw.cmd_leg(a) == 4
        assert "StoreJet leg text changed" in stdout.getvalue()
        assert "fixture file still open" in stdout.getvalue() and not image.exists()
        directory.rmdir()
        for create_images in (False, True):
            def prepare_exit():
                if create_images:
                    directory.mkdir()
                    image.touch()
                raise SystemExit("fixture preparation stopped")

            reading.prepare.side_effect = prepare_exit
            try:
                sw.cmd_leg(a)
            except SystemExit as exc:
                assert exc.code == "fixture preparation stopped"
            else:
                raise AssertionError("preparation exit was swallowed")
            assert not image.exists()
        directory.rmdir()
        reading.prepare.side_effect = collision.prepare
        try:
            sw.cmd_leg(a)
        except FileExistsError:
            pass
        else:
            raise AssertionError("folder ownership refusal was swallowed")
        assert image.read_bytes() == b"another reading"
        image.unlink()
        directory.rmdir()

        def prepare():
            directory.mkdir()
            image.touch()

        reading.prepare.side_effect = prepare
        reading.texts.side_effect = RuntimeError("fixture report failed")
        try:
            sw.cmd_leg(a)
        except RuntimeError as exc:
            assert str(exc) == "fixture report failed"
        else:
            raise AssertionError("report error was swallowed")
        assert not image.exists()


def storejet_real_bot(run):
    registry = ('REGEDIT4\r\n\r\n[HKEY_LOCAL_MACHINE\\SYSTEM\\CurrentControlSet\\Services\\RdcUsb]\r\n'
                '"RdcUsbForceBulkOnly"=dword:00000001\r\n"RdcUsbBulkOnlyOwnId"=dword:00000000\r\n\r\n')
    assert sw.crlf(sw.real_bot_registry()) == registry.encode("ascii")
    reg = '"RdcUsbForceBulkOnly"="1"\n"RdcUsbBulkOnlyOwnId"="0"\n'
    hcd = "SERVICE_NAME: rdcuxhci\n    STATE : 4 RUNNING\n"
    instance = r"USB\VID_174C&PID_5106\SJ123"
    disk = r"USBSTOR\DISK&VEN_STOREJET&PROD_TRANSCEND\SJ123&0"
    tree = "\n".join("%d | status=00000008 | problem=0 | %s | %s" % row for row in (
        (1, r"PCI\VEN_1B36&DEV_000D&SUBSYS_11001AF4\CONTROLLER", "QEMU xHCI"),
        (2, r"USB\RDCUXHCI_ROOT_HUB\0", "RDC root hub"),
        (3, instance, "USB Mass Storage Device"), (4, disk, "StoreJet disk")))
    logs = {"bot-policy": reg, "hcd-st1": hcd, "tree-st1": tree, "bot-ids": instance,
            "bot-service": '"Service"="USBSTOR"', "bot-volume": "E: " + disk}
    com = ["E0 EXIT winpkg 3", "E0 EXIT install 0", r"E0 CHECK st1-write PASS E:\RDCUSJ.BIN",
           r"E0 CHECK st1-read PASS E:\RDCUSJ.BIN"]
    usb = "Device 0.0, Port 1, Speed 5000 Mb/s, Product StoreJet, ID: stdev"
    pkg = run / "bot-pkg"
    pkg.mkdir()
    e0cm = pkg / "E0CM.EXE"
    e0cm.touch()
    (pkg / sw.BIG_PROGRAM).touch()
    winpkg = run / "bot-winpkg"
    for file in ("tools/rdcuinst/RDCUINST.EXE", "nt-x86/rdcuxhci.sys"):
        p = winpkg / file
        p.parent.mkdir(parents=True, exist_ok=True)
        p.touch()

    class Parent:
        def prepare(self):
            self.medium = str(dest / "medium")
            (dest / "medium" / "E0DATA").mkdir(parents=True)
            (dest / "medium" / "E0SETUP.CMD").write_bytes(
                b"echo E0 SETUP OK nt>COM1\r\necho E0 SETUP FAIL nt>COM1\r\n")

    def packet(event, transfer, endpoint, data, setup=b"", status=0):
        header = bytearray(64)
        header[8:11] = bytes((ord(event), transfer, endpoint))
        struct.pack_into("<i", header, 28, status)
        header[40:40+len(setup)] = setup
        return struct.pack("<IIII", 0, 0, 64 + len(data), 64 + len(data)) + header + data

    def cbw(tag, op, length=512):
        cdb = bytes((op, 0)) + bytes(5) + b"\0\1\0"
        fields = struct.pack("<IBBB", length, 0x80 if op == 0x28 else 0, 0, 10)
        return packet("S", 3, 2, b"USBC" + tag + fields + cdb + bytes(6))

    def csw(tag, status=0, residue=0, usb_status=0):
        return packet("C", 3, 0x81, b"USBS" + tag + struct.pack("<IB", residue, status), status=usb_status)

    payload = shake_256(b"StoreJet capture fixture").digest(sw.BIG_BYTES)
    head = struct.pack("<IHHIIII", 0xa1b2c3d4, 2, 4, 0, 0, 65536, 220)
    write_data = packet("S", 3, 2, payload[:256])
    read_data = packet("C", 3, 0x81, payload[:256])
    w, r = b"tag1", b"tag2"
    write = cbw(w, 0x2A) + write_data + csw(w)
    read = cbw(r, 0x28) + read_data + csw(r)
    real_make_reading = sw.make_reading
    for system, controller, case, winusb, policy, accepted in (
        ("xp", "xhci", "uas", None, "force", True), ("2000", "xhci", "uas", None, "force", True),
        ("7", "xhci", "uas", None, "force", True), ("xp", "ehci", "uas", None, "force", False),
        ("xp", "xhci", "uas", "winusb", "force", False), ("xp", "xhci", "uas", None, "stream", False),
        ("xp", "xhci", "uas", None, "nostream", False), ("98se", "xhci", "uas", None, "force", False),
        ("xp64", "xhci", "uas", None, "force", False), ("xp", "xhci", "uasf2", None, "force", False),
    ):
        dest = run / ("bot-" + system + "-" + controller + "-" + case + "-" + str(winusb) + "-" + policy)
        a = SimpleNamespace(windows="windows", port=47200, case=case, system=system, controller=controller,
                            base=str(e0cm), pkg=str(pkg), e0cm=str(e0cm), winpkg=str(winpkg), winusb=winusb,
                            qemu="qemu-system-x86_64", device="storejet", storejet_policy=policy,
                            expect_bytes=None, run=str(dest))
        dest = dest / system
        reading = Mock(dir=str(dest), cleanup_proc=None, boots=["b1", "b2"], policy_boots={"st1": {"tag": "b2", "usb": usb}})
        reading.leg.return_value = True
        reading.texts.return_value = {"com": com, "logs": logs, "host": {}}
        capture = dest / "usbhost-b2.pcap"

        def prepare():
            cls = real_make_reading(SimpleNamespace(Reading=Parent), None)
            staged = cls.__new__(cls)
            staged.a = a
            staged.p = {"family": "nt"}
            staged.case, staged.controller, staged.device = case, controller, a.device
            staged.real_bot, staged.real_storage = True, False
            staged.note = Mock()
            with patch.object(staged, "stage_msbv"):
                staged.prepare()
            assert (dest / "medium" / "E0BOT.REG").read_bytes() == registry.encode("ascii")
            assert (dest / "medium" / sw.REAL_BOT_VOLUME).read_bytes() == (Path(sw.HERE) / sw.REAL_BOT_VOLUME).read_bytes()
            test_file = dest / "medium" / "E0DATA" / sw.BIG_FILE
            assert test_file.stat().st_size == sw.BIG_BYTES
            test_file.write_bytes(payload)
            capture.write_bytes(head + write + read)

        reading.prepare.side_effect = prepare
        with (patch.object(sw, "load_windows", return_value=(None, None)),
              patch.object(sw, "make_reading", return_value=Mock(return_value=reading)),
              redirect_stdout(StringIO()) as stdout):
            assert sw.cmd_leg(a) == (0 if accepted else 4), stdout.getvalue()
        if not accepted:
            assert "--storejet-policy requires" in stdout.getvalue()
            reading.prepare.assert_not_called()
            continue
        leg = (dest / "medium" / "E0LEG.CMD").read_text(encoding="ascii")
        assert leg.index("E0BOT.REG") < leg.index("E0 EXIT install 0")
        assert leg.index("call :send bot-policy") < leg.index("call :send hcd-st1") < leg.index(sw.REAL_BOT_PLUG)
        assert "usbstor.inf" not in leg and "RDCUDEV" not in leg and "UASPKG" not in leg
        assert "reg add" not in leg and "RDCUSJ.BIN" in leg
        assert leg.index('if not "%BOTCOUNT%"=="1"') < leg.index("RDCUSJ.BIN")
        assert leg.index("if defined XS goto st2") < leg.index("RDCUSJ.BIN") < leg.index(sw.REAL_BOT_VOLUME)
        assert 'if not errorlevel 1 set "XS=%1"' in leg
        assert "TESTDATA.BIN" not in leg
        rec = json.loads((dest / "result.json").read_text(encoding="ascii"))
        checks = {row["check"]: row for row in rec["checks"]}
        assert rec["transport"] == "bot" and rec["storejet_policy"] == "force"
        for check in ("bot-traffic", "bot-binding", "bot-volume", "bot-read", "bot-write", "link-speed",
                      "controller-service", "controller-tree", "host-libusb"):
            assert checks[check]["verdict"] == "pass"
        uas = {"commands", "each-lun", "streams", "engine-bound", "units", "device-started", "units-started",
               "drive-write", "drive-read", "content", "check-condition", "abort-task"}
        if system == "7":
            uas.update(("uas-stage", "uas-bind"))
        else:
            assert "uas-stage" not in checks and "uas-bind" not in checks
        for check in uas:
            assert checks[check]["verdict"] == "not_read" and "BOT" in checks[check]["why"]
        if system == "xp":
            (dest / "logs").mkdir()
            for name, log in logs.items():
                (dest / "logs" / (name + ".txt")).write_text(log, encoding="ascii")
            rec["lines"] = com
            (dest / "result.json").write_text(json.dumps(rec), encoding="ascii")
            with redirect_stdout(StringIO()) as recheck:
                assert sw.cmd_check(SimpleNamespace(dir=str(dest))) == 0
            assert "bot-traffic" in recheck.getvalue() and "not_read" in recheck.getvalue()
            rec["host"]["libusb_other"] = ["b2: libusb_alloc_streams: -12 [NOT_SUPPORTED]"]
            (dest / "result.json").write_text(json.dumps(rec), encoding="ascii")
            with redirect_stdout(StringIO()) as recheck:
                assert sw.cmd_check(SimpleNamespace(dir=str(dest))) == 1
            assert "host-libusb" in recheck.getvalue()
            for name, replacement, fail in (
                ("tree-st1", tree.replace("RDCUXHCI_ROOT_HUB", "ROOT_HUB30"), "controller-tree"),
                ("hcd-st1", hcd.replace("4 RUNNING", "1 STOPPED"), "controller-service"),
                ("bot-ids", instance + "\n" + instance + "&BOT", "bot-binding"),
                ("bot-volume", "E: " + disk + "-OTHER", "bot-read"),
                ("bot-volume", "F: " + disk, "bot-write"),
            ):
                altered = dict(logs, **{name: replacement})
                checks = sw.storejet_checks(rec, {"com": com, "logs": altered, "host": {}}, str(dest))
                assert any(row["check"] == fail and row["verdict"] == "fail" for row in checks)
    capture = run / "bot-xp-xhci-uas-None-force" / "usbhost-b2.pcap"
    nonzero_alt = packet("S", 2, 0, b"", b"\x01\x0b\x01\x00\x00\x00\x00\x00")
    for data in (write, read, read + write, cbw(r, 0x12) + csw(r), write + read[:-1],
                 write + cbw(r, 0x28) + read_data + csw(w),
                 write + cbw(r, 0x28) + read_data + csw(r, status=1),
                 write + cbw(r, 0x28) + read_data + csw(r, residue=512),
                 write + cbw(r, 0x28) + read_data + csw(r, usb_status=-1),
                 write + cbw(r, 0x28, length=256) + read_data + csw(r),
                 write + cbw(r, 0x28) + packet("C", 3, 0x81, bytes(256)) + csw(r),
                 write + cbw(r, 0x28) + packet("C", 3, 0x81, payload[512:768]) + csw(r),
                 write + read + nonzero_alt):
        capture.write_bytes(head + data)
        assert not sw.capture_bot(capture, payload)[0]

    q = Mock()
    q.hmp.return_value = usb
    cls_reading = sw.make_reading(SimpleNamespace(Reading=Parent), q)
    physical = cls_reading.__new__(cls_reading)
    physical.policy_boots, physical.boots, physical.libusb_stopped = {}, ["b2"], False
    physical.dir, physical.qmp, physical.device, physical.controller = str(run), 47200, "storejet", "xhci"
    physical.installed = Mock(return_value=True)
    physical.libusb_count = Mock(return_value={"other": []})
    physical.note = Mock()
    physical.logs = Mock()
    for readback, error in (({}, "policy readback"),
                            (dict(logs, **{"bot-policy": reg.replace('"1"', '"0"')}), "policy readback"),
                            (dict(logs, **{"hcd-st1": ""}), "running rdcuxhci")):
        physical.logs.return_value = readback
        try:
            physical.attach_storejet_bot()
        except RuntimeError as exc:
            assert error in str(exc)
        else:
            raise AssertionError("physical attach without " + error)
    q.qmp.assert_not_called()
    physical.logs.return_value = logs
    q.qmp.return_value = {"error": {"desc": "fixture refused passthrough"}}
    physical.attach_storejet_bot()
    checks = sw.storejet_checks({"transport": "bot", "system": "xp", "policy_boots": physical.policy_boots},
                                {"com": com, "logs": logs, "host": {}}, str(run))
    assert any(row["check"] == "bot-traffic" and "fixture refused passthrough" in row["why"] for row in checks)
    q.hmp.assert_not_called()
    physical.policy_boots.clear()
    q.qmp.reset_mock()
    q.qmp.return_value = {"return": {}}
    physical.attach_storejet_bot()
    physical.attach_storejet_bot()
    q.qmp.assert_called_once_with(47200, "device_add", {"driver": "usb-host", "id": "stdev", "bus": "xh.0",
                                  "port": "1", "vendorid": 0x174c, "productid": 0x5106,
                                  "pcap": str(run / "usbhost-b2.pcap")}, allow_error=True)


def sibling_readiness(run):
    guest = burn.guest_leg(sw.leg_text("nt", "uasburn", "xp", "rdcu"), "xp", "sibling-lun",
                           sw.sub_once, sw.DISK_ASSIGN_NT)
    phase = guest[guest.index(">COM1 echo " + burn.PROBE_BEGIN):guest.index(r"echo x>%XL%\P3.ON")]
    timeout = burn.SIBLING_FAILURE + "readable TESTDATA.BIN on writer LUN 1 unavailable in 300 s"
    assert phase.index("sibling-ready") < phase.index("sibling 0 480")
    assert timeout in phase and sw.DISK_ASSIGN_NT in phase
    checks = burn.evaluate("sibling-lun", False, [burn.PROBE_BEGIN, timeout, burn.PROBE_EXIT + "1"],
                           "", "", None, "", system="xp")
    assert ("4.12-R", "guest-exit", False, timeout) in checks
    if os.name != "nt":
        return
    for scenario, polls in (("late", 4), ("assign", 4), ("never", 7)):
        sibling_readiness_case(run, phase, timeout, scenario, polls)
    print("Sibling readiness fixtures passed (late volume, DiskPart assignment, timeout without CLOSE)")


def sibling_readiness_case(run, phase, timeout, scenario, polls):
    # Run the generated phase with deterministic responses from the probe and
    # DiskPart. The probe fails each time until the mock volume can be read.
    probe = r"""@echo off
if "%1"=="sibling-ready" goto probe
echo CLOSE TRACK
if not defined READY echo CLOSE before sibling readiness
if not defined READY exit /b 1
exit /b 0
:probe
set /a POLLS+=1
echo BR sibling-start=123456
if %POLLS% GTR 1 if not "%2"=="123456" exit /b 3
if "%SCENARIO%"=="never" if %POLLS% GEQ 7 exit /b 2
if "%SCENARIO%"=="late" if %POLLS% GEQ 4 set READY=1
if "%SCENARIO%"=="assign" if defined ASSIGNED if %POLLS% GEQ 4 set READY=1
if defined READY exit /b 0
if "%SCENARIO%"=="assign" if not defined ASSIGNED if %POLLS% GEQ 3 echo BR sibling-disk=4
exit /b 1
"""
    diskpart = r"""@echo off
fc /b %2 expected.txt >NUL
if errorlevel 1 exit /b 1
set ASSIGNED=1
echo successfully assigned
"""
    phase = phase.replace('"%BURN%"', r'call .\probe.cmd').replace("diskpart /s", r"call .\assign.cmd /s")
    phase = phase.replace("ping -n 6 127.0.0.1", "ver").replace(r"if exist S:\NUL", "if exist occupied")
    phase = phase.replace(">COM1", ">>serial.txt")
    folder = run / ("sibling-" + scenario)
    (folder / "system32").mkdir(parents=True)
    (folder / "system32/diskpart.exe").touch()
    (folder / "probe.cmd").write_text(probe)
    (folder / "assign.cmd").write_text(diskpart)
    (folder / "expected.txt").write_text("select disk 4\nselect partition 1\nassign letter=S\nlist volume\n")
    (folder / "case.cmd").write_text(
        "@echo off\nsetlocal EnableExtensions DisableDelayedExpansion\nset XL=.\n"
        f"set SystemRoot=.\nset SCENARIO={scenario}\nset POLLS=0\nset READY=\nset ASSIGNED=\n"
        + phase + ">>serial.txt echo polls=%POLLS%\nexit /b 0\n:send\nexit /b 0\n")
    result = subprocess.run([os.environ["COMSPEC"], "/d", "/c", r".\case.cmd"], cwd=folder,
                            capture_output=True, text=True, timeout=30)
    assert result.returncode == 0, (scenario, result.stdout, result.stderr)
    serial = (folder / "serial.txt").read_text().splitlines()
    assert f"polls={polls}" in serial and "CLOSE before sibling readiness" not in serial, serial
    assert ("CLOSE TRACK" in serial) == (scenario != "never"), serial
    assert (timeout in serial) == (scenario == "never"), serial
    assert burn.PROBE_EXIT + ("1" if scenario == "never" else "0") in serial, serial
    if scenario == "assign":
        assert "successfully assigned" in (folder / "DPA.TXT").read_text()
    else:
        assert not (folder / "DP2.TXT").exists()


def uas_writer(run):
    sibling_readiness(run)
    def event(kind, op, duration, elapsed, start, immed=0, status=0, track=0):
        return (f"ms={start + elapsed} {kind} opcode=0x{op:02x} lun=0 lba={track} len=0 immed={immed} "
                f"duration_ms={duration} elapsed_ms={elapsed} held_ms=0 status={status} sense=0x000000\n")

    def pair(op, duration, start, elapsed=None, immed=0, track=0):
        if elapsed is None:
            return event("busy-start", op, duration, 0, start, immed, -1, track) + event(
                "busy-end", op, duration, duration, start, immed, track=track)
        return event("busy-start", op, duration, 0, start, immed, -1, track) + event(
            "busy-abort", op, duration, elapsed, start, immed, -1, track)

    def command(name, ms, timeout=480, good=True, error=0, start=1000, spti="direct", immed=0):
        op, function = {"close-track": (0x5b, 1), "unplug-close": (0x5b, 1), "close-session": (0x5b, 2),
                        "blank": (0xa1, 1), "flush": (0x35, 0), "write": (0x2a, 0),
                        "read": (0x28, 0), "request-sense": (0x03, 0)}.get(name, (0, 0))
        return (f"BR cmd={name} opcode={op} function={function} immed={immed} spti={spti} timeout={timeout} start={start} ms={ms} ioctl={int(good)} "
                f"error={error} scsi=00")

    def poll(sense):
        return [command("tur", 1, 10, False, 1117), command("request-sense", 1, 10),
                f"BR poll sense={sense} progress=100",
                f"BR poll sense={sense} progress=1000", command("tur", 1, 10)]

    def transcript(candidate):
        if burn.PROBE_BEGIN in candidate:
            return candidate
        exits = [line for line in candidate if line.startswith("E0 EXIT burner ")]
        return [burn.PROBE_BEGIN] + [line for line in candidate if line not in exits] + exits

    def results(leg, candidate, events, state, base=False, cut=None, trace="", wire=None, system=None):
        if wire is None:
            wire = clamp_wire if base else wires.get(leg, ())
        checks = burn.evaluate(leg, base, transcript(candidate), events, state, cut, trace, wire, system=system)
        verdicts = {}
        for _, name, passed, _ in checks:
            verdicts[name] = verdicts.get(name, True) and passed
        return verdicts

    duplicates = [("4.12-R", "close", False, "first close"),
                  ("4.12-R", "close", True, "second close")]
    with patch.object(burn, "evaluate", return_value=duplicates):
        assert not results("spti-close-long", [], "", "", wire=())["close"]

    start = ["BR drive=E: vendor=QEMU product=MMC Writer", "BR address port=0 path=0 target=0 lun=0",
             "BR capabilities max=65536 alignment=0x0", "BR adapter max=65536 alignment=0x0",
             "BR port-match=1 buses=1 bytes=100"]
    success = start + ["BR PASS", "E0 EXIT burner 0"]
    failure = start + ["BR FAIL", "E0 EXIT burner 1"]
    write = "ms=1 write lun=0 lba=0 blocks=512 test=0\n"
    disc = "[disc]\nsessions=1\nnwa=512\n"
    content = ["BR verify PASS mib=1 lba=0"]
    closes = [command("close-track", 200010), command("close-session", 200010)]
    close_model = pair(0x5b, 200000, 1000, track=1) + pair(0x5b, 200000, 202000)
    long_closes = [command("close-track", 300010), command("close-session", 300010)]
    long_model = pair(0x5b, 300000, 1000, track=1) + pair(0x5b, 300000, 302000)
    buffered = [command("close-track", 300010, spti="buffered"), command("close-session", 300010, spti="buffered")]
    sibling_drive = "BR sibling-drive F: port=0 path=0 target=0 lun=1"
    fixtures = {
        "spti-close-long": (success + long_closes + content, write + long_model, disc),
        "spti-close-buffered": (success + buffered + content, write + long_model, disc),
        "spti-flush-long": (success + [command("flush", 200010)] + content, write + pair(0x35, 200000, 1000), disc),
        "spti-blank-long": (success + [command("blank", 300663, 9600), "BR disc state=0 last-session=0"],
                            event("busy-start", 0xa1, 400000, 0, 1000, status=-1) +
                            event("busy-end", 0xa1, 400000, 400020, 1000), "nwa=0\nsessions=0\n"),
        "spti-immed": (
            success + [command("blank", 15, immed=1)] + poll("02/04/07") +
            [command("flush", 20, immed=1)] + poll("02/04/08") +
            [command("close-track", 20, immed=1)] + poll("02/04/07") +
            [command("close-session", 20, immed=1)] + poll("02/04/07") + content,
            write + pair(0xa1, 150000, 1000, immed=1) + pair(0x35, 150000, 152000, immed=1) +
            pair(0x5b, 150000, 303000, immed=1, track=1) + pair(0x5b, 150000, 454000, immed=1), disc),
        "cancel-mid-close": (success + ["BR io-entry cmd=close-track tick=1000",
                                        "BR io-submit cmd=close-track ok=0 error=997 result=pending ms=0",
                                        "BR io-wait-start cmd=close-track stage=before-cancel tick=1000 timeout_ms=10000",
                                        "BR io-wait cmd=close-track stage=before-cancel result=258 error=0 ms=10000",
                                        "BR cancel-call cmd=close-track api=CancelIo tick=11000 ok=1 error=0",
                                        "BR io-wait-start cmd=close-track stage=handback tick=11000 timeout_ms=30000",
                                        "BR io-wait cmd=close-track stage=handback result=0 error=0 ms=200",
                                        command("close-track", 10200, good=False, error=995),
                                        "BR cancel completion_ms=200 status=995"],
                             pair(0x5b, 200000, 1000, 10200, track=1), ""),
        "unplug-mid-close": (success + [command("unplug-close", 3200, good=False, error=1167),
                                        "BR unplug alive error=1167 ms=3200"], pair(0x5b, 200000, 1000, 3000, track=1), ""),
        "sibling-lun": (success + closes + content + [sibling_drive] +
                        [f"BR sibling start={n} ms=7 ok=1" for n in (1500, 2500, 3500)],
                        write + close_model, disc),
        "imapi2-erase": (success + ["IM erase PASS ms=10010", "BR disc state=0 last-session=0"],
                         pair(0xa1, 10000, 1000, immed=1), "nwa=0\nsessions=0\n"),
    }
    files = ["IM burn PASS"] + [f"BR file-verify PASS {name}" for name in burn.FILES]
    for name in ("imapi2-burn", "imapiv1-burn", "native-writer-260"):
        fixtures[name] = (success + files, write + pair(0x35, 200000, 1000), disc)
    cut = {"pulled": True}
    def usb_record(ms, event, ep, iu):
        usb = bytearray(64)
        usb[8:12] = bytes((ord(event), 3, ep, 4))
        size = len(usb) + len(iu)
        return struct.pack("<4I", ms // 1000, (ms % 1000) * 1000, size, size) + usb + iu

    def wire_command(ms, tag, op, byte1=0, byte2=0, lun=0, track=0):
        return usb_record(ms, "S", 1, bytes((1, 0, 0, tag, 0, 0, 0, 0, 0, lun)) +
                          bytes(6) + bytes((op, byte1, byte2, 0, 0, track)) + bytes(10))

    def capture(*records):
        path = run / "writer.pcap"
        path.write_bytes(struct.pack("<IHHIIII", 0xa1b2c3d4, 2, 4, 0, 0, 4160, 220) + b"".join(records))
        return burn.wire_requests(path)

    def status(ms, tag, scsi=0):
        return usb_record(ms, "C", 0x82, bytes((3, 0, 0, tag, 0, 0, scsi)) + bytes(9))

    def abort(ms, tag):
        return usb_record(ms, "S", 1, bytes((5, 0, 0, 31, 1, 0, 0, tag)) + bytes(8))

    def response(ms, tag=31, code=0):
        return usb_record(ms, "C", 0x82, bytes((4, 0, 0, tag, 0, 0, 0, code)))

    def close(ms, tag, function, immed=0):
        return wire_command(ms, tag, 0x5b, immed, function, track=int(function == 1))

    def close_records(delay):
        return (close(1000, 7, 1), status(1000 + delay, 7),
                close(2000 + delay, 8, 2), status(2000 + 2 * delay, 8))

    sibling_records = tuple(record for t, tag in zip((1500, 2500, 3500), (9, 10, 11))
                            for record in (wire_command(t, tag, 0x2a, lun=1), status(t + 5, tag)))
    sibling_trace = "".join(f"usb_uas_command dev 4, tag 0x{tag:x}, lun 1, lun64 0x00010000-0x00000000\n"
                            f"usb_uas_scsi_complete dev 4, tag 0x{tag:x}, status 0x0, residue 0\n"
                            for tag in (9, 10, 11))
    trace_close = ("usb_uas_command dev 4, tag 0x7, lun 0, lun64 0x00000000-0x00000000\n"
                   "scsi_req_parsed target 0 lun 0 tag 7 command 91 dir 0 length 0\n")
    trace_done = "usb_uas_scsi_complete dev 4, tag 0x7, status 0x0, residue 0\n"
    trace = trace_close + sibling_trace + trace_done
    long_wire = capture(*close_records(300000))
    clamp_wire = capture(close(1000, 7, 1), abort(122000, 7))
    wires = {
        "spti-close-long": long_wire,
        "spti-close-buffered": long_wire,
        "spti-flush-long": capture(wire_command(1000, 7, 0x35), status(201000, 7)),
        "spti-blank-long": capture(wire_command(1000, 7, 0xa1, 1), status(401022, 7)),
        "spti-immed": capture(wire_command(1000, 7, 0xa1, 0x11), status(1015, 7),
                              wire_command(152000, 7, 0x35, 2), status(152020, 7),
                              close(303000, 7, 1, 1), status(303020, 7),
                              close(454000, 7, 2, 1), status(454020, 7)),
        "cancel-mid-close": capture(close(1000, 7, 1), abort(11200, 7), response(11210)),
        "unplug-mid-close": capture(close(1000, 7, 1)),
        "sibling-lun": capture(close_records(200000)[0], *sibling_records, *close_records(200000)[1:]),
    }
    for name, (serial, log, state) in fixtures.items():
        assert all(results(name, serial, log, state, cut=cut, trace=trace).values()), name
        assert not all(results(name, serial, "", state, cut=cut, trace=trace).values()), name
        assert not all(results(name, [], log, state, cut=cut, trace=trace).values()), name

    for leg, form, guest_ms, wire_ms in (
        ("spti-close-long", "direct", (299719, 290656), (300004, 300003)),
        ("spti-close-buffered", "buffered", (299907, 291250), (300009, 300001)),
    ):
        serial = [burn.PROBE_BEGIN] + start + [
            command(name, ms, spti=form) for name, ms in zip(("close-track", "close-session"), guest_ms)
        ] + content + ["BR PASS", "E0 EXIT burner 0"]
        captured = capture(close(1000, 7, 1), status(1000 + wire_ms[0], 7),
                           close(302000, 8, 2), status(302000 + wire_ms[1], 8))
        assert all(results(leg, serial, write + long_model, disc, wire=captured).values()), leg
        assert not results(leg, serial, write + close_model, disc, wire=captured)["close"]
        assert not results(leg, serial, write + long_model, disc,
                           wire=capture(*close_records(250000)))["close"]
        assert not results(leg, serial, write + long_model, disc,
                           wire=capture(close(1000, 7, 1), abort(121000, 7), response(121010)))["close"]
        for ms in (194000, 406000):
            slipped = [line.replace(f"ms={guest_ms[1]} ", f"ms={ms} ") for line in serial]
            assert not results(leg, slipped, write + long_model, disc, wire=captured)["close"]

    flush_serial = [burn.PROBE_BEGIN] + start + [
        command("write", 0),
        command("flush", 196750), command("close-track", 2000), command("close-session", 2000),
        command("read", 0),
    ] + content + ["BR PASS", "E0 EXIT burner 0"]
    flush_script = (wire_command(950, 8, 0x2a), status(951, 8),
                    wire_command(1000, 9, 0x35), status(201005, 9),
                    close(201062, 13, 1), status(203063, 13),
                    close(203129, 16, 2), status(205130, 16),
                    wire_command(205200, 11, 0x28), status(205201, 11))
    flush_model = (write + pair(0x35, 200000, 1000) + pair(0x5b, 2000, 201062, track=1)
                   + pair(0x5b, 2000, 203129))
    teardown = wire_command(211000, 10, 0x35)
    flush_wire = capture(*flush_script, teardown)
    assert all(results("spti-flush-long", flush_serial,
                       flush_model + event("busy-start", 0x35, 200000, 0, 211000, status=-1),
                       disc, wire=flush_wire).values())
    assert results("spti-flush-long", flush_serial, flush_model + pair(0x35, 200000, 211000),
                   disc, wire=capture(*flush_script, teardown, status(411000, 10)))["flush"]
    assert not results("spti-flush-long", flush_serial, flush_model + pair(0x35, 200000, 211000),
                       disc, wire=capture(*flush_script[:4], wire_command(201030, 10, 0x35),
                                          *flush_script[4:]))["flush"]
    assert not results("spti-flush-long", flush_serial, flush_model + pair(0x35, 200000, 205155),
                       disc, wire=capture(*flush_script[:-2], wire_command(205155, 10, 0x35),
                                          *flush_script[-2:]))["flush"]
    assert results("spti-flush-long", flush_serial + [command("flush", 196750)],
                   flush_model + pair(0x35, 200000, 211000), disc,
                   wire=capture(*flush_script, teardown, status(411000, 10)))["flush"]

    inline = [burn.PROBE_BEGIN] + start + [
        "BR io-submit cmd=close-track ok=1 error=0 result=inline",
        command("close-track", 199993), "BR FAIL", "E0 EXIT burner 1",
    ]
    checks = burn.evaluate("cancel-mid-close", False, inline, pair(0x5b, 200000, 1000, track=1),
                           "", None, "", capture(close(1000, 15, 1), status(201008, 15)))
    assert any(name == "cancel" and not passed and "RIG" in detail and "inline" in detail
               for _, name, passed, detail in checks)
    serial, log, state = fixtures["cancel-mid-close"]
    for prefix in ("BR io-submit ", "BR io-wait ", "BR cancel-call ", "BR cancel "):
        assert not results("cancel-mid-close", [line for line in serial if not line.startswith(prefix)],
                           log, state)["cancel"], prefix
    assert not results("cancel-mid-close", serial, log, state,
                       wire=capture(close(1000, 7, 1), abort(11200, 8)))["cancel"]
    def cancel_result(rows, model=log, wire=wires["cancel-mid-close"], system="7"):
        return next((passed, detail) for _, name, passed, detail in
                    burn.evaluate("cancel-mid-close", False, transcript(rows), model, state, None, "",
                                  wire, system=system) if name == "cancel")

    sync = success + [
        "BR io-entry cmd=close-track tick=1000",
        "BR io-wait-start cmd=close-track stage=before-cancel tick=1000 timeout_ms=10000",
        "BR io-wait cmd=close-track stage=before-cancel result=258 error=0 ms=10000",
        "BR cancel-entry cmd=close-track api=CancelSynchronousIo tick=11000",
        "BR cancel-return cmd=close-track api=CancelSynchronousIo tick=11020 ok=1 error=0",
        "BR io-return cmd=close-track tick=11200 ok=0 error=995",
        command("close-track", 10200, good=False, error=995),
        "BR cancel completion_ms=200 status=995",
    ]
    assert cancel_result(sync)[0]
    for system in ("xp", "2000"):
        assert cancel_result(serial, system=system)[0]
        assert not cancel_result(sync, system=system)[0]
    assert not cancel_result(serial)[0]

    def assert_rig(rows, reason, **kwargs):
        passed, detail = cancel_result(rows, **kwargs)
        assert not passed and "RIG" in detail and reason in detail, detail
        return detail

    missed = [row.replace("tick=11020 ok=1 error=0", "tick=11020 ok=0 error=1168")
              for row in sync]
    normal = [row.replace("tick=11200 ok=0 error=995", "tick=201010 ok=1 error=0")
                 .replace("tick=11020 ok=1 error=0", "tick=201010 ok=1 error=0")
              for row in sync[:-2]] + [command("close-track", 200010),
                                      "BR cancel completion_ms=190010 status=0"]
    normal_model = pair(0x5b, 200000, 1000, track=1)
    normal_wire = capture(close(1000, 7, 1), status(201010, 7))
    passed, detail = cancel_result(normal, model=normal_model, wire=normal_wire)
    assert passed, detail
    assert ("class path withholds user-mode cancel on Windows 7; section 5 cancel proof "
            "comes from XP and 2000 guest legs and the host tests") in detail
    for tick in (1000, 11000, 201010):
        assert str(tick) in detail, detail
    assert not cancel_result(normal, wire=normal_wire)[0]
    model_abort = event("command-abort", 0x5b, 200000, 10200, 1000, status=-1, track=1)
    start_row, end_row = normal_model.splitlines(keepends=True)
    assert not cancel_result(normal, model=start_row + model_abort + end_row, wire=normal_wire)[0]
    assert not cancel_result(normal, model=normal_model, wire=capture(
        close(1000, 7, 1), abort(11200, 7), status(201010, 7)))[0]
    for old, new in (("error=0", "error=5"), ("scsi=00", "scsi=02")):
        broken = [row.replace(old, new) if row.startswith("BR cmd=close-track") else row for row in normal]
        assert not cancel_result(broken, model=normal_model, wire=normal_wire)[0]
    for prefix in ("BR cancel-entry", "BR cancel-return", "BR io-return"):
        assert not cancel_result([row for row in normal if not row.startswith(prefix)],
                                 model=normal_model, wire=normal_wire)[0]
    assert not cancel_result([row.replace("tick=201010 ok=1 error=0", "tick=201010 ok=0 error=5")
                              if row.startswith("BR cancel-return") else row for row in normal],
                             model=normal_model, wire=normal_wire)[0]
    assert_rig(missed, "error=1168")
    for system in ("xp", "2000"):
        assert not cancel_result(normal, model=normal_model, wire=normal_wire, system=system)[0]
    assert_rig([row for row in sync if not row.startswith(("BR io-return", "BR cancel completion"))],
               "no synchronous IOCTL return")
    assert_rig([row.replace("tick=11200", "tick=41000") for row in sync], "bounded 995 handback")
    assert_rig([row.replace("tick=11000", "tick=31000") for row in sync], "deadline")
    assert_rig([row.replace("tick=11200", "tick=10999") for row in sync], "bounded 995 handback")
    # The issuing thread can return while the cancel API is still returning.
    assert cancel_result([row.replace("tick=11020", "tick=11210") for row in sync])[0]
    assert not cancel_result(sync, model=pair(0x5b, 200000, 1000, track=1))[0]
    assert not cancel_result(sync, wire=capture(close(1000, 7, 1), abort(11200, 8)))[0]
    assert not cancel_result(sync, wire=capture(close(1000, 7, 1), abort(31000, 7), response(31010)))[0]
    for name in burn.WRITE_APP:
        serial, log, state = fixtures[name]
        checks = burn.evaluate(name, False, serial, log, state, None, "")
        assert any("no caller-timeout credit" in detail for _, _, passed, detail in checks if passed)
    for name in ("imapiv1-burn", "native-writer-260"):
        discovery = ["IM discovery attempt=31 elapsed_ms=60000",
                     'IM recorder index=1 vendor="QEMU" product="MMC Writer" id="WRITER" path="" path_hr=80004005',
                     "IM recorders count=1 matched=0 next_hr=00000001", "IM select hr=80004005",
                     "IM discovery FAIL RIG - recorder for D: unavailable hr=80004005"]
        checks = burn.evaluate(name, False, transcript(failure + discovery), "", "", None, "", system="xp")
        for probe_name in ("guest-exit", "filesystem"):
            detail = next(detail for _, check_name, passed, detail in checks if check_name == probe_name and not passed)
            assert "RIG" in detail and "count=1 matched=0" in detail and "path_hr=80004005" in detail
    assert "flush-test 0 480" in burn.batch("xp", "spti-flush-long")
    early = pair(0x5b, 300000, 1000, 121000, track=1)
    clamped = failure + [command("close-track", 120800, good=False, error=121)]
    assert all(results("spti-close-long", clamped, early, "", base=True).values())
    submit = (close(1000, 7, 1), abort(122000, 7))
    reuse = wire_command(123000, 7, 0x35)
    retired = capture(*submit, response(122010), reuse, status(123010, 7))
    assert results("spti-close-long", clamped, early, "", base=True, wire=retired)["clamp"]
    retired_pcap = (run / "writer.pcap").read_bytes()
    # A crash during the next packet must preserve the complete records.
    next_record = wire_command(124000, 8, 0x35)
    for tail in (next_record[:10], next_record[:-1]):
        (run / "writer.pcap").write_bytes(retired_pcap + tail)
        assert burn.wire_requests(run / "writer.pcap") == retired
    for records in ((), (response(122010, code=5),), (response(122010, tag=30),),
                    (reuse, response(123010))):
        live = capture(*submit, *records, reuse)
        assert not results("spti-close-long", clamped, early, "", base=True, wire=live)["clamp"]
    unsupported = event("command-unsupported", 0xa4, 0, 0, 1, status=2)
    replay = results("spti-close-long", clamped, early + unsupported, "", base=True, wire=retired)
    assert replay["clamp"] and not replay["writer-log"]
    assert not results("spti-close-buffered", clamped, early, "", base=True)["clamp"]
    buffered_clamp = failure + [command("close-track", 120800, good=False, error=121, spti="buffered")]
    assert all(results("spti-close-buffered", buffered_clamp, early, "", base=True).values())
    assert not results("spti-close-long", buffered_clamp, early, "", base=True)["clamp"]
    reset = failure + [command("close-track", 120800, good=False, error=1117)]
    assert not results("spti-close-long", reset, early, "", base=True)["clamp"]
    close_start = early.splitlines(keepends=True)[0]
    completed = event("busy-end", 0x5b, 300000, 121000, 1000, status=2, track=1)
    completed_other = event("busy-end", 0x5b, 300000, 121000, 1000, status=2, track=0)
    assert len(burn.operation_pairs(burn.model_events(close_start + completed), 0x5b, 0, 300000)) == 1
    assert not burn.operation_pairs(burn.model_events(close_start + completed_other), 0x5b, 0, 300000)
    assert not results("spti-close-long", clamped, early + completed, "", base=True)["clamp"]
    assert not results("spti-close-long", clamped, early + completed_other, "", base=True)["clamp"]
    assert not results("spti-close-long", clamped, write + long_model, "", base=True)["clamp"]
    assert not results("spti-close-long", clamped, early, "", base=True,
                       wire=capture(close(1000, 7, 1), abort(122000, 8)))["clamp"]
    assert not results("spti-flush-long", clamped, early, "", base=True)["clamp"]
    # The 200 s model of the earlier rig is not the 300 s close the record asks for.
    assert not results("spti-close-long", clamped, pair(0x5b, 200000, 1000, 121000), "", base=True)["clamp"]
    assert not results("spti-close-long", success + closes + content, write + close_model, disc)["close"]
    # The buffered leg needs the buffered form on both closes.
    assert not results("spti-close-buffered", success + long_closes + content, write + long_model, disc)["close"]
    split_form = success + long_closes + [command("close-track", 1, spti="buffered"),
                                           command("close-session", 1, spti="buffered")]
    assert not results("spti-close-buffered", split_form, write + long_model, disc)["close"]
    same_function = capture(close(1000, 7, 1), status(301000, 7), close(302000, 8, 1), status(602000, 8))
    assert not results("spti-close-long", success + long_closes + content,
                       write + long_model.replace("lba=0", "lba=1"), disc, wire=same_function)["close"]
    assert not results("spti-close-long", clamped, early, "")["guest-exit"]
    assert not results("spti-close-long", success, early, "", base=True)["guest-exit"]
    assert not results("spti-close-long", success + long_closes + content,
                       write + long_model + "ms=3 command-unsupported opcode=0xff lun=0\n", disc)["writer-log"]
    assert not results("spti-close-long", success + long_closes + content,
                       write + long_model.replace("elapsed_ms=300000", "elapsed_ms=119999"), disc)["close"]
    guest, log, state = fixtures["spti-immed"]
    i = guest.index(command("close-session", 20, immed=1))
    assert not results("spti-immed", guest[:i + 1] + guest[i + 6:], log, state)["immed-close"]
    guest, log, state = fixtures["unplug-mid-close"]
    assert not results("unplug-mid-close", guest, log, state, cut={"pulled": False})["unplug"]
    guest, log, state = fixtures["sibling-lun"]
    assert not results("sibling-lun", guest, log, state, trace="")["sibling"]
    blocked = [x.replace("ms=7 ok=1", "ms=201000 ok=1") for x in guest]
    assert not results("sibling-lun", blocked, log, state, trace=trace)["sibling"]
    assert not results("sibling-lun", guest, log, state, trace=trace.splitlines()[0])["sibling"]
    assert not results("sibling-lun", guest, log, state, trace=trace_close + trace_done + sibling_trace)["sibling"]
    late = capture(*close_records(200000), wire_command(403000, 9, 0x2a, lun=1), status(403010, 9))
    assert not results("sibling-lun", guest, log, state, trace=trace, wire=late)["sibling"]
    for other in ("BR sibling-drive F: port=0 path=0 target=0 lun=0", "BR sibling-drive F: port=1 path=0 target=0 lun=1",
                  "BR sibling-drive F: error=5"):
        assert not results("sibling-lun", [other if x == sibling_drive else x for x in guest], log, state,
                           trace=trace)["sibling"], other
    assert not results("sibling-lun", [x for x in guest if x != sibling_drive], log, state, trace=trace)["sibling"]

    # The three loop completions and their matching writes all need to
    # fit inside the 400 s BLANK, even when the guest clock runs slow.
    guest, log, state = fixtures["spti-blank-long"]
    guest = [row.replace("timeout=9600", "timeout=480") for row in guest] + [
        sibling_drive, *[f"BR sibling start={n} ms=7 ok=1" for n in (1500, 2500, 3500)]]
    blank_start = wire_command(1000, 7, 0xa1, 1)
    blank_done = status(401022, 7)
    blank_wire = capture(blank_start, *sibling_records, blank_done)
    trace_blank = trace_close.replace("command 91 ", "command 161 ")
    blank_trace = trace_blank + sibling_trace + trace_done
    leg = "sibling-blank"
    verdict = results(leg, guest, log, state, trace=blank_trace, wire=blank_wire, system="2000")
    assert verdict.get("blank") and verdict.get("sibling") and all(verdict.values()), verdict

    def blank_sibling(candidate=guest, trace=blank_trace, wire=blank_wire):
        verdict = results(leg, candidate, log, state, trace=trace, wire=wire)
        assert verdict["blank"], verdict
        return verdict["sibling"]

    no_loops = [row for row in guest if not row.startswith("BR sibling ")]
    assert not blank_sibling(no_loops, trace_blank + trace_done, capture(blank_start, blank_done))
    assert not blank_sibling(trace=trace_blank + sibling_trace + trace_done,
                             wire=capture(blank_start, *sibling_records[::2], blank_done))
    assert not blank_sibling(trace=trace_blank + "".join(sibling_trace.splitlines(keepends=True)[::2]) + trace_done)
    assert not blank_sibling([row.replace("start=3500 ms=7", "start=3500 ms=300000") for row in guest])
    assert not blank_sibling(trace=trace_blank + sibling_trace + trace_done,
                             wire=capture(blank_start, *sibling_records[:-1], blank_done, status(401023, 11)))
    before, last_done = sibling_trace.rstrip().rsplit("\n", 1)
    assert not blank_sibling(trace=trace_blank + before + "\n" + trace_done + last_done + "\n")
    assert not results(leg, guest, log, "nwa=0\nsessions=1\n", trace=blank_trace, wire=blank_wire)["blank"]
    for system in ("2000", "xp", "7"):
        assert burn.compatible(system, leg)
        body = burn.batch(system, leg, sw.DISK_ASSIGN_NT)
        assert body.index("sibling-ready") < body.index("sibling-blank 0 480 >COM1")
    assert any("profile=cdrw,media=closed,blank-ms=400000" in arg
               for arg in burn.devices(run, leg, run / "sibling.qcow2", "b2"))
    print("Sibling BLANK fixtures passed (completed, missing, unfinished and late loops)")

    attach = ("usb_port_attach bus 0, port 1, devspeed high+super, portspeed high\n"
              "usb_ehci_port_attach attach port #0, owner ehci, device USB Attached SCSI HBA\n")
    hs_sibling = ("usb_uas_command dev 4, tag 0x3, lun 1, lun64 0x00010000-0x00000000\n"
                  "usb_uas_write_ready dev 4, tag 0x3\n"
                  "usb_uas_scsi_complete dev 4, tag 0x3, status 0x0, residue 0\n")
    hs_records = tuple(record for t in (1500, 2500, 3500)
                       for record in (wire_command(t, 3, 0x2a, lun=1), status(t + 5, 3)))
    hs_writer = trace_blank.replace("0x7", "0x1").replace("tag 7 ", "tag 1 ")
    hs_done = trace_done.replace("0x7", "0x1")
    hs_trace = attach + hs_writer + hs_sibling * 3 + hs_done
    hs_start, hs_end = wire_command(1000, 1, 0xa1, 1), status(401022, 1)
    hs_wire = capture(hs_start, *hs_records, hs_end)
    verdict = results("sibling-blank-hs", guest, log, state, trace=hs_trace, wire=hs_wire)
    assert {"blank", "sibling", "high-speed-streamless"} <= verdict.keys() and all(verdict.values()), verdict
    for invalid in (hs_trace.replace("portspeed high", "portspeed high+super"),
                    hs_trace.replace("device USB Attached SCSI HBA", "device USB Disk"),
                    hs_trace.replace(attach, ""),
                    hs_trace + "usb_xhci_xfer_start 0x100: slotid 1, epid 7, streamid 2\n",
                    hs_trace + "usb_xhci_ep_kick slotid 1, epid 4, streamid 1\n"):
        assert not results("sibling-blank-hs", guest, log, state, trace=invalid, wire=hs_wire)["high-speed-streamless"]
    unreserved = tuple(record for t in (1500, 2500, 3500)
                       for record in (wire_command(t, 2, 0x2a, lun=1), status(t + 5, 2)))
    for invalid, wire in ((attach + hs_writer + hs_done + hs_sibling * 3, hs_wire),
                          (hs_trace, capture(hs_start, *hs_records[:-1], hs_end, status(401023, 3))),
                          (hs_trace.replace("usb_uas_write_ready", "other"), hs_wire),
                          (hs_trace.replace(hs_done, "usb_uas_reset dev 4\n" + hs_done), hs_wire),
                          (hs_trace.replace("0x3", "0x2"), capture(hs_start, *unreserved, hs_end))):
        check = results("sibling-blank-hs", guest, log, state, trace=invalid, wire=wire)
        assert check["blank"] and not check["sibling"], check
    print("High Speed sibling BLANK fixtures passed (attachment, streams, reserve and overlap)")

    # A slow guest clock is acceptable. PCAP record order decides which
    # completion came first even when two records have the same timestamp.
    leg_hs = "sibling-blank-hs"
    held_serial = [row.replace("ms=300663", "ms=76000") for row in no_loops]
    late_loop = "BR sibling start=1500 ms=76000 ok=1"
    held_serial += [late_loop]
    held_model = pair(0xa1, 100000, 1000)
    held_end = status(101022, 1)
    late_write = wire_command(101022, 1, 0x2a, lun=1), status(101022, 1)
    held_wire = capture(hs_start, held_end, *late_write)
    held_trace = attach + hs_writer + hs_done + hs_sibling.replace("0x3", "0x1")

    def blocked_verdict(serial=held_serial, wire=held_wire, trace=held_trace, disc=state, events=held_model):
        return results(leg_hs, serial, events, disc, base=True, trace=trace, wire=wire)

    check = blocked_verdict()
    assert {"blank", "sibling", "high-speed-streamless", "guest-exit"} <= check.keys() and all(check.values()), check
    assert not results(leg_hs, held_serial, held_model, state, trace=held_trace, wire=held_wire)["blank"]
    normal_loop = "BR sibling start=1500 ms=7 ok=1"
    assert not blocked_verdict(held_serial + [normal_loop])["sibling"]
    assert not blocked_verdict(held_serial[:-1])["sibling"]
    assert not blocked_verdict(wire=capture(hs_start, held_end))["sibling"]
    early_read = wire_command(900, 2, 0x28, lun=1), status(101022, 2)
    early_wire = capture(early_read[0], hs_start, early_read[1], held_end, *late_write)
    assert not blocked_verdict(wire=early_wire)["sibling"]
    assert not blocked_verdict(held_serial + [normal_loop], early_wire)["sibling"]
    assert not blocked_verdict(trace=held_trace.replace("portspeed high", "portspeed super"))["high-speed-streamless"]
    assert not blocked_verdict(disc="nwa=0\nsessions=1\n")["blank"]
    assert not blocked_verdict(events=log)["blank"]  # the 400 s candidate model
    assert not blocked_verdict(wire=capture(hs_start, status(121000, 1)))["blank"]

    failed_loop = "BR sibling start=1500 ms=9800 ok=0"
    disturbed_serial = failure + [command("blank", 10400, good=False, error=121), sibling_drive, failed_loop]
    disturbed_model = pair(0xa1, 100000, 1000, 10400)
    tagged_abort = capture(hs_start, abort(11400, 1), response(11410))
    reset_trace = attach + hs_writer + "usb_uas_reset dev 4\n"
    reset_wire = capture(hs_start)

    def disturbed(serial=disturbed_serial, wire=tagged_abort, trace=attach + hs_writer, events=disturbed_model):
        return blocked_verdict(serial, wire, trace, disc="", events=events)

    assert all(disturbed().values())
    assert all(disturbed(wire=reset_wire, trace=reset_trace).values())
    model_start = disturbed_model.splitlines(keepends=True)[0]
    failed_wire = capture(hs_start, abort(11300, 1), status(11400, 1, 2))
    assert all(disturbed(wire=failed_wire, events=model_start).values())
    assert all(disturbed(wire=capture(hs_start, status(11400, 1, 2)), trace=reset_trace, events=model_start).values())
    assert not disturbed(serial=disturbed_serial[:-1])["sibling"]
    assert not disturbed(serial=disturbed_serial[:-1] + ["BR sibling start=11500 ms=1 ok=0"])["sibling"]
    assert not disturbed(serial=disturbed_serial + [normal_loop])["sibling"]
    assert not disturbed(wire=capture(hs_start, *hs_records[:2], abort(11400, 1)))["sibling"]
    assert not disturbed(wire=capture(hs_start, abort(11400, 2)))["blank"]
    assert not disturbed(wire=reset_wire)["blank"]
    assert not disturbed(wire=reset_wire, trace=reset_trace.replace("reset dev 4", "reset dev 5"))["blank"]
    assert not disturbed(wire=reset_wire, trace=attach + hs_writer + hs_done + "usb_uas_reset dev 4\n")["blank"]
    assert not disturbed(wire=reset_wire, trace=attach + "usb_uas_reset dev 4\n" + hs_writer)["blank"]
    assert not disturbed(wire=capture(hs_start, held_end), events=held_model)["blank"]
    assert not disturbed(wire=capture(hs_start, abort(121000, 1)), events=model_start)["blank"]
    # Reset may release the tag and the disk can reuse it on the same USB address.
    reused = capture(hs_start, *late_write)
    assert all(disturbed(wire=reused, trace=reset_trace).values())
    falsely_passed = [row.replace("BR FAIL", "BR PASS").replace("E0 EXIT burner 1", "E0 EXIT burner 0")
                      for row in disturbed_serial]
    assert not disturbed(serial=falsely_passed)["guest-exit"]
    assert not disturbed(trace=hs_writer)["high-speed-streamless"]
    print("Shipped High Speed BLANK control fixtures passed (HELD, DISTURBED by abort or reset, normal progress rejected)")

    close_guest, close_log, close_state = fixtures["sibling-lun"]
    hs_close = hs_writer.replace("command 161 ", "command 91 ")
    close_capture = capture(close(1000, 1, 1), *hs_records, status(201000, 1),
                            close(202000, 2, 2), status(402000, 2))
    verdict = results("sibling-lun-hs", close_guest, close_log, close_state,
                      trace=attach + hs_close + hs_sibling * 3 + hs_done, wire=close_capture)
    assert {"close", "sibling", "high-speed-streamless"} <= verdict.keys() and all(verdict.values()), verdict

    assert 'blank 0 9600 1 >COM1' in burn.batch("xp", "spti-blank-long")
    guest, log, state = fixtures["spti-blank-long"]
    assert not results("spti-blank-long", guest, log, state, wire=())["blank"]
    assert not results("spti-blank-long", guest, log, state,
                       wire=capture(wire_command(1000, 7, 0xa1, 0), status(401000, 7)))["blank"]

    assert not results("spti-blank-long", guest, log, state,
                       wire=capture(wire_command(1000, 7, 0xa1, 1), status(301663, 7)))["blank"]
    assert not results("spti-blank-long", [row.replace("ms=300663", "ms=200000") for row in guest],
                       log, state)["blank"]
    assert not results("spti-blank-long", guest, pair(0xa1, 400000, 1000, 300000), state)["blank"]
    assert not results("spti-blank-long", guest, log, "nwa=0\nsessions=1\n")["blank"]
    lagged, log, state = fixtures["spti-close-buffered"]
    lagged = [row.replace("ms=300010", "ms=197724") if row.startswith("BR cmd=close-track ") else row
              for row in lagged]
    assert results("spti-close-buffered", lagged, log, state, system="2000")["close"]

    # Windows 2000's native-writer job uses direct SPTI with a 260 s budget.
    # An application transcript or the usual 480 s SPTI budget cannot pass it.
    serial, model, state = fixtures["spti-flush-long"]
    ordinary_flush = command("flush", 200010)
    raw_flush = command("flush", 200010, timeout=260)
    raw_serial = [raw_flush if line == ordinary_flush else line for line in serial]
    raw_wire = wires["spti-flush-long"]
    raw_result = results("native-writer-260", raw_serial, model, state, wire=raw_wire, system="2000")
    assert all(raw_result.values()) and raw_result["flush"] and raw_result["content"]
    assert "filesystem" not in raw_result and "model-flush" not in raw_result
    assert not results("native-writer-260", serial, model, state, wire=raw_wire, system="2000")["flush"]
    assert not results("native-writer-260", *fixtures["native-writer-260"], system="2000")["flush"]

    assert {leg for leg in burn.LEGS if burn.compatible("2000", leg)} == {
        "spti-close-long", "spti-close-buffered", "spti-flush-long", "spti-blank-long", "spti-immed",
        "native-writer-260", "cancel-mid-close", "unplug-mid-close", "sibling-lun", "sibling-blank",
        "sibling-lun-hs", "sibling-blank-hs",
    }

    control_args = burn.devices(run, leg_hs, run / "sibling.qcow2", "b2", fail_before=True)
    assert any("blank-ms=100000" in arg and "poll-while-busy=off" in arg for arg in control_args)
    assert any("blank-ms=400000" in arg for arg in burn.devices(run, leg_hs, run / "sibling.qcow2", "b2"))
    for close_leg in burn.CLAMP_LEGS:
        assert burn.devices(run, close_leg, None, "b2", fail_before=True) == burn.devices(run, close_leg, None, "b2")

    # Check the actual guest script and emulator arguments without a launch.
    for leg in burn.LEGS:
        system = "xp" if leg == "imapiv1-burn" else "7"
        args = burn.devices(run, leg, run / "sibling.qcow2", "b2")
        next_args = burn.devices(run, leg, run / "sibling.qcow2", "b3")
        assert sum(x.startswith("usb-uas,id=stdev,bus=xh.0,port=1,pcap=") for x in args) == 1
        assert args[1].endswith("writer-b2.pcap") and next_args[1].endswith("writer-b3.pcap")
        assert sum("scsi-mmcw," in x and "lun=0" in x and "state-file=" in x for x in args) == 1
        assert any("lun=1" in x for x in args) == (leg in burn.SIBLING_LEGS)
        assert any("poll-while-busy=off" in x for x in args) == (leg in burn.HS_LEGS)
        body = burn.batch(system, leg, sw.DISK_ASSIGN_NT)
        assert "E0 EXIT burner" in body
        probe = body.index("E0 BEGIN burner")
        for evidence in ("findstr", "writer-binding-before", "tree-beforeburn", "writer-hashes"):
            assert body.index(evidence) < probe
        if burn.LEGS[leg][0]:
            assert burn.LEGS[leg][0] in body
        elif leg != "imapi2-erase":
            assert body.count("fc /b ") == len(burn.FILES)
    assert burn.firmware(["-accel", "tcg", "-m", "1024"], "bios", "xp") == [
        "-L", "bios", "-accel", "whpx", "-m", "1024"]
    assert burn.firmware(["-machine", "pc,acpi=off", "-cpu", "pentium3,-apic",
                          "-device", "ide-hd,drive=hd0,bus=ide.0,unit=0",
                          "-device", sw.CONTROLLERS["xhci"], "-boot", "order=c"], "bios", "2000") == [
        "-L", "bios", "-accel", "tcg", "-machine", "pc,acpi=off", "-cpu", "pentium3,-apic",
        "-device", "ide-hd,drive=hd0,bus=ide.0,unit=0", "-device", sw.CONTROLLERS["xhci"], "-boot", "order=c"]

    # The clamp requires a Win32 timeout. Neither CHECK CONDITION nor GOOD
    # from a successful IOCTL earns clamp credit, even near 120 s.
    sensed = failure + [command("close-track", 120800).replace("scsi=00", "scsi=02")]
    assert not results("spti-close-long", sensed, early, "", base=True)["clamp"]
    assert not results("spti-close-long", failure + [command("close-track", 120800)], early, "",
                       base=True)["clamp"]
    assert not results("spti-close-long", clamped, early.replace("elapsed_ms=121000", "elapsed_ms=90000"), "",
                       base=True)["clamp"]

    # Phase 2 of the real storage leg is replaced once, on every system and leg the case allows.
    for leg in burn.LEGS:
        for system in ("2000", "xp", "7"):
            if not burn.compatible(system, leg):
                continue
            high_speed = leg in burn.HS_LEGS
            text = burn.guest_leg(sw.leg_text("nt", "uasburn", system, False if high_speed else "rdcu"), system, leg,
                                  sw.sub_once, sw.DISK_ASSIGN_NT)
            assert (r'WINPKG\tools\rdcuinst\RDCUINST.EXE' in text) == (not high_speed)
            assert ("drivers\\usbehci.sys" in text) == high_speed
            assert text.count("E0 EXIT burner") >= 1 and "call :stick st1" not in text, (leg, system)
            assert "E0 PHASE 2 uasburn" in text and text.index("E0 EXIT install 0") < text.index("BURN="), leg
            marker = r"echo x>%XL%\P3.ON"
            assert text.count(marker) == 1
            assert text.index("E0 BEGIN burner") < text.index("E0 EXIT burner") < text.index(marker)
            assert text.index(marker) < text.index("echo E0 END>COM1")
            assert ("RDCUIMV1.EXE" in text) == burn.needs_v1(system, leg), (leg, system)
            if system == "2000":
                assert r'C:\E0\UASPKG' in text
                assert r'"%XC%:\E0CM.EXE" tree' in text and text.count('"%BURN%" binding ') == 1
                assert not re.search(r"(?im)^\s*(?:reg(?:\.exe)?|sc(?:\.exe)?)\s", text)
                assert "imapi" not in text.lower() and "RDCUBRN.JS" not in text
                if leg == "native-writer-260":
                    assert '"%BURN%" flush-test 0 260' in text
    try:
        burn.guest_leg(sw.leg_text("nt", "uas", "xp", "rdcu").replace(burn.PHASE2, ""), "xp",
                       "spti-close-long", sw.sub_once, sw.DISK_ASSIGN_NT)
        raise AssertionError("a leg without phase 2 was accepted")
    except ValueError:
        pass

    digest = "ab" * 32
    hashes = burn.guest_hashes(f"BR sha256={digest} path=C:\\WINDOWS\\system32\\drivers\\RDCUAS.SYS\r\n"
                               "BR hash-error=2 path=C:\\WINDOWS\\system32\\drivers\\imapi.sys\r\n")
    assert hashes == {"rdcuas.sys": digest}, hashes

    # An XP boot can send all stack evidence before it returns a probe result.
    def block(name, *lines):
        return [f"E0 LOG-BEGIN {name}", *lines, f"E0 LOG-END {name}"]

    evidence = ["E0 PHASE 2 uasburn"]
    evidence += block("tree-beforeburn", r"6 | status=0180200A | problem=0 | USB\VID_46F4&PID_0003\1 | UAS")
    evidence += block("writer-binding-before", "Service REG_SZ cdrom", "BR PASS")
    evidence += block("writer-hashes", *(f"BR sha256={digest} path=C:\\Drivers\\{name}"
                                        for name in ("rdcuas.sys", "rdcuxhci.sys", "cdrom.sys")), "BR PASS")
    b2 = run / "serial-b2.log"
    b2.write_text("\n".join(evidence + transcript(clamped)), encoding="ascii")
    (run / "serial-b3.log").write_text("\n".join(evidence + transcript(success)), encoding="ascii")
    (run / "writer-b2.pcap").write_bytes(retired_pcap)
    (run / "writer-b3.pcap").write_bytes(b"")
    (run / "writer.log").write_text(early + unsupported, encoding="ascii")
    rec = {"system": "xp", "leg": "spti-close-long", "fail_before": True, "boots": ["b2", "b3"],
           "binaries_sha256": {"function-package/rdcuas.sys": digest,
                               "controller-package/nt-x86/rdcuxhci.sys": digest}}

    def writer_results():
        reading = burn.guest_reading(run, rec["boots"])
        assert reading[0] == "b2"
        return {row["check"]: row for row in sw.writer_checks(
            rec, {"com": [], "host": {"cut": None}}, run, reading)}

    checks = writer_results()
    for name in ("clamp", "guest-exit", "uas-started", "optical-class", "driver-hashes"):
        assert checks[name]["verdict"] == "pass", checks[name]
    assert checks["writer-log"]["verdict"] == "fail"
    package = run / "writer-package"
    package.mkdir()
    payloads = {"RDCUAS.SYS": b"driver", "RDCUAS.INF": b"inf", "RDCUBRN.EXE": b"helper",
                "RDCUIMV1.EXE": b"imapi helper"}
    for name, content in payloads.items():
        (package / name).write_bytes(content)
    qemu = run / "qemu.exe"
    qemu.write_bytes(b"qemu")
    controller = run / "controller-package"
    (controller / "nt-x86").mkdir(parents=True)
    (controller / "nt-x86" / "rdcuxhci.sys").write_bytes(b"hcd")
    args = SimpleNamespace(pkg=package, winpkg=controller, qemu_bios=None, qemu=qemu, e0cm=qemu)
    with patch.object(sw, "static_dlls", return_value={}):
        sw.save_writer_hashes(args, qemu, run)
    for name in payloads:
        (package / name).unlink()
    package.rmdir()
    rec["binaries_sha256"] = sw.read_writer_hashes(run)
    for name, content in payloads.items():
        assert rec["binaries_sha256"]["function-package/" + name] == sha256(content).hexdigest()
    driver_hash = sha256(payloads["RDCUAS.SYS"]).hexdigest()
    snapshot_log = "\n".join(evidence + transcript(clamped))
    snapshot_log = snapshot_log.replace(f"{digest} path=C:\\Drivers\\rdcuas.sys",
                                        f"{driver_hash} path=C:\\Drivers\\rdcuas.sys")
    snapshot_log = snapshot_log.replace(f"{digest} path=C:\\Drivers\\rdcuxhci.sys",
                                        f"{sha256(b'hcd').hexdigest()} path=C:\\Drivers\\rdcuxhci.sys")
    b2.write_text(snapshot_log, encoding="ascii")
    assert writer_results()["driver-hashes"]["verdict"] == "pass"
    b2.write_text(snapshot_log.replace(driver_hash, digest), encoding="ascii")
    check = writer_results()["driver-hashes"]
    assert check["verdict"] == "fail" and "guest hash mismatch for rdcuas.sys" in check["why"], check
    b2.write_text(snapshot_log, encoding="ascii")
    rec["binaries_sha256"].pop("function-package/RDCUAS.SYS")
    check = writer_results()["driver-hashes"]
    assert check["verdict"] == "fail" and "snapshot hash missing for rdcuas.sys" in check["why"], check
    (run / "binaries-sha256.json").unlink()
    rec["binaries_sha256"] = sw.read_writer_hashes(run)
    check = writer_results()["driver-hashes"]
    assert check["verdict"] == "fail" and "snapshot hash missing for rdcuas.sys" in check["why"], check
    rec["binaries_sha256"] = {"function-package/rdcuas.sys": digest,
                              "controller-package/nt-x86/rdcuxhci.sys": digest}
    b2.write_text("\n".join(evidence + transcript(clamped)), encoding="ascii")
    for boot in rec["boots"]:
        (run / f"cmdline-{boot}.txt").write_text("qemu -accel tcg\n", encoding="ascii")
        (run / f"accel-{boot}.txt").write_text("tcg (tcg forced)\n", encoding="ascii")
    assert writer_results()["whpx"]["verdict"] == "fail"
    rec["system"] = "2000"
    assert writer_results()["tcg"]["verdict"] == "pass"
    (run / "cmdline-b3.txt").write_text("qemu -accel tcg -accel whpx\n", encoding="ascii")
    assert writer_results()["tcg"]["verdict"] == "fail"
    rec["system"] = "xp"
    (run / "writer-b2.pcap").write_bytes(b"")
    (run / "writer-b3.pcap").write_bytes(retired_pcap)
    assert writer_results()["clamp"]["verdict"] == "fail"

    b2.write_text("\n".join(evidence + transcript(start)), encoding="ascii")
    (run / "serial-b3.log").write_text("E0 BOOT nt\nE0 END already\n", encoding="ascii")
    (run / "host.log").write_text("    657 s  boot b2 ended (exit 3221226505)\n", encoding="ascii")
    assert writer_results()["qemu-crash"]["verdict"] == "fail"
    assertion = 'usb_uas_cancel_io: assertion failed: (!"canceled usb packet not found")'
    (run / "qemu-b2.err").write_text(assertion, encoding="ascii")
    checks = writer_results()
    assert "3221226505" in checks["qemu-crash"]["why"] and assertion in checks["qemu-crash"]["why"]
    assert checks["guest-exit"]["verdict"] == checks["clamp"]["verdict"] == "fail"
    for name in ("uas-started", "optical-class", "driver-hashes"):
        assert checks[name]["verdict"] == "pass", checks[name]
    (run / "host.log").unlink()
    assert writer_results()["qemu-crash"]["verdict"] == "fail"
    print("UAS optical writer fixtures passed (including both High Speed legs and the shipped clamp control)")


def pe_image(imports, pe32_plus=True, name_rva=None):
    """A minimal PE image: one section (RVA 0x1000, file offset 0x200) holding
    the import descriptors and the DLL names."""
    opt_size = 240 if pe32_plus else 224
    opt = bytearray(opt_size)
    struct.pack_into("<H", opt, 0, 0x20b if pe32_plus else 0x10b)
    dirs = 112 if pe32_plus else 96
    struct.pack_into("<I", opt, dirs - 4, 16)
    struct.pack_into("<II", opt, dirs + 8, 0x1000, 20 * (len(imports) + 1))
    body = bytearray(0x200)
    names = 20 * (len(imports) + 1)
    for i, dll in enumerate(imports):
        rva = 0x1000 + names if name_rva is None else name_rva
        struct.pack_into("<5I", body, 20 * i, 0, 0, 0, rva, 0x1100)
        body[names:names + len(dll) + 1] = dll.encode("ascii") + b"\0"
        names += len(dll) + 1
    head = bytearray(0x40)
    head[:2] = b"MZ"
    struct.pack_into("<I", head, 0x3c, 0x40)
    coff = struct.pack("<HHIIIHH", 0x8664 if pe32_plus else 0x14c, 1, 0, 0, 0, opt_size, 0x22)
    section = struct.pack("<8sIIIIIIHHI", b".idata", 0x200, 0x1000, 0x200, 0x200, 0, 0, 0, 0, 0xc0000040)
    image = head + b"PE\0\0" + coff + opt + section
    return bytes(image + bytes(0x200 - len(image)) + body)


def qemu_inventory(run):
    """Both import graphs, unresolved names and malformed images."""
    for plus in (True, False):
        assert sw.pe_imports(pe_image(["libglib-2.0-0.dll", "KERNEL32.dll"], plus)) == [
            "libglib-2.0-0.dll", "KERNEL32.dll"]
    assert sw.pe_imports(pe_image([])) == []
    good = pe_image(["a.dll"])
    opt, sec = 0x58, 0x58 + 240
    short_optional = bytearray(good)
    struct.pack_into("<H", short_optional, 0x54, 2)
    short_optional[opt + 2:opt + 42] = good[sec:sec + 40]
    short_directory = bytearray(good)
    struct.pack_into("<I", short_directory, opt + 124, 39)
    straddling = bytearray(good)
    struct.pack_into("<I", straddling, sec + 16, 39)
    trailing_name = bytearray(pe_image(["a.dll"], name_rva=0x11fd))
    trailing_name[-3:] = b"xyz"
    trailing_name += b"\0"
    for bad in (b"", b"MZ", good[:0x40] + b"NE\0\0" + good[0x44:], good[:0x180], good[:0x210],
                pe_image(["a.dll"], name_rva=0x5000), good[:0x200] + b"\1" * 0x200,
                short_optional, short_directory, straddling, trailing_name):
        try:
            sw.pe_imports(bad)
            raise AssertionError("bad PE bytes accepted")
        except ValueError:
            pass
    exe_dir, on_path, system = run / "qemu", run / "ucrt64", run / "Windows"
    for d in (exe_dir, on_path, system / "System32"):
        d.mkdir(parents=True)
    exe = exe_dir / "qemu-system-x86_64.exe"
    exe.write_bytes(pe_image(["libglib-2.0-0.dll", "KERNEL32.dll", "api-ms-win-crt-runtime-l1-1-0.dll",
                              "libbeside.dll", "nowhere.dll"]))
    (exe_dir / "libbeside.dll").write_bytes(pe_image(["libglib-2.0-0.dll", "qemu-system-x86_64.exe"]))
    (on_path / "libglib-2.0-0.dll").write_bytes(pe_image(["libintl-8.dll", "kernel32.dll"]))
    (on_path / "libintl-8.dll").write_bytes(b"not a PE image")
    (on_path / "KERNEL32.dll").write_bytes(b"a copy on PATH is not the one loaded")
    (system / "System32" / "KERNEL32.dll").write_bytes(pe_image([]))
    path = os.pathsep.join([str(system / "System32"), "", str(on_path)])
    img = exe_dir / "qemu-img.exe"
    img.write_bytes(pe_image(["img-only.dll"]))
    (on_path / "img-only.dll").write_bytes(pe_image(["img-leaf.dll", "img-missing.dll"]))
    (on_path / "img-leaf.dll").write_bytes(pe_image([]))
    got = sw.static_dlls((str(exe), str(img)), path, str(system))
    want = {"qemu-dll/libbeside.dll", "qemu-dll/libglib-2.0-0.dll", "qemu-dll/libintl-8.dll",
            "qemu-dll/img-only.dll", "qemu-dll/img-leaf.dll", "qemu-dll-error/libintl-8.dll",
            "qemu-dll-unresolved/nowhere.dll", "qemu-dll-unresolved/img-missing.dll"}
    assert set(got) == want, got
    assert got["qemu-dll/libintl-8.dll"] == sw.sc_sha(on_path / "libintl-8.dll")
    assert got["qemu-dll-error/libintl-8.dll"].startswith("ValueError"), got
    assert list(got) == sorted(got) and got == sw.static_dlls((str(exe), str(img)), path, str(system))
    assert set(sw.static_dlls((str(exe), str(img)), "", str(system))) == {
        "qemu-dll/libbeside.dll", "qemu-dll-unresolved/libglib-2.0-0.dll",
        "qemu-dll-unresolved/nowhere.dll", "qemu-dll-unresolved/img-only.dll"}
    exe.write_bytes(b"MZ")
    assert set(sw.static_dlls((str(exe),), path, str(system))) == {"qemu-dll-error/qemu-system-x86_64.exe"}
    if sys.platform == "win32":
        assert "kernel32.dll" in [n.lower() for n in sw.pe_imports(Path(sys.executable).read_bytes())]
    print("QEMU static DLL inventory fixtures passed")


def nt_serial_actions(run):
    p = cls.ports(47200)
    guest = cls.make_nt_run(SimpleNamespace(NtRun=object), None, None)
    reader = guest()
    reader.run, reader.p = str(run), p
    reader.qmp = Mock(return_value=True)
    log = run / "com1.log"
    reader.a = SimpleNamespace(case="ser-two")
    reader.to(0)
    markers = []
    for phase, _, _, _ in cls.SERIAL_TWO:
        markers.append("SR SNAP %s ready" % phase)
        log.write_text("\n".join(markers) + "\n")
        reader.during()
        if phase == "AB":
            assert reader.state == 1
            markers.append("SR TWO-SESSIONS-END")
            log.write_text("\n".join(markers) + "\n")
            reader.during()
    expected = [("device_add", "dev2"), ("device_del", "dev1"), ("device_add", "dev1"),
                ("device_del", "dev1"), ("device_add", "dev3"), ("device_del", "dev3"),
                ("device_add", "dev1"), ("device_del", "dev1"), ("device_del", "dev2"),
                ("device_add", "dev2"), ("device_add", "dev1")]
    assert [(c.args[0], c.kwargs["id"]) for c in reader.qmp.call_args_list] == expected
    added = {c.kwargs["id"]: (c.kwargs["serial"], c.kwargs["chardev"])
             for c in reader.qmp.call_args_list if c.args[0] == "device_add"}
    assert len({serial for serial, _ in added.values()}) == 3
    assert [added[node][1] for node in ("dev1", "dev2", "dev3")] == ["ser0", "ser1", "ser2"]
    args = cls.nt_devices("ser-two", p)
    for chardev, key in (("ser0", "serial"), ("ser1", "serial2"), ("ser2", "serial3")):
        assert cls.serial_socket(chardev, p[key]) in args
    assert ("usb-userial,id=dev1,bus=x1.0,port=1,chardev=ser0,kind=acm,serial=RDC-ACM-1"
            in cls.nt_devices("ser-acm", p))
    fragments = [b"!RDC-SR:BA-", b"LAST:COM3!", b"other bytes", b""]
    wire = Mock()
    wire.recv.side_effect = fragments
    echo = run / "echo.log"
    with patch.object(cls.socket, "create_connection", return_value=wire):
        cls.Echo(p["serial"], echo).run()
    assert wire.sendall.call_args_list == [call(part) for part in fragments[:-1]]
    assert cls.serial_two_tokens({"echo": echo.read_text()})["a"] == [("BA-LAST", "COM3")]

    for case, part in (("ser-pl2303", "pl2303hx"), ("ser-cp210x", "cp2102")):
        reader.a.case = case
        reader.chip = object()
        old = reader.chip
        reader.qmp.reset_mock()

        def qmp(name, **args):
            # The initial chardev disappeared with dev1. The first re-add
            # can also race completion of the USB device deletion.
            return name != "chardev-remove" and (
                name != "device_add" or reader.qmp.call_args_list.count(call(name, **args)) > 1)

        reader.qmp.side_effect = qmp
        reader.to(0)
        with patch.object(cls.time, "sleep"), patch.object(cls, "stop_chip") as stop, \
             patch.object(cls, "start_chip") as start:
            log.write_text("SR GONE-WAIT\n")
            reader.during()
            reader.t_state -= 20
            log.write_text("SR GONE-REOPEN-WAIT\n")
            reader.during()
            assert reader.state == 3
            reader.during()
        stop.assert_called_once_with(old)
        start.assert_called_once_with(part, p["redir2"], str(run), sys.executable, "-replug")
        add = call("device_add", driver="usb-redir", id="dev1", bus="x1.0", port="1", chardev="red1")
        assert reader.qmp.call_args_list == [
            call("device_del", id="dev1"),
            call("chardev-add", id="red1", backend=cls.redir_backend(p["redir2"])), add, add]
        assert reader.state == 2
    print("NT serial hotplug fixtures passed")


def source_ids(core, windows, model):
    def macro(file, name):
        return re.search(r'^#define\s+' + name + r'\s+"([^"]+)"', file.read_text(), re.M)[1].replace("\\\\", "\\")

    def qualifier(file, name, speed):
        source = file.read_text()
        desc = re.search(r"static const USBDesc " + name + r" = \{(.*?)^\};", source, re.M | re.S)[1]
        assert re.search(r"\." + speed + r"\s*=\s*&", desc)
        vid, pid = (int(re.search(r"\." + field + r"\s*=\s*(0x[0-9a-fA-F]+)", desc)[1], 16)
                    for field in ("idVendor", "idProduct"))
        return "&VID_%04X&PID_%04X" % (vid, pid)

    xhci = core / "src/xhci/xhci_hub.h"
    ehci = windows / "src/wdm/ehci/rdcu_ehci_pure.h"
    hub2 = model / "hw/usb/dev-hub.c"
    hub3 = model / "hw/usb/dev-hub3.c"
    assert re.search(r'strcmp\(s->tt, "single"\)[^{]*\{[^}]*usb_desc\s*=\s*&desc_hub_stt;', hub2.read_text())
    assert re.search(r"usb_desc\s*=\s*&desc_hub3;", hub3.read_text())
    hs = qualifier(hub2, "desc_hub_stt", "high")
    ss = qualifier(hub3, "desc_hub3", "super")
    root, hubs, _ = h.layout("xhci", False)
    assert root == macro(xhci, "XHCI_ID_ROOT_HUB")
    assert [hub[1] for hub in hubs] == [macro(xhci, "XHCI_ID_HUB") + hs, macro(xhci, "XHCI_ID_HUB30") + ss]
    root, hubs, _ = h.layout("ehci", False)
    assert root == macro(ehci, "RDCU_EHCI_ID_ROOT_HUB")
    assert [hub[1] for hub in hubs] == [macro(ehci, "RDCU_EHCI_ID_HUB") + hs]
    assert re.search(r"\.super\s*=\s*&", (model / "hw/usb/dev-storage.c").read_text())


SERIAL_RESET = "usb_serial_handle_control dev 1:1 got control 0x4000, value 0x0"
SERIAL_PROBE = "\n".join(     # the port probe's open and close, before the session
    [SERIAL_RESET, "usb_serial_set_baud dev 1:1 baud rate 9600"]
    + ["usb_serial_handle_control dev 1:1 got control 0x4001, value 0x%x" % v for v in (0x303, 0x300)]) + "\n"
SERIAL_TRACE = "\n".join(
    [SERIAL_RESET, "usb_serial_set_baud dev 1:1 baud rate 9600",
     "usb_serial_handle_control dev 1:1 got control 0x4001, value 0x303",
     "usb_serial_set_baud dev 1:1 baud rate 115384"]
    + ["usb_serial_handle_control dev 1:1 got control 0x4001, value 0x%x" % v
       for v in (0x101, 0x202, 0x100, 0x200, 0x101, 0x202, 0x300)]
    + ["usb_serial_set_baud dev 1:1 baud rate 9600", "usb_serial_handle_control dev 1:1 got control 0x4001, value 0x303"])


def shipped_serial():
    usb = r"USB\VID_0403&PID_6001\RDCSERINF"
    child = r"RDCUSER\PORT\001"
    target = r"\Device\RdcuSerialPnp00000000"
    before = "SI db 0|03\nSI snapshot-end"
    first = "\n".join((
        "SI node %s|-|USB serial bridge|rdcuser|0|8|0|0|-" % usb,
        "SI node %s|COM3|USB Serial Port (COM3)|rdcuser|0|8|0|0|%s" % (child, usb),
        "SI map %s|COM3" % target, "SI link COM3|%s" % target,
        "SI db 0|07", "SI snapshot-end"))
    com = ["SI staged RDCUSER2.INF|oem0.inf", "SI staged RDCUSERC.INF|oem1.inf",
           "SI installed " + usb, "SR OPEN COM3 ok=1",
           "SR ECHO baud=9600 sent=4096 got=4096 sumsent=0a sumgot=0a bad=0 ms=4 ok",
           "SR ECHO baud=115200 sent=4096 got=4096 sumsent=0a sumgot=0a bad=0 ms=4 ok",
           "SR MODEM after=open read=1 status=00", *("SR ESCAPE %s ok=1" % op for op in serinf.sc.SER_ESCAPES),
           *("SR MODEM after=%s read=1 status=00" % op for op in serinf.sc.SER_ESCAPES),
           "SR TIMEOUT-SET ok=1", "SR TIMEOUT ok=1 got=0 ms=2000", "SR CLOSE ok=1", "SR SESS-END", "SR GONE-WAIT",
           "SR GONE-READ ok=0 error=31 got=0 ms=4000",
           "SR GONE-LINK COM3 absent error=2", "SR GONE-CLOSE ok=1",
           "SR GONE-SERIALCOMM values=2", "SR GONE-REOPEN-WAIT", "SR GONE-REOPEN ok=1 after=10",
           "SI disable-open " + child + "|COM3", "SI change held|0|5|0|0|8|0",
           "SI disable-close 1", "SI change closed|1|0|0|0|0|22"]
    logs = {"si-before": before, "si-first": first, "si-same": first,
            "si-other": first, "si-dialogs": "SI dialogs-end"}
    screen = {"samples": 4, "stage_samples": {"ports-child": 1}, "same_socket": "Port 1", "other_socket": "Port 2",
              "same_removed": True, "other_removed": True}

    def verify(logs=logs, com=com, screen=screen, trace=SERIAL_PROBE + SERIAL_TRACE, echo="echoed 8192 bytes in all"):
        result = sw.evaluate("xp", "uhci", "ser-inf", {"com": com, "logs": logs, "trace": trace, "echo": echo,
                                                       "host": {"ser-inf": screen}})
        return {c["check"]: c["verdict"] for c in result}

    full = verify()
    assert len(full) == 11 and set(full.values()) == {"pass"}, full
    assert set(verify({}, [], {}, "", "").values()) == {"NOT_READ"}
    assert verify(echo="echoed 4096 bytes in all")["session-echo"] == "fail"
    assert verify(com=[l.replace("got=4096", "got=4095") for l in com])["session-echo"] == "fail"
    assert verify(com=[l for l in com if l != "SR CLOSE ok=1"])["session-echo"] == "fail"
    bare = verify(trace="")
    assert bare["session-echo"] == bare["session-lines"] == "fail"
    assert verify(com=[l.replace("clrrts ok=1", "clrrts ok=0") for l in com])["session-lines"] == "fail"
    def swapped(old, new):
        assert any(old in l for l in com)
        return verify(com=[l.replace(old, new) for l in com])

    session = ("session-echo", "session-lines", "session-timed-read")
    assert swapped("got=0 ms=2000", "got=0 ms=20")["session-timed-read"] == "fail"
    assert swapped("got=0 ms=2000", "got=0 ms=3000")["session-timed-read"] == "fail"
    assert swapped("TIMEOUT-SET ok=1", "TIMEOUT-SET ok=0")["session-timed-read"] == "fail"
    assert swapped("after=open read=1", "after=open read=0")["session-lines"] == "fail"
    assert swapped("after=setrts2 read=1", "after=setrts2 read=0")["session-lines"] == "fail"
    refused = swapped("SR OPEN COM3 ok=1", "SR OPEN COM3 ok=0 error=5")
    assert all(refused[c] == "fail" for c in session)
    # A second open before the end, no end, and the session's lines after its end: no whole session.
    for com2 in (com + ["SR OPEN COM3 ok=1"], com[:4] + ["SR OPEN COM4 ok=1"] + com[4:], [l for l in com if l != "SR SESS-END"],
                 ["SR OPEN COM3 ok=1", "SR SESS-END"] + [l for l in com if l not in ("SR OPEN COM3 ok=1", "SR SESS-END")]):
        mixed = verify(com=com2)
        assert all(mixed[c] == "fail" for c in session)
    silent = verify(com=[l for l in com if not l.startswith("SR ") or l.startswith("SR GONE-")])
    assert all(silent[c] == "NOT_READ" for c in session)
    # The device's side must be the session's own: the later removal session sets 9600 and both lines too.
    lines = SERIAL_TRACE.splitlines()
    # Without the session's own 9600, neither the later session's nor the earlier probe's stands in for it.
    # The probe's close may be missing from the trace: the session's own reset divides the two.
    unclosed = "\n".join(SERIAL_PROBE.splitlines()[:-1]) + "\n"
    for probe in ("", SERIAL_PROBE, unclosed):
        assert verify(trace=probe + "\n".join(lines[:1] + lines[2:]))["session-echo"] == "fail"
    # Nor does the probe's reset or its both-on request, with its close in the trace or not.
    for probe in ("", SERIAL_PROBE, unclosed):
        for lost in ((0,), (0, 1), (0, 2), (2,), (0, 1, 2)):
            less = verify(trace=probe + "\n".join(l for i, l in enumerate(lines) if i not in lost))
            assert less["session-echo"] == less["session-lines"] == "fail", (probe, lost)
    assert verify(trace=unclosed + SERIAL_TRACE)["session-echo"] == "pass"
    assert verify(trace=SERIAL_TRACE)["session-echo"] == "fail"      # no probe seen
    for drop in (3, 6, 7, 8, 9):     # the change to 115200, then each request that changes a line
        less = verify(trace=SERIAL_PROBE + "\n".join(lines[:drop] + lines[drop + 1:]))
        assert less["session-lines"] == "fail", drop
    assert verify(trace=SERIAL_PROBE + "\n".join(lines[:1] + lines[3:4] + lines[1:3] + lines[4:]))["session-echo"] == "fail"
    assert verify(com=com[:1] + com[2:])["shipped-inf-install"] == "fail"
    assert verify(dict(logs, **{"si-first": first.replace("|-|USB serial bridge", "|COM3|USB serial bridge")}))[
        "parent-com-number"] == "fail"
    assert verify(dict(logs, **{"si-first": first.replace("07", "03")}))["child-com-agreement"] == "fail"
    assert verify(dict(logs, **{"si-other": first.replace("COM3", "COM4")}))["replug-other-socket"] == "fail"
    assert verify(com=com + ["SR GONE-SERIALCOMM %s=COM3" % target])["surprise-removal-open"] == "fail"
    assert verify(com=com[:-3] + ["SI change held|1|0|0|0|0|22"])["disable-open-veto"] == "fail"
    recovered = com[:-3] + ["SI change held|1|0|1|0|25190666|0",
                            "SI change recover|1|0|0|0|25190666|0"] + com[-2:]
    assert verify(com=recovered)["disable-open-veto"] == "pass"
    assert verify(com=recovered[:-1] + ["SI change closed|1|0|0|0|25190666|0"])[
        "disable-open-veto"] == "fail"
    signing = {"kind": "xp-logo", "stage": "first-install", "key": "alt-c", "samples": 2}
    staging_signing = dict(signing, stage="stage")
    child_signing = dict(signing, stage="ports-child")
    parent_wizard = {"kind": "xp-fnh-internet", "stage": "first-install", "key": "esc"}
    internet, method, finish = [{"kind": kind, "stage": "ports-child", "key": "ret"}
                                for kind in ("xp-fnh-internet", "xp-fnh-next", "xp-fnh-finish")]
    answered = [staging_signing, dict(staging_signing), parent_wizard, signing,
                internet, method, child_signing, finish]
    covered = dict(screen, dialogs=answered)
    assert verify(screen=covered)["install-prompts"] == "pass"
    counts = serinf.facts({"logs": logs, "com": com, "host": {serinf.CASE: covered}})
    assert counts["parent_signing_prompt_count"] == 3
    assert counts["child_signing_prompt_count"] == 1
    assert verify(com=com[:1] + com[2:], screen=covered)["install-prompts"] == "fail"
    assert verify(screen=dict(screen, dialogs=answered[1:]))["install-prompts"] == "pass"
    assert counts["child_wizard_run_count"] == 1
    for excess in ([signing], [child_signing], [internet, method, finish]):
        assert verify(screen=dict(screen, dialogs=answered + excess))["install-prompts"] == "fail"
    assert verify(screen=dict(screen, dialogs=[{"kind": "xp-fnh", "samples": 1}]))["install-prompts"] == "fail"
    assert verify(screen=dict(screen, dialogs=[dict(internet, key="alt-t")]))["install-prompts"] == "fail"
    assert verify(screen=dict(screen, dialogs=[dict(signing, key=None)]))["install-prompts"] == "fail"
    assert verify(screen=dict(screen, stage_samples={}, dialogs=[signing]))["install-prompts"] == "NOT_READ"
    assert verify(dict(logs, **{"si-dialogs": "SI dialog Copy Error\nSI dialogs-end"}))["install-prompts"] == "fail"

    for system in ("2000", "xp", "xp64"):
        batch = sw.leg_text("nt", "ser-inf", system)
        assert "RDCUSRT.INF" not in batch and "system32\\drivers\\RDCUSER.SYS" not in batch
        assert 'for %%i in (RDCUSER2.INF RDCUSERC.INF) do (' in batch
        assert batch.index('stage "%XL%') < batch.index("E0 EXIT install 0") < batch.index("E0 WANT plug ser-inf")
        assert batch.index('install "%XL%') < batch.index("E0 SI-WATCH ports-child") < batch.index("si-first")
        assert batch.index('install "%XL%') < batch.index("sess %SIPORT%") < batch.index("gone %SIPORT%") < batch.index("E0 WANT move ser-inf")
        assert set(sw.package_files("ser-inf", system)) == {
            "RDCUSER.SYS", "RDCUSER2.INF", "RDCUSERC.INF", "RDCUSRSS.EXE", "RDCUSRSI.EXE"
        }
    print("Shipped serial INF batch and verdict fixtures passed")


def shipped_serial_watcher():
    class Parent:
        def __init__(self, a):
            self.a, self.p = a, {}
            self.qmp, self.layout, self.shots = 49190, "qwerty", None
            self.note, self.t0 = Mock(), sw.time.time()

        def leg(self, make_watcher):
            return make_watcher("xp")

    class ModalWatcher:
        def __init__(self, port, layout, mode, shots, log):
            self.port, self.layout, self.log = port, layout, log
            self.capture, self.check_black_screen = Mock(), Mock()
            self.keep = lambda screen, kind: kind + ".png"

    for system, wizard in (("xp", "xp-fnh-internet"), ("xp64", "xp-fnh-internet"), ("2000", "w2k-fnh-page")):
        signing, key = serinf.SIGNING_KEYS[system]
        screens = SimpleNamespace(ModalWatcher=ModalWatcher, window_match=Mock())
        q = Mock()
        reading = sw.make_reading(SimpleNamespace(Reading=Parent, screens=screens), q)(
            SimpleNamespace(guest=system, case=serinf.CASE, controller="uhci"))
        watcher = reading.leg()
        def sample(stage, kind, expected_key):
            if reading.ser_inf_stage != stage:
                reading.on_line("E0 SI-WATCH " + stage, watcher)
            matches = {kind: (10, 20)}
            if kind and kind.startswith("xp-fnh-"):
                matches["xp-fnh"] = (10, 19)
            screens.window_match.side_effect = lambda screen, label: matches.get(label)
            q.send_chord.reset_mock()
            watcher.look()
            assert q.send_chord.call_args_list == (
                [call(watcher.port, expected_key, watcher.layout)] if expected_key else [])

        parent = [("first-install", wizard, "esc"), ("first-install", signing, key)]
        child = [("ports-child", wizard, None), ("ports-child", signing, key)]
        if system in ("xp", "xp64"):
            child = [("ports-child", wizard, "alt-t"), ("ports-child", wizard, "ret"),
                     ("ports-child", wizard, None), ("ports-child", "xp-fnh-next", "ret"),
                     ("ports-child", "xp-fnh-next", None), ("ports-child", signing, key),
                     ("ports-child", "xp-fnh-finish", "ret")]
        for step in parent + child:
            sample(*step)

        seen = reading.ser_inf_host["dialogs"]
        if system in ("xp", "xp64"):
            assert [d["kind"] for d in seen] == [wizard, signing, wizard, "xp-fnh-next", signing, "xp-fnh-finish"]
            assert [(d["stage"], d["keys"]) for d in seen] == [
                ("first-install", ["esc"]), ("first-install", ["alt-c"]), ("ports-child", ["alt-t", "ret"]),
                ("ports-child", ["ret"]), ("ports-child", ["alt-c"]), ("ports-child", ["ret"])]
            assert seen[2]["samples"] == 3 and seen[3]["samples"] == 2
            for other in ("xp-fnh", "xp-fnh-no-driver"):
                sample("ports-child", other, "ret")
            assert reading.ser_inf_wizard_keys == 7
            for step in range(8):
                sample("ports-child", None, None)
                sample("ports-child", "xp-fnh-next", "ret" if step < 5 else None)
            assert reading.ser_inf_wizard_keys == 12 and "key" not in seen[-1]
        else:
            assert [(d["stage"], d["kind"], d.get("key")) for d in seen] == parent + child
    print("Shipped serial INF watcher fixtures passed")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--sources", type=Path, nargs=3, metavar=("CORE", "WINDOWS", "MODEL"),
                        help="check hub IDs against these source checkouts")
    args = parser.parse_args()
    shipped_serial()
    shipped_serial_watcher()
    storejet()
    topology()
    work = Path.cwd().resolve()
    run = work / ("fdrigs-" + uuid4().hex)
    run.mkdir()
    try:
        w95_verdicts(run, "ehci", False)
        w95_verdicts(run, "xhci", True)
        topology_launch(run)
        w95_launch(run)
        run_errors(run)
        storejet_prepare_error(run)
        storejet_real_bot(run)
        uas_writer(run)
        qemu_inventory(run)
        nt_serial_actions(run)
    finally:
        if run.resolve().parent == work:
            shutil.rmtree(run)
    if args.sources:
        source_ids(*args.sources)
        print("Hosted hub IDs agree with the driver and model sources")
    print("StoreJet and hosted hub fixtures passed")
