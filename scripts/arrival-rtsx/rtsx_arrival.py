#!/usr/bin/env python3
"""Check the local Realtek card reader candidate and range map.

Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
"""

import argparse
import hashlib
import json
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO_ROOT = os.path.normpath(os.path.join(HERE, "..", ".."))
sys.path.insert(0, os.path.join(REPO_ROOT, "scripts", "arrival"))
from snapshot import check_plan  # noqa: E402
PLAN = os.path.join(HERE, "rtsx-files.json")
RANGE_MAP = os.path.join(HERE, "rtsx-ranges.json")


def read_json(path):
    with open(path, "rb") as f:
        return json.loads(f.read().decode("ascii"))


def sha1_text(text):
    return hashlib.sha1(text.encode("ascii")).hexdigest()


def lf_lines(raw):
    """The lines of a file's bytes, CRLF read as LF, with no final empty
    line for a file that ends in a line ending."""
    text = raw.decode("ascii").replace("\r\n", "\n")
    if text.endswith("\n"):
        text = text[:-1]
    return text.split("\n")


def crlf_bytes(lines):
    return ("\r\n".join(lines) + "\r\n").encode("ascii")


def text_rule_errors(name, raw):
    errs = []
    if any(b > 127 for b in raw):
        errs.append("%s: a byte outside ASCII" % name)
    if any(b < 32 and b not in (9, 10, 13) for b in raw):
        errs.append("%s: a control byte other than TAB, CR and LF" % name)
    if raw.count(b"\n") != raw.count(b"\r\n") or b"\r" in raw.replace(b"\r\n", b""):
        errs.append("%s: a line ending that is not CRLF" % name)
    if raw and not raw.endswith(b"\r\n"):
        errs.append("%s: no line ending at the end" % name)
    return errs


# -- the candidate ------------------------------------------------------------

class Map(object):
    """The range map over candidate files given as lists of LF lines."""

    def __init__(self, m, sources):
        self.m = m
        self.sources = sources
        self.ranges = m["ranges"]
        self.edits = m.get("edits", [])
        self.renames = [(re.compile(r["pattern"]), r["new"]) for r in m.get("renames", [])]

    def dests(self):
        out = []
        for r in self.ranges:
            if r.get("dest") and r["dest"] not in out:
                out.append(r["dest"])
        return out

    def source_errors(self):
        errs = []
        for r in self.m.get("renames", []):
            if not r.get("reason"):
                errs.append("a rename with no reason: %s" % r.get("pattern"))
        seen = {}
        for r in self.ranges:
            s, (a, b) = r["source"], r["lines"]
            lines = self.sources.get(s)
            if lines is None:
                errs.append("%s: a range of a file not in the candidate" % s)
                continue
            if not r.get("class"):
                errs.append("%s %d-%d: no class" % (s, a, b))
            if not r.get("dest") and not r.get("place"):
                errs.append("%s %d-%d: left out with no place" % (s, a, b))
            if a < 1 or b < a or b > len(lines):
                errs.append("%s %d-%d: outside the file's %d lines" % (s, a, b, len(lines)))
                continue
            if sha1_text("\n".join(lines[a - 1:b])) != r["sha1"]:
                errs.append("%s %d-%d: the pin does not match the candidate" % (s, a, b))
            for i in range(a, b + 1):
                if (s, i) in seen:
                    errs.append("%s line %d: placed twice" % (s, i))
                seen[(s, i)] = r
        for s, lines in sorted(self.sources.items()):
            missing = [i for i in range(1, len(lines) + 1) if (s, i) not in seen]
            if missing:
                errs.append("%s: %d lines not placed, the first %d" % (s, len(missing), missing[0]))
        covered = {}
        for e in self.edits:
            s, (a, b) = e["source"], e["lines"]
            where = "edit %s %d-%d" % (s, a, b)
            if not e.get("reason"):
                errs.append("%s: no reason" % where)
            if e.get("kind") != "replace":
                errs.append("%s: not a replacement" % where)
            lines = self.sources.get(s)
            if lines is None or a < 1 or b < a or b > len(lines):
                errs.append("%s: outside the file" % where)
                continue
            if sha1_text("\n".join(lines[a - 1:b])) != e["sha1"]:
                errs.append("%s: the pin does not match the candidate" % where)
            for i in range(a, b + 1):
                r = seen.get((s, i))
                if r is None or r.get("dest") != e["dest"]:
                    errs.append("%s: line %d is not in a range of %s" % (where, i, e["dest"]))
                if (s, i) in covered:
                    errs.append("%s: line %d is in another edit" % (where, i))
                covered[(s, i)] = e
        return errs

    def rename(self, line):
        for pat, new in self.renames:
            line = pat.sub(new, line)
        return line

    def build(self, dest):
        """The lines of dest: its ranges in map order, each line renamed
        unless an edit covers it, an edit's text in place of its lines."""
        starts = {}
        covered = set()
        for e in self.edits:
            if e["dest"] != dest:
                continue
            starts[(e["source"], e["lines"][0])] = e
            for i in range(e["lines"][0], e["lines"][1] + 1):
                covered.add((e["source"], i))
        out = []
        for r in self.ranges:
            if r.get("dest") != dest:
                continue
            lines = self.sources[r["source"]]
            for i in range(r["lines"][0], r["lines"][1] + 1):
                e = starts.get((r["source"], i))
                if e is not None:
                    out.extend(e["text"])
                elif (r["source"], i) not in covered:
                    out.append(self.rename(lines[i - 1]))
        return out


def read_candidate(m):
    out = {}
    root = os.path.join(REPO_ROOT, m["candidate"])
    for r in m["ranges"]:
        s = r["source"]
        if s in out:
            continue
        p = os.path.join(root, s)
        if os.path.isfile(p):
            with open(p, "rb") as f:
                out[s] = lf_lines(f.read())
    plan = read_json(PLAN)
    for it in plan["files"]:
        p = os.path.join(root, it["name"])
        if it["name"] not in out and os.path.isfile(p):
            with open(p, "rb") as f:
                out[it["name"]] = lf_lines(f.read())
    return out


def read_dest(dest):
    p = os.path.join(REPO_ROOT, dest)
    if not os.path.isfile(p):
        return None
    with open(p, "rb") as f:
        return f.read()


def dest_errors(mp, dest, raw):
    if raw is None:
        return ["%s: a destination of the map does not exist" % dest]
    errs = text_rule_errors(dest, raw)
    if errs:
        return errs
    want, got = mp.build(dest), lf_lines(raw)
    if want != got:
        n = next((i for i, (x, y) in enumerate(zip(want, got)) if x != y), min(len(want), len(got)))
        errs.append("%s: differs from the map's text at line %d" % (dest, n + 1))
    return errs


def range_check(m=None, sources=None, read=read_dest):
    m = m or read_json(RANGE_MAP)
    mp = Map(m, sources if sources is not None else read_candidate(m))
    errs = mp.source_errors()
    for e in errs:
        print("FAIL " + e)
    print("source part: %d files, %d ranges, %d renames, %d edits; %d failures"
          % (len(mp.sources), len(mp.ranges), len(mp.renames), len(mp.edits), len(errs)))
    fails = len(errs)
    for d in mp.dests():
        r = dest_errors(mp, d, read(d))
        for e in r:
            print("FAIL " + e)
        fails += len(r)
        print("compared: %s, %d differences" % (d, len(r)))
    print("ranges check: %d failures" % fails)
    return 1 if fails else 0


def cmd_check(args):
    rc = check_plan(PLAN)
    rc2 = range_check()
    print("card reader arrival: %s" % ("0 failures" if not (rc or rc2) else "FAILED"))
    return 1 if (rc or rc2) else 0


def cmd_make_src(args):
    m = read_json(RANGE_MAP)
    mp = Map(m, read_candidate(m))
    errs = mp.source_errors()
    for e in errs:
        print("FAIL " + e)
    if errs:
        return 1
    for d in mp.dests():
        out = crlf_bytes(mp.build(d))
        bad = text_rule_errors(d, out)
        if bad:
            for e in bad:
                print("FAIL " + e)
            return 1
        p = os.path.join(REPO_ROOT, d)
        os.makedirs(os.path.dirname(p), exist_ok=True)
        with open(p, "wb") as f:
            f.write(out)
        print("wrote %s" % d)
    return 0


def cmd_report(args):
    m = read_json(RANGE_MAP)
    mp = Map(m, read_candidate(m))
    for d in mp.dests():
        rs = [r for r in mp.ranges if r.get("dest") == d]
        n = sum(r["lines"][1] - r["lines"][0] + 1 for r in rs)
        built = mp.build(d)
        renamed = 0
        for r in rs:
            for i in range(r["lines"][0], r["lines"][1] + 1):
                line = mp.sources[r["source"]][i - 1]
                if mp.rename(line) != line:
                    renamed += 1
        print("%-44s %5d candidate lines %3d renamed %3d edits %5d lines"
              % (d, n, renamed, len([e for e in mp.edits if e["dest"] == d]), len(built)))
    for r in mp.ranges:
        if not r.get("dest"):
            print("left out: %s %d-%d (%s): %s" % (r["source"], r["lines"][0], r["lines"][1],
                                                  r["class"], r["place"]))
    return 0


# -- self-tests ---------------------------------------------------------------

def cmd_self_test(args):
    fails = [0]
    src = {"a.c": ["/* head", " * old doc */", "int UsbMemSet(void);", "int x;"],
           "b.c": ["/* pci */", "int SdHostCount;"]}

    def rng(s, a, b, dest, cls="card reader", place=None):
        return {"source": s, "lines": [a, b], "sha1": sha1_text("\n".join(src[s][a - 1:b])),
                "dest": dest, "class": cls, "place": place}

    good_ranges = [rng("a.c", 1, 4, "d/a.c"), rng("b.c", 1, 2, None, "not USB", "left out")]
    good_edit = {"dest": "d/a.c", "source": "a.c", "kind": "replace", "lines": [2, 2],
                 "sha1": sha1_text(src["a.c"][1]), "text": [" * new doc */"], "reason": "self-test"}
    renames = [{"pattern": r"\bUsbMemSet\b", "new": "RdcuClUtSet", "reason": "self-test"}]
    good = b"/* head\r\n * new doc */\r\nint RdcuClUtSet(void);\r\nint x;\r\n"

    def check(label, want_fail, ranges=None, edits=None, dests=None, source=None, rn=None):
        m = {"ranges": good_ranges if ranges is None else ranges,
             "edits": [good_edit] if edits is None else edits,
             "renames": renames if rn is None else rn}
        mp = Map(m, source or src)
        errs = mp.source_errors()
        d = {"d/a.c": good} if dests is None else dests
        for dest in mp.dests():
            errs += dest_errors(mp, dest, d.get(dest))
        if bool(errs) != want_fail:
            print("FAIL self-test %s: %s" % (label, errs if errs else "passed"))
            fails[0] += 1

    check("a complete map", False)
    check("a line not placed", True, ranges=[rng("a.c", 1, 3, "d/a.c"), good_ranges[1]])
    check("a line placed twice", True, ranges=good_ranges + [rng("a.c", 4, 4, "d/e.c")],
          dests={"d/a.c": good, "d/e.c": b"int x;\r\n"})
    check("a left-out line with no place", True,
          ranges=[good_ranges[0], rng("b.c", 1, 2, None, "not USB", None)])
    check("a range with no class", True, ranges=[dict(good_ranges[0], **{"class": ""}), good_ranges[1]])
    changed = {"a.c": ["/* head", " * old doc */", "int UsbMemSet(void);", "int y;"], "b.c": src["b.c"]}
    check("a changed candidate line", True, source=changed)
    check("a destination line changed", True, dests={"d/a.c": good.replace(b"int x", b"int z")})
    check("a comment changed with no edit", True, dests={"d/a.c": good.replace(b"head", b"top")})
    check("the edit not made", True, dests={"d/a.c": good.replace(b"new doc", b"old doc")})
    check("the rename not made", True, dests={"d/a.c": good.replace(b"RdcuClUtSet", b"UsbMemSet")})
    check("a rename with no reason", True, rn=[dict(renames[0], reason="")])
    check("an edit with no reason", True, edits=[dict(good_edit, reason="")])
    check("an edit whose pin is wrong", True, edits=[dict(good_edit, sha1=sha1_text("x"))])
    check("an edit outside its destination's ranges", True,
          edits=[dict(good_edit, source="b.c", lines=[1, 1], sha1=sha1_text("/* pci */"))])
    check("a destination missing", True, dests={})
    check("a line ending that is not CRLF", True, dests={"d/a.c": good.replace(b"\r\n", b"\n")})
    check("a byte outside ASCII", True, dests={"d/a.c": good.replace(b"head", b"h\xe9ad")})
    try:
        m = read_json(RANGE_MAP)
        for r in m["ranges"]:
            if not r.get("class") or (not r.get("dest") and not r.get("place")):
                print("FAIL self-test: rtsx-ranges.json %s %s lacks its class or place"
                      % (r["source"], r["lines"]))
                fails[0] += 1
        for e in m.get("edits", []):
            if not e.get("reason"):
                print("FAIL self-test: rtsx-ranges.json edit %s %s lacks its reason"
                      % (e["source"], e["lines"]))
                fails[0] += 1
        plan = read_json(PLAN)
        if len(plan["files"]) != plan["count"] or len(set(f["name"] for f in plan["files"])) != plan["count"]:
            print("FAIL self-test: rtsx-files.json does not list %d distinct files" % plan["count"])
            fails[0] += 1
    except (OSError, ValueError, KeyError) as e:
        print("FAIL self-test: %s" % e)
        fails[0] += 1
    print("rtsx_arrival.py self-test: %d failures" % fails[0])
    return 1 if fails[0] else 0


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("command", choices=['check', 'make-src', 'report', 'self-test'])
    ap.add_argument("dests", nargs="*")
    args = ap.parse_args()
    return ({"check": cmd_check, "make-src": cmd_make_src,
            "report": cmd_report, "self-test": cmd_self_test})[args.command](args)


if __name__ == "__main__":
    sys.exit(main())
