"""Native Windows reading of the shipped serial package."""

import re

import stochecks as sc

CASE = "ser-inf"
PROGRAM = "RDCUSRSI.EXE"
CHILD_INF = "RDCUSERC.INF"
SYSTEMS = ("2000", "xp")

STAGE = r"""echo E0 SI-WATCH stage>COM1
if not exist "%XL%\SERPKG" md "%XL%\SERPKG"
copy /y "%XC%:\PKG\{sys}" "%XL%\SERPKG\{sys}" >NUL
if errorlevel 1 goto fail
for %%i in ({inf} {child_inf}) do (
    copy /y "%XC%:\PKG\%%i" "%XL%\SERPKG\%%i" >NUL
    if errorlevel 1 goto fail
    "%XC%:\PKG\RDCUSRSI.EXE" stage "%XL%\SERPKG\%%i" >COM1
    if errorlevel 1 goto fail
)
"""

BODY = r"""set "SI=%XC%:\PKG\RDCUSRSI.EXE"
set "SS=%XC%:\PKG\RDCUSRSS.EXE"
"%SI%" snapshot >"%XL%\SIREG.TXT"
call :send si-before "%XL%\SIREG.TXT"
echo E0 SI-WATCH first-install>COM1
echo E0 WANT plug ser-inf>COM1
"%SI%" install "%XL%\SERPKG\RDCUSER2.INF" >COM1
echo E0 SI-INSTALL %ERRORLEVEL%>COM1
echo E0 SI-WATCH ports-child>COM1
set "SIPORT="
for /f "delims=" %%p in ('%SI% port') do set "SIPORT=%%p"
ping -n 13 127.0.0.1 >NUL
"%SI%" snapshot >"%XL%\SIREG.TXT"
call :send si-first "%XL%\SIREG.TXT"
if not defined SIPORT goto si_done
echo E0 SI-WATCH same-socket>COM1
"%SS%" gone %SIPORT% >COM1
"%SI%" port >"%XL%\SIPORT.TXT"
"%SI%" snapshot >"%XL%\SIREG.TXT"
call :send si-same "%XL%\SIREG.TXT"
echo E0 SI-WATCH disable>COM1
"%SI%" disable >COM1
echo E0 SI-WATCH other-socket>COM1
echo E0 WANT move ser-inf>COM1
rem Allow time for USB removal before a port probe can see the new attachment.
ping -n 21 127.0.0.1 >NUL
"%SI%" port >"%XL%\SIPORT.TXT"
"%SI%" snapshot >"%XL%\SIREG.TXT"
call :send si-other "%XL%\SIREG.TXT"
:si_done
ping -n 11 127.0.0.1 >NUL
"%SI%" dialogs >"%XL%\SIDLG.TXT"
call :send si-dialogs "%XL%\SIDLG.TXT"
"""

SIGNING_KEYS = {"xp": ("xp-logo", "alt-c"), "2000": ("sig2k", "ret")}
SIGNING_DIALOGS = {kind for kind, key in SIGNING_KEYS.values()}
WIZARD_DIALOGS = ("xp-fnh-internet", "xp-fnh-finish", "xp-fnh-next", "xp-fnh-no-driver",
                  "w2k-fnh-page", "xp-fnh")
SCREEN_DIALOGS = ("xp-logo", "sig2k", "unsigned", "unsafe-removal", *WIZARD_DIALOGS)
XP_CHILD_KEYS = {"xp-fnh-internet": ("alt-t", "ret"), "xp-fnh-next": ("ret",),
                 "xp-fnh-no-driver": ("ret",), "xp-fnh": ("ret",), "xp-fnh-finish": ("ret",)}
WIZARD_KEY_LIMIT = 12


def snapshot(log):
    rows = log.splitlines()
    result = {"complete": "SI snapshot-end" in rows, "parent": [], "child": [],
              "serialcomm": {}, "links": {}, "link_errors": {},
              "comdb": None, "claims": None, "dialogs": [], "errors": []}
    for row in rows:
        if not row.startswith("SI ") or " " not in row[3:]:
            continue
        kind, value = row[3:].split(" ", 1)
        fields = value.split("|")
        if kind == "node" and len(fields) == 9:
            instance, port, friendly, service, cm, status, problem, registry, parent = fields
            entry = dict(instance=instance, port=port, friendly=friendly, service=service,
                         cm=int(cm), status=int(status), problem=int(problem), registry=int(registry),
                         parent=parent)
            group = "child" if instance.upper().startswith("RDCUSER\\PORT\\") else "parent"
            result[group].append(entry)
        if kind in ("map", "link", "link-error") and len(fields) == 2:
            result[{"map": "serialcomm", "link": "links", "link-error": "link_errors"}[kind]][fields[0]] = fields[1]
        if kind == "db" and len(fields) == 2:
            result["comdb"] = value
            if fields[0] in ("0", "2"):
                data = bytes.fromhex(fields[1])
                result["claims"] = [i * 8 + bit + 1 for i, byte in enumerate(data)
                                    for bit in range(8) if byte & (1 << bit)]
        if kind == "dialog":
            result["dialogs"].append(value)
        if kind == "error":
            result["errors"].append(value)
    return result


def com_number(port):
    return int(port[3:]) if re.fullmatch(r"COM[1-9][0-9]*", port, re.I) else None


def child_number(snap):
    if len(snap["child"]) == 1:
        child = snap["child"][0]
        if child["cm"] == 0 and child["status"] & 8 and child["problem"] == 0:
            return com_number(child["port"])
    return None


def facts(t):
    logs = t["logs"]
    com = t["com"]
    snaps = {stage: snapshot(logs.get("si-" + stage, "")) for stage in ("before", "first", "same", "other")}
    before, first = (snaps[s] for s in ("before", "first"))
    claims = before["claims"], first["claims"]
    delta = sorted(set(claims[1]) - set(claims[0])) if None not in claims else None
    first_map = {k: v for k, v in first["serialcomm"].items() if before["serialcomm"].get(k) != v}
    dialog_log = logs.get("si-dialogs", "").splitlines()
    parent_names = [v for node in first["parent"] for v in
                    [node["port"]] + re.findall(r"\((COM[0-9]+)\)", node["friendly"], re.I)]
    parent_numbers = sorted({n for v in parent_names for n in [com_number(v)] if n is not None})
    parent_claims = [n for n in parent_numbers if n in claims[1]] if claims[1] is not None else None
    screen = t["host"].get(CASE, {})
    signings = [d for d in screen.get("dialogs", []) if d["kind"] in SIGNING_DIALOGS]
    child_pages = [d["kind"] for d in screen.get("dialogs", [])
                   if d["kind"] in WIZARD_DIALOGS and d.get("stage") == "ports-child"]
    child_runs = 0
    previous_page = None
    for page in child_pages:
        if (previous_page is None or previous_page in ("xp-fnh-finish", "xp-fnh-no-driver")
                or (page == "xp-fnh-internet" and previous_page != page)):
            child_runs += 1
        previous_page = page
    return {"parent_comdb_candidates": parent_claims, "snapshots": snaps, "new_comdb_claims": delta, "new_serialcomm": first_map,
            "screen": screen,
            "signing_prompt_count": len(signings),
            "parent_signing_prompt_count": sum(d.get("stage") in ("stage", "first-install") for d in signings),
            "child_signing_prompt_count": sum(d.get("stage") == "ports-child" for d in signings),
            "child_wizard_run_count": child_runs,
            "final_dialogs": [l[10:] for l in dialog_log if l.startswith("SI dialog ")],
            "dialog_probe_ended": "SI dialogs-end" in dialog_log,
            "session": [l for l in com if l.startswith("SR GONE-")],
            "operations": [l for l in com if l.startswith(("SI ", "E0 SI-INSTALL "))]}


def checks(reading):
    out = []

    def check(name, result, evidence):
        verdict = "NOT_READ" if result is None else "pass" if result else "fail"
        out.append(sc.item(CASE, name, verdict, evidence))

    s = reading["snapshots"]
    before, first, same, other = (s[k] for k in ("before", "first", "same", "other"))
    host = reading["screen"]
    operations = reading["operations"]
    installed = any(l.startswith("SI installed ") for l in operations)
    staged_infs = {l[10:].split("|")[0].upper() for l in operations if l.startswith("SI staged ")}
    staged = {"RDCUSER2.INF", CHILD_INF} <= staged_infs
    check("shipped-inf-install", staged and installed if operations else None, str(operations[:4]))
    dialogs = sorted({d for snap in s.values() for d in snap["dialogs"]
                      if d not in before["dialogs"]}
                     | (set(reading["final_dialogs"]) - set(before["dialogs"])))
    screens = host.get("dialogs", [])
    unanswered = [d for d in screens if not d.get("expected_removal") and
                  (not d.get("key") or (d.get("stage") == "ports-child" and
                   d["kind"] == "xp-fnh-internet" and d["key"] != "ret"))]
    parent_signing = reading["parent_signing_prompt_count"]
    child_signing = reading["child_signing_prompt_count"]
    child_runs = reading["child_wizard_run_count"]
    other_signing = reading["signing_prompt_count"] - parent_signing - child_signing
    coverage = host.get("stage_samples", {})
    parent_signing_limit = len(staged_infs) + 1  # Staging and one manual-model install.
    excess = (parent_signing > parent_signing_limit or child_signing > 1
              or child_runs > 1 or other_signing)
    prompt = False if unanswered or dialogs or excess else None
    if (prompt is None and staged and installed and before["complete"] and first["complete"]
            and child_number(first) and reading["dialog_probe_ended"] and coverage.get("ports-child")):
        prompt = True
    check("install-prompts", prompt,
          "parent signing prompts=%d (limit %d), child wizard runs=%d, child signing prompts=%d, "
          "other signing prompts=%d, "
          "guest dialogs=%s, unanswered screen dialogs=%s, screen dialogs=%s%s" %
          (parent_signing, parent_signing_limit, child_runs, child_signing, other_signing, dialogs, unanswered, screens,
           ", incomplete install or dialog observation" if prompt is None else ""))

    number = child_number(first)
    parents = first["parent"]
    children = first["child"]
    parent = parents[0] if len(parents) == 1 else {}
    child = children[0] if len(children) == 1 else {}
    claims = reading["new_comdb_claims"]
    parent_read = first["complete"] and not first["errors"] and bool(parent) and parent["registry"] == 0
    clean_parent = (parent.get("port") == "-" and parent.get("friendly") != "?"
                    and not re.search(r"\(COM[0-9]+\)", parent.get("friendly", ""), re.I))
    child_bound = (bool(child) and child["parent"].upper() == parent.get("instance", "").upper()
                   and child["service"].lower() == "rdcuser")
    link = first["links"].get(child.get("port"))
    child_map = bool(link and re.fullmatch(r"\\Device\\RdcuSerialPnp[0-9A-F]{8}", link, re.I)
                     and first["serialcomm"].get(link) == child.get("port"))
    ports_read = parent_read and before["complete"] and not before["errors"] and claims is not None
    parent_result = None
    if parent_read and not clean_parent:
        parent_result = False
    elif ports_read:
        parent_result = (parent.get("service", "").lower() == "rdcuser" and number == 3 and child_bound
                         and claims == [3] and child_map and list(reading["new_serialcomm"].values()) == ["COM3"]
                         and list(first["serialcomm"].values()).count("COM3") == 1)
    check("parent-com-number", parent_result,
          "parent PortName=%s FriendlyName=%s; child=%s; new ComDB bits=%s; new SERIALCOMM=%s%s" %
          (parent.get("port"), parent.get("friendly"), child.get("port"), claims, reading["new_serialcomm"],
           "; parent or baseline registry observation unavailable" if parent_result is None else ""))

    consistent = None
    if first["complete"] and not first["errors"] and first["claims"] is not None:
        consistent = (number in first["claims"] and child_bound and child_map
                      and list(first["serialcomm"].values()).count(child.get("port")) == 1)
    check("child-com-agreement", consistent, "child=%s link=%s SERIALCOMM=%s ComDB=%s%s" %
          (child.get("port"), link, first["serialcomm"], first["claims"],
           "; initial registry observation unavailable" if consistent is None else ""))

    for stage, snap, key in (("same", same, "same_socket"), ("other", other, "other_socket")):
        after = child_number(snap)
        removed = host.get("same_removed" if stage == "same" else "other_removed")
        ran = number and removed and snap["complete"] and not snap["errors"] and host.get(key)
        check("replug-" + stage + "-socket", after == number if ran else None,
              "initial=%s after=%s; %s" % (number, after, host.get(key) or "socket change or snapshot unavailable"))

    session = reading["session"]
    removed = host.get("same_removed")
    read = next((l for l in session if l.startswith("SR GONE-READ ")), "")
    closed = "SR GONE-CLOSE ok=1" in session
    absent = any(re.fullmatch(r"SR GONE-LINK COM\d+ absent error=2", l) for l in session)
    maps = [l for l in session if l.startswith("SR GONE-SERIALCOMM ")]
    mapped = any(l.upper().endswith("=COM%s" % number) or (link and l.startswith("SR GONE-SERIALCOMM " + link + "="))
                 for l in maps)
    reopened = any(l.startswith("SR GONE-REOPEN ok=1 ") for l in session)
    gone = None
    if removed and "SR GONE-WAIT" in session:
        gone = bool(re.search(r"\bok=0 error=[1-9]\d* got=0\b", read) and closed and absent
                    and any(" values=" in l for l in maps) and not mapped and reopened)
    check("surprise-removal-open", gone,
          "USB removal=%s I/O=%s close=%s link removed=%s stale COM=%s reopened=%s" %
          (bool(removed), read or "unread", closed, absent, mapped if maps else "unread", reopened))

    changes = {}
    for l in operations:
        if l.startswith("SI change "):
            label, ok, error, restart, cm, status, problem = l[10:].split("|")
            changes[label] = tuple(map(int, (ok, error, restart, cm, status, problem)))
    disable = None
    if "held" in changes:
        ok, error, restart, cm, status, problem = changes["held"]
        veto = (not ok or restart == 1) and cm == 0 and status & 8 and problem == 0
        if not veto or "SI disable-close 0" in operations:
            disable = False
        elif "closed" in changes:
            ok, error, restart, cm, status, problem = changes["closed"]
            disable = ok == 1 and restart == 0 and cm == 0 and not status & 8 and problem == 22
    check("disable-open-veto", disable, "disable held/closed (ok,error,restart,CM,status,problem)=%s; %s" %
          (changes, "requires an opened child and both property changes" if disable is None else "child status read"))
    return out


def verdict(checks, ended):
    status = sc.verdict(checks, ended)
    return status or (2 if any(c["verdict"] == "NOT_READ" for c in checks) else 0)
