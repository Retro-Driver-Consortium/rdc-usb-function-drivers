# Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
"""Large UVC configurations and an optional UAC 1.0 function for the viewer rig."""

import argparse
import importlib.machinery
import importlib.util
from pathlib import Path
import struct
import sys
from types import SimpleNamespace

# The rig starts this script with Python's isolated mode.
if sys.flags.isolated:
    sys.path.insert(0, str(Path(__file__).resolve().parent))
from camsim_path import simulator_path


model = str(simulator_path(__file__))
loader = importlib.machinery.SourceFileLoader("candidate_uvcsim", model)
spec = importlib.util.spec_from_file_location(loader.name, model, loader=loader)
uvc = importlib.util.module_from_spec(spec)
spec.loader.exec_module(uvc)

AS_EP, AS_PACKET = 0x82, 32
yuy2_frame = uvc.yuy2_frame


def vendor_padding(length):
    if length < 0 or length == 1:
        raise ValueError("configuration total leaves no room for valid padding")
    body = bytearray()
    while length:
        size = min(length, 255)
        if length - size == 1:
            size -= 1
        body.extend(bytes((size, 0xff)) + bytes(size - 2))
        length -= size
    return body


# USB 2.0 section 9.6.5 and the IAD ECN define the standard descriptors.
# Audio Class 1.0 sections 4.3, 4.5 and 4.6 and Audio Data Formats 1.0
# section 2.2.5 define the UAC microphone and its Type I PCM alternate.
AUDIO_STUB = b"".join((
    bytes((8, 11, 2, 2, 1, 0, 0, 0)),                # IAD
    bytes((9, 4, 2, 0, 0, 1, 1, 0, 0)),              # AudioControl
    bytes((9, 0x24, 1, 0, 1, 30, 0, 1, 3)),         # AC header
    bytes((12, 0x24, 2, 1, 1, 2, 0, 1, 0, 0, 0, 0)),  # microphone terminal
    bytes((9, 0x24, 3, 2, 1, 1, 0, 1, 0)),         # USB streaming terminal
    bytes((9, 4, 3, 0, 0, 1, 2, 0, 0)),              # AudioStreaming alt 0
    bytes((9, 4, 3, 1, 1, 1, 2, 0, 0)),              # AudioStreaming alt 1
    bytes((7, 0x24, 1, 2, 1, 1, 0)),                # AS general, PCM
    bytes((11, 0x24, 2, 1, 1, 2, 16, 1, 0x80, 0x3e, 0)),  # mono, 16-bit, 16 kHz
    bytes((9, 5, AS_EP, 5, AS_PACKET, 0, 1, 0, 0)),  # isochronous IN
    bytes((7, 0x25, 1, 0, 0, 0, 0)),                # class-specific endpoint
))


class Camera(uvc.Camera):
    def __init__(self, *args, config_total=None, audio_stub=False, yuy2_only=False, **kwargs):
        if config_total is not None and not 9 <= config_total <= 65535:
            raise ValueError("configuration total must fit the USB wTotalLength field")
        self.config_total = config_total
        self.audio_stub = audio_stub
        self.yuy2_only = yuy2_only
        super().__init__(*args, **kwargs)

    def frames(self, speed, fps):
        if self.yuy2_only:
            self.kinds = {1: "yuy2"}
        return super().frames(speed, fps)

    def configuration(self, speed):
        config = bytearray(super().configuration(speed))
        audio = AUDIO_STUB if self.audio_stub else b""
        if self.config_total is not None:
            # A truncated configuration must miss the second association.
            config.extend(vendor_padding(self.config_total - len(config) - len(audio)))
        config.extend(audio)
        if audio:
            config[4] = 4
        struct.pack_into("<H", config, 2, len(config))
        return bytes(config)


class Model(uvc.Model):
    def reset_device(self):
        self.audio_alt = 0
        self.audio_start = None
        super().reset_device()

    def send(self, kind, ident=0, data=b""):
        # Extend the candidate's usb-redir interface_info and ep_info payloads.
        if self.config and self.cam.audio_stub:
            if kind == uvc.IFINFO:
                data = bytearray(data)
                struct.pack_into("<I", data, 0, 4)
                data[6:8], data[38:40], data[70:72] = b"\x02\x03", b"\x01\x01", b"\x01\x02"
            elif kind == uvc.EPINFO and self.audio_alt:
                data = bytearray(data)
                slot = 16 + (AS_EP & 15)
                data[slot], data[32 + slot], data[64 + slot] = 1, 1, 3
                if self.peer_caps & (1 << uvc.CAP_EP_MAX):
                    struct.pack_into("<H", data, 96 + 2 * slot, AS_PACKET)
        super().send(kind, ident, data)

    def log(self, event, **fields):
        if event == "connected":
            fields.update(config_total=len(self.cam.config[self.cam.speed]), audio_stub=self.cam.audio_stub)
        super().log(event, **fields)

    def request(self, request, rt, value, index, length, payload):
        if self.config and self.cam.audio_stub and index == 3:
            if (request, rt, value, length) == (10, 0x81, 0, 1):
                return uvc.OK, bytes((self.audio_alt,))
            if request == 11 and rt == 0x01 and value in (0, 1) and length == 0:
                self.set_audio_alt(value)
                return uvc.OK, b""
        return super().request(request, rt, value, index, length, payload)

    def set_audio_alt(self, alternate):
        self.audio_alt = alternate
        self.audio_start = None
        self.info()
        self.log("alternate", interface=3, alternate=alternate, capacity=AS_PACKET if alternate else 0)

    def handle(self, kind, ident, packet):
        if not self.connected or not self.cam.audio_stub:
            return super().handle(kind, ident, packet)
        if kind == uvc.SET_CONFIG and packet in (b"\0", b"\1"):
            self.audio_alt = 0
            self.audio_start = None
        if (kind in (uvc.SET_ALT, uvc.GET_ALT) and len(packet) == (2 if kind == uvc.SET_ALT else 1)
                and packet[0] in (2, 3)):
            interface = packet[0]
            current = self.audio_alt if interface == 3 else 0
            alternate = packet[1] if kind == uvc.SET_ALT else current
            status = uvc.OK if self.config and alternate <= (1 if interface == 3 else 0) else uvc.STALL
            if status == uvc.OK and kind == uvc.SET_ALT and interface == 3:
                self.set_audio_alt(alternate)
            self.send(uvc.ALT_STATUS, ident, bytes((status, interface, alternate if status == uvc.OK else current)))
            return
        if (kind in (uvc.START_ISO, uvc.STOP_ISO) and len(packet) == (3 if kind == uvc.START_ISO else 1)
                and packet[0] == AS_EP):
            self.handle_audio_iso(kind, ident, packet)
            return
        super().handle(kind, ident, packet)

    def handle_audio_iso(self, kind, ident, packet):
        start = kind == uvc.START_ISO
        packets, urbs = packet[1:] if start else (0, 0)
        status = uvc.OK
        if not start:
            self.audio_start = None
        elif self.config and self.audio_alt and packets and urbs:
            self.audio_start = self.now()
            self.audio_slot = 0
        else:
            status = uvc.STALL
        self.send(uvc.ISO_STATUS, ident, bytes((status, AS_EP)))
        self.log("iso_stream", start=start, endpoint=AS_EP, status=status,
                 packets_per_urb=packets, urbs=urbs)

    def pump(self, now=None):
        now = self.now() if now is None else now
        super().pump(now)
        if self.audio_start is None or now < self.audio_start:
            return
        rate = uvc.SLOTS[self.cam.speed]
        slot = int((now - self.audio_start) * rate) + 1
        first = max(self.audio_slot, slot - rate // 50)
        if first < slot:
            data = struct.pack("<BBH", AS_EP, uvc.OK, 0)
            self.connection.sendall(b"".join(self.header(uvc.ISO, len(data), n & 0xffffffff) + data
                                             for n in range(first, slot)))
            self.audio_slot = slot

    def run(self):
        # Use the candidate's single-connection loop with its streaming
        # poll interval also while audio is running by itself.
        selector = uvc.select

        def select(readable, writable, exceptional, timeout):
            return selector.select(readable, writable, exceptional,
                                   0.0005 if self.audio_start is not None else timeout)

        uvc.select = SimpleNamespace(select=select)
        try:
            super().run()
        finally:
            uvc.select = selector


def main():
    options = argparse.ArgumentParser(add_help=False, allow_abbrev=False, description=__doc__)
    options.add_argument("--config-total", type=int, help="pad the configuration to this byte count")
    options.add_argument("--audio-stub", action="store_true", help="include a UAC 1.0 microphone with empty packets")
    options.add_argument("--yuy2-only", action="store_true", help="advertise only the YUY2 video format")
    args, base_args = options.parse_known_args()
    if "--help" in base_args or "-h" in base_args:
        print(options.format_help())

    def camera(*positional):
        try:
            return Camera(*positional, **vars(args))
        except ValueError as exc:
            options.error(str(exc))

    uvc.Camera, uvc.Model = camera, Model
    sys.argv[1:] = base_args
    uvc.main()


if __name__ == "__main__":
    main()
