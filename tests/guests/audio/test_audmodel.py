# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
"""Host test of audmodel.py: a made-up reading of a BADD function (the guest's lines,
the marks, one audio file for each plug) that passes every row, then altered copies
that must each fail the row they bear on. Run: python test_audmodel.py"""

import math
import os
import struct
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import audmodel as am  # noqa: E402

RATE = 48000


_TONES = {}


def tone(sec, amp):
    if (sec, amp) not in _TONES:
        one = [struct.pack("<hh", int(amp * math.sin(2 * math.pi * i / 48)), int(amp * math.sin(2 * math.pi * i / 48)))
               for i in range(48)]
        _TONES[(sec, amp)] = b"".join(one) * int(sec * 1000)       # 1 kHz: 48 frames a cycle
    return _TONES[(sec, amp)]


def wav(path, parts):
    """parts: list of (seconds, amplitude) of a 1 kHz tone, stereo s16, 44-byte header."""
    data = b"".join(tone(sec, amp) for sec, amp in parts)
    with open(path, "wb") as f:
        f.write(b"\0" * 44 + data)
    return 44 + len(data)


def reading(d):
    """The made-up reading: plug 1 holds four tones (first, muted, unmuted, the unplugged one),
    plug 2 the tone after the replug."""
    s = 4 * RATE
    marks, pos = [], 44
    parts = []
    for step, amp in (("first", 1400), ("muted-play", 0), ("unmuted-play", 1400), ("unplug-while-playing", 1400)):
        marks.append({"mark": "begin", "step": None if step == "first" else step, "wav": pos, "plug": 1})
        parts.append((3, amp))
        pos += 3 * RATE * 4
        marks.append({"mark": "end", "step": None if step == "first" else step, "wav": pos, "plug": 1})
    wav(os.path.join(d, "p1.wav"), parts)
    wav(os.path.join(d, "p2.wav"), [(3, 1400)])
    marks.append({"mark": "begin", "step": "replug-play", "wav": 44, "plug": 2})
    marks.append({"mark": "end", "step": "replug-play", "wav": 44 + 3 * RATE * 4, "plug": 2})
    lines = ["G MODEL step=mixer-read",
             "G MIX ctl line=Speaker name=Mute kind=mute get=0 value=0 min=0 max=1",
             "G MIX ctl line=Speaker name=Volume kind=volume get=0 value=65535 min=0 max=65535",
             "G MODEL step=muted-play",
             "G MIX set line=Speaker ctl=Mute want=1 set=0 get=0 now=1",
             "G MODEL step=unmuted-play",
             "G MIX set line=Speaker ctl=Mute want=0 set=0 get=0 now=0",
             "G MODEL step=volume",
             "G MIX set line=Speaker ctl=Volume want=32768 set=0 get=0 now=32845",
             "G MIX set line=Speaker ctl=Volume want=65535 set=0 get=0 now=65535",
             "G MODEL step=replug",
             "G FIND name=rdcuaud started=1 seconds=3",
             "G MODEL step=replug-record",
             "G REC peak=16384 rms=11000.0 nonzero=1 samples=1",
             "G MODEL step=replug-play",
             "G PLAY end done=1 ms=3000 reset=0 unprepare=0 close=0",
             "G DRIVER service=rdcuaud ntmp= problem=0 status=0 started=1 cr=0 desc=USB Audio 3.0 device (RDC) id=x",
             "G PNP kind=compatible value=USB\\Class_01&SubClass_20&Prot_30 id=x"]
    lines = ["G REC peak=16384 rms=11000.0 nonzero=1 samples=1"] + lines
    host = {"model": {"wavmarks": marks, "unplugs": ["while a tone played"],
                      "wav": {"1": "p1.wav", "2": "p2.wav"},
                      "log": ["uacx: SET mute unit 2 ch 0 = 1", "uacx: SET volume unit 5 ch 1 = -1536"]}}
    return {"com": lines, "host": host, "ended": True}


def verdicts(t, d, system="98se"):
    return dict((r["check"], r["verdict"]) for r in am.evaluate([], t, d, system))


def main():
    failed = 0
    with tempfile.TemporaryDirectory() as d:
        t = reading(d)
        v = verdicts(t, d)
        bad = [k for k, x in v.items() if x != "PASS"]
        print("%s  a good reading passes every row%s" % ("PASS" if not bad else "FAIL", (": " + ",".join(bad)) if bad else ""))
        failed += bool(bad)

        def alter(name, check, fn):
            nonlocal failed
            t2 = reading(d)
            fn(t2)
            x = verdicts(t2, d).get(check)
            ok = x == "FAIL"
            print("%s  %s fails %s (%s)" % ("PASS" if ok else "FAIL", name, check, x))
            failed += not ok

        alter("a muted tone with sound in it", "sound-muted", lambda t: wav(os.path.join(d, "p1.wav"), [(3, 1400)] * 4))
        reading(d)
        alter("no mark for the unmuted tone", "sound-unmuted-play",
              lambda t: t["host"]["model"].__setitem__("wavmarks", [m for m in t["host"]["model"]["wavmarks"] if m.get("step") != "unmuted-play"]))
        alter("no mark for the tone after the replug", "sound-replug-play",
              lambda t: t["host"]["model"].__setitem__("wavmarks", [m for m in t["host"]["model"]["wavmarks"] if m.get("step") != "replug-play"]))
        alter("an empty file for the muted tone", "sound-muted",
              lambda t: wav(os.path.join(d, "p1.wav"), [(0.2, 0)]))
        reading(d)
        alter("no second plug's file", "unplug-replug", lambda t: t["host"]["model"].__setitem__("wav", {"1": "p1.wav"}))
        alter("a volume set that read back far off", "mixer-volume",
              lambda t: t.__setitem__("com", [l.replace("now=32845", "now=100") for l in t["com"]]))
        alter("only one volume asked", "mixer-volume",
              lambda t: t.__setitem__("com", [l for l in t["com"] if "want=65535" not in l]))
        alter("a driver that never started", "model-binding",
              lambda t: t.__setitem__("com", [l for l in t["com"] if not l.startswith("G DRIVER")]))
        alter("no recording peak", "replug-record-signal",
              lambda t: t.__setitem__("com", [l.replace("peak=16384", "peak=1") for l in t["com"]]))
    print("test_audmodel: %d failed" % failed)
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
