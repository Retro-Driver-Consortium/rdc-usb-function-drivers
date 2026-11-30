# Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
"""Host checks for the large simulated camera's configuration descriptors."""

import io
import hashlib
from pathlib import Path
import runpy
import shutil
import struct
import subprocess
import sys
import tempfile
from types import SimpleNamespace
import unittest

import camsim_big as sim
import run_view


UVC = sim.uvc
CANDIDATE = Path("candidate/usb-wdm-free/uvc98/uvcsim.py")


def parse(blob):
    offset = 0
    while offset < len(blob):
        size = blob[offset]
        if size < 2 or offset + size > len(blob):
            raise ValueError(f"invalid descriptor at {offset}, bLength={size}")
        yield offset, blob[offset:offset + size]
        offset += size


class Transport:
    def __init__(self):
        self.packets = []

    def sendall(self, packet):
        self.packets.append(packet)

    def messages(self):
        messages = []
        for packet in self.packets:
            kind, _, ident = struct.unpack_from("<III", packet)
            messages.append((kind, ident, packet[12:]))
        return messages


class ConfigDescriptors(unittest.TestCase):
    def test_candidate_path_for_repository_and_staged_rig(self):
        with tempfile.TemporaryDirectory() as work:
            root = Path(work).resolve()
            repository = root / "tests/guests/video" / run_view.BIG_MODEL.name
            staged = root / "distribution/rigs/video" / run_view.BIG_MODEL.name
            ancestor_candidate = root / CANDIDATE
            staged_candidate = staged.parent.parent / CANDIDATE
            for path, contents in ((ancestor_candidate, b"ancestor"), (staged_candidate, b"staged")):
                path.parent.mkdir(parents=True)
                path.write_bytes(contents)
            for wrapper, expected in ((repository, ancestor_candidate), (staged, staged_candidate)):
                with self.subTest(wrapper=wrapper):
                    self.assertEqual(sim.candidate_path(wrapper), expected)
                    self.assertEqual(run_view.simulator_files(wrapper), [wrapper, expected])

    def test_simulator_files_for_copied_wrapper(self):
        with tempfile.TemporaryDirectory() as work:
            root = Path(work).resolve()
            rig = root / "tests/guests/video"
            rig.mkdir(parents=True)
            wrapper = rig / run_view.BIG_MODEL.name
            shutil.copyfile(sim.__file__, wrapper)
            shutil.copyfile(Path(sim.__file__).with_name("camsim_path.py"), rig / "camsim_path.py")
            candidate = root / CANDIDATE
            candidate.parent.mkdir(parents=True)
            shutil.copyfile(UVC.__file__, candidate)
            loaded = runpy.run_path(str(wrapper))["uvc"]
            self.assertEqual(Path(loaded.__file__).resolve(), candidate)
            self.assertEqual(run_view.simulator_files(wrapper), [wrapper, candidate])
            isolated = subprocess.run([sys.executable, "-I", "-B", str(wrapper), "--help"],
                                      capture_output=True, text=True, timeout=15)
            self.assertEqual(isolated.returncode, 0, isolated.stderr)

    def test_totals_and_interface_associations(self):
        for yuy2_only in (False, True):
            baseline = sim.Camera(yuy2_only=yuy2_only)
            for total in (2453, 8192):
                for speed in ("high", "full"):
                    with self.subTest(yuy2_only=yuy2_only, total=total, speed=speed):
                        camera = sim.Camera(speed=speed, config_total=total, audio_stub=True,
                                            yuy2_only=yuy2_only)
                        blob = camera.config[speed]
                        self.assertEqual((len(blob), struct.unpack_from("<H", blob, 2)[0]), (total, total))
                        records = list(parse(blob))
                        self.assertEqual(records[0][1][:2], bytes((9, 2)))
                        iads = [(offset, d[2:7]) for offset, d in records if d[1] == 11]
                        self.assertEqual([tuple(iad) for _, iad in iads], [(0, 2, 14, 3, 0), (2, 2, 1, 0, 0)])
                        self.assertGreater(iads[1][0], 2048)
                        self.assertLess(iads[1][0], total)
                        interfaces = {d[2]: tuple(d[5:8]) for _, d in records if d[1] == 4 and d[3] == 0}
                        self.assertEqual(blob[4], len(interfaces))
                        self.assertEqual(interfaces, {0: (14, 1, 0), 1: (14, 2, 0), 2: (1, 1, 0), 3: (1, 2, 0)})
                        video = [d for offset, d in records if 0 < offset < iads[1][0] and d[1] != 0xff]
                        self.assertEqual(video, [d for _, d in parse(baseline.config[speed])][1:])
                        self.assertTrue(any(d[1] == 0xff for _, d in records))

    def test_g12_configuration_bytes(self):
        expected = {
            (False, 2453): ("bf80234ff55f4f64d89507cac53c9a3fe1e1f76fe27c26b8c86e7f292b15ccad",
                            "9d92c0d1ce050918eb08c0b7ae196c681362ea255ce1a79fcbb8e6ea649c9ec3"),
            (False, 8192): ("9d64368e5ba815a9db364b0bc12711cb3634c7c6304010ef923cb166768a7522",
                            "6a81a02f70deb7f6dc4f873e6f3e1dd578c721d8d4f600f09b37915dff9e9894"),
            (True, 2453): ("85ecfa9eca035ebcba12c13759fd4cc696343f2f8ef1dc9f70e7673bf52540bc",
                           "88bfcc8aa87aeacc7580a1037d3408f7b2d3fdc5cc1a8a02cb9cf86402db0af4"),
            (True, 8192): ("a12b41a8b9256666e59fe54fb9196dc6c68b773c464cd5b83a245ea6af7310e9",
                           "f788aaad91311528e3ed525c63e9ae8fa451c80d41e6592f877c991554c00ee6"),
        }
        for (raw, total), digests in expected.items():
            with self.subTest(yuy2_only=raw, total=total):
                camera = sim.Camera(h264="none", config_total=total, audio_stub=True, yuy2_only=raw)
                self.assertEqual(tuple(hashlib.sha256(camera.config[speed]).hexdigest()
                                       for speed in ("high", "full")), digests)

    def test_viewer_model_options(self):
        args = SimpleNamespace(config_total=2453, audio_stub=True, yuy2_only=True)
        self.assertEqual(run_view.model_options(args), ["--config-total", "2453", "--audio-stub", "--yuy2-only"])
        self.assertEqual(run_view.CANDIDATE_MODEL, Path(UVC.__file__).resolve())
        self.assertEqual(run_view.simulator_files(run_view.BIG_MODEL),
                         [run_view.BIG_MODEL, Path(UVC.__file__).resolve()])
        size, ids, config = run_view.probe_model(str(run_view.BIG_MODEL), 2453, True, True)
        self.assertEqual((size, ids, len(config)), (38400, b"\x6d\x04\x4c\x09", 2453))
        self.assertEqual(config[4], 4)

    def test_padding_and_audio_are_independent(self):
        camera = sim.Camera(config_total=2453)
        records = list(parse(camera.config["high"]))
        self.assertEqual(len(camera.config["high"]), 2453)
        self.assertEqual(records[0][1][4], 2)
        self.assertEqual(sum(d[1] == 11 for _, d in records), 1)
        baseline = UVC.Camera()
        self.assertFalse(any(d[1] == 0xff for _, d in parse(baseline.config["high"])))
        audio = sim.Camera(audio_stub=True)
        self.assertEqual(audio.config["high"][4], 4)
        for size in (2, 255, 256, 511):
            self.assertEqual(sum(len(d) for _, d in parse(sim.vendor_padding(size))), size)
        for total in (8, 65536, len(baseline.config["high"]) - 1):
            with self.subTest(total=total), self.assertRaises(ValueError):
                sim.Camera(config_total=total)
        with self.assertRaises(ValueError):
            sim.vendor_padding(1)

    def test_audio_function_is_class_valid(self):
        for total in (2453, 8192):
            for speed in ("high", "full"):
                with self.subTest(total=total, speed=speed):
                    camera = sim.Camera(speed=speed, config_total=total, audio_stub=True)
                    interfaces = {}
                    for _, desc in parse(camera.config[speed]):
                        if desc[1] == 4:
                            group = interfaces[desc[2], desc[3]] = [desc]
                        elif interfaces:
                            group.append(desc)

                    streaming = [number for (number, alt), (iface, *_) in interfaces.items()
                                 if alt == 0 and iface[5:7] == b"\x01\x02"]
                    self.assertEqual(streaming, [3])
                    for number in streaming:
                        alternates = [group for (iface, alt), group in interfaces.items()
                                      if iface == number and alt > 0]
                        self.assertTrue(alternates, f"AudioStreaming interface {number} has no operational alternate")
                        for iface, *body in alternates:
                            self.assertEqual(iface[4:7], b"\x01\x01\x02")
                            general = [d for d in body if d[1:3] == b"\x24\x01"]
                            self.assertEqual(general, [bytes((7, 0x24, 1, 2, 1, 1, 0))])
                            formats = [d for d in body if d[1:3] == b"\x24\x02"]
                            self.assertEqual(formats, [bytes((11, 0x24, 2, 1, 1, 2, 16, 1, 0x80, 0x3e, 0))])
                            endpoints = [d for d in body if d[1] == 5]
                            self.assertEqual(len(endpoints), 1)
                            self.assertEqual((endpoints[0][2], endpoints[0][3] & 3), (0x82, 1))
                            specific = body[body.index(endpoints[0]) + 1]
                            self.assertEqual(specific[1:4], b"\x25\x01\x00")

                    control = [d for d in interfaces[2, 0] if d[1] == 0x24]
                    self.assertEqual(control[0], bytes((9, 0x24, 1, 0, 1, 30, 0, 1, 3)))
                    self.assertEqual(sum(map(len, control)), struct.unpack_from("<H", control[0], 5)[0])
                    self.assertIn(b"\x24\x03\x02\x01\x01", [d[1:6] for d in control[1:]])

    def test_usb_redir_descriptor_reads_and_interface_info(self):
        for total in (2453, 8192):
            with self.subTest(total=total):
                camera = sim.Camera(config_total=total, audio_stub=True)
                transport = Transport()
                model = sim.Model(transport, io.StringIO(), camera)
                model.connected = True
                for length in (9, total):
                    model.control(1, struct.pack("<BBBBHHH", 0x80, 6, 0x80, 0, 0x0200, 0, length))
                    kind, ident, data = transport.messages()[-1]
                    self.assertEqual((kind, ident, data[3]), (UVC.CONTROL, 1, UVC.OK))
                    self.assertEqual(struct.unpack_from("<H", data, 8)[0], length)
                    self.assertEqual(data[10:], camera.config["high"][:length])
                status, other = model.request(6, 0x80, 0x0700, 0, total, b"")
                self.assertEqual((status, other), (UVC.OK, b"\x09\x07" + camera.config["full"][2:]))
                model.handle(UVC.SET_CONFIG, 2, b"\x01")
                info = next(data for kind, _, data in transport.messages() if kind == UVC.IFINFO)
                self.assertEqual(struct.unpack_from("<I", info)[0], 4)
                self.assertEqual(info[4:8], bytes((0, 1, 2, 3)))
                self.assertEqual(info[36:40], bytes((14, 14, 1, 1)))
                self.assertEqual(info[68:72], bytes((1, 2, 1, 2)))
                model.handle(UVC.GET_ALT, 3, b"\x02")
                self.assertEqual(transport.messages()[-1], (UVC.ALT_STATUS, 3, bytes((UVC.OK, 2, 0))))
                model.handle(UVC.SET_ALT, 4, b"\x02\x01")
                self.assertEqual(transport.messages()[-1], (UVC.ALT_STATUS, 4, bytes((UVC.STALL, 2, 0))))

    def test_audio_alternate_and_empty_iso_packets(self):
        ep = 0x82
        slot = 16 + (ep & 15)
        for speed in ("high", "full"):
            with self.subTest(speed=speed):
                camera = sim.Camera(speed=speed, config_total=2453, audio_stub=True)
                transport = Transport()
                model = sim.Model(transport, io.StringIO(), camera, now=lambda: 0)
                model.connected = True
                model.peer_caps = 1 << UVC.CAP_EP_MAX
                model.handle(UVC.SET_CONFIG, 1, b"\x01")
                start = bytes((ep, 1, 1))
                model.handle(UVC.START_ISO, 2, start)
                self.assertEqual(transport.messages()[-1], (UVC.ISO_STATUS, 2, bytes((UVC.STALL, ep))))
                model.handle(UVC.SET_ALT, 3, b"\x03\x01")
                self.assertEqual(transport.messages()[-1], (UVC.ALT_STATUS, 3, bytes((UVC.OK, 3, 1))))
                data = [d for kind, _, d in transport.messages() if kind == UVC.EPINFO][-1]
                self.assertEqual((data[slot], data[32 + slot], data[64 + slot]), (1, 1, 3))
                self.assertEqual(struct.unpack_from("<H", data, 96 + 2 * slot)[0], 32)
                model.handle(UVC.GET_ALT, 4, b"\x03")
                self.assertEqual(transport.messages()[-1], (UVC.ALT_STATUS, 4, bytes((UVC.OK, 3, 1))))
                model.handle(UVC.SET_ALT, 5, b"\x03\x02")
                self.assertEqual(transport.messages()[-1], (UVC.ALT_STATUS, 5, bytes((UVC.STALL, 3, 1))))
                model.handle(UVC.START_ISO, 6, start)
                self.assertEqual(transport.messages()[-1], (UVC.ISO_STATUS, 6, bytes((UVC.OK, ep))))
                model.pump(0)
                model.pump(1 / UVC.SLOTS[speed])
                audio = [packet for packet in transport.packets if packet[0] == UVC.ISO]
                self.assertEqual(audio, [struct.pack("<IIIBBH", UVC.ISO, 4, n, ep, UVC.OK, 0) for n in range(2)])
                self.assertEqual(model.totals["packets"], 0)
                model.handle(UVC.STOP_ISO, 7, bytes((ep,)))
                self.assertEqual(transport.messages()[-1], (UVC.ISO_STATUS, 7, bytes((UVC.OK, ep))))
                model.pump(0.01)
                self.assertEqual(sum(p[0] == UVC.ISO for p in transport.packets), 2)
                self.assertEqual(model.request(11, 0x01, 0, 3, 0, b""), (UVC.OK, b""))
                self.assertEqual(model.request(10, 0x81, 0, 3, 1, b""), (UVC.OK, b"\x00"))
                data = [d for kind, _, d in transport.messages() if kind == UVC.EPINFO][-1]
                self.assertEqual(data[slot], 255)
                self.assertEqual(model.request(11, 0x01, 1, 3, 0, b""), (UVC.OK, b""))
                model.handle(UVC.START_ISO, 8, start)
                model.handle(UVC.SET_CONFIG, 9, b"\x01")
                model.pump(0.02)
                self.assertEqual(sum(p[0] == UVC.ISO for p in transport.packets), 2)
                self.assertEqual(model.request(10, 0x81, 0, 3, 1, b""), (UVC.OK, b"\x00"))


if __name__ == "__main__":
    unittest.main()
