# Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
"""Host checks for the RDC camera viewer's logs and snapshot."""

from collections import Counter
import re
import struct

from vidcheck import row
from viewcrash import POWEROFF_SECONDS

BOOTS_9X = {
    "95": ("setup", "b1"),
    "98se": ("setup", "b1", "b2", "b3"),
    "me": ("setup", "b1", "b2", "b3"),
}
REFERENCES = {"bmp": (24, 16), "jpg": (32, 24)}
XP_PCI_PREFIX = "PCI\\"
XP_ROOT_HUB_PREFIX = "USB\\RDCUEHCI_ROOT_HUB\\"
MAPPER = re.compile(r"(?:^|,\s*)0:[^,]*\bWDM (?:Image Capture|Video for Windows Capture)\b", re.I)

SYSTEM_FILES = ("STREAM.SYS", "KS.SYS", "KSUSER.DLL", "VFWWDM32.DLL", "VFWWDM.DRV")
SETUP_LOG_NAMES = ("setupapi", "setupx", "setuplog", "windows-setuplog")
CAMERA_SETUP = re.compile(r"\brdcuvdu\.(?:inf|sys)\b|\bvid_046d&pid_094c\b", re.I)
BINDING = re.compile(r"G BIND id=([^|]+)\|Driver=([^|]*)\|DevLoader=([^|]*)"
                     r"\|NTMPDriver=([^|]*)\|InfPath=([^|]*)\|InfSection=([^|]*)")
CAMNODE = re.compile(r"G CAMNODE service=\S* ntmp=\S* problem=(\d+) status=([\da-fA-F]{8})"
                     r" started=([01]) cr=(\d+) desc=.* id=(\S+)")


def prompt_poweroff(boot):
    shutdown = boot.get("shutdown")
    event, exit_time = boot.get("shutdown_seconds"), boot.get("exit_seconds")
    return (boot.get("poweroff_requested") is True
            and isinstance(shutdown, dict)
            and shutdown.get("guest") is True and shutdown.get("reason") == "guest-shutdown"
            and type(boot.get("code")) is int and boot["code"] == 0
            and boot.get("monitor_ready") is True and boot.get("monitor_finished") is True
            and "monitor_error" in boot and boot["monitor_error"] is None
            and "unexpected_reset" in boot and boot["unexpected_reset"] is None
            and type(event) in (int, float) and type(exit_time) in (int, float)
            and 0 <= event <= exit_time <= POWEROFF_SECONDS)


def poweroff_checks(system, receipts):
    required = BOOTS_9X[system]
    if not isinstance(receipts, list) or any(not isinstance(boot, dict) for boot in receipts):
        return [row("guest-exit", "FAIL", "invalid 9x boot shutdown receipts")]
    found = tuple(boot.get("boot") for boot in receipts)
    checks = []
    if found != required:
        checks.append(row("guest-exit", "FAIL", f"required boots {required}, found {found}"))
    for boot in receipts:
        passed = boot.get("unexpected") is False and prompt_poweroff(boot)
        checks.append(row("guest-exit", "PASS" if passed else "FAIL",
                          f"{boot.get('boot')}: exit={boot.get('code')}, SHUTDOWN={boot.get('shutdown')}, "
                          f"request observed={boot.get('poweroff_requested')}, "
                          f"event at {boot.get('shutdown_seconds')} s, exit at {boot.get('exit_seconds')} s, "
                          f"monitor ready={boot.get('monitor_ready')}, finished={boot.get('monitor_finished')}, "
                          f"error={boot.get('monitor_error')}, RESET={boot.get('unexpected_reset')}"))
    return checks


def fields(text):
    """An incomplete or ambiguous log cannot satisfy a result row."""
    result = {}
    for line in text.splitlines():
        if not line.strip():
            continue
        key, sep, value = line.partition("=")
        if not sep or key in result or "\x00" in line:
            return {}
        result[key] = value.strip()
    return result


def dimensions(value, pattern):
    match = re.fullmatch(pattern, value)
    return tuple(map(int, match.groups())) if match else ()


def picture(data):
    """Validate a Windows RGB snapshot and measure actual pixels, excluding padding."""
    if len(data) < 54 or data[:2] != b"BM":
        raise ValueError("missing bitmap file header")
    size, reserved, offset, header, width, height, planes, bits, compression, length = (
        struct.unpack_from("<IIIIiiHHII", data, 2))
    if (size != len(data) or reserved or header < 40 or offset < 14 + header
            or not 0 < width <= 8192 or not 0 < abs(height) <= 8192
            or planes != 1 or bits not in (8, 16, 24, 32)
            or compression not in ((0, 3) if bits in (16, 32) else (0,))):
        raise ValueError("invalid or unsupported bitmap layout")
    stride = (width * bits + 31) // 32 * 4
    pixels_size = stride * abs(height)
    if offset + pixels_size != size or length not in (0, pixels_size):
        raise ValueError("bitmap pixel data length does not match the header")
    channels = []
    if compression == 3 or bits == 16:
        if compression == 3:
            if offset < 66 or 40 < header < 52:
                raise ValueError("missing bitmap channel masks")
            masks = struct.unpack_from("<III", data, 54)[::-1]  # B, G, R
        else:
            masks = (0x001f, 0x03e0, 0x7c00)
        used = 0
        for mask in masks:
            if not mask or mask >= 1 << bits or mask & used:
                raise ValueError("invalid bitmap channel masks")
            shift = (mask & -mask).bit_length() - 1
            maximum = mask >> shift
            if maximum & (maximum + 1):
                raise ValueError("noncontiguous bitmap channel mask")
            channels.append((mask, shift, maximum))
            used |= mask
    palette = []
    if bits == 8:
        count = struct.unpack_from("<I", data, 46)[0] or 256
        start = 14 + header
        if count > 256 or start + count * 4 > offset:
            raise ValueError("invalid bitmap palette")
        palette = [data[i:i + 3] for i in range(start, start + count * 4, 4)]
    levels = set()
    step = bits // 8
    for y in range(abs(height)):
        start = offset + y * stride
        for p in range(start, start + width * step, step):
            if channels:
                value = int.from_bytes(data[p:p + step], "little")
                b, g, r = (((value & mask) >> shift) * 255 // maximum for mask, shift, maximum in channels)
            elif palette:
                if data[p] >= len(palette):
                    raise ValueError("bitmap pixel outside the palette")
                b, g, r = palette[data[p]]
            else:
                b, g, r = data[p:p + 3]
            luma = (29 * b + 150 * g + 77 * r) >> 8
            levels.add(luma)
    return (width, abs(height), bits), max(levels) - min(levels), len(levels)


def install_checks(system, logs, lines):
    folder, cabinet = ("WIN98", "DRIVER20.CAB") if system == "98se" else ("WIN9X", "DRIVER7.CAB")
    media = next((line for line in lines if re.fullmatch(
        rf"G MEDIA source=[A-Z]:\\{folder} cabinet={re.escape(cabinet)}", line)), "")
    yield row("setup-media", "PASS" if media else "NOTREAD", media or "no matching CD location reported")

    for stage in ("pre", "plug", "post"):
        evidence = logs.get("install-" + stage, "").splitlines()
        for name in SYSTEM_FILES:
            prefix = "SYSTEM32\\DRIVERS" if name.endswith(".SYS") else "SYSTEM"
            records = [line for line in evidence if line.startswith(f"G FILE {prefix}\\{name} ")]
            reading = records[0] if len(records) == 1 else ""
            match = re.fullmatch(r".+ present bytes=(\d+) version=(\d+\.\d+\.\d+\.\d+)", reading)
            verdict = "PASS" if match and int(match[1]) > 0 else "NOTREAD"
            yield row(f"{stage}-{name.lower()}", verdict, reading or "file evidence missing or ambiguous")

        bindings = [m for line in evidence if (m := BINDING.fullmatch(line))
                    and ("&mi_00" in m[1].lower() or m[4].lower() == "rdcuvdu.sys")]
        states = {m[5].lower(): m for line in evidence if (m := CAMNODE.fullmatch(line))}
        registry = " / ".join(m[0][7:] for m in bindings)
        verdict = "NOTREAD"
        if bindings and all(all(m.groups()) for m in bindings):
            bound = all(m[3].lower() == "*ntkern" and m[4].lower() == "rdcuvdu.sys" for m in bindings)
            verdict = "PASS" if bound else "FAIL"
        yield row(f"{stage}-camera-registry", verdict, registry or "camera interface driver key not read")

        cm = [states[m[1].lower()] for m in bindings if m[1].lower() in states]
        verdict = "NOTREAD"
        if cm and len(cm) == len(bindings) and all(m[4] == "0" for m in cm):
            started = all(m[1] == "0" and int(m[2], 16) & 8 and m[3] == "1" for m in cm)
            verdict = "PASS" if started else ("FAIL" if stage == "post" else "NOTREAD")
        status = " / ".join(f"id={m[5]} status={m[2]} problem={m[1]} started={m[3]} cr={m[4]}" for m in cm)
        yield row(f"{stage}-camera-cm", verdict, status or "camera interface CM status not read")

        found = [name for name in SETUP_LOG_NAMES if logs.get(f"{name}-{stage}", "").strip()]
        camera_logs = []
        if stage != "pre":
            for name in found:
                before = f"{name}-pre"
                baseline_known = before in logs or any(line.startswith(f"E0 LOG-MISSING {before} ") for line in lines)
                if baseline_known:
                    new_lines = Counter(logs[f"{name}-{stage}"].splitlines()) - Counter(logs.get(before, "").splitlines())
                    if any(CAMERA_SETUP.search(line) for line in new_lines):
                        camera_logs.append(f"{name}-{stage}")
        if camera_logs:
            reason = "new camera entries since pre-plug: " + ", ".join(camera_logs)
        elif found:
            reason = ("baseline: " if stage == "pre" else "no new camera entries confirmed: ") + ", ".join(found)
        else:
            reason = "no Setup log contents returned"
        yield row(f"{stage}-setup-logs", "PASS" if camera_logs else "NOTREAD", reason)

    probe = [line for line in lines if re.fullmatch(
        r"G KS filter=[01] interfaces=\d+(?: ours=[01])?(?: (?:open_)?error=\d+)?", line)]
    verdict = "NOTREAD"
    if len(probe) == 1:
        verdict = "PASS" if re.fullmatch(r"G KS filter=1 interfaces=[1-9]\d* ours=1 open_error=0", probe[0]) else "FAIL"
    yield row("ks-filter", verdict, probe[0] if len(probe) == 1 else "filter probe missing or ambiguous")


def evaluate(system, frames, logs, snapshot, lines, host, jpeg=b""):
    checks = []

    def check(name, passed, why):
        checks.append(row(name, "PASS" if passed else "FAIL", why))

    listing = fields(logs.get("viewer-list", ""))
    devices = listing.get("devices", "")
    if system == "95":
        check("viewer-start-list", set(listing) == {"devices"} and "G VIEW EXIT list 0" in lines,
              "devices=" + devices)
    else:
        check("vfw-mapper", set(listing) == {"devices"} and MAPPER.search(devices)
              and "G VIEW EXIT list 0" in lines,
              "devices=" + devices)
        if system in ("98se", "me"):
            check("controller-start", any(re.match(r"G FIND name=rdcuehci started=[1-9]\d*\b", l)
                                          for l in lines), "rdcuehci started before the camera plug")
            checks.extend(install_checks(system, logs, lines))
        if system == "xp" or host.get("mode_2000"):
            expected = {"rdc": "rdcuehci", "inbox": "usbehci"}.get(host.get("mode_2000"), "(rdcuehci|usbehci)")
            controller = [line for line in lines if re.match(rf"G FIND name={expected} ", line)]
            if system == "xp":
                before_plug = lines[:next((i for i, line in enumerate(lines)
                                           if line.startswith("E0 WANT plug ")), len(lines))]
                root_hub = [line for line in before_plug if line.startswith("G FIND name=rdcuehci ")
                            and line.endswith(" id_prefix=" + XP_ROOT_HUB_PREFIX)]
                if any(line.startswith("G FIND name=rdcuehci ") for line in controller):
                    check("root-hub-start", "G VIEW root-hub-start=failed" not in lines
                          and any(re.search(r"\bstarted=[1-9]\d*\b", line) for line in root_hub),
                          ", ".join(root_hub) or "RDC root hub start unreported before plug")
                controller = [line for line in before_plug if line.startswith("G FIND name=usbehci ")
                              or (line.startswith("G FIND name=rdcuehci ")
                                  and line.endswith(" id_prefix=" + XP_PCI_PREFIX))]
            check("controller-start", "G VIEW ehci-start=failed" not in lines
                  and any(re.search(r"\bstarted=[1-9]\d*\b", line) for line in controller),
                  ", ".join(controller) or "EHCI start unreported")
        camera_start = [line for line in lines if line.startswith("G FIND name=rdcuvdu ")]
        check("camera-start", any(re.match(r"G FIND name=rdcuvdu started=[1-9]\d*\b", line)
                                  for line in camera_start), "; ".join(camera_start) or "rdcuvdu start unreported")
        test = fields(logs.get("viewer-test", ""))
        for key in ("connect", "preview"):
            value = test.get(key, "")
            check(key, value == "ok", value or "missing")
        count = test.get("frames", "")
        last = test.get("lastbytes", "")
        check("frames", count.isdecimal() and int(count) >= frames and last.isdecimal() and int(last) > 0,
              "frames=%s (wanted %d), lastbytes=%s" % (count, frames, last))
        fmt = dimensions(test.get("format", ""), r"(\d+)x(-?\d+)\s+\d+\s+\S+.*")
        try:
            bmp, spread, levels = picture(snapshot)
            check("snapshot-size", bool(fmt) and bmp[:2] == (fmt[0], abs(fmt[1])),
                  "bitmap=%s format=%s" % (bmp, test.get("format", "")))
            simulated = host.get("device") == "uvcsim"
            min_levels = min(8, bmp[0] * bmp[1]) if simulated else 2
            min_spread = 8 if simulated else 1
            check("snapshot-content", spread >= min_spread and levels >= min_levels,
                  f"pixel luma spread={spread} (wanted {min_spread}), distinct levels={levels} (wanted {min_levels})")
            size = re.search(r"\bbytes=(\d+)$", test.get("snapshot", ""))
            check("snapshot-bytes", bool(size) and int(size[1]) == len(snapshot), "bytes=%d" % len(snapshot))
            check("snapshot-reopen", dimensions(test.get("view", ""), r"(\d+)x(\d+)x(\d+)") == bmp,
                  "view=" + test.get("view", ""))
        except ValueError as exc:
            check("snapshot", False, str(exc))
        if fmt and test["format"].split()[2].upper() == "MJPG":
            jpeg_size = re.fullmatch(r"ok bytes=(\d+)", test.get("jpeg", ""))
            check("jpeg-sidecar", jpeg.startswith(b"\xff\xd8") and jpeg.endswith(b"\xff\xd9")
                  and jpeg_size and int(jpeg_size[1]) == len(jpeg), "JPEG bytes=%d" % len(jpeg))
        check("viewer-test-result", test.get("result") == "PASS" and "G VIEW EXIT test 0" in lines,
              test.get("result", "missing"))
        checks.append(row("viewer-ui", "NOTREAD", host.get("viewer_ui_evidence", "no /test screenshot saved")))
        if host.get("device") == "uvcsim":
            events = set(host.get("model_events", ()))
            why = host.get("model_trace_error") or ", ".join(sorted(events))
            if not why:
                why = ("plug requested with no model events read" if "E0 WANT plug uvcsim" in lines
                       else "guest did not request a camera plug")
            check("model-stream", {"connected", "commit", "stream_start", "frame"} <= events,
                  why)
        if host.get("device") == "brio":
            check("host-libusb", not host.get("libusb_other") and not host.get("libusb_stopped"),
                  "%s ignored; %s other" % (host.get("libusb_ignored"), host.get("libusb_other")))
    for kind, size in REFERENCES.items():
        log = fields(logs.get("viewer-" + kind, ""))
        view = log.get("view", "")
        found = dimensions(view, r"(\d+)x(\d+)x(\d+)")
        reason = log.get("reason", "")
        if ((system, kind) == ("95", "jpg") and view == "fail" and log.get("result") == "FAIL"
                and reason.startswith(("OLE JPEG ", "The OLE picture library "))
                and "G VIEW EXIT jpg 1" in lines):
            checks.append(row("view-jpg", "NOTREAD", reason))
        else:
            # OleLoadPicture can return a palettized bitmap on 98 SE and ME.
            depths = (24,) if kind == "bmp" else (4, 8, 15, 16, 24, 32)
            check("view-" + kind, found[:2] == size and found[2] in depths and log.get("result") == "PASS"
                  and ("G VIEW EXIT %s 0" % kind) in lines, "view=" + view + (" " + reason if reason else ""))
    check("end", "G VIEW END" in lines and "E0 END" in lines, "viewer leg completed")
    returned = host.get("exchange_files", ())
    exchange_ok = "LIST.TXT" in returned and "G VIEW exchange=missing" not in lines
    check("exchange", exchange_ok, "read back: " + ", ".join(returned) if exchange_ok else
          "no verified LIST.TXT read back from the exchange disk")
    return checks
