"""Host tests of mididev.py: MIDI 1.0, combo and UMP descriptors the parser
reads, the usbredir framing over a fake connection, the echo, and the held
OUT transfer with its cancellation. Standard library only; run as

  python tests/guests/midi/test_mididev.py
"""

import io
import os
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
if HERE not in sys.path:
    sys.path.insert(0, HERE)
import mididev  # noqa: E402


class Fake:
    """A connection with a scripted host side; what the model sends is kept."""

    def __init__(self, data=b""):
        self.left = bytearray(data)
        self.sent = bytearray()

    def recv(self, n):
        if not self.left:
            return b""
        chunk = bytes(self.left[:n])
        del self.left[:n]
        return chunk

    def sendall(self, data):
        self.sent += data


def messages(raw, ids64=False):
    """The messages the model sent, as [(kind, ident, data)]."""
    head = 16 if ids64 else 12
    out = []
    off = 0
    while off + head <= len(raw):
        if ids64:
            kind, length, ident = struct.unpack("<IIQ", raw[off:off + head])
        else:
            kind, length, ident = struct.unpack("<III", raw[off:off + head])
        data = bytes(raw[off + head:off + head + length])
        out.append((kind, ident, data))
        off += head + length
    return out


def msg(kind, ident, data, ids64=False):
    return struct.pack("<IIQ" if ids64 else "<III", kind, len(data), ident) + data


def control(request, reqtype, value, index, length, payload=b""):
    return struct.pack("<BBBBHHH", 0, request, reqtype, 0, value, index, length) + payload


def bulk(endpoint, length, data=b""):
    return struct.pack("<BBHI", endpoint, 0, length, 0) + data


# The packets RdcuMdEncodeByte (src/class/midi/rdcumdpk.c) makes of the
# STOP SysEx's first MIDI bytes F0 7D 52 44 04 05 F7: a CIN byte every three
# MIDI bytes, so the marker F0 7D 52 44 is 04 F0 7D 52 04 44 in the payload.
MARKER_PACKETS = bytes((0x04, 0xF0, 0x7D, 0x52,
                        0x04, 0x44, 0x04, 0x05,
                        0x05, 0xF7, 0x00, 0x00))


def trace():
    return io.StringIO()


def events(t):
    import json
    return [json.loads(l) for l in t.getvalue().splitlines() if l.strip()]


def main():
    fails = []

    def ok(what, cond):
        print("%s  %s" % ("PASS" if cond else "FAIL", what))
        if not cond:
            fails.append(what)

    # The descriptors: every length field agrees with the bytes it counts,
    # the interface is MIDIStreaming, and one cable each way is declared.
    dev = mididev.device_descriptor()
    cfg = mididev.config_descriptor()
    ok("the device descriptor is 18 bytes", len(dev) == 18 and dev[0] == 18)
    ok("the device is class 0 at full speed with a 64-byte control endpoint",
       dev[4] == 0 and dev[5] == 0 and dev[6] == 0 and dev[7] == 64 and
       struct.unpack("<H", dev[2:4])[0] == 0x0110)
    ok("the configuration's wTotalLength counts the whole descriptor",
       len(cfg) == struct.unpack("<H", cfg[2:4])[0] and cfg[1] == 2 and cfg[0] == 9)
    ok("one interface, class 01 subclass 03 protocol 00",
       cfg[4] == 1 and cfg[9 + 2] == 0 and cfg[9 + 5] == 1 and cfg[9 + 6] == 3 and cfg[9 + 7] == 0)
    ok("the interface is alternate 0 with two endpoints", cfg[9 + 3] == 0 and cfg[9 + 4] == 2)
    off, seen_ms, out_ep, in_ep, cs = 9, False, False, False, 0
    while off < len(cfg):
        n = cfg[off]
        ok("descriptor at %d has a length inside the configuration" % off,
           2 <= n <= len(cfg) - off)
        if cfg[off + 1] == 0x24 and cfg[off + 2] == 1:
            seen_ms = True
            ok("the MS header says bcdMSC 1.00 and counts 37 bytes",
               struct.unpack("<H", cfg[off + 3:off + 5])[0] == 0x0100 and
               struct.unpack("<H", cfg[off + 5:off + 7])[0] == 37)
        if cfg[off + 1] == 5:
            if cfg[off + 2] == mididev.OUT_EP:
                out_ep = cfg[off + 3] & 3 == 2
            if cfg[off + 2] == mididev.IN_EP:
                in_ep = cfg[off + 3] & 3 == 2
        if cfg[off + 1] == 0x25:
            cs += 1
            ok("the endpoint's CS descriptor names one embedded jack",
               n >= 4 and cfg[off + 2] == 1 and cfg[off + 3] == 1)
        off += n
    ok("the MS header is there", seen_ms)
    ok("the OUT and IN endpoints are bulk", out_ep and in_ep)
    ok("both endpoints carry a CS_ENDPOINT descriptor", cs == 2)

    # The framing: the hello handshake, a configuration descriptor read, a
    # configuration set, an OUT echoed on an IN, and the end.
    host = msg(0, 0, b"QEMU".ljust(64, b"\x00")) \
        + msg(100, 1, control(6, 0x80, 0x0200, 0, 255)) \
        + msg(100, 2, control(9, 0x00, 1, 0, 0)) \
        + msg(101, 3, bulk(mididev.OUT_EP, 8, b"\x09\x90\x21\x7f\x08\x80\x21\x7f")) \
        + msg(101, 4, bulk(mididev.IN_EP, 16)) \
        + msg(101, 5, bulk(mididev.IN_EP, 0))
    conn = Fake(host)
    t = trace()
    try:
        mididev.Model(conn, t).run()
    except EOFError:
        pass
    sent = messages(conn.sent)
    kinds = [k for k, _, _ in sent]
    ok("hello first, then the endpoint and interface info and the connect",
       kinds[:4] == [0, 5, 4, 1])
    ok("the connect message names the full-speed MIDI class ids",
       sent[3][2][:8] == bytes((1, 0, 0, 0)) + struct.pack("<HH", mididev.VID, mididev.PID))
    reply = [d for k, i, d in sent if k == 100 and i == 1]
    ok("GET_DESCRIPTOR returns the configuration descriptor",
       len(reply) == 1 and reply[0][10:] == cfg[:255])
    reply = [d for k, i, d in sent if k == 101 and i == 4]
    ok("the OUT is echoed whole on the IN", len(reply) == 1 and
       reply[0][8:] == b"\x09\x90\x21\x7f\x08\x80\x21\x7f")
    reply = [d for k, i, d in sent if k == 101 and i == 5]
    ok("a zero-length IN completes with no data", len(reply) == 1 and reply[0][:2] == b"\x82\x00")
    ok("the trace records the connection and the echo", any(
        e["event"] == "connected" for e in events(t)) and any(
        e["event"] == "bulk_in" for e in events(t)))

    # The decoder: the real encoder's packets carry the marker across two
    # event packets, and a packet split by a transfer boundary is carried.
    conn = Fake()
    t = trace()
    m = mididev.Model(conn, t)
    ok("the encoder's packets decode to the STOP SysEx's MIDI bytes",
       m.decode(MARKER_PACKETS) == b"\xf0\x7d\x52\x44\x04\x05\xf7")
    ok("raw MIDI bytes without a CIN are not taken for event packets",
       m.decode(mididev.MARKER) == b"")
    m = mididev.Model(conn, t)
    ok("an event packet split by a transfer boundary decodes whole",
       m.decode(b"\x04\xf0") == b"" and
       m.decode(b"\x7d\x52\x04\x44\x04\x05") == b"\xf0\x7d\x52\x44\x04\x05")

    # The held OUT: the marker, decoded from the payload and found across
    # two transfers, makes the model keep the request; a cancel ends it
    # with usbredir status 1 and is recorded.
    conn = Fake()
    t = trace()
    m = mididev.Model(conn, t)
    m.peer_caps = 0
    m.handle(6, 1, b"\x01")
    conn.sent.clear()
    m.handle(101, 7, bulk(mididev.OUT_EP, 4, MARKER_PACKETS[:4]))
    ok("the first packet is answered: the marker is not complete yet",
       any(k == 101 and i == 7 for k, i, _ in messages(conn.sent)))
    m.handle(101, 8, bulk(mididev.OUT_EP, 8, MARKER_PACKETS[4:]))
    ok("the transfer that completes the marker is held, not answered",
       not any(k == 101 and i == 8 for k, i, _ in messages(conn.sent)))
    ok("the held OUT is in the trace", any(
        e["event"] == "held_out" and e["ident"] == 8 for e in events(t)))
    m.handle(101, 9, bulk(mididev.OUT_EP, 4, b"\x09\x90\x21\x00"))
    ok("an OUT after the marker is held too",
       not any(k == 101 and i == 9 for k, i, _ in messages(conn.sent)))
    m.handle(21, 8, b"")
    reply = [d for k, i, d in messages(conn.sent) if k == 101 and i == 8]
    ok("the cancel ends the held OUT with status 1",
       len(reply) == 1 and reply[0][:2] == bytes((mididev.OUT_EP, 1)))
    ok("the cancel is recorded as held_cancelled", any(
        e["event"] == "held_cancelled" and e.get("reason") == "cancel" for e in events(t)))
    m.frames.clear()
    conn.sent.clear()
    m.handle(101, 11, bulk(mididev.OUT_EP, 4, b"\x09\x90\x21\x00"))
    m.handle(101, 12, bulk(mididev.IN_EP, 16))
    reply = [d for k, i, d in messages(conn.sent) if k == 101 and i == 12]
    ok("after the STOP the device takes a new OUT and echoes it",
       len(reply) == 1 and reply[0][8:] == b"\x09\x90\x21\x00")

    # A pending IN cancelled (the suspend path) is recorded as cancelled.
    conn = Fake()
    t = trace()
    m = mididev.Model(conn, t)
    m.peer_caps = 0
    m.handle(6, 1, b"\x01")
    m.handle(101, 9, bulk(mididev.IN_EP, 64))
    m.handle(21, 9, b"")
    reply = [d for k, i, d in messages(conn.sent) if k == 101 and i == 9]
    ok("a cancelled IN is answered with status 1 and recorded",
       len(reply) == 1 and reply[0][:2] == bytes((mididev.IN_EP, 1)) and
       any(e["event"] == "cancelled" and e["ident"] == 9 for e in events(t)))

    # The power leg's boundary: the guest's power SysEx F0 7D 52 50 F7, as
    # the encoder packs it (04 F0 7D 52, then 06 50 F7 00), split across two
    # transfers, is answered, neither echoed nor held, and logged as
    # power_mark after the input request the device holds.
    conn = Fake()
    t = trace()
    m = mididev.Model(conn, t)
    m.peer_caps = 0
    m.handle(6, 1, b"\x01")
    m.handle(101, 30, bulk(mididev.IN_EP, 1024))
    m.handle(101, 31, bulk(mididev.OUT_EP, 4, b"\x04\xf0\x7d\x52"))
    m.handle(101, 32, bulk(mididev.OUT_EP, 4, b"\x06\x50\xf7\x00"))
    sent = messages(conn.sent)
    ok("the power SysEx's transfers are answered with status 0",
       [d[:2] for k, i, d in sent if k == 101 and i in (31, 32)] ==
       [bytes((mididev.OUT_EP, 0))] * 2)
    ok("the power SysEx is neither echoed nor held",
       not any(k == 101 and i == 30 for k, i, _ in sent) and not m.held)
    ev = events(t)
    order = [e["event"] for e in ev if e["event"] in ("bulk_in_request", "power_mark")]
    ok("the boundary is logged once, after the request the device holds",
       order == ["bulk_in_request", "power_mark"] and
       [e.get("ident") for e in ev if e["event"] == "power_mark"] == [32])
    # the STOP's boundary the same way, logged as stop_mark
    m.handle(101, 40, bulk(mididev.OUT_EP, 4, b"\x04\xf0\x7d\x52"))
    m.handle(101, 41, bulk(mididev.OUT_EP, 4, b"\x06\x53\xf7\x00"))
    ok("the STOP's boundary is answered and logged as stop_mark",
       [e.get("ident") for e in events(t) if e["event"] == "stop_mark"] == [41] and not m.held)
    m.handle(21, 30, b"")
    ok("the request held across the boundary is still the one cancelled",
       any(e["event"] == "cancelled" and e["ident"] == 30 for e in events(t)))
    m.handle(101, 33, bulk(mididev.OUT_EP, 4, b"\x09\x90\x21\x7f"))
    m.handle(101, 34, bulk(mididev.IN_EP, 16))
    reply = [d for k, i, d in messages(conn.sent) if k == 101 and i == 34]
    ok("after the boundary the device echoes again",
       len(reply) == 1 and reply[0][8:] == b"\x09\x90\x21\x7f")

    # Another SysEx that begins as the power one does (the loop's long
    # message, F0 7D 00 ...), split after F0 7D: its first transfer's echo
    # waits for the next one, then both are echoed, in order, whole.
    conn = Fake()
    t = trace()
    m = mididev.Model(conn, t)
    m.peer_caps = 0
    m.handle(6, 1, b"\x01")
    m.handle(101, 40, bulk(mididev.IN_EP, 1024))
    m.handle(101, 41, bulk(mididev.OUT_EP, 4, b"\x06\xf0\x7d\x00"))
    ok("a transfer ending in a beginning of the power SysEx waits",
       not any(k == 101 and i == 40 for k, i, _ in messages(conn.sent)) and
       any(k == 101 and i == 41 for k, i, _ in messages(conn.sent)))
    m.handle(101, 42, bulk(mididev.OUT_EP, 4, b"\x04\x01\x02\x03"))
    m.handle(101, 43, bulk(mididev.IN_EP, 1024))
    first = [d for k, i, d in messages(conn.sent) if k == 101 and i == 40]
    second = [d for k, i, d in messages(conn.sent) if k == 101 and i == 43]
    ok("the next transfer releases it: both echoed in order",
       len(first) == 1 and first[0][8:] == b"\x06\xf0\x7d\x00" and
       len(second) == 1 and second[0][8:] == b"\x04\x01\x02\x03")

    # A reset releases a held transfer and clears the configuration.
    conn = Fake()
    t = trace()
    m = mididev.Model(conn, t)
    m.peer_caps = 0
    m.handle(6, 1, b"\x01")
    m.handle(101, 10, bulk(mididev.OUT_EP, len(MARKER_PACKETS), MARKER_PACKETS))
    m.handle(3, 0, b"")
    ok("a reset ends the held transfer and clears the configuration",
       m.config == 0 and not m.held and
       any(e["event"] == "held_cancelled" and e.get("reason") == "reset" for e in events(t)))

    # The umtab shape (record 0020, section 9.4): the captured set's bytes,
    # two interfaces told to QEMU, the device's own ids, OUT 0x02 echoed on
    # IN 0x81, the MIDIStreaming interface's alternate 0 taken and no other.
    sh = mididev.shape("umtab")
    ok("umtab: the device and configuration are the captured set's 18 and 101 bytes",
       len(sh.device) == 18 and len(sh.config) == 101 and sh.device[8:12] == b"\x82\x05\x68\x01" and
       struct.unpack("<H", sh.config[2:4])[0] == 101)
    ok("umtab: interface 0 audio control, interface 1 MIDIStreaming, as the bytes say",
       sh.config[9 + 2] == 0 and sh.config[9 + 5:9 + 8] == b"\x01\x01\x00" and
       sh.config[27 + 2] == 1 and sh.config[27 + 5:27 + 8] == b"\x01\x03\x00" and
       sh.interfaces == [(0, 1, 1, 0), (1, 1, 3, 0)])
    host = msg(0, 0, b"QEMU".ljust(64, b"\x00") + struct.pack("<I", 1 << 1)) \
        + msg(100, 1, control(6, 0x80, 0x0100, 0, 18)) \
        + msg(100, 2, control(6, 0x80, 0x0200, 0, 255)) \
        + msg(100, 3, control(9, 0x00, 1, 0, 0)) \
        + msg(100, 4, control(11, 0x01, 0, 1, 0)) \
        + msg(100, 5, control(11, 0x01, 0, 2, 0)) \
        + msg(101, 6, bulk(0x02, 4, b"\x09\x90\x21\x7f")) \
        + msg(101, 7, bulk(0x81, 64)) \
        + msg(101, 8, bulk(0x01, 4, b"\x09\x90\x21\x7f"))
    conn = Fake(host)
    t = trace()
    try:
        mididev.Model(conn, t, shape_name="umtab").run()
    except EOFError:
        pass
    sent = messages(conn.sent)
    info = [d for k, _, d in sent if k == 4]
    ok("umtab: QEMU is told of two interfaces, 01/01/00 and 01/03/00",
       info and struct.unpack("<I", info[0][:4])[0] == 2 and info[0][4:6] == b"\x00\x01" and
       info[0][36:38] == b"\x01\x01" and info[0][68:70] == b"\x01\x03" and info[0][100:102] == b"\x00\x00")
    eps = [d for k, _, d in sent if k == 5]
    ok("umtab: endpoints 0x02 and 0x81 bulk, on interface 1",
       eps and eps[0][2] == 2 and eps[0][17] == 2 and eps[0][64 + 2] == 1 and eps[0][64 + 17] == 1)
    connect = [d for k, _, d in sent if k == 1]
    ok("umtab: the connect message names 0582:0168 at full speed, release 1.10",
       connect and connect[0][:8] == bytes((1, 0, 0, 0)) + struct.pack("<HH", 0x0582, 0x0168) and
       connect[0][8:10] == struct.pack("<H", 0x0110))
    reply = dict((i, d) for k, i, d in sent if k == 100)
    ok("umtab: GET_DESCRIPTOR answers the captured bytes",
       reply.get(1, b"")[10:] == sh.device and reply.get(2, b"")[10:] == sh.config)
    ok("umtab: SET_INTERFACE 1 alternate 0 taken, interface 2 refused",
       reply.get(4, b"\xff" * 4)[3] == 0 and reply.get(5, b"\x00" * 4)[3] == 4)
    bulks = dict((i, d) for k, i, d in sent if k == 101)
    ok("umtab: the OUT on 0x02 echoed on 0x81, an OUT on 0x01 refused",
       bulks.get(7, b"")[8:] == b"\x09\x90\x21\x7f" and bulks.get(8, b"\x00\x00")[1] == 4)
    ok("umtab: the trace names the shape",
       any(e["event"] == "connected" and e.get("shape") == "umtab" and e.get("pid") == "0168"
           for e in events(t)))
    try:
        mididev.Model(Fake(), trace(), speed="high", shape_name="umtab")
        refused = False
    except ValueError:
        refused = True
    ok("umtab: high speed refused (the captured set is full speed)", refused)
    ok("lone: the default shape is the old one",
       mididev.Model(Fake(), trace()).shape.config == mididev.config_descriptor() and
       mididev.Model(Fake(), trace()).out_ep == mididev.OUT_EP)

    # Record 0050 section 20: independent descriptor bytes pin the two
    # authored fixtures, including lengths, interface collection and GTB ids.
    expected_combo = bytes.fromhex(
        "09 02 ab 00 03 01 00 80 32 "
        "09 04 00 00 00 01 01 00 00 "
        "0a 24 01 00 01 1f 00 02 01 02 "
        "0c 24 02 01 01 01 00 02 03 00 00 00 "
        "09 24 03 02 01 03 00 01 00 "
        "09 04 01 00 00 01 02 00 00 "
        "09 04 01 01 01 01 02 00 00 "
        "07 24 01 01 01 01 00 "
        "0b 24 02 01 02 02 10 01 80 bb 00 "
        "09 05 03 0d c0 00 01 00 00 "
        "07 25 01 00 00 00 00 "
        "09 04 02 00 02 01 03 00 00 "
        "07 24 01 00 01 25 00 "
        "06 24 02 01 01 00 06 24 02 02 02 00 "
        "09 24 03 01 03 01 02 01 00 09 24 03 02 04 01 01 01 00 "
        "07 05 01 02 40 00 00 05 25 01 01 01 "
        "07 05 82 02 40 00 00 05 25 01 01 03")
    expected_ump = bytes.fromhex("09 02 77 00 01 01 00 80 32") + \
        mididev.config_descriptor()[9:] + bytes.fromhex(
            "09 04 00 01 02 01 03 00 00 07 24 01 00 02 07 00 "
            "07 05 01 02 40 00 00 05 25 02 01 01 "
            "07 05 82 02 40 00 00 05 25 02 01 01")
    for name, expected in (("combo", expected_combo), ("ump", expected_ump)):
        sh = mididev.shape(name)
        ok(name + ": exact descriptor fixture", sh.config == expected)
        off = 0
        while off + 2 <= len(sh.config) and sh.config[off] >= 2:
            off += sh.config[off]
        ok(name + ": every descriptor length ends at the configuration bound",
           off == len(sh.config) == int.from_bytes(sh.config[2:4], "little"))
        try:
            mididev.Model(Fake(), trace(), speed="high", shape_name=name)
            refused = False
        except ValueError:
            refused = True
        ok(name + ": full speed fixture refuses high speed", refused)

    conn, t = Fake(), trace()
    m = mididev.Model(conn, t, shape_name="combo")
    m.handle(6, 1, b"\x01")
    m.handle(9, 2, b"\x01\x01")
    m.handle(9, 3, b"\x02\x00")
    m.handle(10, 4, b"\x01")
    m.handle(9, 5, b"\x02\x01")
    alts = {i: d for k, i, d in messages(conn.sent) if k == 11}
    ok("combo: AS alternate 1 survives MS alternate 0; MS alternate 1 refused",
       alts[2] == b"\x00\x01\x01" and alts[4] == b"\x00\x01\x01"
       and alts[5] == b"\x04\x02\x01")
    infos = [d for k, _, d in messages(conn.sent) if k == 5]
    ok("combo: active iso OUT 03h belongs to AS 1; MIDI bulk endpoints to MS 2",
       infos[-1][3] == 1 and infos[-1][35] == 1 and infos[-1][67] == 1
       and infos[-1][1] == 2 and infos[-1][18] == 2
       and infos[-1][65] == 2 and infos[-1][82] == 2)
    note = b"\x09\x90\x3c\x7f"
    m.bulk_out(6, m.out_ep, note, 0)
    m.bulk_in(7, m.in_ep, 64, 0, b"")
    ok("combo: MIDI still loops while the audio alternate is selected",
       any(k == 101 and i == 7 and d[8:] == note for k, i, d in messages(conn.sent)))
    m.control(8, control(11, 0x01, 0, 1, 0))
    m.control(9, control(10, 0x81, 0, 2, 1))
    ok("combo: standard GET_INTERFACE reads MS independently of AS",
       messages(conn.sent)[-1][2][10:] == b"\x00")

    conn, t = Fake(), trace()
    m = mididev.Model(conn, t, shape_name="ump")
    m.handle(6, 1, b"\x01")
    # A legacy note before selecting alternate 1 is still event packets.
    m.bulk_out(2, m.out_ep, note, 0)
    ok("ump: alternate 0 keeps the MIDI 1.0 loopback", list(m.frames) == [note])
    m.control(3, control(11, 0x01, 1, 0, 0))
    m.control(4, control(10, 0x81, 0, 0, 1))
    ok("ump: standard SET/GET_INTERFACE selects alternate 1",
       m.alt == 1 and messages(conn.sent)[-1][2][10:] == b"\x01")
    gtb = bytes.fromhex("05 26 01 12 00 0d 26 02 01 00 00 01 00 11 00 00 00 00")
    m.control(5, control(6, 0x81, 0x2601, 0, 5))
    m.control(6, control(6, 0x81, 0x2601, 0, 160))
    m.control(7, control(6, 0x81, 0x2600, 0, 160))
    m.control(8, control(6, 0x81, 0x2601, 1, 160))
    replies = {i: d for k, i, d in messages(conn.sent) if k == 100}
    ok("ump: GTB header probe and complete descriptor, with index/interface checked",
       replies[5][10:] == gtb[:5] and replies[6][10:] == gtb
       and replies[7][3] == 4 and replies[8][3] == 4)
    def words(*w):
        return struct.pack("<%dI" % len(w), *w)
    m.bulk_out(9, m.out_ep, words(0xf0000101, 0x1f, 0, 0), 0)
    ok("ump: endpoint discovery returns all five requested notifications, never the request",
       len(m.frames) == 5 and list(m.frames)[0] == words(0xf0010101, 0x81000200, 0, 0)
       and list(m.frames)[-1] == words(0xf0060200, 0, 0, 0))
    m.frames.clear()
    m.bulk_out(10, m.out_ep, words(0xf0000101, 0, 0, 0), 0)
    ok("ump: zero endpoint filter returns nothing", not m.frames)
    m.bulk_out(11, m.out_ep, words(0xf010ff03, 0, 0, 0), 0)
    ok("ump: function block discovery returns active bidirectional group 0 and its name",
       list(m.frames) == [words(0xf0118003, 0x00010000, 0, 0),
                          words(0xf0120052, 0x69672028, 0x52444329, 0)])
    m.frames.clear()
    m.bulk_out(12, m.out_ep, words(0xf0100103, 0, 0, 0), 0)
    ok("ump: unknown function block returns nothing", not m.frames)
    m.bulk_out(13, m.out_ep, words(0xf0050100, 0, 0, 0), 0)
    ok("ump: a MIDI 1 protocol request reports the supported MIDI 2 protocol",
       list(m.frames) == [words(0xf0060200, 0, 0, 0)])
    m.frames.clear()
    ump_note = words(0x40903c00, 0xffff0000)
    m.bulk_out(14, m.out_ep, ump_note[:5], 0)
    ok("ump: a split two-word message is not echoed early", not m.frames)
    m.bulk_out(15, m.out_ep, ump_note[5:], 0)
    ok("ump: MIDI 2 note echoes byte for byte when complete", list(m.frames) == [ump_note])
    m.frames.clear()
    m.bulk_out(16, m.out_ep, words(0x30137d52, 0x44000000), 0)
    ok("ump: decoded SysEx7 holds the STOP marker", 16 in m.held and not m.frames)
    m.cancel(16)
    ok("ump: cancellation releases the held OUT", 16 not in m.held and not m.holding)
    m.bulk_out(17, m.out_ep, words(0x30037d52, 0x50000000), 0)
    m.bulk_out(18, m.out_ep, words(0x30037d52, 0x53000000), 0)
    ok("ump: power and STOP boundaries are logged and never echoed",
       not m.frames and all(any(e["event"] == event for e in events(t))
                            for event in ("power_mark", "stop_mark")))
    m.handle(9, 19, b"\x00\x00")
    m.handle(10, 20, b"\x00")
    ok("ump: usbredir alternate commands return to legacy mode",
       m.alt == 0 and messages(conn.sent)[-1][2] == b"\x00\x00\x00")
    m.select_alt(0, 1)
    m.handle(6, 21, b"\x01")
    ok("ump: configuration select restores alternate 0 and discards partial UMP",
       m.alt == 0 and not m.ump_tail)

    print("test_mididev: %d failed" % len(fails))
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
