#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
"""The MIDI rig's device: a USB MIDI 1.0 loopback, exported to QEMU over
localhost usbredir.

  mididev.py --port N --log FILE [--speed full|high] [--shape lone|umtab|combo|ump]

Four shapes (--shape; record 0050, section 20 for combo and ump). "lone", the default: the one-cable MS-interface
shape of USB MIDI 1.0 (Appendix B) that usb-wdm-free's umtest.c carries as
its fixture and its midiemu.py calls the "lone" profile: one interface,
class 01, subclass 03, protocol 00; one bulk OUT and one bulk IN endpoint,
each with one cable. "umtab": a real class-compliant device's shape, the
captured set umtab's own bytes (tests/host/captured/umtab-device.hex and
umtab-config0.hex, a Roland UM-ONE mk2's descriptors as a request read
them; design record 0020, sections 5.1 and 9.4): vendor and product
0582:0168, an audio control interface 0 before the MIDIStreaming interface
1, bulk OUT 0x02 and IN 0x81, one cable each way, full speed only. Windows'
composite parent makes one function of the two interfaces, named by the
audio control interface (USB\\VID_0582&PID_0168&MI_00), as it does for the
real device; the strings are the rig's own, the set holding no string's
text. In the legacy shapes every bulk OUT is echoed on the bulk IN, so a note
written comes back, and a SysEx is reassembled by the driver from its
event packets. Combo adds the PCM AudioStreaming interface before MIDI
(record 0050 section 20); ump adds alternate 1, USB MIDI 2.0, with GTBs
and UMP endpoint/function block discovery. UMP stream requests receive
notifications; data messages echo, and SysEx7 supplies boundary bytes.

One addition is the STOP reading: when the decoded MIDI bytes of a bulk
OUT's event packets carry the rig's marker SysEx (F0 7D 52 44), or any OUT
comes after it, the model answers none of them and keeps the request
pending, as a device that has stopped taking transfers does. The scan is
over MIDI bytes, because each 4-byte USB MIDI event packet has a CIN byte
before its three MIDI bytes (section 4, table 4-1). A cancellation from
QEMU (the request the guest's driver aborted) is answered with usbredir
status 1, which lets the driver's abort complete. The trace records "held_out" and
"held_cancelled"; a cancelled IN request is "cancelled", and a closed
connection "disconnected".

The power leg's boundary: an OUT whose decoded MIDI bytes carry the power
SysEx (F0 7D 52 50), with the transfers before it that began it (whose
echo waits while their bytes end in a beginning of it), is answered,
neither echoed nor held, and logged as "power_mark", so that the trace itself orders the guest's boundary against
the requests the device holds and their cancellations, whenever the host
reads the guest's line.

The usbredir framing follows candidate/usb-wdm-free/usbcom/acmemu.py in
this repository (same licence and author); no line of usb-wdm-free's
midiemu.py was read for this file.
"""

import argparse
import collections
import hashlib
import json
import os
import socket
import struct
import sys
import time

# usbredir capabilities (SPICE's usb-redirection-protocol.txt v0.9):
# 64-bit packet ids and 32-bit bulk lengths are needed by QEMU on an xHCI
# port; a capability is used when both sides announce it.
CAP_64BIT_IDS = 1 << 5
CAP_32BIT_BULK = 1 << 6
CAPS = (1 << 1) | (1 << 4) | CAP_64BIT_IDS | CAP_32BIT_BULK

MARKER = b"\xf0\x7d\x52\x44"      # SysEx, non-commercial id 7D, "RDCM"
POWER = b"\xf0\x7d\x52\x50"       # the power leg's boundary, "RDCP"
STOPMARK = b"\xf0\x7d\x52\x53"    # after the STOP's close, "RDCS"
# a boundary SysEx the model answers, neither echoes nor holds, and logs
BOUNDARIES = ((POWER, "power_mark"), (STOPMARK, "stop_mark"))
# USB MIDI 1.0 section 4, table 4-1: how many MIDI bytes follow the code
# index nibble (CIN) in each 4-byte event packet. CIN 0 and 1 are reserved.
CIN_BYTES = (0, 0, 2, 3, 3, 1, 2, 3, 3, 3, 3, 3, 2, 2, 3, 1)
VID, PID = 0x1209, 0x0001         # a pid.codes test id, not a product's
OUT_EP, IN_EP = 0x01, 0x82
MAX_PACKET = 64
QUEUE_LIMIT = 1 << 20


def device_descriptor():
    """USB 2.0 chapter 9 device descriptor, full speed, one configuration."""
    return struct.pack("<BBHBBBBHHHBBBB", 18, 1, 0x0110, 0, 0, 0, MAX_PACKET,
                       VID, PID, 0x0100, 1, 2, 0, 1)


def config_descriptor():
    """The configuration: one MIDIStreaming interface, alt 0, one cable
    each way, and the class-specific descriptors that name them (USB MIDI
    1.0, tables 6-2, 6-4, 6-5 and 6-7)."""
    body = bytes([
        9, 4, 0, 0, 2, 1, 3, 0, 0,              # interface 0, alt 0, 2 EPs
        7, 0x24, 1, 0x00, 0x01, 37, 0,          # MS header, bcdMSC 1.00, 37 bytes
        6, 0x24, 2, 1, 1, 0,                    # MIDI IN jack 1, embedded
        6, 0x24, 2, 2, 2, 0,                    # MIDI IN jack 2, external
        9, 0x24, 3, 1, 3, 1, 2, 1, 0,           # MIDI OUT jack 3, embedded, from 1/2
        9, 0x24, 3, 2, 4, 1, 1, 1, 0,           # MIDI OUT jack 4, external, from 1/1
        7, 5, OUT_EP, 2, MAX_PACKET, 0, 0,      # bulk OUT
        5, 0x25, 1, 1, 1,                       # one embedded jack: 1
        7, 5, IN_EP, 2, MAX_PACKET, 0, 0,       # bulk IN
        5, 0x25, 1, 1, 3,                       # one embedded jack: 3
    ])
    total = 9 + len(body)
    return struct.pack("<BBHBBBB", 9, 2, total, 1, 1, 0, 0x80) + bytes([50]) + body



def combo_descriptor():
    """USB Audio 1.0 4.3.2/4.5/4.6: AC collection, PCM AS, then MS.
    Playback is a fixed 48 kHz stereo 16-bit synchronous sink, 192 B/ms.
    This MIDI rig declares the audio path; it does not read audio samples.
    """
    ac = bytes([
        9, 4, 0, 0, 0, 1, 1, 0, 0,
        10, 0x24, 1, 0, 1, 31, 0, 2, 1, 2,
        12, 0x24, 2, 1, 1, 1, 0, 2, 3, 0, 0, 0,  # USB input terminal 1
        9, 0x24, 3, 2, 1, 3, 0, 1, 0,              # speaker output terminal 2
        9, 4, 1, 0, 0, 1, 2, 0, 0,
        9, 4, 1, 1, 1, 1, 2, 0, 0,
        7, 0x24, 1, 1, 1, 1, 0,                    # terminal 1, PCM
        11, 0x24, 2, 1, 2, 2, 16, 1, 0x80, 0xbb, 0,
        9, 5, 3, 0x0d, 192, 0, 1, 0, 0,            # synchronous iso OUT
        7, 0x25, 1, 0, 0, 0, 0,                    # no sampling-rate control
    ])
    ms = bytearray(config_descriptor()[9:])
    ms[2] = 2
    body = ac + ms
    return struct.pack("<BBHBBBBB", 9, 2, 9 + len(body), 3, 1, 0, 0x80, 50) + body


def ump_descriptor():
    """USB MIDI 2.0 5.2/5.3: alt 0 legacy, alt 1 UMP, GTB id 1."""
    body = config_descriptor()[9:] + bytes([
        9, 4, 0, 1, 2, 1, 3, 0, 0,
        7, 0x24, 1, 0, 2, 7, 0,
        7, 5, OUT_EP, 2, 64, 0, 0,
        5, 0x25, 2, 1, 1,
        7, 5, IN_EP, 2, 64, 0, 0,
        5, 0x25, 2, 1, 1,
    ])
    return struct.pack("<BBHBBBBB", 9, 2, 9 + len(body), 1, 1, 0, 0x80, 50) + body


# USB MIDI 2.0 5.4, tables 5-5/5-6: one bidirectional group, MIDI 2.0,
# unspecified bandwidth; descriptor index is the alternate (section 6).
GTBS = bytes([5, 0x26, 1, 18, 0, 13, 0x26, 2, 1, 0, 0, 1, 0, 0x11, 0, 0, 0, 0])
UMP_WORDS = (1, 1, 1, 2, 2, 4, 1, 1, 2, 2, 2, 3, 3, 4, 4, 4)

CAPTURED = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "host", "captured")


def captured(name):
    """The bytes of a captured descriptor file: lower-case hex, 16 to a
    line (tests/host/captured/README.md)."""
    with open(os.path.join(CAPTURED, name), encoding="ascii") as f:
        return bytes(int(x, 16) for x in f.read().split())


class Shape:
    """What the model presents: its descriptors, its ids, its endpoints and
    the interfaces QEMU is told about, as (number, class, subclass,
    protocol)."""

    def __init__(self, name, device, config, out_ep, in_ep, interfaces, ms, high, strings):
        self.name, self.device, self.config = name, device, config
        self.out_ep, self.in_ep, self.interfaces, self.ms = out_ep, in_ep, interfaces, ms
        self.high = high
        self.strings = strings
        self.vid, self.pid, self.release = struct.unpack("<HHH", device[8:14])


def shape(name):
    if name == "lone":
        return Shape("lone", device_descriptor(), config_descriptor(), OUT_EP, IN_EP,
                     [(0, 1, 3, 0)], 0, True, STRINGS)
    if name == "umtab":
        return Shape("umtab", captured("umtab-device.hex"), captured("umtab-config0.hex"),
                     0x02, 0x81, [(0, 1, 1, 0), (1, 1, 3, 0)], 1, False, UMTAB_STRINGS)
    if name == "combo":
        return Shape(name, device_descriptor(), combo_descriptor(), OUT_EP, IN_EP,
                     [(0, 1, 1, 0), (1, 1, 2, 0), (2, 1, 3, 0)], 2, False, STRINGS)
    if name == "ump":
        return Shape(name, device_descriptor(), ump_descriptor(), OUT_EP, IN_EP,
                     [(0, 1, 3, 0)], 0, False, STRINGS)
    raise ValueError("no shape " + name)


def string(text):
    data = text.encode("utf-16le")
    return bytes((len(data) + 2, 3)) + data


STRINGS = {
    0: b"\x04\x03\x09\x04",
    1: string("RDC test rig"),
    2: string("USB MIDI loopback (simulated)"),
}


# The umtab shape's strings: the device descriptor names iManufacturer 1
# and iProduct 2; the captured set holds no string's text, so the rig's own.
UMTAB_STRINGS = {
    0: b"\x04\x03\x09\x04",
    1: string("RDC test rig"),
    2: string("USB MIDI, captured umtab descriptors (simulated)"),
}


def qualifier(d=None):
    d = d or device_descriptor()
    return bytes([10, 6, 0x00, 0x02, d[4], d[5], d[6], MAX_PACKET, 1, 0])


class Model:
    """One usbredir connection to QEMU, as the MIDI device."""

    def __init__(self, connection, trace, speed="full", caps=CAPS, shape_name="lone"):
        self.connection, self.trace = connection, trace
        self.shape = shape(shape_name)
        if speed == "high" and not self.shape.high:
            raise ValueError("the %s shape is full speed only" % shape_name)
        self.out_ep, self.in_ep = self.shape.out_ep, self.shape.in_ep
        self.speed = speed
        self.high = speed == "high"
        self.bulk_max = 512 if self.high else MAX_PACKET
        self.caps = caps
        self.peer_caps = 0
        self.config = 0
        self.alt = 0
        self.alts = {i[0]: 0 for i in self.shape.interfaces}
        self.ump_tail = b""
        self.frames = collections.deque()          # echo data for bulk IN
        self.pending = collections.OrderedDict()   # IN requests, in order
        self.held = collections.OrderedDict()      # OUT requests held
        self.holding = False
        self.tail = b""                            # an event packet split by transfers
        self.scan = b""                            # decoded MIDI bytes, for the marker
        self.defer = []                            # echo data that may begin the power SysEx

    # ------------------------------------------------------------ framing

    @property
    def ids64(self):
        return bool(self.peer_caps & self.caps & CAP_64BIT_IDS)

    @property
    def len32(self):
        return bool(self.peer_caps & self.caps & CAP_32BIT_BULK)

    def log(self, event, **fields):
        row = dict(time=time.time(), event=event)
        row.update(fields)
        self.trace.write(json.dumps(row) + "\n")
        self.trace.flush()

    def send(self, kind, ident=0, data=b""):
        header = "<IIQ" if self.ids64 else "<III"
        self.connection.sendall(struct.pack(header, kind, len(data), ident) + data)

    def exact(self, length):
        data = bytearray()
        while len(data) < length:
            chunk = self.connection.recv(length - len(data))
            if not chunk:
                raise EOFError
            data.extend(chunk)
        return bytes(data)

    def bulk_header(self, endpoint, status, length, stream=0):
        header = struct.pack("<BBHI", endpoint, status, length & 0xFFFF, stream)
        return header + struct.pack("<H", length >> 16) if self.len32 else header

    # ------------------------------------------------------------ replies

    def info(self):
        """The endpoints and interfaces QEMU is told about (usbredir
        messages 5 and 4)."""
        types, intervals, interfaces = bytearray([255] * 32), bytearray(32), bytearray(32)
        packets = [0] * 32
        ms = self.shape.ms
        rows = [(0, 0, 0, 0, MAX_PACKET), (16, 0, 0, 0, MAX_PACKET),
                (self.out_ep & 15, 2, 0, ms, self.bulk_max),
                (16 + (self.in_ep & 15), 2, 0, ms, self.bulk_max)]
        if self.shape.name == "combo" and self.alts[1] == 1:
            rows.append((3, 1, 1, 1, 192))
        for index, kind, interval, interface, packet in rows:
            types[index], intervals[index], interfaces[index], packets[index] = \
                kind, interval, interface, packet
        data = bytes(types + intervals + interfaces)
        if self.peer_caps & (1 << 4):
            data += struct.pack("<32H", *packets)
        self.send(5, data=data)
        numbers, classes, subclasses, protocols = \
            bytearray(32), bytearray(32), bytearray(32), bytearray(32)
        for i, (number, cls, sub, prot) in enumerate(self.shape.interfaces):
            numbers[i], classes[i], subclasses[i], protocols[i] = number, cls, sub, prot
        self.send(4, data=struct.pack("<I", len(self.shape.interfaces)) +
                  numbers + classes + subclasses + protocols)

    def reply(self, ident, endpoint, status, data=b""):
        self.send(101, ident, self.bulk_header(endpoint, status, len(data)) + data)

    def drain(self):
        """Complete pending IN requests in order, as far as echo data goes."""
        while self.pending:
            ident = next(iter(self.pending))
            endpoint, length = self.pending[ident]
            if length == 0:
                del self.pending[ident]
                self.reply(ident, endpoint, 0)
                continue
            if not self.frames:
                break
            frame = self.frames[0]
            data = frame[:length]
            if len(frame) > len(data):
                self.frames[0] = frame[len(data):]
            else:
                self.frames.popleft()
                if data and len(data) % self.bulk_max == 0:
                    self.frames.appendleft(b"")     # the terminating short packet
            del self.pending[ident]
            self.reply(ident, endpoint, 0, data)
            self.log("bulk_in", ident=ident, requested=length, length=len(data),
                     sha256=hashlib.sha256(data).hexdigest())

    def release(self, reason):
        for ident, endpoint in list(self.held.items()):
            self.held.pop(ident)
            self.reply(ident, endpoint, 1)
            self.log("held_cancelled", ident=ident, endpoint=endpoint, reason=reason)
        self.holding = False
        self.tail = b""
        self.scan = b""

    def cancel(self, ident):
        if ident in self.held:
            endpoint = self.held.pop(ident)
            self.reply(ident, endpoint, 1)
            self.log("held_cancelled", ident=ident, endpoint=endpoint, reason="cancel")
            # The driver's STOP aborted the transfer; the device takes
            # transfers again from the next write (the marker is one
            # reading, not a device state that lasts a whole run).
            self.holding = False
            return True
        if ident in self.pending:
            endpoint, _ = self.pending.pop(ident)
            self.reply(ident, endpoint, 1)
            self.log("cancelled", ident=ident, endpoint=endpoint)
            return True
        self.log("cancel_late", ident=ident)
        return False

    # ------------------------------------------------------------ control

    def descriptor(self, value):
        dtype, number = value >> 8, value & 255
        if dtype == 1 and number == 0:
            return self.shape.device
        if dtype == 2 and number == 0:
            return self.shape.config
        if dtype == 3:
            return self.shape.strings.get(number)
        if dtype == 6 and number == 0 and self.high:
            return qualifier(self.shape.device)
        return None

    def control(self, ident, packet):
        if len(packet) < 10:
            raise ValueError("short control header")
        endpoint, request, reqtype, _, value, index, length = \
            struct.unpack("<BBBBHHH", packet[:10])
        payload, result, status = packet[10:], b"", 0
        if not reqtype & 0x80 and len(payload) != length:
            raise ValueError("control OUT length mismatch")
        if reqtype & 0x60 == 0:                        # standard requests
            if (request == 6 and reqtype == 0x81 and value == 0x2601
                    and index == self.shape.ms and self.shape.name == "ump"):
                result = GTBS
            elif request == 6 and reqtype == 0x80:       # GET_DESCRIPTOR
                result = self.descriptor(value)
                if result is None:
                    result, status = b"", 4
            elif request == 0 and reqtype == 0x80:     # GET_STATUS
                result = b"\x00\x00"
            elif request in (1, 3):                    # CLEAR/SET_FEATURE
                if (reqtype & 31) not in (0, 2):
                    status = 4
            elif request == 5:                         # SET_ADDRESS
                pass
            elif request == 8 and reqtype == 0x80:     # GET_CONFIGURATION
                result = bytes((self.config,))
            elif request == 9 and reqtype == 0x00:     # SET_CONFIGURATION
                if value not in (0, 1):
                    status = 4
                else:
                    self.config = value
                    self.reset_alts()
                    self.frames.clear()
                    self.pending.clear()
                    self.release("configuration")
                    if self.config == 1:
                        self.info()
            elif request == 10 and reqtype == 0x81:    # GET_INTERFACE
                result = bytes((self.alts.get(index, 0),))
                if not self.interface_known(index):
                    status = 4
            elif request == 11 and reqtype == 0x01:    # SET_INTERFACE
                if self.select_alt(index, value):
                    self.info()
                else:
                    status = 4
            else:
                status = 4
        else:
            status = 4
        result = result[:length]
        actual = len(result) if reqtype & 0x80 else (0 if status else length)
        header = struct.pack("<BBBBHHH", endpoint, request, reqtype, status,
                             value, index, actual)
        self.send(100, ident, header + result)
        self.log("control", request=request, request_type=reqtype, value=value,
                 index=index, requested=length, actual=actual, status=status)

    def interface_known(self, number):
        return any(i[0] == number for i in self.shape.interfaces)

    def select_alt(self, interface, alt):
        if not self.interface_known(interface) or alt not in (0, 1):
            return False
        if alt == 1 and not ((self.shape.name == "ump" and interface == self.shape.ms)
                             or (self.shape.name == "combo" and interface == 1)):
            return False
        self.alts[interface] = alt
        if interface == self.shape.ms:
            self.alt = alt
            self.ump_tail = b""
            self.tail = self.scan = b""
            self.frames.clear()
            self.defer = []
        self.log("alternate", interface=interface, alternate=alt)
        return True

    def reset_alts(self):
        self.alt = 0
        self.alts = {i[0]: 0 for i in self.shape.interfaces}
        self.ump_tail = b""

    def ump_decode(self, data):
        """USB MIDI 2.0 3.2.2 little-endian words; M2-104-UM 7.1.
        Stream requests are answered, not echoed. Other complete messages
        loop back unchanged. Carry messages split by usbredir transfers.
        """
        self.ump_tail += data
        echo, midi = bytearray(), bytearray()
        while len(self.ump_tail) >= 4:
            first = struct.unpack("<I", self.ump_tail[:4])[0]
            kind = first >> 28
            size = 4 * UMP_WORDS[kind]
            if len(self.ump_tail) < size:
                break
            raw, self.ump_tail = self.ump_tail[:size], self.ump_tail[size:]
            words = struct.unpack("<%dI" % (size // 4), raw)
            if kind == 15:
                self.ump_stream(words)
                continue
            echo += raw
            if kind == 3:                            # SysEx7 (M2-104-UM section 7.7)
                state, count = (first >> 20) & 15, (first >> 16) & 15
                if state > 3 or count > 6:
                    continue
                payload = first.to_bytes(4, "big")[2:] + words[1].to_bytes(4, "big")
                if state in (0, 1):
                    midi.append(0xf0)
                midi += payload[:count]
                if state in (0, 3):
                    midi.append(0xf7)
        return bytes(echo), bytes(midi)

    def ump_stream(self, words):
        status = (words[0] >> 16) & 0x3ff
        replies = []
        def stream(first, second=0, third=0, fourth=0):
            replies.append(struct.pack("<4I", first, second, third, fourth))
        if status == 0:                              # Endpoint Discovery
            filters = words[1] & 31
            if filters & 1:
                stream(0xf0010101, 0x81000200)         # static FB0, MIDI 2 only
            if filters & 2:
                stream(0xf0020000)                   # unspecified identity
            if filters & 4:
                stream(0xf0035269, 0x67202852, 0x44432900)
            if filters & 8:
                stream(0xf0040000, 0x52494731)         # product instance RIG1
            if filters & 16:
                stream(0xf0060200)                   # protocol 2, no JR
            self.log("ump_endpoint_discovery", filters=filters)
        elif status == 5:                            # Stream Configuration Request
            stream(0xf0060200)                       # MIDI 2 only, no JR
            self.log("ump_configuration", protocol=2)
        elif status == 0x10:                         # Function Block Discovery
            block, filters = (words[0] >> 8) & 255, words[0] & 255
            if block in (0, 255):
                if filters & 1:
                    stream(0xf0118003, 0x00010000)    # active bidirectional group 0
                if filters & 2:
                    stream(0xf0120052, 0x69672028, 0x52444329)  # Rig (RDC)
            self.log("ump_function_discovery", block=block, filters=filters)
        self.frames.extend(replies)

    # ------------------------------------------------------------ bulk

    def decode(self, data):
        """The MIDI bytes of a bulk OUT's USB MIDI event packets, with a
        packet split across transfers carried to the next one. The marker
        is looked for here, not in the payload: a CIN byte sits before
        every three MIDI bytes, so F0 7D 52 44 is 04 F0 7D 52 04 44."""
        self.tail += data
        out = bytearray()
        at = 0
        while at + 4 <= len(self.tail):
            count = CIN_BYTES[self.tail[at] & 15]
            out += self.tail[at + 1:at + 1 + count]
            at += 4
        self.tail = self.tail[at:]
        return bytes(out)

    def bulk_out(self, ident, endpoint, data, stream):
        if stream or self.config != 1:
            self.reply(ident, endpoint, 4)
            return
        if self.shape.name == "ump" and self.alt == 1:
            data, decoded = self.ump_decode(data)
        else:
            decoded = self.decode(data)
        seen = self.scan + decoded
        for mark, event in BOUNDARIES:
            if not self.holding and mark in seen:
                # a boundary SysEx, in this transfer or begun in the ones
                # deferred before it: none of it is echoed
                self.scan = b""
                self.defer = []
                self.reply(ident, endpoint, 0)
                self.log(event, ident=ident, endpoint=endpoint, length=len(data))
                return
        marker = MARKER in seen
        if self.holding or marker:
            self.frames.extend(self.defer)
            self.defer = []
            self.holding = True
            self.held[ident] = endpoint
            self.tail = b""
            self.scan = b""
            self.log("held_out", ident=ident, endpoint=endpoint, length=len(data),
                     marker=marker)
            return
        self.scan = seen[-(len(MARKER) - 1):]
        if len(self.frames) + len(self.defer) >= 1024 or \
                sum(len(f) for f in list(self.frames) + self.defer) + len(data) > QUEUE_LIMIT:
            raise ValueError("echo queue exceeds test bound")
        if data:
            self.defer.append(data)
        if not any(seen.endswith(mark[:k]) for mark, _ in BOUNDARIES for k in range(1, len(mark))):
            # what the transfers so far carry cannot begin the power SysEx:
            # echoed, in order; otherwise kept until the next transfer says
            self.frames.extend(self.defer)
            self.defer = []
        self.reply(ident, endpoint, 0)
        self.log("bulk_out", ident=ident, endpoint=endpoint, length=len(data))
        self.drain()

    def bulk_in(self, ident, endpoint, length, stream, payload):
        if stream or self.config != 1 or payload or ident in self.pending \
                or len(self.pending) >= 1024:
            self.reply(ident, endpoint, 4, b"")
            return
        self.log("bulk_in_request", ident=ident, length=length, pending=len(self.pending) + 1)
        self.pending[ident] = (endpoint, length)
        self.drain()

    def handle(self, kind, ident, packet):
        if kind == 3:                                  # reset, no reply
            self.release("reset")
            for pending in list(self.pending):
                self.cancel(pending)
            self.config = 0
            self.alt = 0
            self.frames.clear()
            self.defer = []
            self.reset_alts()
            self.log("reset")
        elif kind in (6, 7):                           # set/get configuration
            if kind == 6:
                if len(packet) != 1 or packet[0] not in (0, 1):
                    self.send(8, ident, b"\x04\x00")
                    return
                self.config = packet[0]
                self.reset_alts()
                self.frames.clear()
                self.defer = []
                self.pending.clear()
                self.release("configuration")
                if self.config == 1:
                    self.info()
                self.log("configuration", value=self.config)
            self.send(8, ident, bytes((0, self.config)))
        elif kind in (9, 10):                          # set/get alt setting
            expected = 2 if kind == 9 else 1
            if len(packet) != expected:
                raise ValueError("bad alternate command")
            interface, alt = packet[0], (packet[1] if kind == 9 else 0)
            if kind == 9:
                status = 0 if self.select_alt(interface, alt) else 4
                if not status:
                    self.info()
            else:
                status = 0 if self.interface_known(interface) else 4
                alt = self.alts.get(interface, 0)
            self.send(11, ident, bytes((status, interface, alt)))
        elif kind in (15, 16):                         # interrupt receiving
            if len(packet) != 1:
                raise ValueError("bad interrupt command")
            self.send(17, ident, bytes((4, packet[0])))
        elif kind == 21:                               # cancel
            if packet:
                raise ValueError("bad cancellation")
            self.cancel(ident)
            self.drain()
        elif kind == 100:
            self.control(ident, packet)
        elif kind == 101:
            size = 10 if self.len32 else 8
            if len(packet) < size:
                raise ValueError("short bulk header")
            endpoint, _, length, stream = struct.unpack("<BBHI", packet[:8])
            if self.len32:
                length |= struct.unpack("<H", packet[8:10])[0] << 16
            data = packet[size:]
            if endpoint == self.out_ep and len(data) != length:
                raise ValueError("bulk OUT length mismatch")
            if endpoint == self.in_ep and data:
                raise ValueError("bulk IN request with payload")
            if endpoint == self.out_ep:
                self.bulk_out(ident, endpoint, data, stream)
            elif endpoint == self.in_ep:
                self.bulk_in(ident, endpoint, length, stream, data)
            else:
                self.reply(ident, endpoint, 4)
        else:
            raise ValueError("unsupported usbredir message %d" % kind)

    def run(self):
        version = b"rdc MIDI 1.0 rig 1.0".ljust(64, b"\x00")
        self.send(0, data=version + struct.pack("<I", self.caps))
        kind, length, ident = struct.unpack("<III", self.exact(12))
        if kind != 0 or ident or length < 64 or length > 4096:
            raise ValueError("invalid hello")
        hello = self.exact(length)
        self.peer_caps = struct.unpack("<I", hello[64:68])[0] if length >= 68 else 0
        self.log("hello", peer=hello[:64].split(b"\x00")[0].decode("ascii", "replace"),
                 capabilities=self.peer_caps)
        self.info()
        sh = self.shape
        connect = struct.pack("<BBBBHH", 2 if self.high else 1, sh.device[4], sh.device[5],
                              sh.device[6], sh.vid, sh.pid)
        if self.peer_caps & (1 << 1):
            connect += struct.pack("<H", sh.release)
        self.send(1, data=connect)
        self.log("connected", model="USB MIDI 1.0 loopback (simulated)", shape=sh.name,
                 vid="%04X" % sh.vid, pid="%04X" % sh.pid, speed=self.speed)
        while True:
            if self.ids64:
                kind, length, ident = struct.unpack("<IIQ", self.exact(16))
            else:
                kind, length, ident = struct.unpack("<III", self.exact(12))
            if length > QUEUE_LIMIT + 64:
                raise ValueError("message exceeds test bound")
            self.handle(kind, ident, self.exact(length))


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--port", type=int, required=True)
    ap.add_argument("--log", required=True)
    ap.add_argument("--speed", choices=("full", "high"), default="full")
    ap.add_argument("--shape", choices=("lone", "umtab", "combo", "ump"), default="lone")
    a = ap.parse_args()
    if a.speed == "high" and not shape(a.shape).high:
        ap.error("the %s shape is full speed only" % a.shape)
    log_dir = os.path.dirname(os.path.abspath(a.log))
    if log_dir:
        os.makedirs(log_dir, exist_ok=True)
    server = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    server.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    try:
        server.bind(("127.0.0.1", a.port))
        server.listen(1)
        print("listening on 127.0.0.1:%d" % a.port, flush=True)
        connection, _ = server.accept()
    except OSError as e:
        print("mididev: %s" % e, file=sys.stderr, flush=True)
        server.close()
        return 2
    with connection, open(a.log, "a", encoding="utf-8") as trace:
        model = Model(connection, trace, a.speed, shape_name=a.shape)
        try:
            model.run()
        except (EOFError, ConnectionResetError, BrokenPipeError, ConnectionAbortedError):
            model.log("disconnected")
        except ValueError as e:
            model.log("error", detail=str(e))
            return 2
    server.close()
    return 0


if __name__ == "__main__":
    sys.exit(main())
