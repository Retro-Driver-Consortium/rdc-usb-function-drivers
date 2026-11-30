#!/usr/bin/env python3
"""uvc98_flow.py - the webcam front end's request policy and ownership from uvc98, and its check.

Design record 0044, sections 4, 9 (step 3) and 14 (roadmap task 8.2;
questions 890 to 895). The range map flow-ranges.json takes four files of
the candidate candidate/usb-wdm-free/uvc98, uvcown.h, uvcflow.h, uvcown.c and
uvcflow.c, into src/class/video/rdcuvdfl.h and rdcuvdfl.c, and uvc98's own
host tests of them, owntest.c and flowtest.c, into tests/host/rdcuvdto.c and
rdcuvdtr.c: every line of the six files placed once, the edits each pinned by
the SHA-1 of the candidate lines it replaces and with its reason. The map is
read and built by scripts/arrival-test-uac1/uac1_arrival.py's own code,
imported, as scripts/arrival-video and scripts/arrival-audio do.

Beyond the map, the check holds the two files under src to their rule: no
system header (no #include <...>), and no include but rdcuvdfl.h.

Commands, from the root of this repository:

    python scripts/arrival-uvc98/uvc98_flow.py pin         the map's pins set from the candidate
    python scripts/arrival-uvc98/uvc98_flow.py make-src    every destination of the map
    python scripts/arrival-uvc98/uvc98_flow.py check       the map and its destinations
    python scripts/arrival-uvc98/uvc98_flow.py report      each destination's lines and edits
    python scripts/arrival-uvc98/uvc98_flow.py self-test   the checks on deliberately broken copies

A change to rdcuvdfl.c, rdcuvdfl.h, rdcuvdto.c or rdcuvdtr.c is made as an
edit of the map, then pin (for a new or moved edit) and make-src. pin writes
only the SHA-1 of what the candidate holds, so no pin is typed by hand.

Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
"""
import argparse
import copy
import json
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO_ROOT = os.path.normpath(os.path.join(HERE, "..", ".."))
sys.path.insert(0, os.path.join(HERE, "..", "arrival-test-uac1"))
sys.dont_write_bytecode = True
import uac1_arrival as base  # noqa: E402

RANGE_MAP = os.path.join(HERE, "flow-ranges.json")
HEADER = "rdcuvdfl.h"
CAND = "candidate/usb-wdm-free/uvc98/"
# Where each file of the candidate goes: held here, apart from the map, so
# that a map whose ranges or edits name another destination fails.
EXPECTED = {
    CAND + "uvcown.h": "src/class/video/rdcuvdfl.h",
    CAND + "uvcflow.h": "src/class/video/rdcuvdfl.h",
    CAND + "uvcown.c": "src/class/video/rdcuvdfl.c",
    CAND + "uvcflow.c": "src/class/video/rdcuvdfl.c",
    CAND + "owntest.c": "tests/host/rdcuvdto.c",
    CAND + "flowtest.c": "tests/host/rdcuvdtr.c",
}


def read_sources(m):
    out = {}
    for s in m["files"]:
        p = os.path.join(REPO_ROOT, s)
        if os.path.isfile(p):
            with open(p, "rb") as f:
                out[s] = base.lf_lines(f.read())
    return out


def map_errors(m, sources):
    errs = []
    for s in m["files"]:
        if s not in sources:
            errs.append("%s: named by the map, not in the candidate" % s)
    for r in m["ranges"]:
        if r["source"] not in m["files"]:
            errs.append("%s: a range of a file the map does not name" % r["source"])
        if not r.get("class") or (not r.get("dest") and not r.get("place")):
            errs.append("%s %s: no class, or left out with no place" % (r["source"], r["lines"]))
    for e in m.get("edits", []):
        if not e.get("reason"):
            errs.append("edit %s %s: no reason" % (e["source"], e["lines"]))
    if sorted(m["files"]) != sorted(EXPECTED):
        errs.append("the map names %s, not the six files of the policy and its cases" % ", ".join(m["files"]))
    for item in m["ranges"] + m.get("edits", []):
        want = EXPECTED.get(item["source"])
        if item.get("dest") != want:
            errs.append("%s %s: placed in %s, not %s" % (item["source"], item["lines"], item.get("dest"), want))
    return errs


INCLUDE = re.compile(r"^\s*#\s*include\s*(\S+)")


def rule_errors(dest, lines):
    """A destination under src: no system header, no include but the
    policy's own header."""
    errs = []
    if not dest.startswith("src/"):
        return errs
    for n, line in enumerate(lines, 1):
        mt = INCLUDE.match(line)
        if mt and mt.group(1) != '"%s"' % HEADER:
            errs.append("%s line %d: includes %s; this part takes no system header and no other file" % (dest, n, mt.group(1)))
        if re.search(r"\b(memset|memcpy|memmove|strlen|malloc|free)\s*\(", line):
            errs.append("%s line %d: calls the C library" % (dest, n))
    return errs


def check(m, sources, read=base.read_dest):
    errs = map_errors(m, sources)
    for e in errs:
        print("FAIL " + e)
    rc = 1 if errs else 0
    rc |= base.range_check(m, sources, read)
    mp = base.Map(m, sources)
    for d in mp.dests():
        raw = read(d)
        bad = rule_errors(d, base.lf_lines(raw)) if raw is not None else []
        for e in bad:
            print("FAIL " + e)
        rc |= 1 if bad else 0
    return rc


def cmd_check(args):
    m = base.read_json(RANGE_MAP)
    rc = check(m, read_sources(m))
    print("uvc98 flow arrival: %s" % ("FAILED" if rc else "0 failures"))
    return rc


def cmd_pin(args):
    m = base.read_json(RANGE_MAP)
    sources = read_sources(m)
    errs = map_errors(m, sources)
    for e in errs:
        print("FAIL " + e)
    if errs:
        return 1
    for item in m["ranges"] + m.get("edits", []):
        a, b = item["lines"]
        lines = sources[item["source"]]
        if a < 1 or b < a or b > len(lines):
            print("FAIL %s %d-%d: outside the file's %d lines" % (item["source"], a, b, len(lines)))
            return 1
        item["sha1"] = base.sha1_text("\n".join(lines[a - 1:b]))
    text = json.dumps(m, indent=1) + "\n"
    with open(RANGE_MAP, "wb") as f:
        f.write(text.replace("\n", "\r\n").encode("ascii"))
    print("pinned %d ranges and %d edits" % (len(m["ranges"]), len(m.get("edits", []))))
    return 0


def cmd_make_src(args):
    m = base.read_json(RANGE_MAP)
    sources = read_sources(m)
    mp = base.Map(m, sources)
    errs = map_errors(m, sources) + mp.source_errors()
    for e in errs:
        print("FAIL " + e)
    if errs:
        return 1
    for d in mp.dests():
        lines = mp.build(d)
        out = base.crlf_bytes(lines)
        bad = base.text_rule_errors(d, out) + rule_errors(d, lines)
        for e in bad:
            print("FAIL " + e)
        if bad:
            return 1
        p = os.path.join(REPO_ROOT, d)
        os.makedirs(os.path.dirname(p), exist_ok=True)
        with open(p, "wb") as f:
            f.write(out)
        print("wrote %s" % d)
    return 0


def cmd_report(args):
    m = base.read_json(RANGE_MAP)
    mp = base.Map(m, read_sources(m))
    for d in mp.dests():
        rs = [r for r in mp.ranges if r.get("dest") == d]
        n = sum(r["lines"][1] - r["lines"][0] + 1 for r in rs)
        es = [e for e in mp.edits if e["dest"] == d]
        print("%-28s %4d candidate lines %3d edits %4d lines" % (d, n, len(es), len(mp.build(d))))
        for e in es:
            print("   edit %s %d-%d: %s" % (os.path.basename(e["source"]), e["lines"][0], e["lines"][1], e["reason"]))
    return 0


def cmd_self_test(args):
    """The check run on copies of the map and of its destinations, each
    broken in one way, each of which must fail; and on the map as it is,
    which must pass."""
    m = base.read_json(RANGE_MAP)
    sources = read_sources(m)
    mp = base.Map(m, sources)
    built = dict((d, base.crlf_bytes(mp.build(d))) for d in mp.dests())
    src_dest = [d for d in built if d.startswith("src/") and d.endswith(".c")][0]

    def reader(over):
        return lambda d: over.get(d, built.get(d))

    def mutate(fn):
        c = copy.deepcopy(m)
        fn(c)
        return c

    def quiet(run):
        old = sys.stdout
        sys.stdout = open(os.devnull, "w")
        try:
            return run()
        finally:
            sys.stdout.close()
            sys.stdout = old

    first_edit = m["edits"][0]
    # A map that puts a system header into the policy, and the policy's text
    # as that map builds it: only the include rule can refuse the pair.
    with_header = mutate(lambda c: c["edits"][[e["dest"] for e in c["edits"]].index(src_dest)]["text"].append("#include <string.h>"))
    header_text = {src_dest: base.crlf_bytes(base.Map(with_header, sources).build(src_dest))}
    cases = [
        ("the map and its destinations as made", False, lambda: check(m, sources, reader({}))),
        ("a range's pin wrong", True,
         lambda: check(mutate(lambda c: c["ranges"][0].__setitem__("sha1", "0" * 40)), sources, reader({}))),
        ("an edit's pin wrong", True,
         lambda: check(mutate(lambda c: c["edits"][0].__setitem__("sha1", "0" * 40)), sources, reader({}))),
        ("an edit with no reason", True,
         lambda: check(mutate(lambda c: c["edits"][0].__setitem__("reason", "")), sources, reader({}))),
        ("a line not placed", True,
         lambda: check(mutate(lambda c: c["ranges"][0].__setitem__("lines", [1, c["ranges"][0]["lines"][1] - 1])), sources, reader({}))),
        ("a line placed twice", True,
         lambda: check(mutate(lambda c: c["ranges"].append(dict(c["ranges"][0], lines=[1, 1]))), sources, reader({}))),
        ("a file named and not in the candidate", True,
         lambda: check(mutate(lambda c: c["files"].append("candidate/usb-wdm-free/uvc98/absent.c")), sources, reader({}))),
        ("a destination missing", True,
         lambda: check(m, sources, reader({src_dest: None}))),
        ("a destination's line changed", True,
         lambda: check(m, sources, reader({src_dest: built[src_dest].replace(b"UVFLOW_BUSY", b"UVFLOW_OK", 1)}))),
        ("a destination with LF line endings", True,
         lambda: check(m, sources, reader({src_dest: built[src_dest].replace(b"\r\n", b"\n")}))),
        ("a system header in the policy, its destination made from that map", True,
         lambda: check(with_header, sources, reader(header_text))),
        ("that map and destination agree, so only the include rule refuses them", False,
         lambda: base.range_check(with_header, sources, reader(header_text))),
        ("a range of the policy placed in another file", True,
         lambda: check(mutate(lambda c: [r.__setitem__("dest", "tests/host/wrong.c") for r in c["ranges"] if r["dest"] == src_dest]
                              + [e.__setitem__("dest", "tests/host/wrong.c") for e in c["edits"] if e["dest"] == src_dest]),
                       sources, reader({"tests/host/wrong.c": built[src_dest]}))),
        ("a file of the policy dropped from the map", True,
         lambda: check(mutate(lambda c: (c["files"].pop(0), c.__setitem__("ranges", c["ranges"][1:]),
                                         c.__setitem__("edits", [e for e in c["edits"] if e["source"] != m["files"][0]]))),
                       sources, reader({}))),
        ("the C library called in the policy", True,
         lambda: rule_errors(src_dest, ["    memset(f,0,sizeof(*f));"]) and 1 or 0),
        ("a test file may include what it needs", False,
         lambda: rule_errors("tests/host/rdcuvdtr.c", ["#include <stdio.h>"]) and 1 or 0),
    ]
    fails = 0
    for label, want, run in cases:
        got = bool(quiet(run))
        if got != want:
            print("FAIL self-test: %s: the check %s" % (label, "passed" if not got else "failed"))
            fails += 1
    print("uvc98_flow.py self-test: %d cases, %d failures (first edit %s %s)"
          % (len(cases), fails, os.path.basename(first_edit["source"]), first_edit["lines"]))
    return 1 if fails else 0


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("command", choices=["pin", "make-src", "check", "report", "self-test"])
    args = ap.parse_args()
    return {"pin": cmd_pin, "make-src": cmd_make_src, "check": cmd_check,
            "report": cmd_report, "self-test": cmd_self_test}[args.command](args)


if __name__ == "__main__":
    sys.exit(main())
