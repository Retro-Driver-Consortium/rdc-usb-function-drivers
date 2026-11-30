"""Host-only checks for the StoreJet policies and hosted hub topology."""

# Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.

import argparse
import json
import re
import shutil
import struct
from contextlib import redirect_stdout
from io import StringIO
from pathlib import Path
from hashlib import shake_256
from types import SimpleNamespace
from uuid import uuid4
from unittest.mock import Mock, call, patch

import hubtopo as h
import run_clswdm as cls
import stochecks as sc
import stowdm as sw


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
    reading = Mock()
    reading.prepare.side_effect = ValueError("StoreJet leg text changed")
    with (patch.object(sw, "load_windows", return_value=(None, None)),
          patch.object(sw, "winpkg_kind", return_value="rdcu"),
          patch.object(sw, "make_reading", return_value=Mock(return_value=reading)),
          patch.object(sw.os.path, "exists", return_value=True), patch.object(sw.os, "listdir", return_value=[]),
          patch.object(sw.os, "makedirs"), redirect_stdout(StringIO()) as stdout):
        assert sw.cmd_leg(a) == 4
        assert "StoreJet leg text changed" in stdout.getvalue()
    reading.setup_boot.assert_not_called()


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
        reading = Mock(dir=str(dest), boots=["b1", "b2"], policy_boots={"st1": {"tag": "b2", "usb": usb}})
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


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--sources", type=Path, nargs=3, metavar=("CORE", "WINDOWS", "MODEL"),
                        help="check hub IDs against these source checkouts")
    args = parser.parse_args()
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
    finally:
        if run.resolve().parent == work:
            shutil.rmtree(run)
    if args.sources:
        source_ids(*args.sources)
        print("Hosted hub IDs agree with the driver and model sources")
    print("StoreJet and hosted hub fixtures passed")
