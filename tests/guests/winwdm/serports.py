"""Guest batch and evidence checks for the shipped VCOMM Ports child."""

import hashlib
import os
import re
import time


FILES = ("rdcuser.sys", "rdcuser9.inf", "rdcusrpd.vxd", "rdcusrss.exe", "port16.exe")
CHILD = "RDCUSER\\PORT\\"
PARENT = "USB\\VID_0403&PID_6001\\"


def batch(native=False):
    session = r"\WINDOWS\WINWDM\RDCUSRSS.EXE"
    start = r"\WINDOWS\COMMAND\START.EXE /W"
    delay = r"\WINDOWS\COMMAND\CHOICE.COM /C:Y /N /T:Y,20 >NUL"
    lines = ["@ECHO OFF", session + " note RUN-BEGIN >COM1", ":PORTWAIT",
             session + r" ports PRE \E0\SELECT.BAT >COM1",
             r"IF EXIST \E0\SELECT.BAT GOTO SESSION",
             delay, "GOTO PORTWAIT", ":SESSION",
             r"CALL \E0\SELECT.BAT", session + " wait %RP% 10 >COM1",
             "IF ERRORLEVEL 1 GOTO PORTWAIT", session + " sess %RP% >COM1",
             r"IF EXIST \PORT16.DON DEL \PORT16.DON",
             r"IF EXIST \PORT16.LOG DEL \PORT16.LOG",
             r"ECHO SERPORTS WIN16 BEGIN >COM1",
             start + r" \WINDOWS\WINWDM\PORT16.EXE %RP%",
             r"IF EXIST \PORT16.LOG TYPE \PORT16.LOG >COM1",
             r"IF EXIST \PORT16.DON ECHO SERPORTS WIN16 DONE >COM1",
             session + " gone %RP% >COM1", session + " ports AFTER >COM1",
             session + " note RUN-END >COM1"]
    if native:
        # Win98 FE's DOS box can fail writes to COM1 on this base.
        e9 = r"\WINDOWS\WINWDM\RDE9.COM "
        converted = []
        for line in lines:
            if line == session + " gone %RP% >COM1":
                converted += [e9 + "SERPORTS PULL-WAIT",
                              r"\WINDOWS\COMMAND\CHOICE.COM /C:Y /N /T:Y,60 >NUL",
                              session + r" wait %RP% 120 >\E0\SERPORTS.LOG",
                              e9 + r"-f \E0\SERPORTS.LOG"]
            elif line == session + " wait %RP% 10 >COM1":
                converted += [line[:-6] + r" >\E0\SERPORTS.LOG",
                              "IF ERRORLEVEL 1 GOTO PORTRETRY", e9 + r"-f \E0\SERPORTS.LOG"]
            elif line == "IF ERRORLEVEL 1 GOTO PORTWAIT":
                continue
            elif line.endswith(" >COM1"):
                condition = " ".join(line.split()[:3]) + " " if line.startswith("IF EXIST ") else ""
                converted += [line[:-6] + r" >\E0\SERPORTS.LOG",
                              condition + e9 + r"-f \E0\SERPORTS.LOG"]
            else:
                converted.append(line)
        lines = converted + ["GOTO PORTEND", ":PORTRETRY",
                             e9 + r"-f \E0\SERPORTS.LOG", "GOTO PORTWAIT", ":PORTEND"]
    return "\n".join(lines) + "\n"


def drive(d, seconds):
    """Wait for Setup and the serial session, including a failed or slow bind."""
    deadline = time.monotonic() + seconds
    next_shot = next_wizard = 0
    number = 0
    previous = None
    manager_shown = False
    log = d.debug if d.native_ports else d.serial
    while time.monotonic() < deadline:
        d.alive()
        d.tick()
        now = time.monotonic()
        if now >= next_shot:
            number += 1
            d.shot("ser-ports-%03d" % number)
            next_shot = now + 30
        if "SR RUN-END" in log():
            return True
        if not d.native_ports and not manager_shown and now >= deadline - 45:
            serial = log().replace("\r", "")
            rows = child_rows(snapshot(serial, "PRE"))
            if "SR OPEN " not in serial and any(bound(row) and started(row) is None for row in rows.values()):
                d.run_box("control sysdm.cpl,,1")
                d.pause(5)
                d.shot("ser-ports-device-manager")
                manager_shown = True
        if (not d.native_ports and not manager_shown and now >= next_wizard and
                CHILD in d.debug().upper() and "SR ECHO " not in log()):
            previous = wizard_page(d, previous)
            next_wizard = now + 12
        d.pause(2)
    return False


def wizard_page(d, previous):
    """Use the older installer rig's dialog fingerprints and keyboard path."""
    import uassetup

    installer = d.ports_installer
    ppm = os.path.join(d.run, "ports-look.ppm")
    try:
        if not d.qmp("screendump", filename=ppm):
            return previous
        w, h, rgb = installer.read_ppm(ppm)
    except (OSError, ValueError) as e:
        d.say("Ports wizard screen: %s" % e)
        return previous
    finally:
        if os.path.isfile(ppm):
            os.remove(ppm)

    box = installer.is_box(w, h, rgb)
    wizard = uassetup.wizard_frame(installer, w, h, rgb)
    dialog = uassetup.dialog_run(installer, w, h, rgb)
    if not dialog or not (250 <= dialog[2] <= 470):
        return previous
    if installer.region_hash(w, rgb, (55, 85), (170, 455)) == uassetup.SEARCH_PAGE:
        d.shot("ser-ports-wizard-search-%06d" % time.monotonic())
        return previous
    fingerprint = hashlib.sha256(rgb).hexdigest()
    if previous and previous[0] == fingerprint:
        return previous
    if (box or wizard or
            (previous is None and 380 <= dialog[2] <= 390 and dialog[0] < 100)):
        key = "ret"
    elif previous and previous[2] == "ret" and dialog != previous[1]:
        # The install/copy dialog opens over the previous hardware page.
        key = "source"
    else:
        return previous
    d.shot("ser-ports-wizard-%06d" % time.monotonic())
    d.say("Ports wizard: " + ("driver source folder, Enter" if key == "source" else "Enter"))
    if key == "source":
        d.g.q.type(r"\WINDOWS\INF\OTHER", 0.2)
    d.sendkey("ret")
    return fingerprint, dialog, key


def snapshot(serial, phase):
    begin = "SERPORTS " + phase + " BEGIN"
    end = "SERPORTS " + phase + " END"
    for block in reversed(serial.split(begin)[1:]):
        data, marker, _ = block.partition(end)
        if marker and re.search(r"^ENUM rc=0$", data, re.M):
            return data.strip("\n")
    return None


def child_rows(data):
    if data is None:
        return {}
    return {name.upper(): body.partition("\nENUM rc=")[0]
            for name, _, body in (block.partition("\n") for block in ("\n" + data).split("\nDEV ")[1:])
            if name.upper().startswith(CHILD)}


def child_status(row):
    status = re.search(r"^STATUS (\d+) problem=(\d+)$", row, re.M)
    if status:
        return int(status[1]), int(status[2])
    values = []
    for name in ("StatusFlags", "Problem"):
        value = re.search(r"^VALUE " + name + r" type=[34] data=([0-9a-f]{2}|[0-9a-f]{4}|[0-9a-f]{8})$", row, re.M | re.I)
        values.append(int.from_bytes(bytes.fromhex(value[1]), "little") if value else None)
    return tuple(values)


def started(row):
    flags, problem = child_status(row)
    return None if flags is None or problem is None else bool(flags & 8 and problem == 0)


def bound(row):
    return all(re.search(pattern, row, re.M | re.I) for pattern in (
        r"^VALUE Class type=1 data=Ports$",
        r"^VALUE Driver type=1 data=Ports\\\d+$",
        r"^CLASS-KEY .*\\CLASS\\PORTS\\\d+$",
        r"^VALUE DevLoader type=1 data=\*vcomm$",
        r"^VALUE PortDriver type=1 data=rdcusrpd\.vxd$",
    ))


def port_name(row):
    port = re.search(r"^VALUE PortName type=1 data=(COM\d+)$", row, re.M | re.I)
    return port[1].upper() if port else None


def evaluate(t, rc, native=False):
    debug = t.get("run-debugcon", "")
    serial = (debug if native else t.get("run-serial", "")).replace("\r", "")
    before, after = snapshot(serial, "PRE"), snapshot(serial, "AFTER")
    rows, later = child_rows(before), child_rows(after)
    active = {name: row for name, row in rows.items() if started(row)}
    identity, row = next(iter(active.items())) if len(active) == 1 else (
        next(iter(rows.items())) if len(rows) == 1 else ("", ""))
    port = port_name(row)
    ports_class = bool(port and bound(row))
    serial_map = before.partition("\nSERIALCOMM rc=")[2] if before else ""
    # A SERIALCOMM value need not use the driver's value name when VCOMM supplies it.
    map_seen = bool(port and re.search(r"^VALUE .* type=1 data=" + port + "$", serial_map, re.M | re.I))
    session = re.findall(r"^SR ECHO baud=(9600|115200) sent=4096 got=4096 .* bad=0 .* ok$", serial, re.M)
    echoed = set(session) == {"9600", "115200"}
    win16 = serial.partition("SERPORTS WIN16 BEGIN\n")[2].partition("SR GONE-")[0]
    removal = [line.upper() for line in debug.splitlines()
               if line.upper().startswith("WINWDM PNP: ")
               and ": REMOVE_DEVICE 00000000" in line.upper()
               and (CHILD in line.upper() or PARENT in line.upper())]
    child_remove = next((i for i, line in enumerate(removal) if identity and identity in line.upper()), None)
    parent_remove = next((i for i, line in enumerate(removal) if PARENT in line.upper()), None)
    traces = [line for line in debug.splitlines()
              if re.search(r"rdcusr|RDCUSER\\PORT|VID_0403&PID_6001|BusRelations", line, re.I)]
    checks, not_read, observed = [], [], []

    def check(what, result, missing):
        if result is None:
            not_read.append({"what": what, "why": missing})
        else:
            checks.append({"what": what, "passed": bool(result)})

    check("Ports child devnode created", bool(rows) if before is not None else None, "no complete Enum snapshot")
    check("Ports child started with problem code 0", bool(active) if active or (rows and all(started(body) is not None for body in rows.values())) else None,
          "no complete ConfigMg or registry status for the Ports child")
    refused = "rdcusrpd: hand-over refused" in debug
    registration = re.search(r"^rdcusrpd: .*Register_Port_Driver.*", debug, re.M | re.I)
    load_failure = next((line for line in traces if line.upper().startswith(("WINWDM", "VCOMM")) and
                         re.search(r"rdcusrpd\.vxd", line, re.I) and
                         re.search(r"(?:load|open).*failed|not loaded", line, re.I)), None)
    for name, body in rows.items():
        flags, problem = child_status(body)
        if not bound(body):
            outcome = "No shipped Ports binding on the Enum node and linked class key"
        elif port_name(body) and (echoed or started(body)):
            outcome = "Bound and named"
        elif refused and not port_name(body):
            outcome = "VxD ran and refused the hand-over; no COM name"
        elif registration and not port_name(body):
            outcome = "VxD registration traced; no COM name"
        elif load_failure:
            outcome = "Bound; VxD load failure traced"
        else:
            outcome = "Bound; VxD load and port-add outcome unavailable in the trace"
        observed.append({"what": name, "read": outcome, "status_flags": flags, "problem": problem,
                         "registry": body})
    if load_failure:
        observed.append({"what": "VxD load failure trace", "read": load_failure})
    if registration:
        observed.append({"what": "Stub registration trace", "read": registration[0]})
    check("Stub registered with VCOMM", False if refused or load_failure else True if ports_class and echoed else None,
          "no conclusive VCOMM registration trace or successful echo through the bound stub")
    check("Class Ports with COM number", ports_class if rows and active else None, "no started Ports child")
    check("SERIALCOMM with COM number", map_seen if port else None, "no started child with a COM number")
    check("Win32 session echo", echoed if "SR ECHO " in serial or "SR OPEN " in serial else None,
          "no session result in the COM1 log")
    check("Win16 OpenComm", bool(re.search(r"^WIN16 OPEN rc=\d+$", win16, re.M)) if re.search(
          r"^WIN16 OPEN rc=-?\d+$", win16, re.M) else None, "no OpenComm return in the COM1 log")
    check("Win16 echo", bool(re.search(r"^WIN16 RESULT rc=0$", win16, re.M)) if "SERPORTS WIN16 DONE" in win16 else None,
          "no completed Win16 probe")
    if native:
        _, pull, tail = serial.partition("SERPORTS PULL-WAIT")
        reopened = bool(port and re.search(r"^SR WAIT " + port + r" ok=1(?: |$)", tail, re.M))
        pulled = bool(pull)
    else:
        reopened = bool(re.search(r"^SR GONE-REOPEN ok=1(?: |$)", serial, re.M))
        pulled = "SR GONE-REOPEN-WAIT" in serial
    hotplug = "adapter taken away" in t.get("host-log", "") and "adapter replugged" in t.get("host-log", "")
    check("Same child and COM number after replug",
          identity in later and started(later[identity]) and port_name(later[identity]) == port and reopened
          if after is not None and port and pulled and hotplug else None,
          "no before and after reading across a confirmed unplug and replug")
    check("Child REMOVE_DEVICE before parent REMOVE_DEVICE",
          child_remove < parent_remove if child_remove is not None and parent_remove is not None else None,
          "no matched pair of completed removal IRPs in the debug log")
    if identity in active:
        observed.append({"what": "Started child instance and COM number", "read": str((identity, port))})
    if later:
        observed.append({"what": "Post-session child instances and COM numbers",
                         "read": str({name: port_name(body) for name, body in later.items()})})
    return {"checks": checks, "not_read": not_read, "observed": observed, "lines": traces,
            "passed": rc == 0 and not not_read and all(c["passed"] for c in checks)}


def selftest(ok):
    for native in (False, True):
        script = batch(native)
        targets = set(re.findall(r"\bGOTO (\w+)", script))
        ok("ser-ports: the %s batch retries discovery and has every branch label" %
           ("native" if native else "hosted"),
           targets <= set(re.findall(r"^:(\w+)$", script, re.M)) and
           "ports PRE" in script and "ports AFTER" in script and "wait %RP% 10" in script)
    absent = evaluate({}, 2)
    ok("ser-ports: every check is NOT_READ with no guest evidence",
       not absent["checks"] and len(absent["not_read"]) == 10 and not absent["passed"])
    row = ("\nDEV " + CHILD + "one\nSTATUS 8 problem=0\n"
           "VALUE Class type=1 data=Ports\nVALUE Driver type=1 data=Ports\\0001\n"
           "VALUE PortName type=1 data=COM4\nCLASS-KEY System\\Class\\Ports\\0001\n"
           "VALUE DevLoader type=1 data=*vcomm\nVALUE PortDriver type=1 data=rdcusrpd.vxd\n"
           "ENUM rc=0\nSERIALCOMM rc=0\nVALUE port type=1 data=COM4\n")
    serial = "SERPORTS PRE BEGIN\n" + row + "SERPORTS PRE END\n"
    def verdict(log):
        return {item["what"]: item["passed"] for item in evaluate({"run-serial": log}, 0)["checks"]}
    checks = verdict(serial)
    ok("ser-ports: child status, Ports class and matching SERIALCOMM have separate checks",
       len(checks) == 4 and all(checks.values()))
    checks = verdict(serial.replace("problem=0", "problem=10"))
    ok("ser-ports: a child with a problem code was created but did not start",
       checks["Ports child devnode created"] and not checks["Ports child started with problem code 0"])
    checks = verdict(serial.replace("STATUS 8", "STATUS 0"))
    ok("ser-ports: a zero problem code alone does not show START",
       not checks["Ports child started with problem code 0"])

    latest = serial.replace("STATUS 8 problem=0", "LOCATE rc=127\n"
                            "VALUE StatusFlags type=4 data=08000000\nVALUE Problem type=3 data=00")
    ok("ser-ports: reads the latest complete scan and the 95 Enum status fallback",
       verdict(serial.replace("STATUS 8", "STATUS 0") + latest + "SERPORTS PRE BEGIN\n")[
           "Ports child started with problem code 0"])
    unnamed = latest.replace("VALUE PortName type=1 data=COM4", "VALUE PortName rc=2")
    def outcome(log, debug=""):
        return evaluate({"run-serial": log, "run-debugcon": debug}, 2)["observed"][0]["read"]
    ok("ser-ports: registry binding and VxD evidence distinguish the failure stages",
       outcome(unnamed.replace("VALUE Driver type=1 data=Ports\\0001", "VALUE Driver rc=2")).startswith("No shipped")
       and outcome(unnamed, "WINWDM loader: load rdcusrpd.vxd failed\n").endswith("failure traced")
       and outcome(unnamed, "rdcusrpd: hand-over refused\n").endswith("no COM name")
       and outcome(unnamed).endswith("unavailable in the trace"))

    echo = "".join("SR ECHO baud=%d sent=4096 got=4096 sumsent=00000100 sumgot=00000100 bad=0 ms=1 ok\n" % baud
                   for baud in (9600, 115200))
    win16 = "SERPORTS WIN16 BEGIN\nWIN16 OPEN rc=2\nWIN16 RESULT rc=0\nSERPORTS WIN16 DONE\n"
    after = "SERPORTS AFTER BEGIN\n" + row + "SERPORTS AFTER END\n"
    serial += echo + win16 + "SR GONE-REOPEN-WAIT\nSR GONE-REOPEN ok=1 after=1\n" + after
    debug = ("WINWDM PnP: " + CHILD + "one: REMOVE_DEVICE 00000000\n"
             "WINWDM PnP: " + PARENT + "one: REMOVE_DEVICE 00000000\n")
    logs = {"run-serial": serial, "run-debugcon": debug, "host-log": "adapter taken away\nadapter replugged"}
    ok("ser-ports: complete hosted reading passes", evaluate(logs, 0)["passed"])
    wrong_order = dict(logs, **{"run-debugcon": "\n".join(reversed(debug.splitlines()))})
    ok("ser-ports: a reversed pair of removal IRPs fails", not evaluate(wrong_order, 0)["passed"])
    changed = dict(logs, **{"run-serial": serial.replace(after, after.replace("COM4", "COM5"))})
    ok("ser-ports: a different COM number after a confirmed replug fails", not evaluate(changed, 0)["passed"])
