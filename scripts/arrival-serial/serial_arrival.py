#!/usr/bin/env python3
"""serial_arrival.py - usb-wdm-free's usbcom into this repository.

Design record 0013, sections 2 and 15 (roadmap questions 170 and 370). Two
arrivals, both checked here:

  * the unadapted candidate, candidate/usb-wdm-free/usbcom: the 19 files of
    record 0013, section 2 (usb-wdm-free's src/serial/usbcom at commit
    8f8ad83c33aa0f3f916b4b37bfa3caf1bdbee30b), by the plan
    candidate-usbcom.json, which holds each file's line count and the SHA-256
    of its blob; LF made CRLF, and the comment and docstring lines of
    comment-rewrites.json rewritten (a date, which no tracked file here may
    carry), each pinned by the SHA-1 of its source line and with its reason;
    with its manifest ARRIVAL.tsv;
  * the serial core's pure part, src/class/serial, the bridges' modules,
    src/manufacturer/serial, and the vectors tests/host/rdcusrtv.c, made from
    source ranges by the maps serial-ranges.json and serial-test-ranges.json:
    every line of the seven source files placed once, in a destination or left
    out with its class and place, each range pinned by the SHA-1 of its lines'
    LF text, with the maps' edits, each pinned and with its reason.

Beside them, the correspondence map serial-engine-map.json: every function of
the candidate's ucio.c, usbcom.c and usbcomv.c placed once, as what carries it
here (record 0013, sections 2 and 16).

The candidate is compared line for line, its rewritten comments checked
to change no code token. The range maps use this repository's shared tools
in scripts/arrival and scripts/arrival-usbnt (record 0051).

Commands, from the root of this repository:

    python scripts/arrival-serial/serial_arrival.py make        the candidate and its manifest
    python scripts/arrival-serial/serial_arrival.py check       the candidate check and the range checks
    python scripts/arrival-serial/serial_arrival.py make-src DEST ...
                                                          write destinations from the maps
                                                          (comments are changed by hand after)
    python scripts/arrival-serial/serial_arrival.py report      ranges per destination and per class
    python scripts/arrival-serial/serial_arrival.py self-test   the core tool's self-test and this
                                                          script's

Options: --source-repo DIR
(a clone of usb-wdm-free; default the environment variable RDCU_WDMFREE, else
../usb-wdm-free beside this repository). The clone is only read, with git at
the commit the plan and the maps name; nothing is written in it.

Python 3, standard library only.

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
sys.dont_write_bytecode = True
sys.path.insert(0, os.path.join(REPO_ROOT, "scripts", "arrival"))
from candidate_history import candidate_bytes  # noqa: E402
PLAN = os.path.join(HERE, "candidate-usbcom.json")
REWRITES = os.path.join(HERE, "comment-rewrites.json")
RANGE_MAPS = [os.path.join(HERE, "serial-ranges.json"),
              os.path.join(HERE, "serial-test-ranges.json")]
ENGINE_MAP = os.path.join(HERE, "serial-engine-map.json")
MANIFEST_HEAD = ["file_here", "source_path", "source_commit", "source_blob_sha1",
                 "source_sha256", "lines", "sha256_here", "notices_in_source",
                 "notices_kept", "changed_on_arrival", "design_record"]


def read_json(path):
    with open(path, "rb") as f:
        return json.loads(f.read().decode("ascii"))


def sha1_text(text):
    return hashlib.sha1(text.encode("ascii")).hexdigest()


def git(repo, *args):
    p = subprocess.run(["git", "-C", repo] + list(args), stdout=subprocess.PIPE,
                       stderr=subprocess.PIPE)
    if p.returncode != 0:
        raise SystemExit("git %s: %s" % (" ".join(args),
                                         p.stderr.decode("ascii", "replace").strip()))
    return p.stdout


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

def read_rewrites(path=REWRITES):
    m = read_json(path)
    out = {}
    for n, e in enumerate(m["entries"], 1):
        for k in ("file", "line", "source_sha1", "arrived", "reason"):
            if k not in e or e[k] in ("", None):
                raise SystemExit("comment-rewrites.json entry %d: no %s" % (n, k))
        out.setdefault(e["file"], []).append(e)
    return out


def rewrite_lines(name, lines, entries):
    """lines with their rewrites made; a pin that does not match, or a line
    past the end, is refused."""
    lines = list(lines)
    for e in entries:
        i = e["line"]
        if i < 1 or i > len(lines):
            raise SystemExit("%s line %d: past the end" % (name, i))
        if sha1_text(lines[i - 1]) != e["source_sha1"]:
            raise SystemExit("%s line %d: the rewrite's pin does not match the source" % (name, i))
        lines[i - 1] = e["arrived"]
    return lines


def source_blob(args, plan, path):
    full = plan["source_prefix"] + path
    blob = git(args.source_repo, "rev-parse", "%s:%s" % (plan["source_commit"], full)).decode("ascii").strip()
    return full, blob, git(args.source_repo, "cat-file", "blob", blob)


def cmd_make(args):
    plan = read_json(PLAN)
    rw = read_rewrites()
    rows = []
    for it in plan["files"]:
        full, blob, raw = source_blob(args, plan, it["source"])
        if hashlib.sha256(raw).hexdigest() != it["sha256"]:
            print("FAIL %s: the blob's SHA-256 is not the record's" % full)
            return 1
        here = plan["dest"] + "/" + it["source"]
        entries = rw.get(here, [])
        out = crlf_bytes(rewrite_lines(here, lf_lines(raw), entries))
        p = os.path.join(REPO_ROOT, here)
        os.makedirs(os.path.dirname(p), exist_ok=True)
        with open(p, "wb") as f:
            f.write(out)
        changed = "line endings LF to CRLF"
        if entries:
            changed += "; %d lines rewritten (scripts/arrival-serial/comment-rewrites.json)" % len(entries)
        rows.append([here, full, plan["source_commit"], blob, it["sha256"], str(it["lines"]),
                     hashlib.sha256(out).hexdigest(), it["notices"], "kept", changed,
                     plan["design_record"]])
        print("wrote %s" % here)
    with open(os.path.join(REPO_ROOT, plan["manifest"]), "wb") as f:
        f.write(crlf_bytes(["\t".join(MANIFEST_HEAD)] + ["\t".join(r) for r in rows]))
    print("wrote %s" % plan["manifest"])
    return 0


def read_manifest(path):
    lines = lf_lines(candidate_bytes(path))
    head = lines[0].split("\t")
    if head != MANIFEST_HEAD:
        raise SystemExit("%s: not the manifest's columns" % path)
    return [dict(zip(head, l.split("\t"))) for l in lines[1:] if l]


def candidate_check(args):
    """Every candidate file equals its source blob, CRLF read as LF and the
    listed lines rewritten; each blob has the record's SHA-256 and line
    count; the manifest names every file of the plan with the hashes of the
    files as they stand."""
    plan = read_json(PLAN)
    rw = read_rewrites()
    rows = read_manifest(plan["manifest"])
    by_here = dict((r["file_here"], r) for r in rows)
    fails = []
    total = 0
    if len(plan["files"]) != plan["count"]:
        fails.append("the plan lists %d files, not %d" % (len(plan["files"]), plan["count"]))
    for f in rw:
        if f not in by_here:
            fails.append("%s: a rewrite of a file not in the manifest" % f)
    for it in plan["files"]:
        here = plan["dest"] + "/" + it["source"]
        r = by_here.pop(here, None)
        if r is None:
            fails.append("%s: in the plan, not in the manifest" % here)
            continue
        full, blob, raw = source_blob(args, plan, it["source"])
        if hashlib.sha256(raw).hexdigest() != it["sha256"]:
            fails.append("%s: the blob's SHA-256 is not the record's" % full)
        if raw.count(b"\n") != it["lines"]:
            fails.append("%s: %d lines, the record says %d" % (full, raw.count(b"\n"), it["lines"]))
        if (r["source_path"], r["source_commit"], r["source_blob_sha1"], r["source_sha256"]) != \
                (full, plan["source_commit"], blob, it["sha256"]):
            fails.append("%s: the manifest's source columns are not the plan's" % here)
        dst = candidate_bytes(here)
        fails += text_rule_errors(here, dst)
        if hashlib.sha256(dst).hexdigest() != r["sha256_here"]:
            fails.append("%s: SHA-256 is not the manifest's" % here)
        want = rewrite_lines(here, lf_lines(raw), rw.get(here, []))
        got = lf_lines(dst)
        if want != got:
            n = next((i for i, (x, y) in enumerate(zip(want, got)) if x != y), min(len(want), len(got)))
            fails.append("%s: differs from %s at line %d" % (here, full, n + 1))
        total += len(got)
    for here in by_here:
        fails.append("%s: in the manifest, not in the plan" % here)
    for f in fails:
        print("FAIL " + f)
    print("candidate: %d files, %d lines, line endings normalised, %d lines rewritten as listed, "
          "%d differences" % (len(plan["files"]), total, sum(len(v) for v in rw.values()), len(fails)))
    return 1 if fails else 0


def load_ranges():
    """Load this repository's range tool without writing bytecode."""
    path = os.path.join(REPO_ROOT, "scripts", "arrival-usbnt", "ranges.py")
    if not os.path.isfile(path):
        raise SystemExit("serial_arrival.py: no %s" % path)
    sys.dont_write_bytecode = True
    spec = importlib.util.spec_from_file_location("rdcu_core_ranges", path)
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


def read_dest(dest):
    if dest.startswith("candidate/"):
        return candidate_bytes(dest).decode("ascii")
    p = os.path.join(REPO_ROOT, dest)
    if not os.path.isfile(p):
        return None
    with open(p, "rb") as f:
        raw = f.read()
    try:
        return raw.decode("ascii")
    except UnicodeDecodeError:
        return raw.decode("latin-1")


def token_check(args, R):
    """The rewritten lines of the candidate's C files change no code token."""
    plan = read_json(PLAN)
    am, sc = R.load_core()
    rmap, paths = am.RenameMap(os.path.join(HERE, "renames-serial.json")), am.PathRules()
    fails = []
    n = 0
    for it in plan["files"]:
        if not it["source"].endswith((".c", ".h")):
            continue
        full, blob, raw = source_blob(args, plan, it["source"])
        here = plan["dest"] + "/" + it["source"]
        dst = read_dest(here)
        if dst is None:
            fails.append("%s: missing" % here)
            continue
        fails += sc.compare_c(here, raw.decode("ascii"), dst.replace("\r\n", "\n"), rmap, paths)
        n += 1
    for f in fails:
        print("FAIL " + f)
    print("candidate tokens: %d C files, %d differences" % (n, len(fails)))
    return 1 if fails else 0


# -- the range map ------------------------------------------------------------

def comparer(R, rename_map):
    am, sc = R.load_core()
    rmap, paths = am.RenameMap(rename_map), am.PathRules()

    def compare(name, built, actual):
        return sc.compare_c(name, built, actual, rmap, paths)
    return compare, sc.form_errors


def range_check(args, R, map_path, text_of=read_dest):
    if "_dir" in read_json(map_path):
        print("FAIL %s: serialized loader directory" % os.path.basename(map_path))
        return 1
    try:
        plan = R.read_plan(map_path, args.source_repo)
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


def cmd_check(args):
    R = load_ranges()
    rc = candidate_check(args)
    rc |= token_check(args, R)
    for p in RANGE_MAPS:
        rc |= range_check(args, R, p)
    rc |= engine_check()
    print("serial arrival: %s" % ("0 failures" if not rc else "FAILED"))
    return 1 if rc else 0


def read_plans(R, args):
    return [R.read_plan(p, args.source_repo) for p in RANGE_MAPS]


def cmd_make_src(args):
    R = load_ranges()
    plans = read_plans(R, args)
    errs = []
    for plan in plans:
        errs += plan.source_errors() + R.overlap_errors(plan)
    if errs:
        for e in errs:
            print("FAIL " + e)
        return 1
    for d in args.dests:
        d = d.replace("\\", "/")
        own = [p for p in plans if d in p.dests()]
        if not own:
            print("FAIL %s: not a destination of the maps" % d)
            return 1
        text = own[0].build(d).replace("\n", "\r\n")
        p = os.path.join(REPO_ROOT, d)
        os.makedirs(os.path.dirname(p), exist_ok=True)
        with open(p, "wb") as f:
            f.write(text.encode("ascii"))
        print("wrote %s" % d)
    return 0


def cmd_report(args):
    R = load_ranges()
    for plan in read_plans(R, args):
        for d in plan.dests():
            rs = [r for r in plan.ranges if r.get("dest") == d]
            n = sum(r["lines"][1] - r["lines"][0] + 1 for r in rs)
            print("%-45s %3d ranges %5d source lines %3d edits%s"
                  % (d, len(rs), n, len([e for e in plan.edits if e["dest"] == d]),
                     "" if read_dest(d) is not None else "  (not arrived)"))
        out = {}
        for r in plan.ranges:
            k = (r["source"], r["class"], r.get("dest") or "left out")
            out[k] = out.get(k, 0) + r["lines"][1] - r["lines"][0] + 1
        for (s, c, d), n in sorted(out.items()):
            print("%-32s %-8s %5d lines  %s" % (s, c, n, d))
    return 0


# -- the correspondence map ---------------------------------------------------

DEF_START = re.compile(r"^(static |void |NTSTATUS |VOID |ULONG |long |int |BOOLEAN |BOOL |RDCUCL_STATUS |"
                       r"unsigned |UCIF_TABLE )[^=;]*\(")


def functions_of(text):
    """The functions defined in a C text: a definition begins at column 0, and
    its header, read on to the line that opens its body, has no ';'."""
    lines = text.replace("\r\n", "\n").split("\n")
    out = []
    for i, l in enumerate(lines):
        if not DEF_START.match(l):
            continue
        j, body = i, False
        while j < len(lines) and j < i + 10:
            if lines[j].startswith("{"):
                body = True
                break
            if lines[j].rstrip().endswith(";"):
                break
            j += 1
        if not body:
            continue
        names = [n for n in re.findall(r"([A-Za-z_]\w*)\s*\(", l) if n != "__declspec"]
        if names:
            out.append(names[0])
    return out


def engine_errors(m, text_of, contract):
    """text_of(path): a file's text or None; contract: the headers' text."""
    errs = []
    want, seen = set(), {}
    for f in m["files"]:
        text = text_of("candidate/usb-wdm-free/usbcom/" + f)
        for n in functions_of(text):
            want.add((f, n))
    for r in m["functions"]:
        k = (r["file"], r["function"])
        if k in seen:
            errs.append("%s %s: placed twice" % k)
        seen[k] = r
        if k not in want:
            errs.append("%s %s: not a function of the candidate" % k)
        c = r.get("class")
        if c == "core":
            text = text_of(r.get("dest", ""))
            if text is None or r.get("destination") not in functions_of(text):
                errs.append("%s %s: no %s in %s" % (k + (r.get("destination"), r.get("dest"))))
        elif c in ("front end", "upper side"):
            if not r.get("dest"):
                errs.append("%s %s: no file" % k)
            elif r.get("destination"):
                text = text_of(r["dest"])
                if text is None or r["destination"] not in functions_of(text):
                    errs.append("%s %s: no %s in %s" % (k + (r["destination"], r["dest"])))
        elif c == "replaced":
            if not r.get("by") or not re.search(r"\b%s\b" % re.escape(r["by"]), contract):
                errs.append("%s %s: %s is not in src/include" % (k + (r.get("by"),)))
        elif c == "left out":
            if not r.get("reason"):
                errs.append("%s %s: no reason" % k)
        else:
            errs.append("%s %s: class %s" % (k + (c,)))
    for k in sorted(want - set(seen)):
        errs.append("%s %s: not placed" % k)
    return errs


def engine_check():
    m = read_json(ENGINE_MAP)
    contract = "".join(read_dest("src/include/" + f) for f in ("rdcuclle.h", "rdcuclsv.h", "rdcuclen.h"))
    errs = engine_errors(m, read_dest, contract)
    for e in errs:
        print("FAIL " + e)
    print("correspondence map: %d files, %d functions; %d failures"
          % (len(m["files"]), len(m["functions"]), len(errs)))
    return 1 if errs else 0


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
    rpath = os.path.join(tmp, "selftest-renames-serial.json")
    with open(rpath, "wb") as f:
        f.write(json.dumps({"about": "self-test", "rows": []}).encode("ascii"))
    am, sc = R.load_core()
    rmap, paths = am.RenameMap(rpath), am.PathRules()

    def check(label, ranges, dests, want_fail, source=None, edits=None):
        p = R.Plan({"sources": ["s.c"], "source_commit": "x", "ranges": ranges,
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
    pin = sha1_text(" * b (struck)")
    if rewrite_lines("t", ["/*", " * b (struck)", " */"],
                     [{"line": 2, "source_sha1": pin, "arrived": " * b"}]) != ["/*", " * b", " */"]:
        print("FAIL self-test: a comment rewrite was not made")
        fails[0] += 1
    for label, e in (("whose pin is wrong", {"line": 2, "source_sha1": "0" * 40, "arrived": " * b"}),
                     ("past the end", {"line": 4, "source_sha1": pin, "arrived": " * b"})):
        try:
            rewrite_lines("t", ["/*", " * b (struck)", " */"], [e])
            print("FAIL self-test: a comment rewrite %s was made" % label)
            fails[0] += 1
        except SystemExit:
            pass
    for label, b, want in (("clean bytes", b"a\r\n", False), ("a bare LF", b"a\n", True),
                           ("a byte outside ASCII", b"\xe9\r\n", True),
                           ("no line ending at the end", b"a", True)):
        if bool(text_rule_errors("t", b)) != want:
            print("FAIL self-test: the text rule on %s" % label)
            fails[0] += 1
    cand = "static void A(int x)\n{\n}\nvoid __stdcall B(void)\n{\n}\nstatic int P(int);\n"
    here = "static int C(void)\n{\n}\n"
    files = {"candidate/usb-wdm-free/usbcom/f.c": cand, "d.c": here}
    good = [{"file": "f.c", "function": "A", "class": "core", "dest": "d.c", "destination": "C"},
            {"file": "f.c", "function": "B", "class": "replaced", "by": "RdcuClX"}]
    for label, rows, want in (
            ("a complete map", good, False),
            ("a function not placed", good[:1], True),
            ("one placed twice", good + good[:1], True),
            ("a destination function missing", [dict(good[0], destination="Z"), good[1]], True),
            ("a destination file missing", [dict(good[0], dest="z.c"), good[1]], True),
            ("an upper side named in its file", [dict(good[0], **{"class": "upper side"}), good[1]], False),
            ("an upper side's function missing",
             [dict(good[0], **{"class": "upper side", "destination": "Z"}), good[1]], True),
            ("an operation not in the contract", [good[0], dict(good[1], by="RdcuClY")], True),
            ("one that is not the candidate's", good + [dict(good[1], function="P")], True),
            ("left out with no reason", [good[0], {"file": "f.c", "function": "B", "class": "left out"}], True)):
        if bool(engine_errors({"files": ["f.c"], "functions": rows}, files.get, "void RdcuClX(void);")) != want:
            print("FAIL self-test of the correspondence map: %s" % label)
            fails[0] += 1
    for p in RANGE_MAPS:
        name = os.path.basename(p)
        try:
            m = read_json(p)
        except (OSError, ValueError) as e:
            print("FAIL self-test: %s: %s" % (name, e))
            fails[0] += 1
            continue
        for r in m["ranges"]:
            if not r.get("class") or (r.get("dest") is None and not r.get("place")):
                print("FAIL self-test: %s %s %s lacks its class or place" % (name, r["source"], r["lines"]))
                fails[0] += 1
        for e in m.get("edits", []):
            if not e.get("reason"):
                print("FAIL self-test: an edit of %s lacks its reason" % name)
                fails[0] += 1
    os.remove(rpath)
    print("serial_arrival.py self-test: %d failures" % fails[0])
    return 1 if fails[0] else 0


def cmd_self_test(args):
    cmd = [sys.executable, "-B", os.path.join(REPO_ROOT, "scripts", "arrival-usbnt", "ranges.py"),
           "--self-test"]
    rc = subprocess.call(cmd)
    rc |= self_test_ranges(load_ranges(), args)
    return 1 if rc else 0


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("command", choices=["make", "check", "make-src", "report", "self-test"])
    ap.add_argument("dests", nargs="*")
    ap.add_argument("--source-repo")
    args = ap.parse_args()
    if not args.source_repo:
        args.source_repo = os.environ.get("RDCU_WDMFREE") or \
            os.path.normpath(os.path.join(REPO_ROOT, "..", "usb-wdm-free"))
    return {"make": cmd_make, "check": cmd_check, "make-src": cmd_make_src,
            "report": cmd_report, "self-test": cmd_self_test}[args.command](args)


if __name__ == "__main__":
    sys.exit(main())
