#!/usr/bin/env python3
"""Check the xHCI98 UAS candidate, local range map and engine correspondence.

Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
"""

import argparse
import hashlib
import importlib.util
import json
import os
import re
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO_ROOT = os.path.normpath(os.path.join(HERE, "..", ".."))
sys.path.insert(0, os.path.join(REPO_ROOT, "scripts", "arrival"))
from candidate_history import candidate_bytes  # noqa: E402
from snapshot import check_plan  # noqa: E402
PLAN = os.path.join(HERE, "candidate-xhci98-uas.json")
RANGE_MAP = os.path.join(HERE, "uas-ranges.json")
ENGINE_MAP = os.path.join(HERE, "uas-engine-map.json")


def read_json(path):
    with open(path, "rb") as f:
        return json.loads(f.read().decode("ascii"))


def core_tool(args, name):
    path = os.path.join(REPO_ROOT, "scripts", "arrival", name)
    if not os.path.isfile(path):
        raise SystemExit("uas_arrival.py: no %s" % path)
    return path


def run(cmd):
    print("> " + " ".join(os.path.relpath(c, REPO_ROOT) if os.path.isabs(c) and
                          c.startswith(REPO_ROOT) else c for c in cmd))
    sys.stdout.flush()
    return subprocess.call(cmd)


def load_ranges():
    """Load this repository's range tool without writing bytecode."""
    path = os.path.join(REPO_ROOT, "scripts", "arrival-usbnt", "ranges.py")
    if not os.path.isfile(path):
        raise SystemExit("uas_arrival.py: no %s" % path)
    sys.dont_write_bytecode = True
    spec = importlib.util.spec_from_file_location("rdcu_core_ranges", path)
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


def read_dest(dest):
    p = os.path.join(REPO_ROOT, dest)
    if not os.path.isfile(p):
        return None
    with open(p, "rb") as f:
        raw = f.read()
    try:
        return raw.decode("ascii")
    except UnicodeDecodeError:
        return raw.decode("latin-1")


# -- the candidate ------------------------------------------------------------

def rewrite_text(name, text, entries):
    """text (LF) with its comment-line rewrites made; a pin that does not
    match, or a line past the end, is refused."""
    lines = text.split("\n")
    for e in entries:
        i = e["line"]
        if i < 1 or i > len(lines):
            raise SystemExit("%s line %d: past the end" % (name, i))
        old = lines[i - 1]
        if hashlib.sha1(old.encode("ascii")).hexdigest() != e["source_sha1"]:
            raise SystemExit("%s line %d: the rewrite's pin does not match the source" % (name, i))
        lines[i - 1] = e["arrived"]
    return "\n".join(lines)


def comparer(R, rename_map):
    am, sc = R.load_core()
    rmap, paths = am.RenameMap(rename_map), am.PathRules()

    def compare(name, built, actual):
        return sc.compare_c(name, built, actual, rmap, paths)
    return compare, sc.form_errors


def range_check(args, R, map_path=RANGE_MAP, text_of=read_dest):
    try:
        plan = R.read_plan(map_path)
    except R.MapError as e:
        print("FAIL " + str(e))
        return 1
    errs = plan.source_errors() + R.overlap_errors(plan)
    for e in errs:
        print("FAIL " + e)
    print("source part: %d files, %d ranges, %d edits; %d failures"
          % (len(plan.m["sources"]), len(plan.ranges), len(plan.edits), len(errs)))
    compare, form = comparer(R, R.map_path(plan.m))
    fails = len(errs)
    for d in plan.dests():
        r = R.dest_errors(plan, d, text_of, compare, form)
        if r is None:
            print("FAIL %s: a destination of the map does not exist" % d)
            fails += 1
            continue
        for e in r:
            print("FAIL " + e)
        fails += len(r)
        print("compared: %s, %d differences" % (d, len(r)))
    print("ranges check: %d failures" % fails)
    return 1 if fails else 0


# -- the engine's correspondence map (record 0012, section 11) --------------

FN_HEAD = re.compile(r"^(?:static\s+)?[A-Za-z_][A-Za-z0-9_]*(?:\s+[A-Za-z_][A-Za-z0-9_]*)*"
                     r"[\s\*]+([A-Za-z_][A-Za-z0-9_]*)\s*\(")
FN_NOT = {"if", "while", "for", "switch", "return", "typedef", "struct", "else", "do", "case"}


def c_functions(text):
    """The function definitions of a C text: (name, line) of each line at
    column 0 that begins a declaration (an optional static, type words, a
    name and an opening parenthesis) whose header ends in an opening brace
    before any semicolon outside its parentheses."""
    lines = text.replace("\r\n", "\n").split("\n")
    out = []
    for i, l in enumerate(lines):
        m = FN_HEAD.match(l)
        if not m or l.split()[0] in FN_NOT or m.group(1) in FN_NOT:
            continue
        depth, j, verdict = 0, i, None
        while j < len(lines) and verdict is None:
            for ch in lines[j][(l.index("(") if j == i else 0):]:
                if ch == "(":
                    depth += 1
                elif ch == ")":
                    depth -= 1
                elif depth == 0 and ch in "{;":
                    verdict = ch
                    break
            j += 1
        if verdict == "{":
            out.append((m.group(1), i + 1))
    return out


def engine_errors(m, source_text, engine_text):
    """The map's rules: every function of the candidate's files placed once
    at its line, each placement's class one section 2's table allows for
    its place, what each place needs given (a carrier, a task, the
    operation that replaces it, a reason), and every carrier of a row not
    defined in the engine file. source_text(file) gives a
    candidate file's text. Returns (errors, counts)."""
    errs = []
    found = {}
    for f in m["files"]:
        t = source_text(f)
        if t is None:
            errs.append("%s: not in the candidate" % f)
            continue
        for name, line in c_functions(t):
            found[(f, name)] = line
    carriers = set(n for n, _ in c_functions(engine_text)) if engine_text is not None else set()
    if engine_text is None:
        errs.append("%s: the engine file does not exist" % m["engine"])
    seen = {}
    counts = {}
    for r in m["rows"]:
        key = (r.get("file"), r.get("function"))
        where = "%s %s" % key
        if key in seen:
            errs.append("%s: placed twice" % where)
        seen[key] = r
        if key not in found:
            errs.append("%s: not a function of the candidate" % where)
        elif found[key] != r.get("line"):
            errs.append("%s: at line %d, the map says %s" % (where, found[key], r.get("line")))
        place = r.get("place")
        if place not in m["classes"]:
            errs.append("%s: no such place %r" % (where, place))
            continue
        if r.get("class") not in m["classes"][place]:
            errs.append("%s: class %r is not one the %s takes" % (where, r.get("class"), place))
        if place == "core":
            if not r.get("carries"):
                errs.append("%s: core with no carrier" % where)
            elif r["carries"] not in carriers:
                errs.append("%s: its carrier %s is not defined in %s" % (where, r["carries"], m["engine"]))
        elif place == "front end" and r.get("task") not in m["tasks"]:
            errs.append("%s: front end with no task of %s" % (where, m["tasks"]))
        elif place == "replaced" and not r.get("by"):
            errs.append("%s: replaced by nothing named" % where)
        elif place == "left out" and not r.get("reason"):
            errs.append("%s: left out with no reason" % where)
        counts[place] = counts.get(place, 0) + 1
    for key in sorted(found):
        if key not in seen:
            errs.append("%s %s: not placed" % key)
    return errs, counts


def read_repo(rel):
    if rel.startswith("candidate/"):
        return candidate_bytes(rel).decode("ascii")
    p = os.path.join(REPO_ROOT, rel)
    if not os.path.isfile(p):
        return None
    with open(p, "rb") as f:
        return f.read().decode("ascii")


def engine_check(args, map_path=ENGINE_MAP):
    try:
        m = read_json(map_path)
    except (OSError, ValueError) as e:
        print("FAIL %s: %s" % (os.path.basename(map_path), e))
        return 1
    errs, counts = engine_errors(m, lambda f: read_repo(m["candidate"] + "/" + f),
                                 read_repo(m["engine"]))
    for e in errs:
        print("FAIL " + e)
    print("engine map: %d functions placed; %s; %d failures"
          % (len(m["rows"]), ", ".join("%s %d" % kv for kv in sorted(counts.items())), len(errs)))
    return 1 if errs else 0


def cmd_check(args):
    R = load_ranges()
    rc = check_plan(PLAN)
    rc2 = range_check(args, R)
    rc3 = engine_check(args)
    print("UAS arrival: %s" % ("0 failures" if not (rc or rc2 or rc3) else "FAILED"))
    return 1 if (rc or rc2 or rc3) else 0


def cmd_make_src(args):
    R = load_ranges()
    plan = R.read_plan(RANGE_MAP)
    errs = plan.source_errors() + R.overlap_errors(plan)
    if errs:
        for e in errs:
            print("FAIL " + e)
        return 1
    rows = read_json(R.map_path(plan.m))["rows"]
    for d in args.dests:
        d = d.replace("\\", "/")
        if d not in plan.dests():
            print("FAIL %s: not a destination of the map" % d)
            return 1
        text = R.rename_strings(plan.build(d), rows).replace("\n", "\r\n")
        if any(ord(c) > 127 for c in text):
            print("FAIL %s: a byte outside ASCII" % d)
            return 1
        p = os.path.join(REPO_ROOT, d)
        os.makedirs(os.path.dirname(p), exist_ok=True)
        with open(p, "wb") as f:
            f.write(text.encode("ascii"))
        print("wrote %s" % d)
    return 0


def cmd_report(args):
    R = load_ranges()
    plan = R.read_plan(RANGE_MAP)
    for d in plan.dests():
        rs = [r for r in plan.ranges if r.get("dest") == d]
        n = sum(r["lines"][1] - r["lines"][0] + 1 for r in rs)
        print("%-24s %3d ranges %5d source lines %3d edits%s"
              % (d, len(rs), n, len([e for e in plan.edits if e["dest"] == d]),
                 "" if read_dest(d) is not None else "  (not arrived)"))
    out = {}
    for r in plan.ranges:
        k = (r["source"], r["class"], r.get("dest") or "left out")
        out[k] = out.get(k, 0) + r["lines"][1] - r["lines"][0] + 1
    for (s, c, d), n in sorted(out.items()):
        print("%-14s %-8s %5d lines  %s" % (s, c, n, d))
    return 0


# -- self-tests ---------------------------------------------------------------

def self_test_ranges(R, args):
    """The range check as this script runs it, on a map of its own: the
    source read from a small C text, destinations given as text."""
    fails = [0]
    src = ["/* head */",
           "#include \"../compat.h\"",
           "#include \"../bus.h\"",
           "ULONG Get(void)",
           "{",
           "    return 4;",
           "}",
           "ULONG Bus(void) { return BUS_VALUE; }"]

    def rng(a, b, dest, cls="IU", place=None):
        return {"source": "s.c", "lines": [a, b], "sha1": R.sha1_text(R.lines_text(src, a, b)),
                "dest": dest, "class": cls, "place": None if dest else (place or "left out")}

    good_ranges = [rng(1, 2, "d.c"), rng(3, 3, None, "B"), rng(4, 7, "d.c"),
                   rng(8, 8, None, "B")]
    good_edits = [{"dest": "d.c", "source": "s.c", "kind": "replace", "lines": [2, 2],
                   "sha1": R.sha1_text(src[1]), "text": "#include \"types.h\"",
                   "reason": "self-test"}]
    good = ("/* comment of its own */\n#include \"types.h\"\nULONG Get(void)\n{\n"
            "    return 4;\n}\n")
    tmp = os.path.join(REPO_ROOT, "obj")
    os.makedirs(tmp, exist_ok=True)
    rpath = os.path.join(tmp, "selftest-renames-uas.json")
    with open(rpath, "wb") as f:
        f.write(json.dumps({"about": "self-test", "rows": []}).encode("ascii"))
    am, sc = R.load_core()
    rmap, paths = am.RenameMap(rpath), am.PathRules()

    def check(label, ranges, dests, want_fail, source=None, edits=None):
        p = R.Plan({"sources": ["s.c"], "source_snapshot": "x", "ranges": ranges,
                    "edits": good_edits if edits is None else edits},
                   {"s.c": list(source or src)})
        errs = p.source_errors() + R.overlap_errors(p)
        for d in p.dests():
            if d not in dests:
                errs.append("%s: missing" % d)
                continue
            errs += sc.compare_c(d, p.build(d), dests[d], rmap, paths)
        if bool(errs) != want_fail:
            print("FAIL self-test %s: %s" % (label, errs if errs else "passed"))
            fails[0] += 1

    check("a complete map with its edit", good_ranges, {"d.c": good}, False)
    check("a line not placed", good_ranges[:3], {"d.c": good}, True)
    check("a line placed twice", good_ranges + [rng(5, 5, "e.c")], {"d.c": good, "e.c": "{\n"}, True)
    changed = list(src)
    changed[5] = "    return 8;"
    check("a changed source line", good_ranges, {"d.c": good}, True, changed)
    check("a token changed in the destination", good_ranges, {"d.c": good.replace("return 4", "return 5")}, True)
    check("the edit not made", good_ranges, {"d.c": good.replace("types.h", "../compat.h")}, True)
    check("an edit with no reason", good_ranges, {"d.c": good}, True,
          edits=[dict(good_edits[0], reason="")])
    check("an edit whose pin is wrong", good_ranges, {"d.c": good}, True,
          edits=[dict(good_edits[0], sha1=R.sha1_text(src[2]))])
    check("a left-out line kept", good_ranges, {"d.c": good + "ULONG Bus(void) { return BUS_VALUE; }\n"}, True)
    check("a destination missing", good_ranges, {}, True)
    pin = hashlib.sha1(b" * b (struck)").hexdigest()
    if rewrite_text("t", "/*\n * b (struck)\n */", [{"line": 2, "source_sha1": pin,
                                                         "arrived": " * b"}]) != "/*\n * b\n */":
        print("FAIL self-test: a comment rewrite was not made")
        fails[0] += 1
    for label, e in (("whose pin is wrong", {"line": 2, "source_sha1": "0" * 40, "arrived": " * b"}),
                     ("past the end", {"line": 4, "source_sha1": pin, "arrived": " * b"})):
        try:
            rewrite_text("t", "/*\n * b (struck)\n */", [e])
            print("FAIL self-test: a comment rewrite %s was made" % label)
            fails[0] += 1
        except SystemExit:
            pass
    try:
        m = read_json(RANGE_MAP)
        for r in m["ranges"]:
            if not r.get("class") or (r.get("dest") is None and not r.get("place")):
                print("FAIL self-test: uas-ranges.json %s %s lacks its class or place"
                      % (r["source"], r["lines"]))
                fails[0] += 1
        for e in m.get("edits", []):
            if not e.get("reason"):
                print("FAIL self-test: uas-ranges.json edit %s %s lacks its reason"
                      % (e["source"], e["lines"]))
                fails[0] += 1
    except (OSError, ValueError) as e:
        print("FAIL self-test: uas-ranges.json: %s" % e)
        fails[0] += 1
    os.remove(rpath)
    print("uas_arrival.py self-test: %d failures" % fails[0])
    return 1 if fails[0] else 0


def self_test_engine():
    """The engine map's check on a map and texts of its own."""
    fails = [0]
    src = ("static VOID a(VOID)\n{\n}\nVOID b(int x);\n"
           "NTSTATUS NTAPI c(int x,\n                 int y)\n{\n}\n")
    eng = "static void a2(void)\n{\n}\n"
    base = {"files": ["s.c"], "engine": "e.c",
            "classes": {"core": ["E", "D"], "front end": ["W"], "replaced": ["E", "W"],
                        "left out": ["E", "W"]},
            "tasks": ["4.3"]}
    good = [{"file": "s.c", "function": "a", "line": 1, "class": "E", "place": "core", "carries": "a2"},
            {"file": "s.c", "function": "c", "line": 5, "class": "W", "place": "front end", "task": "4.3"}]

    def check(label, rows, want_fail, engine=eng):
        m = dict(base, rows=rows)
        errs, _ = engine_errors(m, lambda f: src if f == "s.c" else None, engine)
        if bool(errs) != want_fail:
            print("FAIL self-test engine map, %s: %s" % (label, errs if errs else "passed"))
            fails[0] += 1

    def but(i, **kw):
        rows = [dict(r) for r in good]
        rows[i].update(kw)
        for k, v in list(rows[i].items()):
            if v is None:
                del rows[i][k]
        return rows

    check("a complete map", good, False)
    check("a function not placed", good[:1], True)
    check("a function placed twice", good + [dict(good[1])], True)
    check("a line that is not the function's", but(0, line=2), True)
    check("a prototype placed", good + [{"file": "s.c", "function": "b", "line": 4, "class": "E",
                                         "place": "replaced", "by": "x"}], True)
    check("a carrier not in the engine", but(0, carries="a3"), True)
    check("no engine file", good, True, engine=None)
    check("a class the place does not take", but(0, **{"class": "W"}), True)
    check("a place that does not exist", but(1, place="elsewhere"), True)
    check("a front end with no task", but(1, task=None), True)
    check("a replaced row naming nothing", but(1, place="replaced", task=None), True)
    check("a left-out row with no reason", but(1, place="left out", task=None), True)
    check("left out with its reason", but(1, place="left out", task=None, reason="r"), False)
    try:
        m = read_json(ENGINE_MAP)
        if not m.get("rows"):
            print("FAIL self-test: uas-engine-map.json has no rows")
            fails[0] += 1
    except (OSError, ValueError) as e:
        print("FAIL self-test: uas-engine-map.json: %s" % e)
        fails[0] += 1
    print("uas_arrival.py engine map self-test: %d failures" % fails[0])
    return 1 if fails[0] else 0


def cmd_self_test(args):
    rc = 0
    rc |= self_test_engine()
    for t in ("strip_compare.py", "apply_renames.py"):
        rc |= run([sys.executable, "-B", core_tool(args, t), "--self-test"])
    rc |= run([sys.executable, "-B", os.path.join(REPO_ROOT, "scripts", "arrival-usbnt", "ranges.py"),
               "--self-test"])
    rc |= self_test_ranges(load_ranges(), args)
    return 1 if rc else 0


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("command", choices=['check', 'make-src', 'report', 'self-test'])
    ap.add_argument("dests", nargs="*")
    args = ap.parse_args()
    return ({"check": cmd_check, "make-src": cmd_make_src,
            "report": cmd_report, "self-test": cmd_self_test})[args.command](args)


if __name__ == "__main__":
    sys.exit(main())
