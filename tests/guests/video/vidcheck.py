"""The webcam rig's checks: pure functions over the texts a reading gives
(the guest's G lines on COM1 and the host's own record). run_vidg.py
calls evaluate(); test_vidcheck.py holds each row to a made-up reading and
to altered copies that must fail.

A row is {"check", "verdict" (PASS, FAIL or NOTREAD), "why"}.
"""

import re

RAW_BITS = {"YUY2": 16, "UYVY": 16, "NV12": 12, "I420": 12, "M420": 12, "Y800": 8}
IGNORED_LIBUSB = "libusb_kernel_driver_active: -12 [NOT_SUPPORTED]"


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


def _all(lines, prefix):
    return [l for l in lines if l.startswith(prefix)]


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


def luma_picture(lines):
    """The first frame's 40 x 30 luma samples from its G YROW lines, as
    bytes (row by row), or None when a row is missing or malformed."""
    rows = {}
    for l in lines:
        m = re.match(r"G YROW (\d+) ([0-9a-f]{80})$", l)
        if m:
            rows[int(m.group(1))] = bytes.fromhex(m.group(2))
    if sorted(rows) != list(range(30)):
        return None
    return b"".join(rows[r] for r in range(30))


def evaluate(system, size, t, controller="usb-ehci,id=xh"):
    """system: '98se', '2000' or 'xp'; size: (w, h) asked for; t: {'com':
    lines, 'host': {...}, 'ended': bool}. The controller is QEMU's device argument."""
    w, h = size
    lines = _lines(t.get("com", []))
    host = t.get("host") or {}
    fourcc = host.get("fourcc", "YUY2")
    if not isinstance(fourcc, str) or fourcc not in RAW_BITS:
        return [row("format", "FAIL", "unknown raw FourCC %r" % fourcc)]
    bits = RAW_BITS[fourcc]
    compression = fourcc.encode("ascii")[::-1].hex()
    ended = bool(t.get("ended"))
    rows = []

    stage = _last(lines, "G STAGE ")
    rows.append(row("stage", "PASS" if _field(stage, "ok", int) == 1 else "FAIL",
                    stage or "no G STAGE line"))

    if system == "98se" and controller.split(",", 1)[0] == "usb-ehci":
        f = _last(lines, "G FIND name=rdcuehci")
        rows.append(row("controller-driver", "PASS" if (_field(f, "started", int) or 0) >= 1 else "FAIL",
                        "rdc-usb-windows's rdcuehci.sys on the EHCI: %s" % (f or "no G FIND line")))

    f = _last(lines, "G FIND name=rdcuvdu")
    drv = [l for l in _all(lines, "G DRIVER ") if "rdcuvdu" in l.lower()]
    ok = (_field(f, "started", int) or 0) >= 1
    mismatch = host.get("usb_speed_mismatch")
    if mismatch and not ok:
        rows.append(row("usb-attach", "FAIL", mismatch))
    rows.append(row("install", "PASS" if ok else "FAIL",
                    "%s; %s" % (f or "no G FIND line for rdcuvdu", drv[-1] if drv else "no G DRIVER line")))

    show = _last(lines, "G SHOW ")
    cams = _all(lines, "G CAMNODE ")
    rows.append(row("camera-nodes", "PASS" if cams and (_field(show, "rdcuvdu_started", int) or 0) >= 1
                    else "FAIL",
                    "%d devnode(s) of the camera; %s" % (len(cams), show or "no G SHOW line")))

    filt = _last(lines, "G KS filter=")
    rows.append(row("filter", "PASS" if _field(filt, "filter", int) == 1 and _field(filt, "ours", int) == 1
                    else "FAIL", filt or "no G KS filter= line"))

    ranges = _last(lines, "G KS ranges=")
    adv = _field(ranges, "advertised", int)
    listed = any(re.match(r"G RANGE \d+ %s %dx%d " % (fourcc, w, h), line) for line in lines)
    if fourcc == "YUY2":
        listed = (_field(ranges, "yuy2", int) or 0) >= 1
    rows.append(row("ranges", "PASS" if adv == 1 and listed else "FAIL",
                    "%s (%s %dx%d wanted)" % (ranges or "no G KS ranges= line", fourcc, w, h)))

    inter = _last(lines, "G KS INTERSECT ")
    want = "%dx%d" % (w, h)
    ok = (inter is not None and _field(inter, "ok", int) == 1 and _field(inter, "format") == want
          and _field(inter, "bits", int) == bits and _field(inter, "compression") == compression
          and _field(inter, "sample", int) == w * h * bits // 8)
    rows.append(row("intersect", "PASS" if ok else "FAIL", inter or "no G KS INTERSECT line"))

    pin = _last(lines, "G KS PIN ")
    rows.append(row("pin", "PASS" if _field(pin, "result", int) == 0 else "FAIL", pin or "no G KS PIN line"))

    summ = _last(lines, "G KS frames=")
    frames = _field(summ, "frames", int)
    good = _field(summ, "good", int)
    each = _all(lines, "G FRAME ")
    rows.append(row("frames", "PASS" if frames and good == frames and len(each) == frames else "FAIL",
                    "%s; %s" % (summ or "no G KS frames= line", "; ".join(e[8:80] for e in each[:3]))))
    plaus = _field(summ, "plausible", int)
    pic = luma_picture(lines)
    spread = (max(pic) - min(pic)) if pic else None
    rows.append(row("content", "PASS" if frames and plaus == frames and pic is not None and spread > 0 else "FAIL",
                    "plausible %s frames %s of %s (not all zero, luma spread, 8 or more luma values); "
                    "first frame's 40x30 luma %s" % (fourcc, plaus, frames,
                                                     "spread %d" % spread if pic else "missing")))
    rows.append(row("close", "PASS" if _field(summ, "closed", int) == 1 and _last(lines, "G KS PASS") else "FAIL",
                    "STOP and the pin and filter closes: %s" % (_last(lines, "G KS PASS") or
                                                                _last(lines, "G KS FAIL") or "no verdict line")))

    mj = _field(ranges, "mjpg", int)
    rows.append(row("mjpeg", "NOTREAD", "MJPEG ranges offered by the driver: %s; no MJPEG frame is read by this "
                    "rig" % mj))

    if host.get("device"):
        other = host.get("libusb_other") or []
        rows.append(row("host-libusb", "FAIL" if other or host.get("libusb_stopped") else "PASS",
                        "libusb lines in QEMU's error output: %d of the ignored line (%s), %d other%s"
                        % (host.get("libusb_ignored", 0), IGNORED_LIBUSB, len(other),
                           (": " + other[0]) if other else "")))

    rows.append(row("end", "PASS" if ended else "FAIL", "G END seen" if ended else "no G END line"))
    return rows


def verdict(rows, ended):
    if any(r["verdict"] == "FAIL" for r in rows):
        return "FAIL"
    if not ended:
        return "INCOMPLETE"
    return "PASS"
