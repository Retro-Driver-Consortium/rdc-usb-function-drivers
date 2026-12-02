# Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
"""Read the viewer checks and guest leg generation without starting guests."""

from contextlib import redirect_stdout
import base64
from io import StringIO
import json
from pathlib import Path
import re
import struct
import subprocess
import tempfile
import threading
import time
from types import SimpleNamespace
import unittest
from unittest.mock import Mock, call, patch

import run_view
import viewcheck
import viewcrash


def bitmap(flat=False, two_levels=False, peak=255):
    # Width is odd so a coloured padding byte cannot count as a pixel.
    levels = (0,) * 6 if flat else ((0,) * 5 + (peak,) if two_levels else (0, 50, 100, 150, 200, 255))
    pixels = b"".join(bytes((level,)) * 3 for level in levels[:3]) + b"\xff" * 3
    pixels += b"".join(bytes((level,)) * 3 for level in levels[3:]) + b"\xff" * 3
    return (b"BM" + struct.pack("<III", 54 + len(pixels), 0, 54)
            + struct.pack("<IiiHHIIiiII", 40, 3, 2, 1, 24, 0, len(pixels), 0, 0, 0, 0) + pixels)


def poweroff_receipt(tag):
    return dict(boot=tag, code=0, poweroff_requested=True, shutdown_seconds=5, exit_seconds=6,
                shutdown=dict(guest=True, reason="guest-shutdown"), monitor_ready=True, monitor_finished=True,
                monitor_error=None, unexpected_reset=None, unexpected=False)


class ViewChecks(unittest.TestCase):
    def setUp(self):
        self.snapshot = bitmap()
        self.logs = {
            "viewer-list": "devices=0:Microsoft WDM Image Capture (Win32)\r\n\r\n",
            "viewer-test": ("connect=ok\npreview=ok\nformat=3x2 16 YUY2\nframes=30\nlastbytes=12\n"
                            "snapshot=C:\\VIDPKG\\SNAP.BMP bytes=78\nview=3x2x24\nresult=PASS\n"),
            "viewer-bmp": "view=24x16x24\nresult=PASS\n",
            "viewer-jpg": "view=32x24x24\nresult=PASS\n",
        }
        self.lines = ["G FIND name=rdcuehci started=1 seconds=0", "G FIND name=rdcuvdu started=1 seconds=24",
                      "G VIEW EXIT list 0", "G VIEW EXIT test 0", "G VIEW EXIT bmp 0", "G VIEW EXIT jpg 0",
                      "G VIEW END", "E0 END"]
        self.host = dict(device="uvcsim", exchange_files=["LIST.TXT"],
                         model_events=["connected", "commit", "stream_start", "frame"])

    def fails(self, system="98se"):
        return {r["check"] for r in viewcheck.evaluate(system, 30, self.logs, self.snapshot,
                                                       self.lines, self.host) if r["verdict"] == "FAIL"}

    def test_good(self):
        for system in ("98se", "me", "2000"):
            self.assertEqual(self.fails(system), set())

    def test_xp_rdc_requires_both_devnodes_before_plug(self):
        pci = self.lines[0] + " id_prefix=" + viewcheck.XP_PCI_PREFIX
        hub = "G FIND name=rdcuehci started=1 seconds=9 id_prefix=" + viewcheck.XP_ROOT_HUB_PREFIX
        plug = "E0 WANT plug uvcsim"
        for receipts, failed in (
            ([pci, hub, plug], set()),
            ([hub, plug], {"controller-start"}),
            ([pci, plug], {"root-hub-start"}),
            ([pci, plug, hub], {"root-hub-start"}),
            ([pci, hub.replace("started=1", "started=0")], {"root-hub-start"}),
            ([pci, hub.replace("ROOT_HUB", "ROOT_HUB_OTHER"), plug], {"root-hub-start"}),
            ([pci.replace("started=1", "started=0"), hub, plug], {"controller-start"}),
        ):
            with self.subTest(receipts=receipts):
                original = self.lines
                self.lines = receipts + original[1:]
                self.assertEqual(self.fails("xp"), failed)
                self.lines = original

    def test_xp_inbox_uses_only_its_controller(self):
        self.lines[0] = "G FIND name=usbehci started=1 seconds=0"
        self.assertEqual(self.fails("xp"), set())
        rows = viewcheck.evaluate("xp", 30, self.logs, self.snapshot, self.lines, self.host)
        self.assertNotIn("root-hub-start", {r["check"] for r in rows})

    def test_xp_controller_failure_and_absent_model(self):
        self.lines[0] = "G FIND name=rdcuehci started=0 seconds=420"
        self.lines.append("G VIEW ehci-start=failed")
        self.host["model_events"] = []
        rows = {r["check"]: r for r in viewcheck.evaluate(
            "xp", 30, self.logs, self.snapshot, self.lines, self.host)}
        self.assertEqual(rows["controller-start"]["verdict"], "FAIL")
        self.assertEqual(rows["model-stream"]["why"], "guest did not request a camera plug")
        self.lines.append("E0 WANT plug uvcsim")
        rows = {r["check"]: r for r in viewcheck.evaluate(
            "xp", 30, self.logs, self.snapshot, self.lines, self.host)}
        self.assertEqual(rows["model-stream"]["why"], "plug requested with no model events read")

    def test_altered_log_fields(self):
        original = self.logs["viewer-test"]
        for before, after, check in (
            ("connect=ok", "connect=fail", "connect"),
            ("preview=ok", "preview=fail", "preview"),
            ("frames=30", "frames=29", "frames"),
            ("lastbytes=12", "lastbytes=0", "frames"),
            ("format=3x2", "format=4x2", "snapshot-size"),
            ("bytes=78", "bytes=77", "snapshot-bytes"),
            ("view=3x2x24", "view=3x2x32", "snapshot-reopen"),
            ("result=PASS", "result=FAIL timeout", "viewer-test-result"),
        ):
            with self.subTest(check=check, field=before):
                self.logs["viewer-test"] = original.replace(before, after)
                self.assertEqual(self.fails(), {check})

    def test_broken_or_flat_bitmap(self):
        self.snapshot = bitmap(flat=True)
        self.assertEqual(self.fails(), {"snapshot-content"})
        self.snapshot = bitmap(two_levels=True)
        self.assertEqual(self.fails(), {"snapshot-content"})
        self.snapshot = bitmap()[:-1]
        self.assertEqual(self.fails(), {"snapshot"})

    def test_brio_low_contrast_snapshot(self):
        self.host["device"] = "brio"
        self.snapshot = bitmap(two_levels=True, peak=1)
        self.assertEqual(self.fails(), set())
        self.snapshot = bitmap(flat=True)
        self.assertEqual(self.fails(), {"snapshot-content"})

    def test_2000_requires_selected_controller(self):
        self.host["mode_2000"] = "rdc"
        self.assertEqual(self.fails("2000"), set())
        self.host["mode_2000"] = "inbox"
        self.assertEqual(self.fails("2000"), {"controller-start"})
        self.lines[0] = self.lines[0].replace("rdcuehci", "usbehci")
        self.assertEqual(self.fails("2000"), set())

    def test_bitmap_masks(self):
        pixels = b"\x00\x00\xff\xff"
        data = (b"BM" + struct.pack("<III", 70, 0, 66)
                + struct.pack("<IiiHHIIiiII", 40, 2, 1, 1, 16, 3, len(pixels), 0, 0, 0, 0)
                + struct.pack("<III", 0xf800, 0x7e0, 0x1f) + pixels)
        self.assertEqual(viewcheck.picture(data), ((2, 1, 16), 255, 2))
        with self.assertRaisesRegex(ValueError, "masks"):
            viewcheck.picture(data[:58] + data[54:58] + data[62:])

    def test_mapper_and_picture(self):
        self.logs["viewer-list"] = "devices=0:Another camera, 1:Microsoft WDM Image Capture"
        self.logs["viewer-jpg"] = "view=32x23x24"
        self.assertEqual(self.fails(), {"vfw-mapper", "view-jpg"})

    def test_palettized_jpeg(self):
        self.logs["viewer-jpg"] = "view=32x24x4\nresult=PASS\n"
        for system in run_view.OLD:
            self.assertEqual(self.fails(system), set())
        self.logs["viewer-jpg"] = "view=32x24x4\nresult=FAIL\n"
        self.assertEqual(self.fails(), {"view-jpg"})

    def test_missing_evidence(self):
        self.host["model_events"].remove("frame")
        self.lines.remove("G VIEW END")
        self.assertEqual(self.fails(), {"model-stream", "end"})

    def test_required_guest_receipts(self):
        for line, expected in (("G VIEW EXIT list 0", "vfw-mapper"),
                               ("G VIEW EXIT test 0", "viewer-test-result"),
                               ("G VIEW EXIT bmp 0", "view-bmp"),
                               ("G VIEW EXIT jpg 0", "view-jpg"), ("E0 END", "end")):
            with self.subTest(line=line):
                self.lines.remove(line)
                self.assertEqual(self.fails(), {expected})
                self.lines.append(line)
        self.logs["viewer-list"] = ""
        self.host["exchange_files"] = []
        self.assertEqual(self.fails(), {"vfw-mapper", "exchange"})
        self.lines.append("G VIEW exchange=found drive=E")
        self.assertEqual(self.fails(), {"vfw-mapper", "exchange"})

    def test_read_back_artifacts(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            screens = root / "screens"
            screens.mkdir()
            screenshot = screens / "viewer-ui.png"
            # A valid 1x1 PNG cannot show the viewer window.
            png = base64.b64decode("iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAQAAAC1HAwCAAAAC0lEQVR42mP8/x8AAwMCAO+a1V8AAAAASUVORK5CYII=")
            screenshot.write_bytes(png)
            (root / "SNAP.BMP").write_bytes(self.snapshot)
            listing = root / "LIST.TXT"
            listing.write_bytes(self.logs["viewer-list"].encode("ascii"))
            self.lines[0] = "G FIND name=usbehci started=1 seconds=0"
            self.lines.insert(0, run_view.TEST_BEGIN)
            shutdown = dict(boot="b2", code=0, unexpected=False, poweroff_requested=True,
                            shutdown={"reason": "guest-shutdown", "guest": True})
            rec = dict(system="xp", frames=30, lines=self.lines, logs=self.logs, boot_exits=[shutdown],
                       host=dict(self.host, viewer_ui_sha256=run_view.video.sha256(screenshot)),
                       evidence_sha256={listing.name: run_view.video.sha256(listing)})
            for content, markers, detail in (
                (png, self.lines, "1x1) available for visual inspection. "
                 "The /test markers and matching SHA-256 do not verify that the viewer window is visible."),
                (png, self.lines[1:], "without both ordered /test markers"),
                (png[:25] + bytes([png[25] ^ 1]) + png[26:], self.lines, "no matching recorded SHA-256"),
                (run_view.PNG_MAGIC, self.lines, "incomplete or invalid"),
                (None, self.lines, "no /test screenshot saved"),
            ):
                with self.subTest(detail=detail):
                    if content is None:
                        screenshot.unlink()
                    else:
                        screenshot.write_bytes(content)
                    rec["lines"] = markers
                    rows, code = run_view.evaluate(root, rec)
                    self.assertEqual(code, 0)
                    ui = next(r for r in rows if r["check"] == "viewer-ui")
                    self.assertEqual(ui["verdict"], "NOTREAD")
                    self.assertIn(detail, ui["why"])
            listing.unlink()
            rows, code = run_view.evaluate(root, rec)
            self.assertEqual(code, 1)
            self.assertEqual({r["check"] for r in rows if r["verdict"] == "FAIL"}, {"exchange"})

    def test_evaluate_crash_and_shutdown_receipts(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            (root / "SNAP.BMP").write_bytes(self.snapshot)
            listing = root / "LIST.TXT"
            listing.touch()
            clean = dict(boot="b2", code=0, shutdown={"reason": "guest-shutdown", "guest": True},
                         unexpected=False, poweroff_requested=True, monitor_ready=True, monitor_finished=True)
            guest_reset = dict(clean, boot="setup", shutdown={"reason": "guest-reset", "guest": True})
            host_quit = dict(clean, shutdown={"reason": "host-qmp-quit", "guest": False})
            crash = dict(boot="b2", stop="*** STOP: 0x0000007E", screenshot="screens/b2-bugcheck.png")
            for boots, crashes, failed in (
                ([clean], [], set()),
                ([dict(guest_reset, poweroff_requested=False, cold_start_reset="before the first E0 line",
                       startup_stop="cold-start reset"), clean], [], set()),
                ([dict(guest_reset, poweroff_requested=True, cold_start_reset="recognised logon DLL failure",
                       startup_stop="cold-start reset"), clean], [], {"guest-exit"}),
                ([dict(guest_reset, startup_stop="setup power-off reset"), clean], [], set()),
                ([dict(guest_reset, startup_stop="setup power-off reset", before_camera=False),
                  clean], [], {"guest-exit"}),
                ([dict(guest_reset, boot="b1", poweroff_requested=False, before_camera=False,
                       cold_start_reset="before the first E0 line", startup_stop="cold-start reset"),
                  clean], [], {"guest-exit"}),
                ([dict(host_quit, safe_poweroff_screen=True)], [], set()),
                ([dict(host_quit, boot="b1", poweroff_requested=False, startup_stop="cold-start host quit"),
                  clean], [], set()),
                ([clean], [crash], {"guest bugcheck"}),
                ([guest_reset], [], {"guest-exit"}),
                ([dict(host_quit, safe_poweroff_screen=True, poweroff_requested=False)], [], {"guest-exit"}),
                ([dict(clean, unexpected=True)], [], {"guest-exit"}),
                ([dict(clean, shutdown={})], [], {"guest-exit"}),
                ([host_quit], [], {"guest-exit"}),
                ([dict(clean, monitor_ready=False)], [], {"guest-exit"}),
                ([dict(clean, poweroff_requested=False)], [], {"guest-exit"}),
                ([], [], {"guest-exit"}),
            ):
                with self.subTest(boots=boots, crashes=crashes):
                    rec = dict(system="2000", frames=30, lines=self.lines, logs=self.logs, host=self.host,
                               evidence_sha256={listing.name: run_view.video.sha256(listing)},
                               boot_exits=boots, bugchecks=crashes)
                    rows, code = run_view.evaluate(root, rec)
                    self.assertEqual(code, int(bool(failed)))
                    self.assertEqual({r["check"] for r in rows if r["verdict"] == "FAIL"}, failed)

    def test_evaluate_phase1_poweroff_reset(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            (root / "SNAP.BMP").write_bytes(self.snapshot)
            listing = root / "LIST.TXT"
            listing.touch()
            boot = dict(boot="b1-start7", code=0, shutdown={"reason": "guest-reset", "guest": True},
                        unexpected=False, poweroff_requested=True, monitor_ready=True, monitor_finished=True,
                        before_camera=True, startup_stop="phase 1 power-off reset")
            receipt = "E0 EXIT install 0\nE0 POWEROFF\n"
            cases = (
                (receipt, {}, "rdc", False),
                (None, {}, "rdc", True),
                ("E0 POWEROFF\n", {}, "rdc", True),
                ("E0 POWEROFF\nE0 EXIT install 0\n", {}, "rdc", True),
                (receipt.rstrip(), {}, "rdc", True),
                ("E0 WANT plug brio\n" + receipt, {}, "rdc", True),
                (receipt + "E0 WANT plug brio\n", {}, "rdc", True),
                (receipt + "E0 WANT plug\n", {}, "rdc", True),
                (receipt, {"code": 1}, "rdc", True),
                (receipt, {"shutdown": {"reason": "guest-reset", "guest": False}}, "rdc", True),
                (receipt, {"before_camera": False}, "rdc", True),
                (receipt, {"before_camera": None}, "rdc", True),
                (receipt, {"poweroff_requested": False}, "rdc", True),
                (receipt, {"monitor_ready": False}, "rdc", True),
                (receipt, {"monitor_finished": False}, "rdc", True),
                (receipt, {"monitor_error": "monitor read failed"}, "rdc", True),
                (receipt, {"monitor_ready": None}, "rdc", True),
                (receipt, {"monitor_finished": None}, "rdc", True),
                (receipt, {"unexpected_reset": {"reason": "guest-reset"}}, "rdc", True),
                (receipt, {"boot": "b2"}, "rdc", True),
                (receipt, {}, "inbox", True),
            )
            exits = [(serial, dict(boot, **fields), mode, failed)
                     for serial, fields, mode, failed in cases]
            for missing in ("monitor_ready", "monitor_finished"):
                boot_exit = boot.copy()
                del boot_exit[missing]
                exits.append((receipt, boot_exit, "rdc", True))
            for serial, boot_exit, mode, failed in exits:
                with self.subTest(serial=serial, boot_exit=boot_exit, mode=mode):
                    log = root / f"serial-{boot_exit['boot']}.log"
                    if serial is None:
                        log.unlink(missing_ok=True)
                    else:
                        log.write_text(serial, encoding="ascii")
                    rec = dict(system="2000", mode_2000=mode, frames=30, lines=self.lines, logs=self.logs,
                               host=self.host, boot_exits=[boot_exit],
                               evidence_sha256={listing.name: run_view.video.sha256(listing)})
                    rows, code = run_view.evaluate(root, rec)
                    self.assertEqual(code, int(failed))
                    failures = {r["check"] for r in rows if r["verdict"] == "FAIL"}
                    self.assertEqual("guest-exit" in failures, failed)

    def test_evaluate_requires_successful_full_configuration_read(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            (root / "SNAP.BMP").write_bytes(self.snapshot)
            listing = root / "LIST.TXT"
            listing.touch()
            total = 2453
            rec = dict(system="me", frames=30, lines=self.lines, logs=self.logs, host=self.host,
                       evidence_sha256={listing.name: run_view.video.sha256(listing)}, model_config_total=total,
                       boot_exits=[poweroff_receipt(tag) for tag in ("setup", "b1", "b2", "b3")])
            trace = root / "uvcsim.jsonl"
            full = dict(event="control", request_type=0x80, request=6, value=0x0200,
                        index=0, status=0, requested=8192, actual=total)
            for entry, verdict in ((None, "FAIL"), (dict(full, actual=2048), "FAIL"),
                                   (dict(full, requested=2048), "FAIL"), (dict(full, status=1), "FAIL"),
                                   (dict(full, status=False), "FAIL"), (dict(full, index=1), "FAIL"),
                                   (full, "PASS")):
                with self.subTest(entry=entry):
                    if entry is not None:
                        trace.write_text(json.dumps(entry) + "\n", encoding="ascii")
                    rows, code = run_view.evaluate(root, rec)
                    self.assertEqual(code, int(verdict == "FAIL"))
                    self.assertEqual(next(r for r in rows if r["check"] == "model-configuration-read")["verdict"],
                                     verdict)

    def test_saved_9x_poweroff_receipts_for_every_boot(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            for system, tags in (("95", ("setup", "b1")), ("98se", ("setup", "b1", "b2", "b3")),
                                 ("me", ("setup", "b1", "b2", "b3"))):
                with self.subTest(system=system):
                    rec = dict(system=system, frames=30, lines=self.lines, logs=self.logs, host=self.host)
                    valid = [poweroff_receipt(tag) for tag in tags]
                    for receipts, passed in ((valid, True), ([], False), (None, False), ([None], False),
                                             (valid + valid[-1:], False), (valid[::-1], False),
                                             *((valid[:i] + valid[i + 1:], False) for i in range(len(valid)))):
                        rows, _ = run_view.evaluate(root, dict(rec, boot_exits=receipts))
                        exit_rows = [r for r in rows if r["check"] == "guest-exit"]
                        self.assertTrue(exit_rows)
                        self.assertEqual(all(r["verdict"] == "PASS" for r in exit_rows), passed)

    def test_saved_9x_poweroff_receipt_guards(self):
        valid = poweroff_receipt("b1")
        for key, invalid in (
            ("shutdown", None), ("shutdown", []), ("shutdown", dict(reason="guest-shutdown", guest=1)),
            ("shutdown", dict(reason="host-qmp-quit", guest=False)),
            ("shutdown", dict(reason="guest-reset", guest=True)),
            ("code", 1), ("code", False), ("poweroff_requested", False), ("monitor_ready", False),
            ("monitor_finished", False), ("monitor_error", "QMP refused"),
            ("unexpected_reset", dict(reason="guest-reset", guest=True)), ("unexpected", True),
            ("shutdown_seconds", -1), ("shutdown_seconds", 7), ("shutdown_seconds", True),
            ("exit_seconds", 30.01), ("exit_seconds", float("nan")), ("exit_seconds", "6"),
        ):
            with self.subTest(key=key, invalid=invalid):
                changed = dict(valid, safe_poweroff_screen=True, startup_stop="setup power-off reset")
                changed[key] = invalid
                rows = viewcheck.poweroff_checks("95", [poweroff_receipt("setup"), changed])
                self.assertEqual(rows[-1]["verdict"], "FAIL")
        for key in valid.keys() - {"boot"}:
            with self.subTest(missing=key):
                changed = dict(valid)
                del changed[key]
                rows = viewcheck.poweroff_checks("95", [poweroff_receipt("setup"), changed])
                self.assertEqual(rows[-1]["verdict"], "FAIL")
        self.assertTrue(viewcheck.prompt_poweroff(dict(valid, shutdown_seconds=30, exit_seconds=30)))

    def test_missing_driver_or_other_libusb_line(self):
        self.lines.pop(0)
        self.lines[0] = "G FIND name=rdcuvdu started=0 seconds=421"
        self.host.update(device="brio", libusb_other=["libusb error"])
        self.assertEqual(self.fails(), {"controller-start", "camera-start", "host-libusb"})

    def test_windows_95_reports_missing_jpeg_decode(self):
        self.logs["viewer-list"] = "devices="
        self.logs["viewer-jpg"] = "view=fail\nresult=FAIL\nreason=OLE JPEG picture support is unavailable."
        self.lines[self.lines.index("G VIEW EXIT jpg 0")] = "G VIEW EXIT jpg 1"
        self.assertEqual(self.fails("95"), set())
        self.assertIn("view-jpg", {r["check"] for r in viewcheck.evaluate(
            "95", 30, self.logs, b"", self.lines, {}) if r["verdict"] == "NOTREAD"})
        del self.logs["viewer-jpg"]
        self.assertEqual(self.fails("95"), {"view-jpg"})

    def test_missing_mjpeg_sidecar(self):
        self.logs["viewer-test"] = self.logs["viewer-test"].replace("YUY2", "MJPG") + "jpeg=ok bytes=8\n"
        self.assertEqual(self.fails(), {"jpeg-sidecar"})
        jpeg = b"\xff\xd8abcd\xff\xd9"
        rows = viewcheck.evaluate("2000", 30, self.logs, self.snapshot, self.lines, self.host, jpeg)
        self.assertEqual({r["check"] for r in rows if r["verdict"] != "PASS"}, {"viewer-ui"})

    def test_diagnostics_without_evidence(self):
        rows = list(viewcheck.install_checks("98se", self.logs, self.lines))
        self.assertGreater(len(rows), 20)
        self.assertTrue(all(r["verdict"] == "NOTREAD" for r in rows))

    def test_diagnostics_with_evidence(self):
        name = r"USB\VID_046D&PID_094C&MI_00\A"
        files = [
            "G FILE " + (r"SYSTEM32\DRIVERS" if f.endswith(".SYS") else "SYSTEM") + "\\" + f
            + " present bytes=4096 version=4.90.0.3000" for f in viewcheck.SYSTEM_FILES]
        self.logs["install-post"] = "\n".join(files + [
            f"G CAMNODE service= ntmp=rdcuvdu.sys problem=0 status=00000008 started=1 cr=0 desc=Camera id={name}",
            fr"G BIND id={name}|Driver=MEDIA\0001|DevLoader=*NTKERN|NTMPDriver=rdcuvdu.sys|InfPath=OEM1.INF|InfSection=Driver",
        ])
        self.logs["setupx-pre"] = "base setup log\nold rdcuvdu.inf entry"
        self.logs["setupx-plug"] = self.logs["setupx-pre"] + "\nunrelated driver setup"
        self.logs["setupx-post"] = self.logs["setupx-plug"] + f"\nsuccessful install of {name}"
        self.logs["install-plug"] = self.logs["install-post"].replace("problem=0", "problem=28").replace("started=1", "started=0")
        self.lines += [r"G MEDIA source=F:\WIN9X cabinet=DRIVER7.CAB", "G KS filter=1 interfaces=1 ours=1 open_error=0"]

        def verdicts():
            return {r["check"]: r["verdict"] for r in viewcheck.install_checks("me", self.logs, self.lines)}

        good = verdicts()
        self.assertTrue(all(v == "PASS" for k, v in good.items() if k.startswith("post-")))
        self.assertEqual(good["setup-media"], "PASS")
        self.assertEqual(good["ks-filter"], "PASS")
        self.assertEqual(good["pre-stream.sys"], "NOTREAD")
        self.assertEqual(good["pre-setup-logs"], "NOTREAD")
        self.assertEqual(good["plug-setup-logs"], "NOTREAD")
        self.assertEqual(good["plug-camera-cm"], "NOTREAD")
        self.logs["install-post"] = (self.logs["install-post"].replace("4096 version=", "0 version=", 1)
                                     .replace("problem=0", "problem=1").replace("InfPath=OEM1.INF", "InfPath="))
        self.logs["setupx-post"] = "\n"
        self.lines[-1] = "G KS filter=0 interfaces=1 ours=1 open_error=2"
        bad = verdicts()
        self.assertEqual(bad["post-stream.sys"], "NOTREAD")
        self.assertEqual(bad["post-camera-registry"], "NOTREAD")
        self.assertEqual(bad["post-camera-cm"], "FAIL")
        self.assertEqual(bad["post-setup-logs"], "NOTREAD")
        self.assertEqual(bad["ks-filter"], "FAIL")

    def test_prompt_filename(self):
        self.assertEqual(run_view.copy_prompt_file("The file 'KS.CAT' on Windows 98\ncannot be found."), "ks.cat")
        self.assertEqual(run_view.copy_prompt_file("The file 'stream-sys' on Windows ME"), "stream.sys")
        self.assertIsNone(run_view.copy_prompt_file("Copying Files\nSource: DRIVER7.CAB"))

    def test_xp_restart_prompt(self):
        self.assertTrue(run_view.xp_restart_prompt(
            "System Settings Change\nWindows has Finished installing new devices.\n"
            "00 you want to restart your computer now?"))
        self.assertFalse(run_view.xp_restart_prompt("Display Settings\nRestart your computer now?"))

    def fake_boot(self, system="2000", mode_2000="rdc"):
        class QmpError(Exception):
            pass

        class BaseReading:
            def __init__(self, a):
                self.a = a
                self.p = {"hw": ["-smp", "2"], "signing_ignore": True}
                self.qmp, self.boots = 49220, []
                self.dir = self.shots = "fixture"
                self.note, self.shot, self.setup_watcher, self.wait_off = Mock(), Mock(), Mock(), Mock()
                self.run_box_calls = []
                self.plugged = set()

            def start(self, tag):
                self.boots.append(tag)
                self.plugged = set()
                return proc

            def run_box(self, text):
                self.run_box_calls.append(text)

        q, proc = Mock(QmpError=QmpError), Mock()
        proc.poll.return_value = None
        a = SimpleNamespace(system=system, mode_2000=mode_2000, device="brio", camera="brio",
                            size=(160, 120), frames=30)
        r = run_view.make_reading(SimpleNamespace(Reading=BaseReading, PROFILES={}), q)(a)
        r.start_crash_monitor = Mock()
        r.wait_sp3_screen = Mock(return_value=True)
        return r, q, proc

    def test_brio_plug_args(self):
        r, _, _ = self.fake_boot("2000")
        args = r.plug_args("b2")
        self.assertEqual(args["driver"], "usb-host")
        self.assertEqual((args["isobufs"], args["isobsize"]), (16, 128))

    def test_sp3_setup_retries_restart_unrecognised_logon_and_no_receipt(self):
        r, q, proc = self.fake_boot()
        q.serial_lines.side_effect = lambda path, prefix: (
            ["E0 SETUP OK nt"] if Path(path).name == "serial-setup-4.log" else [])
        ocr = ["Boot Logo", "Log On to Windows", "Start", "Log On to Windows", "Recycle Bin"]
        clock = [value for n in range(6) for value in (n * 121, n * 121, (n + 1) * 121)]
        clock += [726, 726]
        with patch.object(run_view, "sp3_logon_failure", side_effect=[True, False, False, False]), \
                patch.object(run_view, "prompt_ocr", side_effect=ocr), \
                patch.object(run_view, "time", Mock(monotonic=Mock(side_effect=clock))):
            r.setup_boot()
        self.assertEqual(r.boots, ["setup", "setup-2", "setup-3", "setup-4"])
        self.assertEqual(q.send_chord.call_args_list, [call(49220, "ret")] * 3)
        proc.wait.assert_called_once_with(timeout=30)
        self.assertEqual(q.stop_qemu.call_count, 4)
        for tag in r.boots:
            r.shot.assert_any_call(tag + "-logon")
        q.serial_lines.assert_any_call(str(Path("fixture", "serial-setup-3.log")), "E0 SETUP")
        self.assertEqual(r.run_box_calls[0], r"D:\E0SETUP.CMD D")
        r.wait_off.assert_called_once_with(proc)

    def test_sp3_setup_exhausts_all_sixteen_starts(self):
        r, q, proc = self.fake_boot()
        with patch.object(run_view, "sp3_logon_failure", return_value=True):
            with self.assertRaisesRegex(RuntimeError, "exhausted 16 cold starts"):
                r.setup_boot()
        self.assertEqual(len(r.boots), 16)
        self.assertEqual(q.stop_qemu.call_count, 16)
        self.assertEqual(len(set(r.boots)), 16)
        self.assertEqual(r.run_box_calls, [])

    def test_sp3_warm_restart_reaches_logon_on_same_process(self):
        r, q, proc = self.fake_boot()
        r.a.sp3_warm_restart = True
        r.crash_monitor = Mock(bugcheck=None, unexpected_reset=None)
        r.crash_monitor.guest_reset.wait.return_value = True
        with patch.object(run_view, "sp3_logon_failure", side_effect=[True, False]), \
                patch.object(run_view, "prompt_ocr", return_value="Log On to Windows"), \
                patch.object(r, "read_screen", return_value="recycle bin"):
            self.assertTrue(r.enter_sp3_logon(proc, "setup"))
        self.assertEqual(q.mock_calls, [
            call.qmp(49220, "set-action", {"reboot": "reset"}),
            call.send_chord(49220, "ret"),
            call.qmp(49220, "set-action", {"reboot": "shutdown"}),
            call.send_chord(49220, "ret"),
        ])
        self.assertEqual(r.crash_monitor.guest_reset.mock_calls, [call.clear(), call.wait(timeout=30)])
        self.assertEqual(r.shot.call_args_list, [call("setup-logon"), call("setup-warm-logon")])
        self.assertEqual(r.wait_sp3_screen.call_args_list, [
            call(proc, minimum=120, maximum=1200), call(proc, minimum=120, maximum=1200),
            call(proc, minimum=0, maximum=240),
        ])
        proc.wait.assert_not_called()

    def test_sp3_warm_restart_falls_back_to_cold_retry(self):
        for observed in (False, True):
            with self.subTest(observed=observed):
                r, q, proc = self.fake_boot()
                r.a.sp3_warm_restart = True
                r.crash_monitor = Mock(bugcheck=None, unexpected_reset=None)
                r.crash_monitor.guest_reset.wait.return_value = observed
                with patch.object(run_view, "sp3_logon_failure", return_value=True):
                    self.assertFalse(r.enter_sp3_logon(proc, "b1"))
                self.assertEqual(r.sp3_logon_restart, observed)
                self.assertEqual(q.qmp.call_args_list, [
                    call(49220, "set-action", {"reboot": "reset"}),
                    call(49220, "set-action", {"reboot": "shutdown"}),
                ])
                self.assertEqual(q.send_chord.call_count, 1 + observed)
                self.assertEqual(proc.wait.call_count, int(observed))

    def test_sp3_poller_retries_and_stage_gate_uses_successful_boot(self):
        r, q, proc = self.fake_boot()
        q.serial_lines.side_effect = lambda path, prefix=None: {
            ("serial-b1-start2.log", "E0 BOOT"): ["E0 BOOT nt"],
        }.get((Path(path).name, prefix), [])
        with patch.object(run_view, "sp3_logon_failure", return_value=True):
            self.assertIs(r.start("b1"), proc)
        self.assertEqual(r.boots, ["b1", "b1-start2"])
        self.assertEqual(Path(r.serial).name, "serial-b1-start2.log")
        q.stop_qemu.assert_called_once_with(proc, r.qmp)
        r.shot.assert_any_call("b1-logon")
        with self.assertRaisesRegex(RuntimeError, "INF staging did not complete") as failed:
            r.start("b2")
        self.assertEqual(r.boot_error(failed.exception),
                         "b2: controller boot withheld: INF staging did not complete on b1")
        q.serial_lines.assert_called_with(r.serial)
        self.assertEqual(r.boots, ["b1", "b1-start2"])

    def fake_shutdowns(self, r, q, proc, reason="guest-reset", guest=True, bugcheck=False, *,
                       ready=True, finished=True, error=None):
        def start():
            proc.poll.return_value = None
            monitor = viewcrash.Monitor(49223, "fixture", r.active_boot, q,
                                        Mock(return_value="*** STOP: 0x0000007E"), r.note)

            def read_event(timeout):
                if bugcheck:
                    q.read_ppm.return_value = SimpleNamespace(w=640, h=480, px=lambda x, y: (
                        (255, 255, 255) if x < 60 and y in (9, 21, 33, 45) else (0, 0, 170)))
                    monitor.screen()
                conn = Mock()
                event = {"event": "SHUTDOWN", "data": {"guest": guest, "reason": reason}}
                conn.recv.side_effect = [b'{"return": {}, "id": "ready"}\r\n'
                                         + json.dumps(event).encode() + b"\r\n", b""]
                monitor.listen(conn)
                monitor.ready = monitor.ready and ready
                if error:
                    monitor.error = error

            r.crash_monitor = monitor
            r.crash_thread = Mock(join=read_event)
            r.crash_thread.is_alive.return_value = not finished

        r.start_crash_monitor.side_effect = start
        q.serial_lines.return_value = []

    def test_sp3_logon_failure_reset_retries_setup(self):
        r, q, proc = self.fake_boot()
        self.fake_shutdowns(r, q, proc)
        q.serial_lines.side_effect = lambda path, prefix="E0 ": (
            ["E0 SETUP OK nt"] if Path(path).name == "serial-setup-2.log" else ["E0 SETUP BEGIN"])
        proc.wait.side_effect = lambda **_: setattr(proc.poll, "return_value", 0)
        setup_sp3_start = r.setup_sp3_start

        def second_setup(proc, tag):
            if tag == "setup":
                return setup_sp3_start(proc, tag)
            proc.poll.return_value = 0
            r.poweroff_requested = True
            return True

        r.setup_sp3_start = second_setup
        with patch.object(run_view, "sp3_logon_failure", return_value=True):
            r.setup_boot()
        self.assertEqual(r.boots, ["setup", "setup-2"])
        self.assertEqual(r.boot_exits[0]["cold_start_reset"], "recognised logon DLL failure")
        self.assertFalse(r.boot_exits[0]["unexpected"])

    def test_sp3_reset_before_e0_retries_poller(self):
        for tag in ("b1", "b2"):
            with self.subTest(tag=tag):
                r, q, proc = self.fake_boot()
                self.fake_shutdowns(r, q, proc)
                q.serial_lines.side_effect = lambda path, prefix="E0 ": (
                    ["E0 EXIT install 0"] if Path(path).name == "serial-b1.log" and tag == "b2" else [])

                def enter(*_):
                    if r.active_boot == tag:
                        proc.poll.return_value = 0
                        return False
                    return True

                r.enter_sp3_logon = enter
                r.wait_sp3_poller = Mock(return_value=True)
                with patch.object(run_view.threading, "Thread"):
                    self.assertIs(r.start(tag), proc)
                self.assertEqual(r.boots, [tag, f"{tag}-start2"])
                self.assertEqual(r.boot_exits[0]["cold_start_reset"], "before the first E0 line")
                self.assertFalse(r.keep_disk)

    def test_sp3_setup_reset_during_requested_poweroff_completes_setup(self):
        r, q, proc = self.fake_boot()
        self.fake_shutdowns(r, q, proc)
        q.serial_lines.return_value = ["E0 SETUP OK nt"]
        r.enter_sp3_logon = Mock(return_value=True)

        def wait_off(_):
            r.poweroff_requested = True
            proc.poll.return_value = 0
            return True

        r.wait_off.side_effect = wait_off
        r.setup_boot()
        self.assertEqual(r.boots, ["setup"])
        self.assertFalse(r.keep_disk)
        self.assertNotIn("cold_start_reset", r.boot_exits[0])
        self.assertEqual(r.boot_exits[0]["startup_stop"], "setup power-off reset")

    def test_sp3_cold_start_host_quit_is_saved(self):
        r, q, proc = self.fake_boot()
        self.fake_shutdowns(r, q, proc, reason="host-qmp-quit", guest=False)
        r.enter_sp3_logon = r.wait_sp3_poller = Mock(return_value=True)
        r.start("b1")
        proc.poll.return_value = 0
        r.finish_crash_monitor(retry=True, sp3_startup="b1")
        self.assertFalse(r.boot_exits[0]["unexpected"])
        self.assertEqual(r.boot_exits[0]["startup_stop"], "cold-start host quit")

    def test_sp3_unexpected_exit_stops_startup(self):
        for reason, guest, lines in (("guest-reset", True, ["E0 BOOT nt"]),
                                     ("guest-reset", False, []), ("guest-shutdown", True, [])):
            with self.subTest(reason=reason, guest=guest, lines=lines):
                r, q, proc = self.fake_boot()
                self.fake_shutdowns(r, q, proc, reason=reason, guest=guest)
                q.serial_lines.return_value = lines

                def enter(*_):
                    proc.poll.return_value = 0
                    return False

                r.enter_sp3_logon = enter
                with self.assertRaisesRegex(RuntimeError, "SP3 startup stopped"):
                    r.start("b1")
                self.assertEqual(r.boots, ["b1"])
                self.assertTrue(r.keep_disk)
                self.assertTrue(r.boot_exits[0]["unexpected"])

    def test_sp3_phase1_reset_requires_poweroff_receipts_and_unplugged_camera(self):
        receipt = ["E0 EXIT install 0", "E0 POWEROFF"]
        for lines, attached, plugged, bugcheck, reset, accepted in (
            (receipt, False, False, False, False, True),
            (receipt[:1], False, False, False, False, False),
            (receipt[1:], False, False, False, False, False),
            (receipt[::-1], False, False, False, False, False),
            (["E0 EXIT install 1", "E0 POWEROFF"], False, False, False, False, False),
            (["E0 WANT plug brio"] + receipt, False, False, False, False, False),
            (receipt + ["E0 WANT plug brio"], False, False, False, False, False),
            (receipt + ["E0 WANT plug"], False, False, False, False, False),
            (receipt, True, False, False, False, False),
            (receipt, True, True, False, False, False),
            (receipt, False, True, False, False, False),
            (receipt, False, False, True, False, False),
            (receipt, False, False, False, True, False),
        ):
            with self.subTest(lines=lines, attached=attached, plugged=plugged, bugcheck=bugcheck, reset=reset):
                r, q, proc = self.fake_boot()
                self.fake_shutdowns(r, q, proc, bugcheck=bugcheck)
                r.enter_sp3_logon = r.wait_sp3_poller = Mock(return_value=True)
                r.start("b1")
                q.serial_lines.return_value = lines
                if attached:
                    r.arm_camera_attach()
                if plugged:
                    r.plugged.add(r.a.camera)
                if reset:
                    r.crash_monitor.unexpected_reset = {"reason": "guest-reset"}
                proc.poll.return_value = 0
                r.finish_crash_monitor()
                boot = r.boot_exits[0]
                self.assertEqual(r.keep_disk, not accepted)
                self.assertEqual(boot.get("startup_stop"), "phase 1 power-off reset" if accepted else None)
                if accepted:
                    with patch.object(run_view.threading, "Thread"):
                        self.assertIs(r.start("b2"), proc)
                else:
                    with self.assertRaisesRegex(RuntimeError, "further boots withheld"):
                        r.start("b2")

    def test_sp3_phase1_reset_requires_clean_guest_exit_on_rdc_b1(self):
        for system, mode, tag, code, shutdown in (
            ("2000", "rdc", "b1", 1, {}),
            ("2000", "rdc", "b1", 0, {"guest": False}),
            ("2000", "rdc", "b1", 0, {"ready": False}),
            ("2000", "rdc", "b1", 0, {"finished": False}),
            ("2000", "rdc", "b1", 0, {"error": "monitor read failed"}),
            ("2000", "inbox", "b1", 0, {}),
            ("xp", "rdc", "b1", 0, {}),
            ("2000", "rdc", "setup", 0, {}),
        ):
            with self.subTest(system=system, mode=mode, tag=tag, code=code, shutdown=shutdown):
                r, q, proc = self.fake_boot(system, mode)
                self.fake_shutdowns(r, q, proc, **shutdown)
                r.enter_sp3_logon = r.wait_sp3_poller = Mock(return_value=True)
                r.start(tag)
                q.serial_lines.return_value = ["E0 EXIT install 0", "E0 POWEROFF"]
                proc.poll.return_value = code
                r.finish_crash_monitor()
                self.assertTrue(r.boot_exits[0]["unexpected"])
                self.assertNotIn("startup_stop", r.boot_exits[0])
                self.assertTrue(r.keep_disk)
                with self.assertRaisesRegex(RuntimeError, "further boots withheld"):
                    r.start("b2")

    def test_sp3_requested_poweroff_reset_is_not_a_cold_start_retry(self):
        r, q, proc = self.fake_boot()
        self.fake_shutdowns(r, q, proc)
        r.enter_sp3_logon = r.wait_sp3_poller = Mock(return_value=True)
        r.start("b1")
        r.sp3_logon_restart = True
        q.serial_lines.return_value = ["E0 POWEROFF"]
        proc.poll.return_value = 0
        r.finish_crash_monitor(sp3_startup="b1")
        self.assertTrue(r.keep_disk)
        self.assertNotIn("startup_stop", r.boot_exits[0])

    def test_sp3_phase1_poweroff_can_finish_during_poller_wait(self):
        r, q, proc = self.fake_boot()
        self.fake_shutdowns(r, q, proc)
        q.serial_lines.return_value = ["E0 BOOT nt", "E0 EXIT install 0", "E0 POWEROFF"]
        r.enter_sp3_logon = Mock(return_value=True)

        def wait_poller(*_):
            proc.poll.return_value = 0
            return False

        r.wait_sp3_poller = wait_poller
        self.assertIs(r.start("b1"), proc)
        self.assertEqual(r.boots, ["b1"])
        self.assertEqual(r.boot_exits[0]["startup_stop"], "phase 1 power-off reset")

    def test_sp3_exit_after_plug_keeps_overlay(self):
        for reason in ("guest-reset", "guest-shutdown"):
            with self.subTest(reason=reason):
                r, q, proc = self.fake_boot()
                self.fake_shutdowns(r, q, proc, reason=reason)
                q.serial_lines.return_value = ["E0 EXIT install 0", "E0 BOOT nt"] + (
                    ["E0 POWEROFF"] if reason == "guest-reset" else [])
                r.enter_sp3_logon = Mock(return_value=True)
                with patch.object(run_view.threading, "Thread"):
                    r.start("b2")
                r.arm_camera_attach()
                r.plugged.add(r.a.camera)
                proc.poll.return_value = 0
                r.cleanup_children()
                self.assertTrue(r.keep_disk)
                self.assertTrue(r.boot_exits[0]["unexpected"])
                with self.assertRaisesRegex(RuntimeError, "further boots withheld"):
                    r.start("b2")

    def test_post_attach_reset_fails_even_after_guest_poweroff(self):
        r, q, proc = self.fake_boot("xp")
        r.guest_proc = proc
        proc.poll.return_value = 0
        q.serial_lines.return_value = ["E0 POWEROFF"]
        monitor = viewcrash.Monitor(49223, "fixture", "b2", q, Mock(), r.note)
        r.crash_monitor, r.crash_thread = monitor, Mock(is_alive=Mock(return_value=False))
        r.arm_camera_attach()
        conn = Mock()
        conn.recv.return_value = (
            b'{"return": {}, "id": "ready"}\r\n'
            b'{"event": "RESET", "data": {"guest": true, "reason": "guest-reset"}}\r\n'
            b'{"event": "SHUTDOWN", "data": {"guest": true, "reason": "guest-shutdown"}}\r\n')
        monitor.listen(conn)
        r.finish_crash_monitor()
        self.assertTrue(r.keep_disk)
        self.assertTrue(r.boot_exits[0]["unexpected"])
        self.assertEqual(r.boot_exits[0]["unexpected_reset"]["reason"], "guest-reset")

    def test_sp3_bugcheck_overrides_retry(self):
        r, q, proc = self.fake_boot()
        self.fake_shutdowns(r, q, proc, bugcheck=True)
        proc.wait.side_effect = lambda **_: setattr(proc.poll, "return_value", 0)
        with patch.object(run_view, "sp3_logon_failure", return_value=True):
            with self.assertRaisesRegex(RuntimeError, "SP3 setup stopped .*bugcheck"):
                r.setup_boot()
        self.assertEqual(r.boots, ["setup"])
        self.assertTrue(r.keep_disk)
        self.assertTrue(r.boot_exits[0]["unexpected"])
        self.assertEqual(r.bugchecks, [dict(boot="setup", stop="*** STOP: 0x0000007E",
                                           screenshot="screens/setup-bugcheck.png")])
        self.assertEqual(Path(q.write_png.call_args.args[0]).name, "setup-bugcheck.png")

    def test_sp3_early_resets_exhaust_cold_start_budget(self):
        r, q, proc = self.fake_boot()
        self.fake_shutdowns(r, q, proc)

        def reset(*_):
            proc.poll.return_value = 0
            return False

        r.enter_sp3_logon = reset
        with self.assertRaisesRegex(RuntimeError, "exhausted 16 cold starts"):
            r.start("b1")
        self.assertEqual(len(r.boots), 16)
        self.assertEqual(r.boots[-1], "b1-start16")
        self.assertEqual([row.get("cold_start_reset") for row in r.boot_exits],
                         ["before the first E0 line"] * 16)
        self.assertNotIn("trying another cold start", r.note.call_args.args[0])

    def test_xp_checks_late_restart_prompt_before_typing(self):
        r, q, _ = self.fake_boot("xp")
        r.start("setup")
        with patch.object(run_view, "time", Mock()), patch.object(run_view, "prompt_ocr", side_effect=[
                "System Settings Change\nDo you want to restart your computer now?",
                "Desktop",
        ]):
            q.send_chord.side_effect = lambda *_: self.assertEqual(r.run_box_calls, [])
            r.run_box(r"D:\E0SETUP.CMD D")
        q.send_chord.assert_called_once_with(49220, "alt-n")
        self.assertEqual(r.run_box_calls, [r"D:\E0SETUP.CMD D"])

    def test_xp_keeps_inherited_signing_ignore(self):
        r, _, _ = self.fake_boot("xp")
        self.assertTrue(r.p["signing_ignore"])

    def test_preview_keeps_last_in_window_screen_and_digest(self):
        r, q, _ = self.fake_boot()
        begin = [run_view.TEST_BEGIN]
        end = begin + ["G VIEW EXIT test 0"]
        q.serial_lines.side_effect = [[], begin, begin, begin, begin, end, end]
        q.grab.side_effect = [b"in-window sample", b"late desktop"]
        q.write_png.side_effect = lambda path, screen: Path(path).write_bytes(screen)
        with tempfile.TemporaryDirectory() as directory:
            r.dir = r.shots = directory
            with patch.object(run_view, "prompt_ocr") as ocr:
                r.preview_screen("fixture")
            ocr.assert_not_called()
            image = Path(directory, "viewer-ui.png")
            self.assertEqual(image.read_bytes(), b"in-window sample")
            self.assertEqual(r.preview_sha256, run_view.video.sha256(image))

    def test_preview_skips_capture_if_markers_are_already_complete(self):
        r, q, _ = self.fake_boot()
        q.serial_lines.return_value = [run_view.TEST_BEGIN, "G VIEW EXIT test 0"]
        r.preview_screen("fixture")
        q.grab.assert_not_called()
        q.write_png.assert_not_called()
        self.assertIsNone(r.preview_sha256)

    def test_xp_preview_settles_and_skips_a_test_that_already_ended(self):
        r, q, _ = self.fake_boot("xp")
        r.screen_stop = Mock()
        r.screen_stop.wait.return_value = False
        r.screen_stop.is_set.return_value = False
        begin = [run_view.TEST_BEGIN]
        end = begin + ["G VIEW EXIT test 0"]
        with tempfile.TemporaryDirectory() as directory:
            r.dir = r.shots = directory
            q.serial_lines.side_effect = [begin, end]
            r.preview_screen("fixture")
            self.assertEqual(r.screen_stop.wait.call_args_list, [call(0.05), call(0.5)])
            q.grab.assert_not_called()

            def grab(*_):
                self.assertEqual(r.screen_stop.wait.call_args, call(0.5))
                return b"viewer sample"

            q.serial_lines.side_effect = [begin, begin, begin]
            q.grab.side_effect = grab
            r.save_preview = Mock()
            r.preview_screen("fixture")
            q.grab.assert_called_once()
            r.save_preview.assert_called_once_with(b"viewer sample")

    def test_nt_ehci_inf_gate(self):
        nt = "[Ehci.Dev.NTx86]\n CopyFiles = Ehci.CopyFiles, EHCI.CopyOS ; sources\n"
        copy_os = "[Ehci.CopyOS]\n USBD.sys,,,16\n"
        self.assertTrue(run_view.nt_ehci_copies_usbd(nt + copy_os))
        for bad in (nt, nt + copy_os.replace("USBD.sys", "other.sys"),
                    nt + copy_os.replace("USBD.sys", "; USBD.sys"),
                    nt + copy_os.replace("[Ehci.CopyOS]", "[Other]"),
                    nt.replace("EHCI.CopyOS", "EHCI.CopyOSExtra") + copy_os,
                    nt.replace("[Ehci.Dev.NTx86]", "[Ehci.Dev.NTamd64]") + copy_os):
            with self.subTest(inf=bad):
                self.assertFalse(run_view.nt_ehci_copies_usbd(bad))

    def test_model_preflight_errors(self):
        with tempfile.TemporaryDirectory() as directory:
            model = Path(directory, "model.py")
            for source in ("if :", "raise RuntimeError('bad import')", "Camera = 1\nyuy2_frame = len",
                           "camera_for = lambda _: None", "raise SystemExit(0)"):
                with self.subTest(source=source):
                    model.write_text(source, encoding="ascii")
                    with self.assertRaisesRegex(ValueError, "cannot probe camera model model.py"):
                        run_view.probe_model(str(model))
        size, ids, _ = run_view.probe_model(str(run_view.simulator_path(run_view.__file__)))
        self.assertEqual(size, 38400)
        self.assertEqual(ids, struct.pack("<HH", run_view.CAMERA_VID, run_view.CAMERA_PID))

    def test_leg_rejects_impossible_config_before_loading_guest_rig(self):
        camera = run_view.probe_model(str(run_view.BIG_MODEL), audio_stub=True)[2]
        for total in (len(camera) - 1, len(camera) + 1, 65536):
            with self.subTest(total=total):
                args = SimpleNamespace(cmd="leg", system="xp", camera="uvcsim", mode_2000=None,
                                       restore_usb2=None, camera_inf=None, ehci_package=None, frames=30,
                                       port=49220, base="base", qemu="qemu.exe", e0cm="E0CM.EXE",
                                       qemu_firmware=None, package="pkg", model=None, cdrom=None,
                                       config_total=total, audio_stub=True, yuy2_only=False)
                with patch.object(Path, "is_file", return_value=True), \
                        patch.object(run_view, "package_inputs", return_value={}), \
                        patch.object(run_view.video, "load_windows") as load, \
                        self.assertRaisesRegex(ValueError, "cannot probe camera model"):
                    run_view.configure(args)
                load.assert_not_called()

    def test_no_camera_inf_on_95(self):
        args = SimpleNamespace(system="95", camera="none", mode_2000=None, restore_usb2=None,
                               camera_inf="unneeded.inf")
        with self.assertRaisesRegex(ValueError, "--camera-inf requires a camera leg"):
            run_view.configure(args)

    def test_prepare_and_boot_arguments(self):
        class BaseReading:
            def __init__(self, a):
                self.a = a
                self.p = {"family": "nt", "hw": ["-smp", "2", "-accel", "tcg,thread=multi"]}
                self.dir = a.work
                self.qimg = "qemu-img"

            def prepare(self):
                self.medium = str(Path(self.dir, "medium"))
                medium = Path(self.medium)
                (medium / "PKG").mkdir(parents=True)
                for file in Path(self.a.package).iterdir():
                    (medium / "PKG" / file.name).write_bytes(file.read_bytes())
                (medium / "E0SETUP.CMD").write_text(":said\necho E0 SETUP OK\n", encoding="ascii")

            def qemu_args(self, tag):
                return self.p["hw"] + ["-audiodev", "none,id=ad0", "-device", "qemu-xhci,id=xh,p2=4,p3=0"]

        q = Mock()
        reading = run_view.make_reading(SimpleNamespace(Reading=BaseReading), q)
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            pkg, nt = root / "pkg", root / "nt"
            pkg.mkdir()
            nt.mkdir()
            for name in run_view.package_files("xp"):
                (pkg / name).write_bytes(b"package")
            (pkg / "extra.txt").write_bytes(b"extra")
            for name in run_view.EHCI:
                (nt / name).write_bytes(b"NT EHCI")
            inf, usb2 = root / "camera.inf", root / "restore.cmd"
            inf.write_bytes(b"camera INF override")
            usb2.write_bytes(b"USB2 restore")

            for system, mode in (("2000", "rdc"), ("2000", "inbox"), ("xp", "rdc")):
                with self.subTest(system=system, mode=mode):
                    inbox = mode == "inbox"
                    args = SimpleNamespace(system=system, mode_2000=mode, device="brio", camera="uvcsim",
                                           size=(160, 120), frames=30, work=str(root / (system + mode)),
                                           package=str(pkg), camera_inf=str(inf), cdrom=None,
                                           ehci_package=None if inbox else str(nt),
                                           restore_usb2=str(usb2) if inbox else None)
                    r = reading(args)
                    r.qmp = 49220
                    r.prepare()
                    medium = Path(r.medium)
                    setup = (medium / "E0SETUP.CMD").read_text(encoding="ascii")
                    self.assertIn("CRASHCTL.VBS\nif errorlevel 1 goto fail\necho G CRASHCONTROL", setup)
                    self.assertIn(r"MinidumpDir=%SystemRoot%\Minidump>COM1", setup)
                    self.assertLess(setup.index("CRASHCTL.VBS"), setup.index("E0 SETUP OK"))
                    self.assertEqual((medium / "CRASHCTL.VBS").read_bytes(),
                                     run_view.video.crlf(viewcrash.SETUP))
                    staged = medium / "PKG"
                    self.assertEqual({p.name for p in staged.iterdir()}, set(run_view.package_files(system, mode)))
                    self.assertEqual((staged / "rdcuvdu.inf").read_bytes(), inf.read_bytes())
                    if inbox:
                        self.assertEqual((medium / "USB2FIX.CMD").read_bytes(), usb2.read_bytes())
                        setup = (medium / "E0SETUP.CMD").read_text(encoding="ascii")
                        self.assertLess(setup.index("USB2FIX.CMD"), setup.index("E0 SETUP OK"))
                    else:
                        self.assertFalse((medium / "USB2FIX.CMD").exists())
                        self.assertNotIn("USB2FIX", (medium / "E0SETUP.CMD").read_text(encoding="ascii"))
                        self.assertEqual((staged / "rdcuehci.inf").read_bytes(), b"NT EHCI")
                        with self.assertRaisesRegex(RuntimeError, "INF staging did not complete"):
                            q.serial_lines.return_value = []
                            r.start("b2")
                    self.assertEqual(Path(r.dir, "exchange", run_view.EXCHANGE_MARK).read_bytes(), b"RDC viewer\r\n")
                    q.make_fat_image.assert_called_with("qemu-img", str(Path(r.dir, "exchange")), r.exchange)
                    for tag, attached in (("setup", False), ("b1", inbox), ("b2", True)):
                        launch = r.qemu_args(tag)
                        self.assertIn(f"tcp:127.0.0.1:{r.qmp + 3},server=on,wait=off", launch)
                        if r.rdc_2000:
                            self.assertIn(run_view.SP3_CONTROLLER, launch)
                            self.assertEqual(launch[:len(run_view.SP3_HW)], run_view.SP3_HW)
                            self.assertEqual(launch[launch.index("-machine") + 1], "pc,acpi=off")
                            self.assertNotIn("-audiodev", launch)
                        else:
                            self.assertEqual(run_view.video.CONTROLLER in launch, attached)
                        self.assertEqual("ide-hd,drive=out0,bus=ide.1,unit=0" in launch, tag == "b2")
                        if system == "xp":
                            self.assertEqual(launch[launch.index("-smp") + 1], "1")

    def test_ports_and_guest_cleanup(self):
        args = SimpleNamespace(system="xp", camera="brio", frames=30, port=5898,
                               mode_2000=None, restore_usb2=None, camera_inf=None)
        with self.assertRaisesRegex(ValueError, "5899"):
            run_view.configure(args)

        class BaseReading:
            def __init__(self, unused):
                self.p, self.qmp = {"hw": ["-smp", "2"]}, 49220

            def start(self, tag):
                return proc

        proc = Mock()
        proc.poll.return_value = None
        q = Mock()
        reader = run_view.make_reading(SimpleNamespace(Reading=BaseReading), q)(args)
        reader.start_crash_monitor = Mock()
        reader.start("setup")
        reader.cleanup_children()
        q.stop_qemu.assert_called_once_with(proc, 49220)

    def test_bugcheck_color_and_stop_text(self):
        def screen(background, text):
            return SimpleNamespace(w=640, h=480, px=lambda x, y: (
                (255, 255, 255) if text and x < 60 and y in (9, 21, 33, 45) else background))

        self.assertTrue(viewcrash.has_blue_screen(screen((0, 0, 170), True)))
        self.assertFalse(viewcrash.has_blue_screen(screen((0, 0, 170), False)))
        self.assertFalse(viewcrash.has_blue_screen(screen((58, 110, 165), True)))
        stop = "*** STOP:0x0000007E (0xC0000005)"
        self.assertEqual(viewcrash.stop_text("Technical information\n" + stop), stop)
        self.assertIsNone(viewcrash.stop_text("STOP: setup.exe"))

    def test_unreadable_blue_screen_needs_stable_graphics_post_attach(self):
        q = Mock()
        screen = SimpleNamespace(w=720, h=400, px=lambda x, y: (
            (255, 255, 255) if x < 60 and y in (9, 21, 33, 45) else (0, 0, 170)),
            digest=Mock(return_value="navy text"))
        q.read_ppm.return_value = screen
        monitor = viewcrash.Monitor(49223, "fixture", "b2", q, Mock(return_value="Checking file system"), Mock())
        monitor.camera_attach.set()
        monitor.screen()
        monitor.screen()
        self.assertIsNone(monitor.bugcheck)
        self.assertIsNone(monitor.deadline)
        self.assertEqual(Path(q.write_png.call_args.args[0]).name, "b2-blue-screen.png")
        screen.w, screen.h = 640, 480
        monitor.screen()
        self.assertIsNone(monitor.bugcheck)
        monitor.screen()
        self.assertIn("suspected bugcheck", monitor.bugcheck["stop"])
        self.assertIsNotNone(monitor.deadline)

    def test_qmp_shutdown_fragment_and_clean_poweroff(self):
        for reason in ("guest-reset", "guest-shutdown", "host-qmp-quit", "host-error"):
            with self.subTest(reason=reason):
                q, conn, note = Mock(), Mock(), Mock()
                conn.recv.side_effect = [
                    b'{"QMP": {}}\r\n{"return": {}, "id": "ready"}\r\n',
                    b'{"event": "SHUT', f'DOWN", "data": {{"reason": "{reason}"}}}}\r\n'.encode(),
                ]
                monitor = viewcrash.Monitor(49223, "fixture", "b2", q, Mock(), note)
                monitor.listen(conn)
                self.assertEqual(monitor.shutdown["reason"], reason)
                self.assertIn(reason, note.call_args.args[0])
                self.assertEqual(viewcrash.unexpected_exit(0, reason, True),
                                 reason != "guest-shutdown")
                self.assertTrue(viewcrash.unexpected_exit(0, reason, False))
        self.assertFalse(viewcrash.unexpected_exit(0, "host-qmp-quit", True, safe_screen=True))
        self.assertTrue(viewcrash.unexpected_exit(1, None, True))
        self.assertTrue(viewcrash.unexpected_exit(0, None, True))
        self.assertTrue(viewcrash.unexpected_exit(0, None, False))

    def test_live_9x_receipts_and_progression(self):
        for name, event, exit_code, exit_at, monitor_error, expected in (
            ("prompt", ("SHUTDOWN", True, "guest-shutdown"), 0, 106, None, True),
            ("late process exit", ("SHUTDOWN", True, "guest-shutdown"), 0, 131, None, False),
            ("late shutdown event", ("SHUTDOWN", True, "guest-shutdown"), 0, 132, None, False),
            ("timeout", ("SHUTDOWN", True, "guest-shutdown"), None, None, None, False),
            ("capture failure", ("SHUTDOWN", True, "guest-shutdown"), None, None, None, False),
            ("exit before capture", ("SHUTDOWN", True, "guest-shutdown"), None, None, None, False),
            ("reset shutdown", ("SHUTDOWN", True, "guest-reset"), 0, 106, None, False),
            ("reset event", ("RESET", True, "guest-reset"), 0, 106, None, False),
            ("host quit", ("SHUTDOWN", False, "host-qmp-quit"), 0, 106, None, False),
            ("missing event", None, 0, 106, None, False),
            ("monitor still running", ("SHUTDOWN", True, "guest-shutdown"), 0, 106, None, False),
            ("monitor error", None, None, None, OSError("monitor failed"), False),
            ("invalid QMP JSON", b'[]\r\n', 0, 106, None, False),
        ):
            with self.subTest(name=name), tempfile.TemporaryDirectory() as directory:
                r, q, proc = self.fake_boot("98se")
                del r.wait_off
                r.dir = r.shots = directory
                r.copy_dirs_9x, r.ended = Mock(), Mock(return_value=True)
                r.poweroff_shot_9x = Mock()
                q.serial_lines.side_effect = lambda *_: ["E0 POWEROFF"]
                q.stop_qemu.side_effect = lambda *_: setattr(proc.poll, "return_value", 0)
                proc.poll.return_value = exit_code
                thread = Mock()
                thread.is_alive.return_value = name == "monitor still running"

                def start_monitor():
                    monitor = viewcrash.Monitor(49223, directory, r.active_boot, q, Mock(), r.note,
                                                poweroff_process=proc)
                    r.crash_monitor, r.crash_thread = monitor, thread
                    ready = b'{"QMP": {}}\r\n{"return": {}, "id": "ready"}\r\n'
                    packet = event
                    if isinstance(packet, tuple):
                        kind, guest, reason = packet
                        packet = json.dumps(dict(event=kind, data=dict(guest=guest, reason=reason))).encode() + b"\r\n"
                    conn = Mock()
                    conn.recv.side_effect = [ready, monitor_error or packet or b""]
                    connection = Mock()
                    connection.__enter__ = Mock(return_value=conn)
                    connection.__exit__ = Mock(return_value=False)
                    q.serial_lines.side_effect = [[], ["E0 POWEROFF"], ["E0 POWEROFF"]]
                    event_at = 131 if name == "late shutdown event" else 105
                    clock = [100, 102, 104, event_at, event_at, exit_at]
                    proc.wait.side_effect = None if exit_code == 0 else subprocess.TimeoutExpired("qemu", 30)
                    proc.wait.return_value = exit_code
                    with patch.object(viewcrash.socket, "create_connection", return_value=connection), \
                            patch.object(viewcrash.time, "monotonic", side_effect=clock):
                        monitor.run()
                    proc.wait.side_effect = wait
                    q.serial_lines.side_effect = None
                    q.serial_lines.return_value = ["E0 POWEROFF"]
                    self.assertEqual(monitor.requested_at, 100)
                    self.assertEqual(json.loads(conn.sendall.call_args.args[0])["execute"], "qmp_capabilities")
                    if name == "monitor error":
                        self.assertEqual(monitor.error, "monitor failed")

                now = 130
                capture_commands = []
                registers = (
                    "EIP=00005dde ESP=abcd4321 CR3=00001000\n"
                    "CS =014f 00400000 0000ffff 0000fb00\n"
                    "SS =0157 00600000 0000ffff 0000f300\n"
                    "GDT=     00010000 000001ff\n"
                    "LDT=0028 00020000 000003ff 00008200\n"
                )

                def wait(timeout):
                    nonlocal now
                    now += timeout
                    if name == "exit before capture":
                        proc.poll.return_value = 0
                        return 0
                    raise subprocess.TimeoutExpired("qemu", timeout)

                def qmp(port, command, arguments=None, *, timeout):
                    nonlocal now
                    self.assertEqual(port, r.qmp)
                    self.assertIsNone(proc.poll())
                    capture_commands.append((command, arguments))
                    self.assertEqual(timeout, 9.5 if command == "pmemsave" else 4)
                    now += 2.5
                    if command == "stop":
                        self.assertEqual(now, 162.5)
                        return
                    if command == "human-monitor-command":
                        return registers
                    destination = Path(arguments["filename"])
                    if name == "capture failure" and destination.name.endswith("-gdt.bin"):
                        raise q.QmpError("GDT fixture failure")
                    with destination.open("wb") as out:
                        out.truncate(arguments.get("size", 1))

                q.qmp.side_effect = qmp
                q.cpu_summary.return_value = "CS=014F EIP=00005DDE"
                r.start_crash_monitor.side_effect = start_monitor
                with patch.object(run_view, "time", SimpleNamespace(monotonic=lambda: now)):
                    if expected:
                        self.assertTrue(r.leg())
                        self.assertEqual(r.boots, ["b1", "b2", "b3"])
                    else:
                        with self.assertRaisesRegex(RuntimeError, "guest-exit"):
                            r.leg()
                        self.assertEqual(r.boots, ["b1"])
                        self.assertTrue(r.keep_disk)
                        self.assertEqual(viewcheck.poweroff_checks("98se", r.boot_exits)[-1]["verdict"], "FAIL")
                        if name == "monitor still running":
                            self.assertIs(r.boot_exits[-1]["monitor_finished"], False)
                    q.stop_qemu.assert_not_called()
                    if exit_code is None:
                        r.poweroff_shot_9x.assert_called_once()
                        proc.wait.assert_called_with(timeout=30)
                    if exit_code is None and name != "exit before capture":
                        self.assertEqual([cmd for cmd, _ in capture_commands],
                                         ["stop", "human-monitor-command", *["memsave"] * 4,
                                          "screendump", "pmemsave"])
                        self.assertEqual(capture_commands[1][1], {"command-line": "info registers", "cpu-index": 0})
                        for _, arguments in capture_commands[2:6]:
                            self.assertEqual(arguments["cpu-index"], 0)
                        for (_, arguments), expected_range in zip(capture_commands[2:6] + capture_commands[7:],
                                                                   ((0x10000, 512), (0x20000, 1024),
                                                                    (0x4055de, 4096), (0x603b21, 4096),
                                                                    (0, 16 * 1024 * 1024))):
                            self.assertEqual((arguments["val"], arguments["size"]), expected_range)
                        regs, = Path(directory).glob("spin-*-regs.txt")
                        self.assertRegex(regs.name, r"^spin-b1-t60-\d{8}T\d{12}Z-regs\.txt$")
                        self.assertEqual(regs.read_text(encoding="ascii"), registers)
                        prefix = regs.name.removesuffix("regs.txt")
                        files = {"regs.txt", "gdt.bin", "ldt.bin", "code.bin", "stack.bin",
                                 "screen.ppm", "phys-low16m.bin"}
                        if name == "capture failure":
                            files.remove("gdt.bin")
                            r.note.assert_any_call(prefix[:-1] + ": gdt failed: QmpError: GDT fixture failure")
                        self.assertEqual({p.name for p in Path(directory).glob("spin-*")},
                                         {prefix + suffix for suffix in files})
                    else:
                        q.qmp.assert_not_called()
                        self.assertFalse(list(Path(directory).glob("spin-*")))
                    r.cleanup_children()
                if exit_code is None and name != "exit before capture":
                    q.stop_qemu.assert_called_once()
                    self.assertIsNone(r.boot_exits[-1]["code"])
                self.assertEqual(r.boot_exits[-1]["unexpected"], not expected)

    def test_aborted_9x_poller_cleanup_receipt_fails_saved_check(self):
        r, q, proc = self.fake_boot("98se")
        monitor = viewcrash.Monitor(49223, r.dir, "b1", q, Mock(), r.note, poweroff_process=proc)
        monitor.ready = True
        monitor.requested_at, monitor.shutdown_at, monitor.exit_at = 100, 105, 106
        monitor.shutdown, monitor.exit_code = dict(guest=True, reason="guest-shutdown"), 0
        thread = Mock(is_alive=Mock(return_value=False))

        def start_monitor():
            r.crash_monitor, r.crash_thread = monitor, thread
            proc.poll.return_value = 0

        r.start_crash_monitor.side_effect = start_monitor
        r.setup_watcher.side_effect = RuntimeError("poller aborted before wait_off")
        with self.assertRaisesRegex(RuntimeError, "poller aborted"):
            r.leg()
        r.wait_off.assert_not_called()
        self.assertEqual(r.boots, ["b1"])
        self.assertEqual(r.boot_exits, [])
        r.cleanup_children()
        q.stop_qemu.assert_not_called()
        self.assertEqual(r.boot_exits, [dict(poweroff_receipt("b1"), unexpected=True)])
        self.assertTrue(r.keep_disk)
        # Complete the boot list to isolate the cleanup receipt from coverage failures.
        receipts = [poweroff_receipt("setup"), *r.boot_exits, poweroff_receipt("b2"), poweroff_receipt("b3")]
        saved = json.loads(json.dumps(dict(system="98se", camera="uvcsim", frames=30, logs=self.logs,
                                           lines=self.lines, host=self.host, boot_exits=receipts)))
        with tempfile.TemporaryDirectory() as directory:
            rows, code = run_view.evaluate(Path(directory), saved)
        self.assertEqual(code, 1)
        self.assertEqual([row["verdict"] for row in rows if row["check"] == "guest-exit"],
                         ["PASS", "FAIL", "PASS", "PASS"])

    def test_9x_poller_leaves_dialog_loop_on_serial_poweroff(self):
        r, q, proc = self.fake_boot("98se")
        monitor = viewcrash.Monitor(49223, r.dir, "b1", q, Mock(), r.note, poweroff_process=proc)
        r.start_crash_monitor.side_effect = lambda: setattr(r, "crash_monitor", monitor)
        r.crash_thread = Mock(is_alive=Mock(return_value=True))
        r.copy_dirs_9x, r.on_line = Mock(), Mock()
        r.install_seen = Mock(return_value=False)
        proc.poll.side_effect = [None, None, None, 0]
        q.serial_lines.side_effect = [[], ["E0 BOOT 9x"], ["E0 BOOT 9x", "E0 POWEROFF"]]
        with patch.object(run_view.time, "sleep") as sleep, \
                patch.object(run_view.time, "monotonic", side_effect=lambda: 100 + 8 * sleep.call_count):
            r.poller_boot_9x("b1")
        self.assertEqual(q.serial_lines.call_count, 3)
        watcher = r.setup_watcher.return_value
        self.assertEqual(r.on_line.call_args_list, [call("E0 BOOT 9x", watcher), call("E0 POWEROFF", watcher)])
        watcher.look.assert_called_once_with()
        self.assertEqual(sleep.call_args_list, [call(2), call(2)])
        self.assertIsNone(monitor.requested_at)
        r.wait_off.assert_called_once_with(proc)

    def test_9x_monitor_anchors_marker_on_first_read(self):
        q, proc = Mock(), Mock()
        q.serial_lines.return_value = ["E0 POWEROFF"]
        proc.wait.return_value = 0
        monitor = viewcrash.Monitor(49223, "fixture", "b1", q, Mock(), Mock(), poweroff_process=proc)
        conn = Mock()
        conn.recv.return_value = (b'{"QMP": {}}\r\n{"return": {}, "id": "ready"}\r\n'
                                  b'{"event": "SHUTDOWN", "data": {"guest": true, "reason": "guest-shutdown"}}\r\n')
        with patch.object(viewcrash.socket, "create_connection") as connect, \
                patch.object(viewcrash.time, "monotonic", side_effect=[100, 105, 105, 106]):
            connect.return_value.__enter__.return_value = conn
            monitor.run()
        self.assertEqual((monitor.requested_at, monitor.shutdown_at, monitor.exit_at), (100, 105, 106))
        proc.wait.assert_called_once_with(timeout=25)

    def test_shutdown_spin_capture_32_bit_stack_and_null_ldtr(self):
        for ldtr in ("0000", "0004"):
            with self.subTest(ldtr=ldtr), tempfile.TemporaryDirectory() as directory:
                registers = (
                    "EIP=00005dde ESP=12344321 CR3=00001000\n"
                    "CS =0028 00400000 0000ffff 0000fb00\n"
                    "SS =0030 00600000 ffffffff 00cf9300\n"
                    "GDT=     00010000 000001ff\n"
                    f"LDT={ldtr} 00000000 00000000 00008200\n"
                )
                q, note = Mock(), Mock()
                q.cpu_summary.return_value = "CS=0028 EIP=00005DDE"

                def qmp(port, command, arguments, *, timeout):
                    if command == "human-monitor-command":
                        return registers
                    if arguments is not None:
                        with Path(arguments["filename"]).open("wb") as out:
                            out.truncate(arguments.get("size", 1))

                q.qmp.side_effect = qmp
                run_view.capture_shutdown_spin(q, 49220, directory, "setup", note)
                stack, = Path(directory).glob("spin-*-stack.bin")
                self.assertFalse(list(Path(directory).glob("spin-*-ldt.bin")))
                prefix = stack.name.removesuffix("-stack.bin")
                note.assert_any_call(f"{prefix}: ldt skipped: LDTR is null")
                note.assert_any_call(f"{prefix}: saved {stack.name} at 0x12943b21 (4096 bytes)")
                ranges = [entry.args[2] for entry in q.qmp.call_args_list if entry.args[1] == "memsave"]
                self.assertEqual([(args["val"], args["size"]) for args in ranges],
                                 [(0x10000, 512), (0x4055de, 4096), (0x12943b21, 4096)])

    def test_shutdown_spin_capture_budget_and_late_outcomes(self):
        # Hold a QMP save open until the caller has returned from the bounded join.
        for succeeds in (False, True):
            with self.subTest(succeeds=succeeds), tempfile.TemporaryDirectory() as directory:
                entered_screendump = threading.Event()
                release = threading.Event()
                workers = []
                caller = threading.current_thread()
                q, note = Mock(), Mock()
                budget = 0.5

                def monotonic():
                    # Account for a worker that gets CPU time after the caller starts the budget.
                    if threading.current_thread() is caller:
                        return 100
                    return 101 if release.is_set() else 100.2

                def qmp(port, command, arguments, *, timeout):
                    if command == "screendump":
                        workers.append(threading.current_thread())
                        entered_screendump.set()
                        release.wait(2)
                        if not succeeds:
                            raise TimeoutError("stalled QMP")
                        Path(arguments["filename"]).write_bytes(b"image")

                q.qmp.side_effect = qmp
                with patch.object(run_view, "SPIN_CAPTURE_SECONDS", budget), \
                        patch.object(run_view, "time", SimpleNamespace(monotonic=monotonic)):
                    try:
                        start = time.monotonic()
                        run_view.capture_shutdown_spin(q, 49220, directory, "setup", note)
                        self.assertLess(time.monotonic() - start, 1)
                        self.assertTrue(entered_screendump.wait(2))
                        self.assertEqual(len(workers), 1)
                        self.assertTrue(workers[0].is_alive())
                        capture = q.qmp.call_args
                        self.assertEqual(capture.args[:2], (49220, "screendump"))
                        self.assertAlmostEqual(capture.kwargs["timeout"], 0.3)
                        screen = Path(capture.args[2]["filename"])
                        prefix = screen.name.removesuffix("-screen.ppm")
                        note.assert_any_call(f"{prefix}: capture timed out after 0.5 s; in-flight file may be incomplete")
                    finally:
                        release.set()
                        for worker in workers:
                            worker.join(2)
                            self.assertFalse(worker.is_alive())
                outcome = f"saved {screen.name} (5 bytes)" if succeeds else "screen failed: TimeoutError: stalled QMP"
                note.assert_any_call(f"{prefix}: {outcome}")
                self.assertEqual([entry.args[1] for entry in q.qmp.call_args_list],
                                 ["stop", "human-monitor-command", "screendump"])

    def fake_9x_setup(self, system):
        r, q, proc = self.fake_boot(system)
        del r.wait_off
        r.layout = "qwerty"
        monitor = viewcrash.Monitor(49223, r.dir, "setup", q, Mock(), r.note, poweroff_process=proc)

        def start_monitor():
            r.crash_monitor = monitor
            r.crash_thread = Mock(is_alive=Mock(return_value=False))

        r.start_crash_monitor.side_effect = start_monitor
        r.setup_watcher.return_value.escape98.return_value = False
        q.serial_lines.return_value = ["E0 SETUP OK 9x"]
        now = 0

        def sleep(seconds):
            nonlocal now
            now += seconds

        clock = SimpleNamespace(monotonic=lambda: now, sleep=sleep)
        return r, q, proc, monitor, clock

    def test_9x_setup_timestamps_request_before_enter_and_checks_exit(self):
        for system in ("95", "98se", "me"):
            with self.subTest(system=system):
                r, q, proc, monitor, clock = self.fake_9x_setup(system)

                def key(_, chord, *args):
                    if chord == "ret":
                        self.assertEqual(monitor.requested_at, clock.monotonic())
                        monitor.ready = True
                        monitor.shutdown = dict(guest=True, reason="guest-shutdown")
                        monitor.shutdown_at = clock.monotonic() + 5
                        monitor.exit_code, monitor.exit_at = 0, clock.monotonic() + 6
                        proc.poll.return_value = 0
                        raise q.QmpError("connection closed")
                    self.assertIsNone(r.crash_monitor.requested_at)

                q.send_chord.side_effect = key
                q.send_text.side_effect = lambda *_: self.assertIsNone(monitor.requested_at)
                with patch.object(run_view, "time", clock):
                    r.setup_boot()
                command = "rundll32.exe shell32.dll,SHExitWindowsEx 5"
                if system == "95":
                    command = r"C:\WINDOWS\RUNDLL.EXE USER.EXE,ExitWindows"
                q.send_text.assert_called_once_with(r.qmp, command, r.layout)
                self.assertEqual(r.run_box_calls, [r"D:\E0SETUP.BAT D"])
                self.assertEqual(r.boot_exits, [poweroff_receipt("setup")])
                q.stop_qemu.assert_not_called()

    def test_failed_9x_setup_receipt_stops_before_poller(self):
        r, q, proc, monitor, clock = self.fake_9x_setup("95")

        def key(_, chord, *args):
            if chord == "ret":
                monitor.ready = True
                monitor.shutdown = dict(guest=False, reason="host-qmp-quit")
                monitor.shutdown_at = clock.monotonic() + 5
                monitor.exit_code, monitor.exit_at = 0, clock.monotonic() + 6
                proc.poll.return_value = 0

        q.send_chord.side_effect = key
        r.a.run, r.a.base, r.a.restore_usb2 = "fixture", "base.qcow2", None
        r.leg, r.texts = Mock(), Mock(return_value={"com": []})
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory, "run")
            r.dir = r.shots = str(root)
            r.prepare = Mock(side_effect=root.mkdir)
            with patch.object(run_view, "time", clock), \
                    patch.object(run_view, "package_inputs", return_value={}), redirect_stdout(StringIO()):
                self.assertEqual(run_view.leg(r.a, Mock(return_value=r)), 1)
            saved = json.loads((root / "result.json").read_text(encoding="ascii"))
        r.leg.assert_not_called()
        self.assertEqual(r.boots, ["setup"])
        self.assertEqual(len(saved["boot_exits"]), 1)
        self.assertIs(saved["boot_exits"][0]["unexpected"], True)
        self.assertIn("guest-exit: prompt setup power-off was not observed", saved["error"])

    def test_qmp_warm_restart_accepts_only_requested_guest_reset_before_attach(self):
        for guest, reason, attach, requested, expected in (
            (True, "guest-reset", False, True, True),
            (True, "guest-reset", True, True, False),
            (True, "guest-reset", False, False, False),
            (False, "guest-reset", False, True, False),
            (True, "guest-shutdown", False, True, False),
        ):
            with self.subTest(guest=guest, reason=reason, attach=attach, requested=requested):
                conn = Mock()
                event = {"event": "RESET", "data": {"guest": guest, "reason": reason}}
                conn.recv.side_effect = [json.dumps(event).encode() + b"\r\n", b""]
                monitor = viewcrash.Monitor(49223, "fixture", "setup", Mock(), Mock(), Mock())
                if requested:
                    monitor.expect_warm_reset.set()
                if attach:
                    monitor.camera_attach.set()
                monitor.listen(conn)
                self.assertEqual(monitor.guest_reset.is_set(), expected)
                self.assertEqual(monitor.unexpected_reset, None if expected else event["data"])
                self.assertIsNone(monitor.shutdown)

    def test_wait_off_reads_fresh_screenshot_from_capture_hook(self):
        class BaseReading:
            def __init__(self, a):
                self.p = {"hw": ["-smp", "2"]}
                self.shots = a.shots

            def shot(self, name):
                Path(self.shots, name + ".png").write_bytes(b"fixture")
                return object()

            def wait_off(self, proc, seconds):
                if proc.poll() is None:
                    self.shot("shutdown-screen")
                return True

        reading = run_view.make_reading(SimpleNamespace(Reading=BaseReading), Mock())
        with tempfile.TemporaryDirectory() as directory:
            args = SimpleNamespace(system="2000", mode_2000="rdc", device="brio",
                                   size=(160, 120), frames=30, shots=directory)
            r = reading(args)
            r.crash_monitor = Mock()
            proc = Mock(poll=Mock(return_value=None))
            screenshot = Path(directory, "shutdown-screen.png").resolve()
            with patch.object(run_view, "prompt_ocr", return_value="It is now safe to\nturn off your computer") as ocr:
                self.assertTrue(r.wait_off(proc))
                self.assertTrue(r.safe_poweroff_screen)
                ocr.assert_called_once_with("-Image", screenshot)

                ocr.reset_mock()
                proc.poll.return_value = 0
                self.assertTrue(r.wait_off(proc))
                self.assertFalse(r.safe_poweroff_screen)
                ocr.assert_not_called()

                proc.poll.return_value = None
                ocr.return_value = "Windows is shutting down"
                self.assertTrue(r.wait_off(proc))
                self.assertFalse(r.safe_poweroff_screen)

    def test_missing_shutdown_or_monitor_keeps_overlay_after_poweroff_marker(self):
        for ready, reason, error, alive, safe, fail in (
            (True, "guest-shutdown", None, False, False, False),
            (True, None, None, False, False, True),
            (False, None, "connection refused", False, False, True),
            (True, "guest-shutdown", None, True, False, True),
            (True, "host-qmp-quit", None, False, False, True),
            (True, "host-qmp-quit", None, False, True, False),
        ):
            with self.subTest(ready=ready, reason=reason, error=error, alive=alive, safe=safe):
                r, q, proc = self.fake_boot("xp")
                r.guest_proc = proc
                proc.poll.return_value = 0
                q.serial_lines.return_value = ["E0 POWEROFF"]
                r.safe_poweroff_screen = safe
                monitor = viewcrash.Monitor(49223, "fixture", "b2", q, Mock(), r.note)
                monitor.ready, monitor.error = ready, error
                if reason:
                    monitor.shutdown = dict(reason=reason, guest=reason == "guest-shutdown")
                r.crash_monitor, r.crash_thread = monitor, Mock(is_alive=Mock(return_value=alive))
                r.finish_crash_monitor()
                self.assertEqual(r.keep_disk, fail)
                self.assertEqual(r.boot_exits[0]["unexpected"], fail)
                self.assertEqual(r.boot_exits[0]["monitor_ready"], ready)
                self.assertIs(r.boot_exits[0]["safe_poweroff_screen"], safe)

    def test_bugcheck_screenshot_and_overlay_decision(self):
        r, q, proc = self.fake_boot("xp")
        proc.poll.return_value = 0
        q.serial_lines.return_value = []
        r.guest_proc = proc
        q.read_ppm.return_value = SimpleNamespace(w=640, h=480, px=lambda x, y: (
            (255, 255, 255) if x < 60 and y in (9, 21, 33, 45) else (0, 0, 170)))
        monitor = viewcrash.Monitor(49223, "fixture", "b2", q,
                                    Mock(return_value="*** STOP: 0x0000007E"), r.note)
        monitor.screen()
        self.assertEqual(Path(q.write_png.call_args.args[0]).name, "b2-bugcheck.png")
        self.assertEqual(monitor.bugcheck["stop"], "*** STOP: 0x0000007E")
        monitor.shutdown = {"reason": "host-qmp-quit"}
        r.crash_monitor, r.crash_thread = monitor, Mock()
        r.finish_crash_monitor()
        self.assertTrue(r.keep_disk)
        self.assertEqual(r.bugchecks, [monitor.bugcheck])
        self.assertTrue(r.boot_exits[0]["unexpected"])

    def test_model_events_accept_utf8_and_ignore_partial_line(self):
        trace = Mock()
        trace.read_text.return_value = '{"event":"hello","detail":"caf\u00e9"}\n{"event":'
        self.assertEqual(run_view.model_events(trace), ["hello"])
        trace.read_text.assert_called_once_with(encoding="utf-8")

    def test_watcher_with_and_without_copy_prompt(self):
        class LegacyWatcher:
            def __init__(self, port, layout, mode, shots, log, any_size_logo=False):
                self.port = port
                self.layout = layout
                self.log = log
                self.copy_typed = 0
                self.copy_dirs = [r"C:\VIDPKG", r"D:\WIN98"]
                self.last = None
                self.prefix = "b3-"
                self.keep = Mock(return_value="copy.png")

            def look9x(self, screen):
                raise AssertionError("legacy Copy Files can skip the file")

        class ModernWatcher(LegacyWatcher):
            def __init__(self, port, layout, mode, shots, log, copy_prompt=None):
                super().__init__(port, layout, mode, shots, log)
                self.copy_prompt = copy_prompt

        read_prompt = Mock(side_effect=["ks.cat", "stream.sys", "stream.sys", "stream.sys"])
        screens = SimpleNamespace(Watcher=ModernWatcher, dialog98=Mock(return_value="insert-disk-copy"))
        q = Mock()
        args = (screens, q, 42, "qwerty", "9x", "screens", Mock(), read_prompt)
        self.assertIs(run_view.copy_watcher(*args).copy_prompt, read_prompt)
        screens.Watcher = LegacyWatcher
        watcher = run_view.copy_watcher(*args)
        screen = Mock()
        watcher.look9x(screen)  # First observation of the dialog.
        for i in range(6):
            watcher.look9x(screen)
            self.assertEqual(q.send_text.call_count, i // 2 + 1)
        with self.assertRaisesRegex(RuntimeError, r"b3-.*stream\.sys \(copy\.png\)"):
            watcher.look9x(screen)
        self.assertEqual([call.args[1] for call in q.send_text.call_args_list],
                         [watcher.copy_dirs[i] for i in (0, 0, 1)])
        self.assertNotIn("alt-s", [call.args[1] for call in q.send_chord.call_args_list])
        self.assertEqual(watcher.keep.call_count, 4)

    def test_queue_evidence(self):
        lines = ["line-%03d" % i for i in range(100)]
        self.logs.update(setupapi="\n".join(lines), **{"setupapi#2": "again", "camera-inf": "oem0.inf",
                                                        "install-post": "G SHOW camera_nodes=1"})
        out = StringIO()
        why = "detail " * 40 + "end of reason"
        with redirect_stdout(out), patch.object(Path, "is_file", return_value=False):
            run_view.print_evidence(Path("run"), self.logs, ["G USB2 poller=ok"])
            run_view.report([viewcheck.row("test", "PASS", why)], 0)
        text = out.getvalue()
        self.assertNotIn("line-019", text)
        self.assertEqual(re.findall(r"(?m)^line-\d+$", text), lines[-80:])
        for value in ("--- setupapi#2 ---", "oem0.inf", "VIEW.TXT", "frames=30", "LIST.TXT",
                      "BMP.TXT", "JPG.TXT", "camera_nodes=1", "G USB2 poller=ok", why):
            self.assertIn(value, text)

    def test_xp_camera_wizard_must_clear_before_test(self):
        for camera in ("uvcsim", "brio"):
            with self.subTest(camera=camera):
                cmd = run_view.commands("xp", camera, 30)
                finish = r">COM1 C:\VIDPKG\vidgd.exe finish-fnh"
                self.assertEqual(cmd.count(finish), 1)
                self.assertLess(cmd.index("find rdcuvdu 420"), cmd.index(finish))
                self.assertIn('if "%CAMSTART%"=="failed" goto pictures\n'
                              + finish + "\nif errorlevel 1 goto wizardfail\n>COM1 echo "
                              + run_view.TEST_BEGIN + "\n", cmd)
                self.assertIn(":wizardfail\n>COM1 echo G VIEW wizard-clear=failed\ngoto failed\n", cmd)
        for system in ("98se", "me", "2000", "95"):
            camera = "none" if system == "95" else "uvcsim"
            self.assertNotIn("finish-fnh", run_view.commands(system, camera, 30))

    def test_all_legs(self):
        for system in run_view.SYSTEMS:
            for camera in (("none",) if system == "95" else ("brio", "uvcsim")):
                with self.subTest(system=system, camera=camera):
                    cmd = run_view.commands(system, camera, 30)
                    self.assertLessEqual(set(re.findall(r"\bgoto (\w+)", cmd)),
                                         set(re.findall(r"(?m)^:(\w+)", cmd)))
                    self.assertEqual(cmd.count("/list "), 1)
                    self.assertEqual(cmd.count("/view "), 2)
                    self.assertIn("VIDOUT.ID", cmd)
                    self.assertIn("E0 POWEROFF", cmd)
                    if system in ("2000", "xp"):
                        self.assertIn(">COM1 echo G VIEW EXIT list %ERRORLEVEL%", cmd)
                        self.assertIn(">COM1 echo E0 EXIT install 0", cmd)
                    if system == "xp":
                        self.assertLess(cmd.index("usbvideo.inf"), cmd.index("midiinst.exe stage"))
                        self.assertLess(cmd.index(r"stage C:\VIDPKG\rdcuehci.inf"),
                                        cmd.index(r"stage C:\VIDPKG\rdcuvdu.inf"))
                        pci = f"find-id rdcuehci 420 {viewcheck.XP_PCI_PREFIX}"
                        hub = f"find-id rdcuehci 420 {viewcheck.XP_ROOT_HUB_PREFIX}"
                        self.assertIn(f"{pci}\nif errorlevel 1 goto ehcifail", cmd)
                        self.assertIn(f"{hub}\nif errorlevel 1 goto hubfail\ngoto quiet\n:inboxehci", cmd)
                        self.assertIn("goto inboxehci", cmd)
                        self.assertLess(cmd.index(pci), cmd.index(hub))
                        self.assertLess(cmd.index(hub), cmd.index("E0 WANT quiet"))
                        self.assertIn(":hubfail\n>COM1 echo G VIEW root-hub-start=failed\ngoto failed", cmd)
                        self.assertIn("find usbehci 420\nif errorlevel 1 goto ehcifail", cmd)
                        self.assertLess(cmd.index("find usbehci 420"), cmd.index("E0 WANT plug"))
                        self.assertLess(cmd.index("E0 WANT plug"), cmd.index("find rdcuvdu 420"))
                        self.assertIn("G VIEW ehci-start=failed", cmd)
                        self.assertNotIn("havedisk", cmd)
                    if system == "2000":
                        self.assertNotIn("G USB2", cmd)
                        self.assertLess(cmd.index(r"stage C:\VIDPKG\rdcuehci.inf"),
                                        cmd.index(r"stage C:\VIDPKG\rdcuvdu.inf"))
                        self.assertIn("find rdcuehci 420\nif errorlevel 1 goto ehcifail", cmd)
                        self.assertLess(cmd.index("find rdcuehci 420"), cmd.index("E0 WANT plug"))
                        cmd = run_view.commands(system, camera, 30, "inbox")
                        self.assertLessEqual(set(re.findall(r"\bgoto (\w+)", cmd)),
                                             set(re.findall(r"(?m)^:(\w+)", cmd)))
                        self.assertNotIn("rdcuehci.inf", cmd)
                        self.assertIn("find usbehci 420\nif errorlevel 1 goto ehcifail", cmd)
                        for name in run_view.USB2_FILES:
                            self.assertIn(fr'\drivers\{name}" goto usb2fail', cmd)
                        self.assertLess(cmd.index("G USB2 poller=ok"), cmd.index("midiinst.exe stage"))
                        self.assertLess(cmd.index("E0 WANT quiet"), cmd.index("E0 WANT plug"))
                        self.assertLess(cmd.index("find rdcuvdu 420"), cmd.index("RDCUDEV.EXE show"))
                        self.assertIn(fr'RDCUDEV.EXE show "{run_view.CAMERA_ID}"', cmd)
                        self.assertNotIn("havedisk", cmd)
                    if system in run_view.OLD:
                        source, names, folder, cabinet, _ = run_view.SETUP_MEDIA[system]
                        self.assertIn(fr"%XC%:\{source}\*.*", cmd)
                        for name in names:
                            self.assertIn(fr"if not exist C:\VIDPKG\{source}\{name} goto stagefail", cmd)
                        self.assertIn(fr"%%d:\{folder}\{cabinet}", cmd)
                        self.assertLess(cmd.index("LOG-END install-pre"), cmd.index("WANT plug"))
                        self.assertLess(cmd.index("WANT plug"), cmd.index("LOG-BEGIN install-plug"))
                        self.assertLess(cmd.index("find rdcuvdu"), cmd.index("LOG-BEGIN install-post"))
                        self.assertLess(cmd.index("LOG-END install-post"), cmd.index('if "%CAMSTART%"'))
                        self.assertIn(r"setupx-post C:\WINDOWS\SETUPX.LOG", cmd)
                        self.assertIn("vidgd.exe ksprobe", cmd)
                    if system == "95":
                        self.assertNotIn("rdcuvdu", cmd)
                        self.assertNotIn("WANT plug", cmd)
                        self.assertNotIn("/test", cmd)
                    else:
                        self.assertEqual(cmd.count("E0 WANT plug " + camera), 1)
                        self.assertEqual(cmd.count(r"/test 0 30 C:\VIDPKG\SNAP.BMP C:\VIDPKG\VIEW.TXT"), 1)
                        self.assertLess(cmd.index("find rdcuvdu"), cmd.index("/list"))
                        self.assertLess(cmd.index(run_view.TEST_BEGIN), cmd.index("/test"))


if __name__ == "__main__":
    unittest.main()
