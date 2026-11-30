#!/usr/bin/env python3
"""uvc98_arrival.py - usb-wdm-free's uvc98 into this repository.

Design record 0003, section 3.1 (which of its files come), record 0017,
section 2 (uvc98, the base of the WDM binary) and roadmap task 8.2: the
unadapted candidate candidate/usb-wdm-free/uvc98, the files of the plan
uvc98-files.json (usb-wdm-free's src/video/uvc98 at commit
8f8ad83c33aa0f3f916b4b37bfa3caf1bdbee30b), each with its line count and the
SHA-256 of its blob; LF made CRLF, and the lines of comment-rewrites.json
rewritten (a date, which no tracked file here may carry), each pinned by the
SHA-1 of its source line and with its reason; with its manifest ARRIVAL.tsv.

The candidate is not built, and nothing under src/ includes it: it is the
comparison base of the merge with the video core (record 0003, section 4.9;
task 8.3). CamCheck arrived directly in src/class/video/rdcuview.c by the
later decision (record 0075). The check also compares its arrival blob
with the pinned source blob.

Commands, from the root of this repository:

    python scripts/arrival-uvc98/uvc98_arrival.py survey      the source folder's files, for the plan
    python scripts/arrival-uvc98/uvc98_arrival.py plan        the plan of the files that come
    python scripts/arrival-uvc98/uvc98_arrival.py pin         the rewrites' pins, from the source
    python scripts/arrival-uvc98/uvc98_arrival.py make        the candidate and its manifest
    python scripts/arrival-uvc98/uvc98_arrival.py check       the candidate and direct arrival checks
    python scripts/arrival-uvc98/uvc98_arrival.py self-test   this script's cases
    python scripts/arrival-uvc98/uvc98_arrival.py crlf FILE.. write the named files with CRLF

Option: --source-repo DIR (a clone of usb-wdm-free; default the environment
variable RDCU_WDMFREE, else ../usb-wdm-free beside this repository). The
clone is only read, with git at the commit the plan names; nothing is
written in it. check reads it for the comparison.

Python 3, standard library only.

Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
"""

import argparse
import hashlib
import json
import os
import re
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO_ROOT = os.path.normpath(os.path.join(HERE, "..", ".."))
PLAN = os.path.join(HERE, "uvc98-files.json")
REWRITES = os.path.join(HERE, "comment-rewrites.json")
MANIFEST_HEAD = ["file_here", "source_path", "source_commit", "source_blob_sha1",
                 "source_sha256", "lines", "sha256_here", "notices_in_source",
                 "notices_kept", "changed_on_arrival", "design_record"]
NOTICE_RE = re.compile(r"SPDX-License-Identifier|Copyright")
NOT_BROUGHT = [
    "README.md",
    "preview.cmd",
    "UVCM2.INF", "UVCM298.INF", "UVCSIM.INF", "UVCSIM1.INF",
    "uvcm1.rc", "uvcm2.rc", "uvcmini.rc",
]
DIRECT_ARRIVAL = {"camcheck.c": "a6a1fef5bdcd65d8f525108f90b3212a48ae3723:src/class/video/rdcuview.c"}
SOURCE_COMMIT = "8f8ad83c33aa0f3f916b4b37bfa3caf1bdbee30b"
SOURCE_PREFIX = "src/video/uvc98/"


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


def source_repo(args):
    if args.source_repo:
        return args.source_repo
    env = os.environ.get("RDCU_WDMFREE")
    if env:
        return env
    return os.path.join(REPO_ROOT, "..", "usb-wdm-free")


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


def source_files(repo):
    """The source folder's files, each with its relative path and bytes."""
    names = git(repo, "ls-tree", "-r", "--name-only", SOURCE_COMMIT,
                "--", SOURCE_PREFIX.rstrip("/") + "/").decode("ascii").split("\n")
    for full in names:
        if not full:
            continue
        rel = full[len(SOURCE_PREFIX):]
        raw = git(repo, "cat-file", "blob", "%s:%s" % (SOURCE_COMMIT, full))
        yield rel, raw


def plan_entry(rel, raw):
    return {"source": rel, "lines": raw.count(b"\n"),
            "sha256": hashlib.sha256(raw).hexdigest(), "notices": notices_of(raw)}


def cmd_show(args):
    """Print source lines with their numbers, for the rewrite entries."""
    repo = source_repo(args)
    name = args.paths[0]
    lo = int(args.paths[1])
    hi = int(args.paths[2])
    raw = git(repo, "cat-file", "blob", "%s:%s%s" % (SOURCE_COMMIT, SOURCE_PREFIX, name))
    lines = survey_lines(raw)
    for i in range(lo, min(hi, len(lines)) + 1):
        print("%s:%d: %s" % (name, i, lines[i - 1]))
    return 0


def self_test():
    fails = []
    cases = 0

    def case(what, got, want):
        nonlocal cases
        cases += 1
        if got != want:
            fails.append("%s: %s, %s expected" % (what, got, want))

    def refused(fn):
        try:
            fn()
        except SystemExit:
            return True
        return False

    case("a clean CRLF file", len(text_rule_errors("a", b"a\r\nb\r\n")), 0)
    case("an LF file", len(text_rule_errors("a", b"a\nb\r\n")), 1)
    lines = ["a", "b", "c"]
    e = [{"line": 2, "source_sha1": sha1_text("b"), "arrived": "B"}]
    case("a rewrite", rewrite_lines("f", lines, e), ["a", "B", "c"])
    case("a rewrite with a wrong pin",
         refused(lambda: rewrite_lines("f", lines, [{"line": 2, "source_sha1": "0", "arrived": "B"}])),
         True)
    case("a rewrite past the end",
         refused(lambda: rewrite_lines("f", lines, [{"line": 4, "source_sha1": sha1_text("c"), "arrived": "C"}])),
         True)
    case("a source file is brought", is_brought("uvcdesc.c"), True)
    case("CamCheck is excluded from the candidate", is_brought("camcheck.c"), False)
    case("testdata is not brought", is_brought("testdata/brio100/CONFIG.BIN"), False)
    case("the source README is not brought", is_brought("README.md"), False)
    case("a build script is not brought", is_brought("build.cmd"), False)
    case("notices of a head",
         notices_of(b"/* SPDX-License-Identifier: GPL-2.0-or-later\r\n"
                    b" * Copyright (C) 2026 Example */\r\nint x;\r\n"),
         "SPDX-License-Identifier: GPL-2.0-or-later; Copyright (C) 2026 Example")
    case("no notice", notices_of(b"int x;\r\n"), "none")
    for f in fails:
        print("FAIL " + f)
    print("self-test: %d cases, %d failures" % (cases, len(fails)))
    return 1 if fails else 0


def cmd_pin(args):
    """Set every rewrite's source_sha1 from the source line, so that no hash
    is typed by hand."""
    m = read_json(REWRITES)
    repo = source_repo(args)
    for e in m["entries"]:
        if "/uvc98/" not in e["file"]:
            raise SystemExit("%s: not a candidate path" % e["file"])
        rel = e["file"].split("/uvc98/", 1)[1]
        raw = git(repo, "cat-file", "blob", "%s:%s%s" % (SOURCE_COMMIT, SOURCE_PREFIX, rel))
        lines = lf_lines(raw)
        i = e["line"]
        if i < 1 or i > len(lines):
            raise SystemExit("%s line %d: past the end" % (e["file"], i))
        e["source_sha1"] = sha1_text(lines[i - 1])
        print("%s:%d %s" % (rel, i, e["source_sha1"]))
    text = json.dumps(m, indent=2) + "\n"
    with open(REWRITES, "wb") as f:
        f.write(crlf_bytes(text.split("\n")[:-1]))
    print("wrote %s: %d entries" % (os.path.relpath(REWRITES, REPO_ROOT), len(m["entries"])))
    return 0


def cmd_plan(args):
    """Write the plan of the files that come, from the source commit; the
    plan then pins each file's line count and SHA-256."""
    repo = source_repo(args)
    files = [plan_entry(rel, raw) for rel, raw in source_files(repo) if is_brought(rel)]
    plan = {
        "about": "usb-wdm-free's uvc98, brought in as it stands as the unadapted candidate "
                 "candidate/usb-wdm-free/uvc98 (record 0003, section 3.1; record 0017, "
                 "section 2; roadmap task 8.2): its sources, headers, host tests, simulators "
                 "and test tools; nothing renamed, split or restructured; the changes on "
                 "arrival are LF to CRLF and the lines of comment-rewrites.json. Each file's "
                 "line count and the SHA-256 of its blob. Not brought: README.md, which this "
                 "candidate's own README replaces; the INFs and resource scripts, written "
                 "anew here under the names of README.md; the build and test scripts, which "
                 "this repository's scripts replace; preview.cmd, outside by question 3; "
                 "and testdata, its three binary files waiting with no licence "
                 "(record 0003, section 3.1) and its README not brought, the Brio 100 "
                 "descriptors having arrived as hex in tests/host/captured by question 356. "
                 "The later decision (maintainers: \"Viewer from CamCheck\") brought camcheck.c "
                 "directly into src/class/video/rdcuview.c (record 0075).",
        "source_commit": SOURCE_COMMIT,
        "source_prefix": SOURCE_PREFIX,
        "dest": "candidate/usb-wdm-free/uvc98",
        "manifest": "candidate/usb-wdm-free/uvc98/ARRIVAL.tsv",
        "design_record": "record 0003, section 3.1; record 0017, section 2; roadmap task 8.2",
        "count": len(files),
        "files": files,
    }
    text = json.dumps(plan, indent=2) + "\n"
    with open(PLAN, "wb") as f:
        f.write(crlf_bytes(text.replace("\r\n", "\n").split("\n")[:-1]))
    print("wrote %s: %d files" % (os.path.relpath(PLAN, REPO_ROOT), len(files)))
    return 0


def source_blob(repo, plan, path):
    full = plan["source_prefix"] + path
    blob = git(repo, "rev-parse", "%s:%s" % (plan["source_commit"], full)).decode("ascii").strip()
    return full, blob, git(repo, "cat-file", "blob", blob)


def survey_lines(raw):
    """The lines of a file's bytes for the survey, a byte outside ASCII
    read as latin-1 rather than refused."""
    text = raw.decode("latin-1").replace("\r\n", "\n")
    if text.endswith("\n"):
        text = text[:-1]
    return text.split("\n")


def notices_of(raw):
    out = []
    for line in survey_lines(raw)[:20]:
        if not NOTICE_RE.search(line):
            continue
        s = line.strip()
        for lead in ("rem ", "/*", "*", "//", "#", ";"):
            if s.startswith(lead):
                s = s[len(lead):].strip()
        if s.endswith("*/"):
            s = s[:-2].strip()
        if s and s not in out:
            out.append(s)
    return "; ".join(out) if out else "none"


def is_brought(rel):
    """Whether the file goes into the unadapted candidate under record
    0003, section 3.1. The INFs, resources and build and test scripts have
    replacements here. preview.cmd and testdata stay outside the candidate.
    Record 0075 puts camcheck.c directly in src/.
    """
    if rel in NOT_BROUGHT or rel in DIRECT_ARRIVAL:
        return False
    if rel.startswith("testdata/"):
        return False
    if rel.endswith((".cmd", ".ps1")):
        return False
    return True


DATE_RE = re.compile(r"\b(19|20)\d\d[-/]\d{1,2}[-/]\d{1,2}\b")


def cmd_survey(args):
    """The source folder's files and the lines in them that carry a date."""
    repo = source_repo(args)
    names = git(repo, "ls-tree", "-r", "--name-only", SOURCE_COMMIT,
                "--", SOURCE_PREFIX.rstrip("/") + "/").decode("ascii").split("\n")
    rows = []
    dated = []
    nonascii = []
    for full in names:
        if not full:
            continue
        rel = full[len(SOURCE_PREFIX):]
        raw = git(repo, "cat-file", "blob", "%s:%s" % (SOURCE_COMMIT, full))
        lines = survey_lines(raw)
        rows.append((rel, len(lines), hashlib.sha256(raw).hexdigest(), notices_of(raw)))
        for i, line in enumerate(lines, 1):
            if DATE_RE.search(line):
                dated.append("%s:%d: %s" % (rel, i, line))
            if any(ord(c) > 127 for c in line):
                nonascii.append("%s:%d: %s" % (rel, i, line))
    for rel, n, sha, notices in rows:
        print("%s\t%d\t%s\t%s" % (rel, n, sha, notices))
    print("")
    for d in dated:
        print("DATE %s" % d)
    for d in nonascii:
        print("NON-ASCII %s" % d)
    print("survey: %d files, %d dated lines, %d lines outside ASCII"
          % (len(rows), len(dated), len(nonascii)))
    return 0


def cmd_make(args):
    plan = read_json(PLAN)
    rw = read_rewrites()
    repo = source_repo(args)
    rows = []
    for it in plan["files"]:
        full, blob, raw = source_blob(repo, plan, it["source"])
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
            changed += "; %d lines rewritten (scripts/arrival-uvc98/comment-rewrites.json)" % len(entries)
        rows.append([here, full, plan["source_commit"], blob, it["sha256"], str(it["lines"]),
                     hashlib.sha256(out).hexdigest(), it["notices"], "kept", changed,
                     plan["design_record"]])
        print("wrote %s" % here)
    with open(os.path.join(REPO_ROOT, plan["manifest"]), "wb") as f:
        f.write(crlf_bytes(["\t".join(MANIFEST_HEAD)] + ["\t".join(r) for r in rows]))
    print("wrote %s" % plan["manifest"])
    return 0


def read_manifest(path):
    with open(path, "rb") as f:
        lines = lf_lines(f.read())
    head = lines[0].split("\t")
    if head != MANIFEST_HEAD:
        raise SystemExit("%s: not the manifest's columns" % path)
    return [dict(zip(head, l.split("\t"))) for l in lines[1:] if l]


def cmd_check(args):
    """Every candidate file equals its source blob, CRLF read as LF and the
    listed lines rewritten; each blob has the record's SHA-256 and line
    count; the manifest names every file of the plan with the hashes of the
    files as they stand. A direct arrival matches its pinned source blob."""
    plan = read_json(PLAN)
    rw = read_rewrites()
    repo = source_repo(args)
    rows = read_manifest(os.path.join(REPO_ROOT, plan["manifest"]))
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
        full, blob, raw = source_blob(repo, plan, it["source"])
        if hashlib.sha256(raw).hexdigest() != it["sha256"]:
            fails.append("%s: the blob's SHA-256 is not the record's" % full)
        if raw.count(b"\n") != it["lines"]:
            fails.append("%s: %d lines, the record says %d" % (full, raw.count(b"\n"), it["lines"]))
        if (r["source_path"], r["source_commit"], r["source_blob_sha1"], r["source_sha256"]) != \
                (full, plan["source_commit"], blob, it["sha256"]):
            fails.append("%s: the manifest's source columns are not the plan's" % here)
        p = os.path.join(REPO_ROOT, here)
        if not os.path.isfile(p):
            fails.append("%s: missing" % here)
            continue
        with open(p, "rb") as f:
            dst = f.read()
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
    for rel, arrival in DIRECT_ARRIVAL.items():
        full, source, _ = source_blob(repo, plan, rel)
        actual = git(REPO_ROOT, "rev-parse", "--verify", arrival).decode("ascii").strip()
        if actual != source:
            fails.append("%s: arrival blob %s differs from source blob %s" % (full, actual, source))
        else:
            print("direct arrival: %s matches source blob %s" % (full, source))
    for f in fails:
        print("FAIL " + f)
    print("candidate: %d files, %d lines, line endings normalised, %d lines rewritten as listed, "
          "%d differences" % (len(plan["files"]), total, sum(len(v) for v in rw.values()), len(fails)))
    print("uvc98 arrival: %s" % ("0 failures" if not fails else "FAILED"))
    return 1 if fails else 0


def cmd_crlf(args):
    for name in args.paths:
        p = os.path.join(REPO_ROOT, name)
        with open(p, "rb") as f:
            raw = f.read()
        out = crlf_bytes(lf_lines(raw))
        with open(p, "wb") as f:
            f.write(out)
        print("wrote %s with CRLF" % name)
    return 0


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("command", choices=("survey", "show", "plan", "pin", "make", "check",
                                        "self-test", "crlf"))
    ap.add_argument("paths", nargs="*")
    ap.add_argument("--source-repo", default="")
    args = ap.parse_args()
    if args.command == "survey":
        return cmd_survey(args)
    if args.command == "show":
        return cmd_show(args)
    if args.command == "plan":
        return cmd_plan(args)
    if args.command == "pin":
        return cmd_pin(args)
    if args.command == "self-test":
        return self_test()
    if args.command == "make":
        return cmd_make(args)
    if args.command == "check":
        return cmd_check(args)
    if not args.paths:
        ap.error("crlf needs at least one file")
    return cmd_crlf(args)


if __name__ == "__main__":
    sys.exit(main())
