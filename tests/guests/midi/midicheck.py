"""The MIDI rig's pure half: one guest reading's checks, over the guest's
COM1 lines, the USB MIDI device model's trace and the host's own record.

Standard library only; test_midicheck.py checks it on the host with no
guest. run_midig.py writes what it read into <run>/result.json and calls
evaluate() a second time from `check`.

The guest program (midigd.c) writes its lines on COM1, each starting "G ".
The batch file (made by run_midig.py) writes "G WANT ..." lines the host
answers and a "G PHASE ..." line for each start. The model (mididev.py,
usb-wdm-free's midiemu.py with one OUT transfer held) writes JSON lines:
the events this rig adds are "held_out" and "held_cancelled", and the
input path's are "bulk_in_request", "bulk_in" and "cancelled". The power
leg's boundary is the model's own "power_mark" event, the guest's power
SysEx, done before the guest asks for the wake, so a cancellation is bound
to the request the device held before the suspend in the order the device
saw them, however late the host reads the guest's line; the last
"connected" event bounds that window to this connection, whose packet ids
an earlier connection's may repeat. The host's own power_mark, the
model's event count when it read the line, is kept as a note only.

Windows 98 SE and ME register no service: the INF's Loader9x section
writes NTMPDriver under the devnode's own driver key and the driver is
loaded through NTKERN and MMDEVLDR. Their installation is read from that
value (the guest's "G DEVICE ... ntmp="), not from an NT service.
"""

import re

# The engine gives an OUT transfer RDCUMD_OUT_MS (2,000) to end before it
# cancels it (src/class/midi/rdcumden.c, DrainOut), measured from the
# transfer's submission; the guest calls the STOP 500 ms after the write,
# so a STOP that found the transfer held returns about 1.5 to 2 s later,
# and the bound allows the cancel's round trip. A STOP that returns
# sooner did not drain the transfer.
STOP_MIN_MS = 1000
STOP_MAX_MS = 3000

PHASE1 = "G PHASE 1"
PHASE2 = "G PHASE 2"


def _lines(com):
    out = []
    for l in com:
        l = l.rstrip("\r\n \t")
        if l.startswith("G "):
            out.append(l)
    return out


def _last(lines, prefix):
    got = None
    for l in lines:
        if l.startswith(prefix):
            got = l
    return got


def _field(line, name, conv=str):
    """The value of name=... in a line, or None."""
    if line is None:
        return None
    m = re.search(r"(?:^|\s)%s=(\S+)" % re.escape(name), line)
    if m is None:
        return None
    try:
        return conv(m.group(1))
    except ValueError:
        return None


def _ports(lines):
    """: [(direction, index, name)] in the order the guest printed them."""
    out = []
    for l in lines:
        m = re.match(r"^G PORT (IN|OUT) (\d+): (.*)$", l)
        if m:
            out.append((m.group(1), int(m.group(2)), m.group(3).strip()))
    return out


def _events(model):
    return [e for e in model if isinstance(e, dict)]


def _ev(model, name):
    return [e for e in _events(model) if e.get("event") == name]


def row(check, verdict, why):
    return {"check": check, "verdict": verdict, "why": why}


def evaluate(system, manual, t):
    """The reading's rows: [(check, 'PASS'|'FAIL'|'NOTREAD', why)].
    system: '98se', 'me', '2000', 'xp' or 'xp64'; manual: the INF was picked by
    hand; t: {'com': lines, 'model': events, 'host': {...}, 'ended': bool}."""
    lines = _lines(t.get("com", []))
    model = _events(t.get("model", []))
    host = t.get("host", {}) or {}
    ended = bool(t.get("ended"))
    rows = []

    is9x = system in ("98se", "me")
    shape = t.get("shape", "lone")
    driver = {"lone": "rdcumidi", "ump": "rdcumidi",
              "umtab": "rdcuaud", "combo": "rdcuaud"}.get(shape)
    if driver is None:
        rows.append(row("shape", "FAIL", "unknown shape: " + str(shape)))
        driver = "unknown"
    dev = _last(lines, "G DEVICE ")
    service = _field(dev, "service")
    ntmp = _field(dev, "ntmp")
    problem = _field(dev, "problem", int)
    started = _field(dev, "started", int)
    svc = _last(lines, "G SVC ")
    ports = _ports(lines)
    port_line = _last(lines, "G PORTS ")
    loop = _last(lines, "G LOOP received=")
    loop_final = _last(lines, "G LOOP final=")
    stop = _last(lines, "G STOP reset=")
    power = _last(lines, "G POWER acpi=")
    hold_open = _last(lines, "G HOLD opened=")
    hold = _last(lines, "G HOLD gone=")

    if manual:
        rows.append(row("inf-staged", "NOTREAD",
                        "the INF was picked by hand (no SetupCopyOEMInf); the model line is the INF's"))
    else:
        # Every INF the leg staged: the class INF and, for umtab, rdcumidm.inf.
        stages = [l for l in lines if l.startswith("G STAGE ")]
        ok = bool(stages) and all(_field(l, "ok", int) == 1 for l in stages)
        rows.append(row("inf-staged", "PASS" if ok else "FAIL",
                        "; ".join(stages) or "no G STAGE line"))

    def bound9x():
        # Started, no problem, and the INF's Loader9x value in the
        # devnode's own driver key: 98 SE and ME register no service.
        return (started == 1 and problem == 0 and ntmp is not None
                and ntmp.lower() == driver + ".sys")

    if dev is None:
        rows.append(row("install", "FAIL",
                        "no G DEVICE line: " + (dev or "the guest printed none")))
        rows.append(row("driver-started", "FAIL", "no G DEVICE line"))
    else:
        if is9x:
            ok = bound9x()
            rows.append(row("install", "PASS" if ok else "FAIL",
                            "ntmp=%s problem=%s started=%s (9x has no service; the INF's "
                            "Loader9x writes NTMPDriver under the devnode's driver key)"
                            % (ntmp, problem, started)))
        else:
            rows.append(row("install", "PASS" if service is not None and service.lower() == driver else "FAIL",
                            "service=%s problem=%s started=%s" % (service, problem, started)))
        ok = problem == 0 and started == 1
        rows.append(row("driver-started", "PASS" if ok else "FAIL",
                        "status %s, problem %s, %s" % (_field(dev, "status"), problem,
                                                       "started" if started == 1 else "not started")))

    if is9x:
        rows.append(row("driver-service", "NOTREAD",
                        "9x loads the driver through the INF's Loader9x (NTMPDriver=%s); "
                        "it has no service" % (ntmp or "absent")))
    elif svc is None:
        rows.append(row("driver-service", "FAIL", "no G SVC line"))
    else:
        name = _field(svc, "name")
        image = _field(svc, "image")
        rows.append(row("driver-service", "PASS" if name and name.lower() == driver and image and
                        image.replace("/", "\\").lower().split("\\")[-1] == driver + ".sys" else "FAIL",
                        "service %s, image %s" % (name, image)))

    n_in = _field(port_line, "in", int)
    n_out = _field(port_line, "out", int)
    rows.append(row("ports-listed", "PASS" if (n_in or 0) >= 1 and (n_out or 0) >= 1 else "FAIL",
                    port_line or "no G PORTS line"))
    # This driver's names carry the RDC mark (AGENTS.md, Names); a real
    # device's name ("UM-ONE (RDC)") need not say MIDI; the system's MIDI
    # Mapper is a MIDI port but not this driver's.
    def ours(n):
        low = n.lower()
        return "(rdc)" in low and "wavetable" not in low

    names = [n for _, _, n in ports if ours(n)]
    names_in = [n for d, _, n in ports if d == "IN" and ours(n)]
    names_out = [n for d, _, n in ports if d == "OUT" and ours(n)]
    rows.append(row("port-name", "PASS" if names_in and names_out else "FAIL",
                    "MIDI port names: %s" % ("; ".join(names) if names else "none")))

    # QEMU's OHCI serves one asynchronous packet at a time: the input
    # request the device holds (usb-redir answers it only with data) blocks
    # every other transfer, so no OUT packet reaches the device (QEMU's
    # trace: usb_ohci_td_too_many_pending). Read as such when the guest
    # sent its notes, received none, and the device saw an input request
    # and no OUT transfer.
    ohci_blocked = (t.get("controller") == "ohci" and loop is not None
                    and _field(loop, "received", int) == 0 and _field(loop, "outputDone", int) == 1
                    and bool(_ev(model, "bulk_in_request")) and not _ev(model, "bulk_out")
                    and not _ev(model, "held_out")
                    and _field(loop_final, "cleanup") == "complete" and _field(loop_final, "errors", int) == 0)
    ohci_why = ("QEMU's OHCI serves one asynchronous packet at a time and the input request the device "
                "holds blocks every OUT transfer (no OUT reached the device)")
    if ohci_blocked:
        rows.append(row("loop", "NOTREAD", "%s; %s" % (ohci_why, loop)))
    elif loop is None or loop_final is None:
        rows.append(row("loop", "FAIL",
                        "no G LOOP received= or final= line (%s / %s)" % (loop, loop_final)))
    else:
        got = _field(loop, "received", int)
        want = _field(loop, "expected", int)
        errs = _field(loop, "errors", int)
        done = _field(loop, "outputDone", int)
        fgot = _field(loop_final, "final", int)
        ferrs = _field(loop_final, "errors", int)
        clean = _field(loop_final, "cleanup")
        ok = (got is not None and got == want and want > 0 and errs == 0 and done == 1
              and fgot == want and ferrs == 0 and clean == "complete"
              and _last(lines, "G LOOP PASS") is not None)
        rows.append(row("loop", "PASS" if ok else "FAIL",
                        "%s; %s" % (loop, loop_final)))

    # the case reached: the port opened and closed, the device held the
    # marker transfer, the guest sent the boundary after the close
    reached = (stop is not None and _field(stop, "reset", int) == 0 and _field(stop, "close", int) == 0
               and bool(_ev(model, "held_out")) and _field(_last(lines, "G STOP marked="), "marked", int) == 1)
    if reached and system == "2000" and t.get("controller") == "uhci":
        # QEMU's UHCI keeps an async OUT packet in flight after 2000's UHCD
        # has aborted it and written the next transfer into the same TD
        # (same address and token): the device never sees the cancel nor
        # any later OUT packet, so the STOP's return and the device's
        # cancel cannot be read on this controller (the drain's ABORT_PIPE
        # itself succeeds and ends the transfer within milliseconds)
        why = ("QEMU's UHCI keeps the held OUT packet after 2000's UHCD has aborted it and reused its "
               "TD, so the device sees no cancel; the guest's line: %s" % stop)
        rows.append(row("stop-returned", "NOTREAD", why))
        rows.append(row("stop-device-cancel", "NOTREAD", why))
    elif (ohci_blocked and stop is not None and _field(stop, "reset", int) == 0
          and _field(stop, "close", int) == 0 and _field(_last(lines, "G STOP marked="), "marked", int) == 1):
        why = "%s; the guest's line: %s" % (ohci_why, stop)
        rows.append(row("stop-returned", "NOTREAD", why))
        rows.append(row("stop-device-cancel", "NOTREAD", why))
    elif stop is None:
        rows.append(row("stop-returned", "FAIL", "no G STOP line"))
        rows.append(row("stop-device-cancel", "FAIL", "no G STOP line"))
    else:
        reset = _field(stop, "reset", int)
        ms = _field(stop, "ms", int)
        close = _field(stop, "close", int)
        closems = _field(stop, "closems", int)
        held = _field(stop, "held", int)
        # the reset's time or the close's, whatever the header: the system
        # may complete a SysEx into its own buffers before the device has
        # it (2000, XP), the reset (XP) or the close (2000) being the STOP
        # the held transfer meets; stop-device-cancel binds the device's
        # cancel to before the boundary sent after the close
        def in_time(r, m):
            return r == 0 and m is not None and STOP_MIN_MS <= m <= STOP_MAX_MS
        ok_time = in_time(reset, ms) or in_time(close, closems)
        ok = reset == 0 and ok_time and _last(lines, "G STOP PASS") is not None
        rows.append(row("stop-returned", "PASS" if ok else "FAIL",
                        "%s (want the reset's or the close's return within %d to %d ms, and the "
                        "guest's PASS line)"
                        % (stop, STOP_MIN_MS, STOP_MAX_MS)))
        held_ids = set(e.get("ident") for e in _ev(model, "held_out"))
        # a cancel counts only before the boundary the guest sends after the
        # STOP's close (the model's stop_mark): a later one is the removal's
        smarks = [i for i, e in enumerate(model) if e.get("event") == "stop_mark"]
        smark = smarks[0] if smarks else None
        cancelled = [e for i, e in enumerate(model)
                     if e.get("event") == "held_cancelled" and e.get("ident") in held_ids
                     and smark is not None and i < smark]
        rows.append(row("stop-device-cancel", "PASS" if held_ids and cancelled else "FAIL",
                        "the model held %d transfer(s) and saw %d cancelled before the STOP's boundary%s"
                        % (len(held_ids), len(cancelled), "" if smark is not None else " (no stop_mark)")))

    if power is None:
        rows.append(row("power", "FAIL", "no G POWER line: the guest did not read its power capabilities"))
    else:
        s3 = _field(power, "s3", int)
        acpi = _field(power, "acpi", int)
        if not s3 and acpi:
            rows.append(row("power", "NOTREAD",
                            "%s; %s: the system offers no standby (S1 to S3), so no device is put "
                            "into D3; PowerChangeState was not read"
                            % (power, _last(lines, "G PWRCAPS") or "no G PWRCAPS line")))
        elif not s3:
            rows.append(row("power", "NOTREAD",
                            "%s: the base has no ACPI (Standard PC), so a system standby puts no device "
                            "into D3; PowerChangeState was not read" % power))
        else:
            # The cancellation must end the input request the device
            # already held before the guest marked the boundary (the
            # model's own "power_mark" event: the guest's SysEx, done
            # before it asks for the wake and the suspend, in the order
            # the device saw it, whenever the host reads the request
            # line), and it must come before the note the guest read on
            # the same streams after the resume: a cancel from the
            # post-resume cleanup or from the later removal is another
            # request and is not this evidence. The host's own
            # power_mark is a note of when it read the line, not used.
            armed = _field(_last(lines, "G POWER armed="), "armed", int)
            marked = _field(_last(lines, "G POWER marked="), "marked", int)
            resumed = _last(lines, "G POWER resumed received=")
            rgot = _field(resumed, "received", int)
            rerr = _field(resumed, "errors", int)
            # Only this connection's events: QEMU numbers its packets per
            # connection, so an earlier boot's request can carry the same
            # ident as one of this boot's.
            starts = [i for i, e in enumerate(model) if e.get("event") == "connected"]
            first = starts[-1] if starts else 0
            marks = [i for i, e in enumerate(model) if i >= first and e.get("event") == "power_mark"]
            mark = marks[-1] if marks else None
            before = model[first:mark] if mark is not None else []
            requested = [e.get("ident") for e in before
                         if e.get("event") == "bulk_in_request"]
            settled = set(e.get("ident") for e in before
                          if e.get("event") in ("bulk_in", "cancelled"))
            pending = [i for i in requested if i is not None and i not in settled]
            cancels = [i for i, e in enumerate(model)
                       if i >= first and e.get("event") == "cancelled" and e.get("ident") in pending]
            echoes = [i for i, e in enumerate(model)
                      if mark is not None and i >= mark and e.get("event") == "bulk_in"
                      and (e.get("length") or 0) > 0]
            during = bool(cancels) and bool(echoes) and min(cancels) < min(echoes)
            ok = (mark is not None and armed == 1 and marked == 1 and rgot is not None and rgot >= 3
                  and rerr == 0 and bool(pending) and during
                  and "G SUSPEND" in lines and "G RESUMED" in lines
                  and "G POWER PASS" in lines)
            rows.append(row("power", "PASS" if ok else "FAIL",
                            "%s; armed=%s; the device held %d input request(s) before the "
                            "wake, %d ended before the resumed note (%s) reached the guest"
                            % (power, armed, len(pending), len(cancels),
                               (resumed or "no G POWER resumed line"))))

    if hold_open is None or hold is None:
        rows.append(row("remove", "FAIL",
                        "no G HOLD opened= and gone= lines (%s / %s)" % (hold_open, hold)))
    else:
        opened = _field(hold_open, "opened", int)
        gone = _field(hold, "gone", int)
        inclose = _field(hold, "inclose", int)
        outclose = _field(hold, "outclose", int)
        ms = _field(hold, "ms", int)
        # the ports gone once the streams have closed (on 2000 only then:
        # PortCls is not told of a surprise removal, record 0020, q. 779)
        after = _field(hold, "after", int)
        how = _field(hold, "how")
        left_ok = how in ("count", "left")
        closems = _field(hold, "closems", int)
        disc = _ev(model, "disconnected")
        # a stream the system closed with the departed device answers
        # MMSYSERR_NODRIVER (6) on XP: the close returned
        ok = (host.get("removed") and opened == 1 and gone == 1 and inclose in (0, 6) and outclose in (0, 6)
              and ms is not None and ms < 30000 and after == 1 and left_ok
              and closems is not None and closems < 30000 and bool(disc)
              and _last(lines, "G HOLD PASS") is not None)
        rows.append(row("remove", "PASS" if ok else "FAIL",
                        "%s; %s; host removed the device %s; the model %s"
                        % (hold_open, hold, "yes" if host.get("removed") else "no",
                           "saw the disconnect" if disc else "saw no disconnect")))

    rows.append(row("end", "PASS" if ended else "FAIL",
                    "G END seen" if ended else "no G END line: the guest did not finish"))

    if system == "98se":
        # The 98 SE leg's own reading: the INF's [Manufacturer] line is
        # decorated (Models,NTx86.5.1,NTamd64). A started devnode whose
        # driver key holds the Loader9x NTMPDriver means 98 SE read the
        # line and bound the driver from it; no driver means it did not
        # (or the install failed for another reason, which the install
        # row shows). 98 SE writes no service, so none is required.
        bound = bound9x()
        rows.append(row("98se-manufacturer", "PASS" if bound else "FAIL",
                        "the decorated [Manufacturer] line: the driver %s from the INF on 98 SE "
                        "(ntmp=%s, started=%s)" % ("bound" if bound else "did not bind",
                                                   ntmp, started)))

    if shape == "ump":
        setting = _last(lines, "G UMP setting=")
        rows.append(row("ump-setting", "PASS" if _field(setting, "setting", int) == 1
                        and _field(setting, "ok", int) == 1 else "FAIL",
                        setting or "no device-key setting readback"))
        alt = any(e.get("event") == "alternate" and e.get("interface") == 0
                  and e.get("alternate") == 1 for e in model)
        gtb = any(e.get("event") == "control" and e.get("request") == 6
                  and e.get("request_type") == 0x81 and e.get("value") == 0x2601
                  and e.get("index") == 0 and e.get("status") == 0
                  and e.get("actual") == 18 for e in model)
        discovery = (any(e.get("filters", 0) & 1 for e in
                         _ev(model, "ump_endpoint_discovery")) and
                     any(e.get("block") in (0, 255) and e.get("filters", 0) & 3 == 3
                         for e in _ev(model, "ump_function_discovery")))
        rows.append(row("ump-discovery", "PASS" if alt and gtb and discovery else "FAIL",
                        "alternate 1=%s GTB=%s endpoint and block discovery=%s" % (alt, gtb, discovery)))
    return rows


def passed(rows):
    return all(r["verdict"] in ("PASS", "NOTREAD") for r in rows)


def verdict(rows, ended):
    """PASS when every row passed or was not read and the reading ended;
    FAIL when a row failed or the reading did not end."""
    if any(r["verdict"] == "FAIL" for r in rows):
        return "FAIL"
    if not ended:
        return "INCOMPLETE"
    return "PASS" if passed(rows) else "FAIL"
