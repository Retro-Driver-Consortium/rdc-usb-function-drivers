# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
"""The audio rig's checks for QEMU's usb-uacx models of USB Audio 3.0
(design record 0090): the rows added to audcheck.evaluate's for a model
device. Pure functions over the guest's G lines, the host's marks (the audio
file's size at each tone's begin and end, the unplugs) and the model's own
request log, and over the audio file QEMU wrote (what the model was played).

The tone is 1 kHz, stereo, 16-bit, 48 kHz, at about -24 dBFS (audgd.c); the
model's recording is a 1 kHz (left) and 1.5 kHz (right) sine at -6 dBFS.
"""

import os
import re
import struct

import audcheck as ac

row = ac.row
RATE = 48000
TONE_MIN_RMS = 150.0       # the played tone's rms is about 1400; a muted one is 0
SILENT_MAX_RMS = 20.0
CAPTURE_MIN_PEAK = 8000    # -6 dBFS is 16384


def read_wav(path):
    """The samples of a QEMU wav file (44-byte header, s16 stereo) as a list
    of (left, right); the data length in the header is not trusted: QEMU
    writes it when it closes the file, so the file's length is used."""
    with open(path, "rb") as f:
        raw = f.read()
    data = raw[44:]
    n = len(data) // 4
    return struct.unpack("<%dh" % (2 * n), data[:n * 4])


def segment(samples, a, b):
    """The left channel between the byte offsets a and b of the file."""
    lo = max(0, (a - 44) // 4)
    hi = max(lo, (b - 44) // 4)
    return samples[2 * lo:2 * hi:2]


def rms(x):
    return (sum(v * v for v in x) / len(x)) ** 0.5 if len(x) else 0.0


def zero_crossings_hz(x, rate=RATE):
    """The tone's frequency from its rising zero crossings, over the span of
    the span given."""
    if not len(x):
        return 0.0
    hits = [i for i in range(1, len(x)) if x[i - 1] < 0 <= x[i]]
    if len(hits) < 3:
        return 0.0
    return (len(hits) - 1) * rate / float(hits[-1] - hits[0])


def active_span(x, window=480):
    """The first and last window whose rms is above the silence limit, as
    sample indexes (None, None when there is none)."""
    first = last = None
    for i in range(0, len(x) - window + 1, window):
        if rms(x[i:i + window]) > SILENT_MAX_RMS:
            if first is None:
                first = i
            last = i + window
    return first, last


def holes(x, window=480, limit=3):
    """Silent windows inside the active span (the tone's own holes)."""
    first, last = active_span(x, window)
    if first is None:
        return 0
    return sum(1 for i in range(first, last - window + 1, window) if rms(x[i:i + window]) <= SILENT_MAX_RMS)


def plays(marks):
    """The tone segments: (step, begin wav size, end wav size or None, plug)."""
    out, cur = [], None
    for m in marks:
        if m["mark"] == "begin":
            cur = [m.get("step"), m["wav"], None, m.get("plug")]
            out.append(cur)
        elif m["mark"] == "end" and cur is not None and cur[2] is None:
            cur[2] = m["wav"]
    return out


def step_lines(lines, step):
    """The G lines between 'G MODEL step=<step>' and the next step mark."""
    out, on = [], False
    for l in lines:
        if l.startswith("G MODEL step="):
            on = l.split("=", 1)[1].split()[0] == step
            continue
        if on:
            out.append(l)
    return out


def _sound_name(step):
    return {"muted-play": "sound-muted", "unplug-while-playing": "sound-unplug"}.get(step, "sound-" + (step or "first"))


def mix_sets(lines):
    sets = []
    for l in lines:
        m = re.match(r"G MIX set line=(.*?) ctl=(.*?) want=(-?\d+) set=(\d+) get=(\d+) now=(\d+)$", l)
        if m:
            sets.append({"line": m.group(1), "ctl": m.group(2), "want": int(m.group(3)),
                         "set": int(m.group(4)), "get": int(m.group(5)), "now": int(m.group(6))})
    return sets


def mix_ctls(lines):
    out = []
    for l in lines:
        m = re.match(r"G MIX ctl line=(.*?) name=(.*?) kind=(\w+) get=(\d+) value=(\d+) min=(\d+) max=(\d+)$", l)
        if m:
            out.append({"line": m.group(1), "name": m.group(2), "kind": m.group(3), "get": int(m.group(4)),
                        "value": int(m.group(5)), "min": int(m.group(6)), "max": int(m.group(7))})
    return out


def evaluate(rows, t, wav_dir, system=None):
    lines = ac._lines(t.get("com", []))
    model = (t.get("host") or {}).get("model") or {}
    out = list(rows)
    out.append(row("model-binding", *_binding(lines, system)))
    if system == "1064pc":
        out.append(row("win10-own-driver", *_own_driver(lines)))

    ctls = mix_ctls(step_lines(lines, "mixer-read"))
    kinds = sorted(set(c["kind"] for c in ctls if c["get"] == 0))
    ok = "mute" in kinds and "volume" in kinds
    out.append(row("mixer-controls", "PASS" if ok else "FAIL",
                   "%d controls read, kinds %s" % (len(ctls), ",".join(kinds) or "none")))

    for name, step, want_kind, want in (("mixer-mute", "muted-play", "mute", 1),
                                        ("mixer-unmute", "unmuted-play", "mute", 0)):
        sets = [s for s in mix_sets(step_lines(lines, step))]
        sets = [s for s in sets if s["want"] == want]
        good = [s for s in sets if s["set"] == 0 and s["get"] == 0 and s["now"] == want]
        out.append(row(name, "PASS" if sets and len(good) == len(sets) else "FAIL",
                       "%d of %d set requests set %d and read it back" % (len(good), len(sets), want)))
    vsets = [s for s in mix_sets(step_lines(lines, "volume")) if s["want"] in (32768, 65535)]
    # a read-back is the driver's step of the request: within 1% of the control's range
    vgood = [s for s in vsets if s["set"] == 0 and s["get"] == 0 and abs(s["now"] - s["want"]) <= 655]
    both = set(s["want"] for s in vsets) == set((32768, 65535))
    out.append(row("mixer-volume", "PASS" if vsets and both and len(vgood) == len(vsets) else "FAIL",
                   "%d of %d volume sets accepted; read back %s" % (
                       len(vgood), len(vsets), ",".join(str(s["now"]) for s in vsets) or "-")))

    log = model.get("log") or []
    mutes = [l for l in log if "SET mute unit" in l]
    vols = [l for l in log if "SET volume unit" in l]
    out.append(row("model-requests", "PASS" if mutes and vols else "FAIL",
                   "the model logged %d mute and %d volume requests; first: %s" % (
                       len(mutes), len(vols), (mutes or vols or ["none"])[0])))
    if system == "1064pc" and not (mutes and vols):
        # Windows 10's mixer controls are the audio engine's: the device's feature unit is not asked
        out[-1] = row("model-requests", "NOTREAD", "Windows 10's mixer reaches no device control: the model logged %d mute and %d volume requests" % (len(mutes), len(vols)))

    # the sound the model was given: each plug has its own audio file (QEMU starts it again
    # at each plug), and a tone's marks are sizes in the file of the plug that was in place
    segs = plays(model.get("wavmarks") or [])
    wavs = model.get("wav") or {}
    if not segs or not wavs:
        out.append(row("model-sound", "FAIL", "no audio file or no tone mark"))
    else:
        loaded = {}
        for i, (step, a, b, plug) in enumerate(segs):
            path = os.path.join(wav_dir, wavs.get(str(plug), "")) if wav_dir else None
            if plug not in loaded:
                try:
                    loaded[plug] = read_wav(path)
                except (OSError, TypeError) as e:
                    loaded[plug] = None
            samples = loaded[plug]
            label = step or "first"
            if samples is None:
                out.append(row("sound-" + label, "FAIL", "the audio file of plug %s is unreadable" % plug))
                continue
            tail = len(samples) * 2 + 44
            nxt = segs[i + 1][1] if i + 1 < len(segs) and segs[i + 1][3] == plug else tail
            x = segment(samples, a, nxt if b is None else min(nxt, max(b, a) + 4 * RATE))
            # the file's size is read when the guest's line arrives and QEMU writes in blocks:
            # a half second off each end keeps the neighbours' sound out of the reading
            if len(x) > 2 * RATE:
                x = x[RATE // 2:len(x) - RATE // 2]
            if len(x) < RATE // 2:
                # a segment with no sound to measure is no evidence of silence
                out.append(row(_sound_name(step), "FAIL", "only %d frames measured" % len(x)))
                continue
            r = rms(x)
            if step == "muted-play":
                out.append(row("sound-muted", "PASS" if r <= SILENT_MAX_RMS else "FAIL",
                               "rms %.1f while the playback mute was set" % r))
            elif step == "unplug-while-playing":
                out.append(row("sound-unplug", "PASS" if r > TONE_MIN_RMS else "FAIL",
                               "rms %.1f before the unplug" % r))
            else:
                first, last = active_span(x)
                hz = zero_crossings_hz(x[first:last]) if first is not None else 0.0
                ok = r > TONE_MIN_RMS and 950.0 <= hz <= 1050.0
                out.append(row("sound-" + label, "PASS" if ok else "FAIL",
                               "rms %.1f, %.1f Hz, %d silent 10 ms windows inside the tone" % (r, hz, holes(x))))
    seen = set((s[0] or "first") for s in segs)
    for need in ("first", "muted-play", "unmuted-play", "unplug-while-playing", "replug-play"):
        if need not in seen and not any(need == (s[0] or "first") for s in segs):
            out.append(row(_sound_name(need), "FAIL", "the guest's line for this tone was not seen"))
    # the recordings
    for name, step in (("record-signal", None), ("replug-record-signal", "replug-record")):
        if step is None:
            src = []
            for l in lines:
                if l.startswith("G MODEL step=") and "mixer-read" in l:
                    break
                src.append(l)
        else:
            src = step_lines(lines, step)
        peak = _last_peak(src)
        if step is None:
            out[:] = [r for r in out if r["check"] != "record-signal"]
        out.append(row(name, "PASS" if peak is not None and peak >= CAPTURE_MIN_PEAK else "FAIL",
                       "recorded peak %s (the model's 1 kHz sine is about 16000)" % peak))
    unplugs = model.get("unplugs") or []
    plugged_twice = len(wavs) >= 2
    out.append(row("unplug-replug", "PASS" if unplugs and any("tone played" in u for u in unplugs) and plugged_twice else "FAIL",
                   "unplugs: %s; plugs with an audio file: %d" % (", ".join(unplugs) or "none", len(wavs))))
    after = step_lines(lines, "replug")
    started = [l for l in after if l.startswith("G FIND name=rdcuaud")]
    out.append(row("replug-driver", "PASS" if started and (ac._field(started[-1], "started", int) or 0) >= 1 else "FAIL",
                   started[-1] if started else "no G FIND after the replug"))
    rp = step_lines(lines, "replug-play")
    pe = ac._last(rp, "G PLAY end")
    out.append(row("replug-play", "PASS" if pe and ac._field(pe, "done", int) == 1 else "FAIL",
                   pe or "no tone ended after the replug"))
    return out


def _binding(lines, system=None):
    ids = [l for l in lines if l.startswith("G PNP kind=compatible") and "Prot_30" in l]
    # Windows 98 SE names the driver by its driver key's NTMPDriver, the NT systems by service
    started = [l for l in lines if l.startswith("G DRIVER ") and ("service=rdcuaud " in l or "ntmp=rdcuaud.sys" in l)
               and "started=1" in l]
    named = [l for l in started if "USB Audio 3.0 device (RDC)" in l]
    by_hand = [l for l in started if l not in named]
    cid = ids[0].split("value=")[1].split()[0] if ids else "no compatible id line"
    if system == "1064pc":
        # Windows 10 carries its own driver for 3.0: only the hand-picked id is listed there
        if by_hand:
            return "PASS", "compatible id %s; this driver by the hand-picked id" % cid
        return "FAIL", "the driver did not run on the hand-picked id (%s)" % cid
    if named:
        return "PASS", "compatible id %s; bound by the INF's 3.0 line: %s" % (cid, named[0][:100])
    if by_hand:
        return "PASS", "compatible id %s; installed by hand (the rig installs the INF's first model): %s" % (cid, by_hand[0][:100])
    return "FAIL", "this driver did not run on the function (%s)" % cid


def _own_driver(lines):
    """Before the install on Windows 10 the function belongs to the system's own driver."""
    pre = []
    for l in lines:
        if l.startswith("G INSTALL target"):
            break
        pre.append(l)
    nodes = [l for l in pre if l.startswith("G DEVNODE ") and "MI_00" in l]
    if not nodes:
        return "FAIL", "no function node before the install"
    ours = [l for l in nodes if "service=rdcuaud" in l]
    return ("FAIL" if ours else "PASS"), "function node before the install: %s" % nodes[-1][:140]


def _last_peak(lines):
    for l in reversed(lines):
        v = ac._field(l, "peak", int) if l.startswith("G REC peak=") else None
        if v is not None:
            return v
    return None
