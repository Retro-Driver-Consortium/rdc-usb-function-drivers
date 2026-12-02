"""A simulated bidirectional USB printer on the existing redirect framing.

SPDX-License-Identifier: GPL-2.0-or-later
Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
Printer class sections 3 and 4: interface 07/01/02, bulk OUT and IN,
GET_DEVICE_ID, GET_PORT_STATUS and SOFT_RESET. Bulk IN echoes OUT only
for this model's data-integrity check; it is no printer language engine.
"""
import argparse
import io
from pathlib import Path
import socket
import struct
import sys

ROOT = Path(__file__).resolve().parents[3]
sys.dont_write_bytecode = True
sys.path.insert(0, str(ROOT / 'scripts' / 'arrival'))
from candidate_history import simulator_file

sys.path.insert(0, str(simulator_file('candidate/usb-wdm-free/usbcom/acmemu.py').parent))
import acmemu

ID_TEXT = b'MFG:RDC;MDL:SIMULATED;CMD:RAW;DES:SIMULATED printer;'
DEVICE_ID = struct.pack('>H', len(ID_TEXT) + 2) + ID_TEXT

class Printer(acmemu.Model):
    def __init__(self, connection, trace):
        super().__init__(connection, trace)
        self.interfaces = 1
        self.fns[0].comm = self.fns[0].data = 0
        self.fns[0].intr = 0
        self.device = struct.pack('<BBHBBBBHHHBBBB', 18, 1, 0x200, 0, 0, 0, 64,
                                  0x1209, 1, 0x100, 1, 2, 3, 1)
        self.config_desc = bytes([9, 2, 32, 0, 1, 1, 0, 0x80, 50,
                                  9, 4, 0, 0, 2, 7, 1, 2, 0,
                                  7, 5, 2, 2, 64, 0, 0,
                                  7, 5, 0x81, 2, 64, 0, 0])
        acmemu.PROFILES['uno'] = (0x1209, 1)
        acmemu.STRINGS[2] = acmemu.string('SIMULATED printer')
        acmemu.STRINGS[3] = acmemu.string('1')

    def info(self):
        types = bytearray([255] * 32)
        packets = [0] * 32
        for ep, kind in ((0, 0), (16, 0), (2, 2), (17, 2)):
            types[ep], packets[ep] = kind, 64
        data = bytes(types + bytearray(64))
        if self.peer_caps & (1 << 4):
            data += struct.pack('<32H', *packets)
        self.send(5, data=data)
        classes, subs, protos = bytearray(32), bytearray(32), bytearray(32)
        classes[0], subs[0], protos[0] = 7, 1, 2
        self.send(4, data=struct.pack('<I', 1) + bytearray(32) + classes + subs + protos)

    def control(self, ident, packet):
        ep, request, typ, _, value, index, length = struct.unpack('<BBBBHHH', packet[:10])
        if typ & 0x60 != 0x20:
            return super().control(ident, packet)
        result, status = b'', 4
        if self.config == 1 and index == 0 and value == 0:
            if typ == 0xa1 and request == 0:
                result, status = DEVICE_ID[:length], 0
            elif typ == 0xa1 and request == 1 and length == 1:
                result, status = b'\x18', 0
            elif typ in (0x21, 0x23) and request == 2 and length == 0:
                status = 0
        self.send(100, ident, struct.pack('<BBBBHHH', ep, request, typ, status,
                                          value, index, len(result)) + result)
        self.log('printer_control', request=request, request_type=typ,
                 status=status, actual=len(result))

class Capture:
    def __init__(self): self.data = bytearray()
    def sendall(self, data): self.data.extend(data)

def selftest():
    peer = Capture()
    model = Printer(peer, io.StringIO())
    assert len(model.config_desc) == 32 and model.config_desc[14:17] == bytes([7, 1, 2])
    model.config = 1
    for request, typ, length, expected in ((0, 0xa1, 1025, DEVICE_ID),
                                           (1, 0xa1, 1, b'\x18'), (2, 0x21, 0, b'')):
        peer.data.clear()
        model.control(1, struct.pack('<BBBBHHH', 0x80 if typ & 128 else 0,
                                     request, typ, 0, 0, 0, length))
        assert peer.data[15] == 0 and peer.data[22:] == expected
    peer.data.clear()
    model.control(2, struct.pack('<BBBBHHH', 128, 1, 0xa1, 0, 0, 1, 1))
    assert peer.data[15] == 4
    print('printer model: descriptor and class request checks passed')

if __name__ == '__main__':
    ap = argparse.ArgumentParser()
    ap.add_argument('--port', type=int)
    ap.add_argument('--log', type=Path)
    ap.add_argument('--part')
    ap.add_argument('--self-test', action='store_true')
    args = ap.parse_args()
    if args.self_test:
        selftest()
    else:
        with socket.socket() as server, args.log.open('x') as trace:
            server.bind(('127.0.0.1', args.port))
            server.listen(1)
            print('printer listening', flush=True)
            conn, _ = server.accept()
            with conn:
                try: Printer(conn, trace).run()
                except (EOFError, ConnectionResetError, BrokenPipeError): pass
