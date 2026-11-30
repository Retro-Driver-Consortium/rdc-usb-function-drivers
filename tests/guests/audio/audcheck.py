"""The audio rig's checks: pure functions over the texts a reading gives
(the guest's G lines on COM1 and the host's own record). run_audg.py
calls evaluate(); test_audcheck.py holds each row to a made-up reading and
to altered copies that must fail.

A row is {"check", "verdict" (PASS, FAIL or NOTREAD), "why"}.
"""

import re

IGNORED_LIBUSB = "libusb_kernel_driver_active: -12 [NOT_SUPPORTED]"
SECONDS = 5
RDC_ROOT_HUB = r"USB\RDCUXHCI_ROOT_HUB"
RDC_X4_PARENT = r"USB\RDCUXHCI_COMPOSITE&VID_041E&PID_3278"


def row(check, verdict, why):
    return {"check": check, "verdict": verdict, "why": why}


def _lines(com):
    out = []
    for l in com:
        l = l.strip()
        i = l.find("G ")
        if i >= 0:
            out.append(l[i:])
    return out


def _last(lines, prefix):
    for l in reversed(lines):
        if l.startswith(prefix):
            return l
    return None


def _field(line, name, conv=str):
    if line is None:
        return None
    m = re.search(r"(?:^|\s)%s=(\S*)" % re.escape(name), line)
    if not m:
        return None
    try:
        return conv(m.group(1))
    except ValueError:
        return None


def evaluate(system, direction, t, host_stack=None):
    """system: '98se' or 'xp'; direction: 'rec' (capture only) or 'both'
    (capture, then playback); t: {'com': lines, 'host': {...}, 'ended': bool}."""
    lines = _lines(t.get("com", []))
    host = t.get("host") or {}
    rows = []

    stage = _last(lines, "G STAGE ")
    rows.append(row("stage", "PASS" if _field(stage, "ok", int) == 1 else "FAIL", stage or "no G STAGE line"))
    controller = {"rdc-xhci": "rdcuxhci", "xhci98": "xhci98"}.get(host_stack)
    if controller or system == "98se":
        name = controller or "rdcuehci"
        prefix = "G FIND name=" + name
        f = _last(lines, prefix)
        rows.append(row("xhci-started" if controller else "ehci-started",
                        "PASS" if (_field(f, "started", int) or 0) >= 1 else "FAIL",
                        f or "no " + prefix + " line"))
    if host_stack == "rdc-xhci":
        for check, device_id in (("root-hub-started", RDC_ROOT_HUB),
                                 ("composite-started", RDC_X4_PARENT)):
            f = _last(lines, "G FIND id=" + device_id + " ")
            rows.append(row(check, "PASS" if (_field(f, "started", int) or 0) >= 1 else "FAIL",
                            f or "no start check for " + device_id))
    if system == "98se":
        setup = _last(lines, "G SETUP98 fail=")
        blocked = _last(lines, "G SETUP98 blocked ")
        legacy = _last(lines, "G AUDIO probes=skipped reason=setup-dialog")
        if _field(setup, "fail") == "probe-version" or (legacy and _last(lines, "G USAGE ")):
            rows.append(row("setup-98se", "FAIL", "audgd.exe lacks this rig's setup commands; rebuild it"))
        elif _field(setup, "fail") == "helper-error":
            rows.append(row("setup-98se", "FAIL", setup))
        elif setup or legacy:
            rows.append(row("setup-98se", "FAIL", blocked or setup or "the hardware dialog did not clear"))
        elif "G SETUP98 helper=ready" not in lines:
            rows.append(row("setup-98se", "FAIL", "no G SETUP98 helper=ready line"))
        else:
            settled = _last(lines, "G SETUP98 wait=x4 ")
            rows.append(row("setup-98se", "PASS" if _field(settled, "ready", int) == 1 else "FAIL",
                            settled or "no X4 setup wait completed"))
    if system != "98se":
        inst = _last(lines, "G INSTALL ok=")
        rows.append(row("install", "PASS" if inst and "ok=1" in inst else "FAIL",
                        inst or "no G INSTALL line (the INF's model by hand)"))
    audio = "uac2wdm" if host_stack == "xhci98" else "rdcuaud"
    f = _last(lines, "G FIND name=" + audio)
    rows.append(row("driver-started", "PASS" if (_field(f, "started", int) or 0) >= 1 else "FAIL",
                    f or "no G FIND line for " + audio))

    wave = _last(lines, "G WAVE ")
    oo, oi = _field(wave, "ours_out", int), _field(wave, "ours_in", int)
    rows.append(row("wave-devices", "PASS" if (oo or 0) >= 1 and (oi or 0) >= 1 else "FAIL",
                    wave or "no G WAVE line"))

    ro = _last(lines, "G REC device=")
    rr = _last(lines, "G REC prepare=")
    rs = _last(lines, "G REC peak=")
    wave_name = {"rdc-xhci": "(RDC)", "xhci98": "(wdm-free)"}.get(host_stack)
    ok = ((not wave_name or (ro and wave_name in ro)) and _field(ro, "open", int) == 0 and rr is not None and _field(rr, "done", int) == 1
          and _field(rr, "close", int) == 0 and _field(rr, "start", int) == 0
          and (_field(rr, "bytes", int) or 0) >= 0.9 * (_field(rr, "expected", int) or 1 << 30))
    rows.append(row("record", "PASS" if ok else "FAIL", "%s; %s" % (ro, rr)))
    rows.append(row("record-signal", "NOTREAD",
                    "nothing is connected to the input, so the samples are not judged: %s" % rs))

    if direction == "both":
        po = _last(lines, "G PLAY device=")
        pb = _last(lines, "G PLAY begin")
        pe = _last(lines, "G PLAY end")
        ok = (_field(po, "open", int) == 0 and _field(pb, "write", int) == 0 and pe is not None
              and _field(pe, "done", int) == 1 and _field(pe, "close", int) == 0)
        rows.append(row("play", "PASS" if ok else "FAIL", "%s; %s; %s" % (po, pb, pe)))
        rows.append(row("play-sound", "NOTREAD", "what reached the X4's output is not measured (no loopback)"))
        stall = host.get("play_stall")
        rows.append(row("play-stall", "FAIL" if stall else "PASS",
                        stall or "no 60 s silence of the guest with the tone's transfer outstanding"))
    else:
        rows.append(row("play", "NOTREAD", "a capture-only reading: no playback"))

    for name, line in (("record-time", rr), ("play-time", _last(lines, "G PLAY end"))):
        if line is not None:
            rows.append(row(name, "NOTREAD", "%d s of audio took %s ms in the guest (an emulator machine): %s"
                            % (SECONDS, _field(line, "ms"), line)))

    other = host.get("libusb_other") or []
    rows.append(row("host-libusb", "FAIL" if other or host.get("libusb_stopped") else "PASS",
                    "libusb lines in QEMU's error output: %d of the ignored line, %d other%s"
                    % (host.get("libusb_ignored", 0), len(other), (": " + other[0]) if other else "")))
    ended = bool(t.get("ended"))
    rows.append(row("end", "PASS" if ended else "FAIL", "G END seen" if ended else "no G END line"))
    return rows


def verdict(rows, ended):
    if any(r["verdict"] == "FAIL" for r in rows):
        return "FAIL"
    if not ended:
        return "INCOMPLETE"
    return "PASS"
