#!/usr/bin/env python3
"""audio_arrival.py - the merged audio core's arrivals, and their check.

Design record 0017, sections 4 and 5 (roadmap tasks 7.1, 7.3, 7.4, 7.6 and
7.8). Four parts, each made and checked here:

  * the captured descriptor sets that come in (question 356), as hex text:
    captured-sets.json names each blob of usb-wdm-free at commit
    8f8ad83c33aa0f3f916b4b37bfa3caf1bdbee30b with its size and SHA-256 and
    the file tests/host/captured/<name>.hex that holds its bytes, 16 to a
    line. A tracked file is ASCII text here, so the bytes come as text; the
    check turns each back and compares it with its blob and its SHA-256;
  * the unadapted candidate candidate/usb-wdm-free/audio-tests: the host
    tests of usb-wdm-free's uac2 that the core's modules are held to, by the
    plan audio-files.json, as scripts/arrival-test-uac1 does it, with the
    rewritten lines of candidate-rewrites.json;
  * the core's files and their tests, made from that candidate and from the
    candidate candidate/usb-wdm-free/audio (record 0015) by the range map
    audio-ranges.json: every line of every file it names placed once or left
    out with its class and its place, renames applied by word to every
    placed line no edit covers, and edits, each pinned and with its reason.
    The map's ranges, pins, edits and renames are read and built by
    scripts/arrival-test-uac1/uac1_arrival.py's own code, imported;
  * the engine and the synthesizer (record 0014, section 8.1; record 0017,
    sections 4.1 and 10): the candidate candidate/winusb-1.4-pre/audio by
    the plan engine-files.json, each file WINUSB 1.4-pre's less the line
    ranges its question holds (question 216), which never enter it, listed
    in HELD.tsv with the SHA-1 of their text; and the second range map,
    engine-ranges.json, from that candidate into src/class/audio, read and
    built by the same code as the first.

Commands, from the root of this repository:

    python scripts/arrival-audio/audio_arrival.py make          candidate, manifest and captured sets
    python scripts/arrival-audio/audio_arrival.py make-src      every destination of both maps
    python scripts/arrival-audio/audio_arrival.py check         all four parts
    python scripts/arrival-audio/audio_arrival.py report        each destination's lines, renames and edits
    python scripts/arrival-audio/audio_arrival.py self-test     the checks on deliberately broken copies

--source-repo (default: RDCU_WDMFREE, else ..\\usb-wdm-free beside this
repository) is a usb-wdm-free clone, read with git at the commit the plan
names; nothing in it is changed. The WINUSB 1.4-pre engine is checked
against its local snapshot manifest.

Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
"""
import argparse
import hashlib
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO_ROOT = os.path.normpath(os.path.join(HERE, "..", ".."))
sys.path.insert(0, os.path.join(HERE, "..", "arrival-test-uac1"))
sys.dont_write_bytecode = True
import uac1_arrival as base  # noqa: E402
sys.path.insert(0, os.path.join(REPO_ROOT, "scripts", "arrival"))
from candidate_history import candidate_bytes, git  # noqa: E402
from snapshot import blob_id, check_plan  # noqa: E402

PLAN = os.path.join(HERE, "audio-files.json")
REWRITES = os.path.join(HERE, "candidate-rewrites.json")
CAPTURED = os.path.join(HERE, "captured-sets.json")
RANGE_MAP = os.path.join(HERE, "audio-ranges.json")
ENGINE_PLAN = os.path.join(HERE, "engine-files.json")
ENGINE_MAP = os.path.join(HERE, "engine-ranges.json")
BRIDGE_ARRIVAL = os.path.join(HERE, "usbwin13", "arrival.json")
MAPS = [RANGE_MAP, ENGINE_MAP]
ENGINE_HEAD = ["file_here", "source_path", "source_snapshot", "source_blob_sha1",
               "source_sha256", "lines", "held_lines", "lines_here", "sha256_here",
               "notices_in_source", "notices_kept", "changed_on_arrival", "design_record",
               "arrived_blob_sha1"]
HELD_HEAD = ["file_here", "source_path", "first", "last", "sha1", "question", "what"]


# -- the captured sets --------------------------------------------------------

def hex_lines(raw):
    return [" ".join("%02x" % b for b in raw[i:i + 16]) for i in range(0, len(raw), 16)]


def captured_bytes(text):
    """The bytes of a hex file's text; None when a line is not 1 to 16
    two-digit lower-case numbers, or a line but the last is not full."""
    out = bytearray()
    lines = text.replace("\r\n", "\n").split("\n")
    if lines and lines[-1] == "":
        lines.pop()
    for n, line in enumerate(lines):
        words = line.split(" ")
        if len(words) > 16 or (len(words) < 16 and n + 1 < len(lines)):
            return None
        for w in words:
            if len(w) != 2 or any(c not in "0123456789abcdef" for c in w):
                return None
            out.append(int(w, 16))
    return bytes(out)


def captured_errors(item, raw, blob):
    """raw: the hex file's bytes, or None; blob: the source blob's bytes."""
    name = item["file"]
    if raw is None:
        return ["%s: missing" % name]
    errs = base.text_rule_errors(name, raw)
    if errs:
        return errs
    got = captured_bytes(raw.decode("ascii"))
    if got is None:
        return ["%s: not lines of 16 hex bytes" % name]
    if len(got) != item["bytes"]:
        errs.append("%s: %d bytes, the list says %d" % (name, len(got), item["bytes"]))
    if hashlib.sha256(got).hexdigest() != item["sha256"]:
        errs.append("%s: the SHA-256 is not the list's" % name)
    if blob is not None and got != blob:
        errs.append("%s: differs from its blob" % name)
    return errs


def blob_of(args, plan, path):
    blob = base.git(args.source_repo, "rev-parse", "%s:%s" % (plan["source_commit"], path)).decode("ascii").strip()
    return blob, base.git(args.source_repo, "cat-file", "blob", blob)


def captured_check(args):
    plan = base.read_json(CAPTURED)
    fails = []
    listed = set()
    for it in plan["files"]:
        blob, raw = blob_of(args, plan, it["source"])
        if blob != it["blob"]:
            fails.append("%s: the blob is not the list's" % it["source"])
        p = os.path.join(REPO_ROOT, it["file"])
        listed.add(os.path.basename(p))
        data = None
        if os.path.isfile(p):
            with open(p, "rb") as f:
                data = f.read()
        fails += captured_errors(it, data, raw)
    folder = os.path.join(REPO_ROOT, plan["dest"])
    for n in sorted(os.listdir(folder)) if os.path.isdir(folder) else []:
        if n.endswith(".hex") and n not in listed:
            fails.append("%s/%s: not in the list" % (plan["dest"], n))
    for f in fails:
        print("FAIL " + f)
    print("captured sets: %d files, %d bytes, %d differences"
          % (len(plan["files"]), sum(i["bytes"] for i in plan["files"]), len(fails)))
    return 1 if fails else 0


def cmd_make(args):
    plan = base.read_json(CAPTURED)
    for it in plan["files"]:
        _, raw = blob_of(args, plan, it["source"])
        if hashlib.sha256(raw).hexdigest() != it["sha256"]:
            print("FAIL %s: the blob's SHA-256 is not the list's" % it["source"])
            return 1
        p = os.path.join(REPO_ROOT, it["file"])
        os.makedirs(os.path.dirname(p), exist_ok=True)
        with open(p, "wb") as f:
            f.write(base.crlf_bytes(hex_lines(raw)))
        print("wrote %s" % it["file"])
    plan = base.read_json(PLAN)
    rw = base.read_rewrites(REWRITES)
    rows = []
    for it in plan["files"]:
        full, blob, raw = base.source_blob(args, plan, it["source"])
        if hashlib.sha256(raw).hexdigest() != it["sha256"]:
            print("FAIL %s: the blob's SHA-256 is not the plan's" % full)
            return 1
        here = plan["dest"] + "/" + it["source"]
        entries = rw.get(here, [])
        out = base.crlf_bytes(base.rewrite_lines(here, base.lf_lines(raw), entries))
        p = os.path.join(REPO_ROOT, here)
        os.makedirs(os.path.dirname(p), exist_ok=True)
        with open(p, "wb") as f:
            f.write(out)
        changed = "line endings LF to CRLF"
        if entries:
            changed += "; lines rewritten: %d (scripts/arrival-audio/candidate-rewrites.json)" % len(entries)
        rows.append([here, full, plan["source_commit"], blob, it["sha256"], str(it["lines"]),
                     hashlib.sha256(out).hexdigest(), it["notices"], "kept", changed,
                     plan["design_record"]])
        print("wrote %s" % here)
    with open(os.path.join(REPO_ROOT, plan["manifest"]), "wb") as f:
        f.write(base.crlf_bytes(["\t".join(base.MANIFEST_HEAD)] + ["\t".join(r) for r in rows]))
    print("wrote %s" % plan["manifest"])
    return 0


# -- the engine's candidate ---------------------------------------------------

def held_numbers(it):
    out = set()
    for h in it["held"]:
        out.update(range(h["lines"][0], h["lines"][1] + 1))
    return out


def engine_lines(it, lines):
    """The candidate's lines: the source's, less every held line."""
    held = held_numbers(it)
    return [l for i, l in enumerate(lines, 1) if i not in held]


def engine_source_errors(it, raw):
    """A source file that is not the plan's: its SHA-256, its line count,
    the pin of each held range, the ranges in order and apart."""
    name = it["source"]
    errs = []
    if hashlib.sha256(raw).hexdigest() != it["sha256"]:
        errs.append("%s: the SHA-256 is not the plan's" % name)
        return errs
    lines = base.lf_lines(raw)
    if len(lines) != it["lines"]:
        errs.append("%s: %d lines, the plan says %d" % (name, len(lines), it["lines"]))
    last = 0
    for h in it["held"]:
        a, b = h["lines"]
        if a <= last or b < a or b > len(lines):
            errs.append("%s %d-%d: a held range out of order, overlapping or outside the file" % (name, a, b))
            continue
        last = b
        if base.sha1_text("\n".join(lines[a - 1:b])) != h["sha1"]:
            errs.append("%s %d-%d: the held range's pin does not match the source" % (name, a, b))
        if not h.get("question") or not h.get("what"):
            errs.append("%s %d-%d: a held range with no question or no description" % (name, a, b))
    return errs


def engine_compare(it, here, src_lines, got_lines):
    """The candidate against its source: equal to the source less its held
    lines. A candidate holding any line of a held range differs."""
    want = engine_lines(it, src_lines)
    if want == got_lines:
        return []
    n = next((i for i, (x, y) in enumerate(zip(want, got_lines)) if x != y), min(len(want), len(got_lines)))
    return ["%s: differs from %s less its held ranges at line %d" % (here, it["source"], n + 1)]


def held_rows(plan):
    rows = []
    for it in plan["files"]:
        for h in it["held"]:
            rows.append([plan["dest"] + "/" + it["name"], it["source"], str(h["lines"][0]), str(h["lines"][1]),
                         h["sha1"], str(h["question"]), h["what"]])
    return rows


def read_table(path, head):
    lines = base.lf_lines(candidate_bytes(path))
    if lines[0].split("\t") != head:
        raise SystemExit("%s: not the table's columns" % path)
    return [l.split("\t") for l in lines[1:] if l]


def engine_check(args):
    """Check the local candidate and the recorded omissions."""
    plan = base.read_json(ENGINE_PLAN)
    fails = []
    if len(plan["files"]) != plan["count"]:
        fails.append("the plan lists %d files, not %d" % (len(plan["files"]), plan["count"]))
    rows = dict((r[0], r) for r in read_table(plan["manifest"], ENGINE_HEAD))
    if read_table(plan["held_list"], HELD_HEAD) != held_rows(plan):
        fails.append("%s: not the plan's held ranges" % plan["held_list"])
    total = 0
    for it in plan["files"]:
        here = plan["dest"] + "/" + it["name"]
        r = rows.pop(here, None)
        n = len(held_numbers(it))
        if r is None:
            fails.append("%s: in the plan, not in the manifest" % here)
            continue
        if [r[1], *r[4:8]] != [it["source"], it["sha256"], str(it["lines"]), str(n), str(it["lines"] - n)]:
            fails.append("%s: the manifest's source columns are not the plan's" % here)
        dst = candidate_bytes(here, r[-1])
        fails += base.text_rule_errors(here, dst)
        if hashlib.sha256(dst).hexdigest() != r[8]:
            fails.append("%s: SHA-256 is not the manifest's" % here)
        got = base.lf_lines(dst)
        if len(got) != it["lines"] - n:
            fails.append("%s: %d lines, the manifest says %d" % (here, len(got), it["lines"] - n))
        total += len(got)
    for here in rows:
        fails.append("%s: in the manifest, not in the plan" % here)
    for f in fails:
        print("FAIL " + f)
    held = sum(len(it["held"]) for it in plan["files"])
    print("engine candidate: %d files, %d lines, %d held ranges; %d differences"
          % (len(plan["files"]), total, held, len(fails)))
    return check_plan(ENGINE_PLAN) | bool(fails)


# -- the range maps -----------------------------------------------------------

def bridge_bytes(item):
    # The checkout carries a new arrival until there is an object to read.
    name = item["candidate"]
    raw = base.read_dest(name)
    if raw is not None:
        return raw
    return base.crlf_bytes(base.lf_lines(
        git(name, "cat-file", "blob", item["candidate_blob"])))


def bridge_check(plan):
    manifest = base.read_json(os.path.join(REPO_ROOT, plan["bridge_arrival"]))
    rows = [r for r in held_rows(plan)
            if [int(r[2]), int(r[3])] not in plan["superseded_held_ranges"]]
    code = manifest["files"][0]
    for h in plan["bridge_held"]:
        rows.append([code["candidate"], code["source"], *map(str, h["lines"]),
                     h["sha1"], str(h["question"]), h["what"]])
    actual = base.lf_lines(base.read_dest(plan["current_held_list"]))
    if actual != ["\t".join(HELD_HEAD)] + ["\t".join(r) for r in rows]:
        raise ValueError("current bridge held list differs from the plan")
    covered = [i for a, b in plan["superseded_held_ranges"] for i in range(a, b + 1)]
    partition = [r["source_lines"] for r in code["ranges"]]
    partition += [r["lines"] for r in plan["bridge_held"]]
    if sorted(i for a, b in partition for i in range(a, b + 1)) != covered:
        raise ValueError("bridge arrival and held ranges do not partition the historical ranges")
    for item in manifest["files"]:
        name = item["candidate"]
        raw = bridge_bytes(item)
        bad = base.text_rule_errors(name, raw)
        lines = base.lf_lines(raw)
        if hashlib.sha256(raw).hexdigest() != item["candidate_sha256"] or blob_id(raw.replace(b"\r\n", b"\n")) != item["candidate_blob"]:
            bad.append(name + ": candidate digest differs")
        last = 0
        for r in item["ranges"]:
            a, b = r["candidate_lines"]
            x, y = r["source_lines"]
            if (a != last + 1 or b < a or b > len(lines) or b - a != y - x
                    or base.sha1_text("\n".join(lines[a - 1:b])) != r["sha1"]):
                bad.append(name + ": candidate range differs")
            last = b
        if last != len(lines):
            bad.append(name + ": candidate range coverage differs")
        if bad:
            raise ValueError("\n".join(bad))
    print("USBWIN 1.3 audio bridge: %d excerpts, %d held ranges"
          % (sum(len(item["ranges"]) for item in manifest["files"]), len(rows)))


def read_sources(m):
    """Every file the map names, by its path from the root."""
    bridge = {item["candidate"]: item for item in base.read_json(BRIDGE_ARRIVAL)["files"]}
    return {name: base.lf_lines(bridge_bytes(bridge[name]) if name in bridge else candidate_bytes(name))
            for name in m["files"]}


def map_errors(m, sources):
    errs = []
    for s in m["files"]:
        if s not in sources:
            errs.append("%s: named by the map, not in the candidate" % s)
    for r in m["ranges"]:
        if r["source"] not in m["files"]:
            errs.append("%s: a range of a file the map does not name" % r["source"])
    return errs


def fact_errors(comparison, dest=base.read_dest):
    """Facts-only ranges: pin the reference and every authored region, not bodies."""
    errs, ids, covered = [], set(), {}
    for source in comparison.get("sources", []):
        for fact in source["facts"]:
            if fact["id"] in ids or not fact.get("comparison"):
                errs.append("fact has a duplicate id or no comparison: " + fact["id"])
            ids.add(fact["id"])
            a, b = fact["lines"]
            if a < 1 or b < a:
                errs.append("fact range changed: " + fact["id"])
    for region in comparison.get("regions", []):
        path = region["file"]
        raw = dest(path)
        lines = base.lf_lines(raw) if raw is not None else []
        a, b = region["lines"]
        if path not in covered:
            covered[path] = [0, len(lines)]
            errs += base.text_rule_errors(path, raw) if raw is not None else [path + ": missing fact destination"]
        if a != covered[path][0] + 1 or b < a or b > len(lines):
            errs.append(path + ": fact regions overlap, leave a gap or exceed the file")
        covered[path][0] = b
        if base.sha1_text("\n".join(lines[a - 1:b])) != region["sha1"]:
            errs.append(path + ": fact region changed: " + region["name"])
        if not region.get("reason") or not region.get("facts") or any(f not in ids for f in region["facts"]):
            errs.append(path + ": fact region lacks its reason or reference")
    for path in comparison.get("destinations", []):
        if path not in covered:
            errs.append(path + ": no fact regions")
    for path, (end, total) in covered.items():
        if end != total:
            errs.append(path + ": lines after the last fact region")
    return errs


def fact_check(m):
    comparison = m.get("fact_comparison")
    if comparison is None:
        return 0
    errs = fact_errors(comparison)
    for err in errs:
        print("FAIL " + err)
    print("fact comparison: %d sources, %d facts, %d regions; %d failures" %
          (len(comparison["sources"]), sum(len(s["facts"]) for s in comparison["sources"]),
           len(comparison["regions"]), len(errs)))
    return 1 if errs else 0


def cmd_check(args):
    base.PLAN = PLAN
    read = base.read_rewrites
    base.read_rewrites = lambda: read(REWRITES)
    rc = captured_check(args)
    rc |= base.candidate_check(args)
    rc |= engine_check(args)
    try:
        bridge_check(base.read_json(ENGINE_PLAN))
    except ValueError as error:
        print("FAIL " + str(error))
        rc = 1
    for path in MAPS:
        if not os.path.isfile(path):
            continue
        print("map: %s" % os.path.basename(path))
        m = base.read_json(path)
        sources = read_sources(m)
        errs = map_errors(m, sources)
        for e in errs:
            print("FAIL " + e)
        rc |= 1 if errs else 0
        rc |= base.range_check(m, sources)
        rc |= fact_check(m)
    print("audio arrival: %s" % ("FAILED" if rc else "0 failures"))
    return rc


def cmd_make_src(args):
    for path in MAPS:
        m = base.read_json(path)
        sources = read_sources(m)
        mp = base.Map(m, sources)
        errs = map_errors(m, sources) + mp.source_errors()
        for e in errs:
            print("FAIL " + e)
        if errs:
            return 1
        for d in mp.dests():
            out = base.crlf_bytes(mp.build(d))
            bad = base.text_rule_errors(d, out)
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
    for path in MAPS:
        m = base.read_json(path)
        mp = base.Map(m, read_sources(m))
        print("map: %s" % os.path.basename(path))
        for d in mp.dests():
            rs = [r for r in mp.ranges if r.get("dest") == d]
            n = sum(r["lines"][1] - r["lines"][0] + 1 for r in rs)
            renamed = 0
            for r in rs:
                for i in range(r["lines"][0], r["lines"][1] + 1):
                    line = mp.sources[r["source"]][i - 1]
                    renamed += mp.rename(line) != line
            print("%-36s %5d candidate lines %4d renamed %3d edits %5d lines"
                  % (d, n, renamed, len([e for e in mp.edits if e["dest"] == d]), len(mp.build(d))))
        for r in mp.ranges:
            if not r.get("dest"):
                print("left out: %s %d-%d (%s): %s" % (r["source"], r["lines"][0], r["lines"][1],
                                                      r["class"], r["place"]))
    return 0


def cmd_self_test(args):
    fails = 0
    raw = bytes(range(40))
    item = {"file": "t.hex", "bytes": 40, "sha256": hashlib.sha256(raw).hexdigest()}
    good = base.crlf_bytes(hex_lines(raw))
    cases = [
        ("the bytes as they are", False, good, raw, item),
        ("missing", True, None, raw, item),
        ("one byte changed", True, good.replace(b"05", b"06"), raw, item),
        ("a byte dropped", True, good.replace(b" 27", b""), raw, item),
        ("a short line before the last", True, good.replace(b" 0f\r\n", b"\r\n"), raw, item),
        ("upper case", True, good.replace(b"0a", b"0A"), raw, item),
        ("a line ending that is not CRLF", True, good.replace(b"\r\n", b"\n"), raw, item),
        ("a blob that differs", True, good, raw + b"x", item),
        ("the list's SHA-256 wrong", True, good, raw, dict(item, sha256="0" * 64)),
        ("the list's size wrong", True, good, raw, dict(item, bytes=41)),
    ]
    for label, want, data, blob, it in cases:
        if bool(captured_errors(it, data, blob)) != want:
            print("FAIL self-test %s" % label)
            fails += 1
    n = len(cases)
    m = {"files": ["a.c"], "ranges": [{"source": "b.c", "lines": [1, 1], "sha1": "", "class": "core"}]}
    n += 1
    if len(map_errors(m, {})) != 2:
        print("FAIL self-test: a file named and absent, or placed and not named, was taken")
        fails += 1
    # The engine's candidate: a source of six lines, lines 2-3 and 5 held.
    src = ["a", "#ifdef X", "x();", "b", "#endif", "c"]
    sraw = base.crlf_bytes(src)

    def held(a, b):
        return {"lines": [a, b], "sha1": base.sha1_text("\n".join(src[a - 1:b])), "question": 213, "what": "x"}
    it = {"source": "s.c", "lines": 6, "sha256": hashlib.sha256(sraw).hexdigest(),
          "held": [held(2, 3), held(5, 5)]}
    engine_cases = [
        ("the candidate as made", False, lambda: engine_compare(it, "c", src, ["a", "b", "c"])),
        ("a held line in the candidate", True, lambda: engine_compare(it, "c", src, ["a", "x();", "b", "c"])),
        ("a held line in place of its neighbour", True, lambda: engine_compare(it, "c", src, ["a", "#endif", "c"])),
        ("a line of the source dropped", True, lambda: engine_compare(it, "c", src, ["a", "c"])),
        ("the source as planned", False, lambda: engine_source_errors(it, sraw)),
        ("the source changed", True, lambda: engine_source_errors(it, sraw.replace(b"x();", b"y();"))),
        ("a held range's pin wrong", True,
         lambda: engine_source_errors(dict(it, held=[dict(held(2, 3), sha1="0" * 40)]), sraw)),
        ("held ranges overlapping", True, lambda: engine_source_errors(dict(it, held=[held(2, 3), held(3, 5)]), sraw)),
        ("a held range past the end", True,
         lambda: engine_source_errors(dict(it, held=[{"lines": [6, 7], "sha1": "", "question": 1, "what": "x"}]), sraw)),
        ("a held range with no question", True,
         lambda: engine_source_errors(dict(it, held=[dict(held(2, 3), question=None)]), sraw)),
    ]
    for label, want, run in engine_cases:
        if bool(run()) != want:
            print("FAIL self-test engine: %s" % label)
            fails += 1
    n += len(engine_cases)
    fact = {"id": "one", "lines": [1, 1], "sha1": base.sha1_text("x"), "comparison": "facts only"}
    region = {"file": "d.c", "name": "one", "lines": [1, 1], "sha1": base.sha1_text("x"),
              "facts": ["one"], "reason": "authored"}
    source = {"source": "s.c", "sha256": hashlib.sha256(b"x\r\n").hexdigest(), "facts": [fact]}
    comparison = {"sources": [source], "regions": [region]}
    fact_cases = [
        (False, comparison, b"x\r\n", b"x\r\n"),
        (True, comparison, b"x\r\n", b"y\r\n"),
        (True, comparison, b"x\r\n", b"x\r\ny\r\n"),
        (True, dict(comparison, regions=[region, region]), b"x\r\n", b"x\r\n"),
        (True, dict(comparison, regions=[dict(region, facts=["absent"])]), b"x\r\n", b"x\r\n"),
        (True, dict(comparison, regions=[dict(region, reason="")]), b"x\r\n", b"x\r\n"),
        (True, dict(comparison, regions=[dict(region, lines=[2, 2])]), b"x\r\n", b"x\r\n"),
    ]
    for want, model, snapshot, authored in fact_cases:
        if bool(fact_errors(model, lambda path: authored)) != want:
            print("FAIL self-test fact comparison")
            fails += 1
    n += len(fact_cases)
    print("audio_arrival.py self-test: %d cases, %d failures" % (n, fails))
    return 1 if fails else 0


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("command", choices=["make", "make-src", "check", "report", "self-test"])
    ap.add_argument("--source-repo")
    args = ap.parse_args()
    if not args.source_repo:
        args.source_repo = os.environ.get("RDCU_WDMFREE") or \
            os.path.normpath(os.path.join(REPO_ROOT, "..", "usb-wdm-free"))
    return {"make": cmd_make, "make-src": cmd_make_src, "check": cmd_check,
            "report": cmd_report, "self-test": cmd_self_test}[args.command](args)


if __name__ == "__main__":
    sys.exit(main())
