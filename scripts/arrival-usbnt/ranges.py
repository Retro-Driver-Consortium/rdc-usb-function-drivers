#!/usr/bin/env python3
# Own copy from rdc-usb-core scripts/arrival-usbnt/ranges.py, SHA-256 8b55f76cf621ccf2ec6f95bc9786178de426b6dd5d8027a2096a8917d69f17b9; notices retained.
"""Check, show or materialize ranges from a source map.

A map can supply historical or tracked local_sources or a pinned source_commit from
a checkout named by source_repo or --source-repo. Use --map FILE to
choose a map, or --self-test to check the shared range logic.
"""

import argparse
import difflib
import hashlib
import json
import os
import re
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO_ROOT = os.path.normpath(os.path.join(HERE, "..", ".."))
TOOLS = os.path.join(REPO_ROOT, "scripts", "arrival")
sys.dont_write_bytecode = True
sys.path.insert(0, TOOLS)
from candidate_history import candidate_bytes  # noqa: E402
# Local empty map: FD has no upstream USBNT arrival map beside this tool.
EMPTY_MAP = os.path.join(TOOLS, "renames-storage-candidate.json")
KINDS = ("insert", "delete", "replace")
STRING = re.compile(r'"(\\.|[^"\\])*"')


class RangeMap(dict):
    """Keep the map's location outside the serializable mapping."""

    def __init__(self, values, path):
        super().__init__(values)
        self.directory = os.path.dirname(os.path.abspath(path))


def map_path(m):
    """The rename map the range map names (rename_map, relative to the
    range map's folder), else the empty one."""
    if not m.get("rename_map"):
        return EMPTY_MAP
    return os.path.normpath(os.path.join(getattr(m, "directory", HERE), m["rename_map"]))


def source_repo(args, m):
    """Return the checkout named for a pinned source map."""
    if args.source_repo:
        return args.source_repo
    if m.get("source_repo"):
        return os.path.normpath(os.path.join(REPO_ROOT, m["source_repo"]))
    return None


def rename_strings(text, rows):
    """The map's rows of context c-string applied to the string literals of
    a built destination, by word, as the comparison applies them. A row of
    match "exact" takes only a literal that is the whole of its text, and a
    row with preceded_by only a literal whose code just before it ends in
    that name, as the map's rows state (arrival_map.py, substitute)."""
    for row in rows:
        if "c-string" not in row["contexts"]:
            continue
        word = re.compile(r"\b" + re.escape(row["old"]) + r"\b")
        exact = row.get("match") == "exact"
        before = row.get("preceded_by")

        def one(s, row=row, word=word, exact=exact, before=before, src=text):
            lit = s.group(0)
            if exact and lit[1:-1] != row["old"]:
                return lit
            if before is not None:
                prev = PREV_NAME.search(src, 0, s.start())
                if prev is None or prev.group(1) != before:
                    return lit
            return word.sub(lambda _: row["new"], lit)
        text = STRING.sub(one, text)
    return text


# the name a literal follows, white space between (rename_strings)
PREV_NAME = re.compile(r"([A-Za-z_]\w*)\s*\Z")
STATIC_DEF = re.compile(r"^static\s+[^;=(]*?\b([A-Za-z_]\w*)\s*\(")
IDENT = re.compile(r"[A-Za-z_]\w*")


class MapError(Exception):
    pass


def sha1_text(text):
    return hashlib.sha1(text.encode("ascii")).hexdigest()


def read_json(path):
    with open(path, "rb") as f:
        return json.loads(f.read().decode("ascii"))


def load_core():
    sys.path.insert(0, TOOLS)
    sys.dont_write_bytecode = True
    import arrival_map  # noqa: E402
    import strip_compare  # noqa: E402
    return arrival_map, strip_compare


def git_source(repo, commit, path):
    p = subprocess.run(["git", "-C", repo, "cat-file", "blob", "%s:%s" % (commit, path)],
                       stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    if p.returncode != 0:
        raise MapError("git cat-file %s:%s failed in %s" % (commit, path, repo))
    return p.stdout.decode("ascii").replace("\r\n", "\n")


def split_lines(text):
    lines = text.split("\n")
    if lines and lines[-1] == "":
        lines.pop()
    return lines


def lines_text(lines, a, b):
    return "\n".join(lines[a - 1:b])


class Plan:
    """The map with its sources read: sources maps a source path to its lines."""

    def __init__(self, m, sources):
        self.m = m
        self.sources = sources
        self.ranges = m["ranges"]
        self.edits = m.get("edits", [])

    # -- the source part ------------------------------------------------
    def source_errors(self):
        errs = []
        for src in self.m["sources"]:
            if src not in self.sources:
                errs.append("%s: not read" % src)
                continue
            n = len(self.sources[src])
            seen = [0] * (n + 1)
            for r in self.ranges:
                if r["source"] != src:
                    continue
                a, b = r["lines"]
                if a < 1 or b > n or a > b:
                    errs.append("%s %d-%d: outside the file (%d lines)" % (src, a, b, n))
                    continue
                for i in range(a, b + 1):
                    seen[i] += 1
                if sha1_text(lines_text(self.sources[src], a, b)) != r["sha1"]:
                    errs.append("%s %d-%d: the pin does not match the source" % (src, a, b))
                if r.get("dest") is None and not r.get("place"):
                    errs.append("%s %d-%d: left out with no place" % (src, a, b))
                if not r.get("class"):
                    errs.append("%s %d-%d: no class" % (src, a, b))
            for i in range(1, n + 1):
                if seen[i] == 0:
                    errs.append("%s line %d: not placed" % (src, i))
                elif seen[i] > 1:
                    errs.append("%s line %d: placed %d times" % (src, i, seen[i]))
        for r in self.ranges:
            if r["source"] not in self.m["sources"]:
                errs.append("%s: a range of a file the map does not list" % r["source"])
        for e in self.edits:
            errs.extend(self.edit_errors(e))
        errs.extend(self.linkage_errors())
        errs.extend(self.new_file_errors())
        return errs

    def range_of(self, dest, src, line):
        for r in self.ranges:
            if r.get("dest") == dest and r["source"] == src and r["lines"][0] <= line <= r["lines"][1]:
                return r
        return None

    def edit_errors(self, e):
        where = "%s: edit at %s %s" % (e.get("dest"), e.get("source"), e.get("lines") or e.get("at"))
        if e.get("kind") not in KINDS:
            return ["%s: kind %r" % (where, e.get("kind"))]
        if not e.get("reason"):
            return ["%s: no reason" % where]
        lines = self.sources.get(e["source"])
        if lines is None:
            return ["%s: source not read" % where]
        if e["kind"] == "insert":
            side, line = e["at"]
            if side not in ("before", "after"):
                return ["%s: at must be before or after" % where]
            if self.range_of(e["dest"], e["source"], line) is None:
                return ["%s: the anchor is not in a range of the destination" % where]
            if sha1_text(lines_text(lines, line, line)) != e["sha1"]:
                return ["%s: the anchor's pin does not match" % where]
            return []
        a, b = e["lines"]
        r = self.range_of(e["dest"], e["source"], a)
        if r is None or b > r["lines"][1]:
            return ["%s: not inside one range of the destination" % where]
        if sha1_text(lines_text(lines, a, b)) != e["sha1"]:
            return ["%s: the pin does not match the source" % where]
        if e["kind"] == "replace" and "text" not in e:
            return ["%s: a replacement with no text" % where]
        return []

    def linkage_errors(self):
        """A static function defined in one destination and named in a range
        of another needs a linkage edit on its definition line."""
        errs = []
        defs = []
        for r in self.ranges:
            if r.get("dest") is None:
                continue
            code = self.code_lines(r["source"])
            for i in range(r["lines"][0], r["lines"][1] + 1):
                m = STATIC_DEF.match(code[i - 1])
                if m and not self.declares_only(r["source"], i):
                    defs.append((m.group(1), r["dest"], r["source"], i))
        for name, dest, src, line in defs:
            users = set()
            for r in self.ranges:
                if r.get("dest") == dest:
                    continue
                if r.get("dest") is None and not self.m.get("left_out_links"):
                    continue
                # an assembly destination never names a C static: what it
                # calls is external, and its ';' comments are not C's
                if (r.get("dest") or "").lower().endswith(ASM_EXT):
                    continue
                for ln in self.kept_code(r):
                    if name in IDENT.findall(ln):
                        users.add(r["dest"] or "the host (%s)" % r.get("place"))
                        break
            if not users:
                continue
            ok = any(e.get("linkage") and e["dest"] == dest and e["source"] == src
                     and e["kind"] == "replace" and e["lines"][0] <= line <= e["lines"][1]
                     for e in self.edits)
            if not ok:
                errs.append("%s: static %s (%s %d) is used by %s; no linkage edit"
                            % (dest, name, src, line, ", ".join(sorted(users))))
        return errs

    def kept_lines(self, r):
        """The lines of a range that its edits do not delete or replace."""
        a, b = r["lines"]
        gone = set()
        for e in self.edits:
            if e["kind"] in ("delete", "replace") and e["dest"] == r.get("dest") \
                    and e["source"] == r["source"]:
                gone.update(range(e["lines"][0], e["lines"][1] + 1))
        return [self.sources[r["source"]][i - 1] for i in range(a, b + 1) if i not in gone]

    def kept_code(self, r):
        """The code of the lines kept_lines gives: for a C source its
        comments removed as the whole file reads them, a comment that spans
        lines included, and its string literals emptied; for any other
        source each line's own comment and strings (strip_comment)."""
        a, b = r["lines"]
        kept = set(range(a, b + 1))
        for e in self.edits:
            if e["kind"] in ("delete", "replace") and e["dest"] == r.get("dest") \
                    and e["source"] == r["source"]:
                kept.difference_update(range(e["lines"][0], e["lines"][1] + 1))
        code = self.code_lines(r["source"])
        return [code[i - 1] for i in range(a, b + 1) if i in kept]

    def code_lines(self, src):
        """A source's lines with their C comments removed across lines and
        their literals emptied (a C file), else each line by
        strip_comment."""
        cache = self.__dict__.setdefault("_code", {})
        if src not in cache:
            lines = self.sources[src]
            if not src.lower().endswith((".c", ".h")):
                cache[src] = [strip_comment(ln) for ln in lines]
            else:
                text = C_LITERAL.sub(blank_literal, "\n".join(lines))
                cache[src] = text.split("\n")
        return cache[src]

    def declares_only(self, src, line):
        """Whether the static named at a line is a declaration: its first
        ';' comes before any '{' (the code read past the line's end)."""
        code = self.code_lines(src)
        for i in range(line - 1, len(code)):
            for ch in code[i]:
                if ch == ";":
                    return True
                if ch == "{":
                    return False
        return False

    # -- building a destination -------------------------------------------
    def dests(self):
        out = []
        for r in self.ranges:
            d = r.get("dest")
            if d is not None and d not in out:
                out.append(d)
        for f in self.m.get("new_files", []):
            if f["dest"] not in out:
                out.append(f["dest"])
        return out

    def new_file(self, dest):
        for f in self.m.get("new_files", []):
            if f["dest"] == dest:
                return f
        return None

    def new_file_errors(self):
        """A file written new for a move (a header that declares a moved
        function, say): its whole code is in the map, with its reason, and
        no range or edit of a source reaches it."""
        errs = []
        seen = set()
        for f in self.m.get("new_files", []):
            d = f.get("dest")
            if not d or "text" not in f or not f.get("reason"):
                errs.append("%s: a new file needs dest, text and reason" % d)
                continue
            if d in seen:
                errs.append("%s: a new file listed twice" % d)
            seen.add(d)
            if any(r.get("dest") == d for r in self.ranges) or \
                    any(e.get("dest") == d for e in self.edits):
                errs.append("%s: a new file is also a destination of ranges or edits" % d)
        return errs

    def build(self, dest):
        nf = self.new_file(dest)
        if nf is not None:
            return nf["text"] + "\n"
        out = []
        for r in self.ranges:
            if r.get("dest") != dest:
                continue
            src = r["source"]
            lines = self.sources[src]
            mine = [e for e in self.edits if e["dest"] == dest and e["source"] == src]
            i = r["lines"][0]
            while i <= r["lines"][1]:
                for e in mine:
                    if e["kind"] == "insert" and e["at"] == ["before", i]:
                        out.extend(e["text"].split("\n"))
                span = [e for e in mine if e["kind"] in ("delete", "replace") and e["lines"][0] == i]
                if span:
                    e = span[0]
                    if e["kind"] == "replace":
                        out.extend(e["text"].split("\n"))
                    last = e["lines"][1]
                else:
                    out.append(lines[i - 1])
                    last = i
                for k in range(i, last + 1):
                    for e2 in mine:
                        if e2["kind"] == "insert" and e2["at"] == ["after", k]:
                            out.extend(e2["text"].split("\n"))
                i = last + 1
        return "\n".join(out) + "\n"


ASM_EXT = (".asm", ".inc")
MAX_ASM_REPORTED = 20


def asm_code(line):
    """A NASM line without its comment, its runs of spaces and tabs outside quoted
    strings made one, trimmed; a quoted string kept byte for byte, since its
    spaces are data."""
    out = []
    q = None
    gap = False
    for c in line:
        if q:
            out.append(c)
            if c == q:
                q = None
            continue
        if c in " \t":
            gap = True
            continue
        if c == ";":
            break
        if gap and out:
            out.append(" ")
        gap = False
        if c in "'\"`":
            q = c
        out.append(c)
    return "".join(out).strip()


def asm_lines(text):
    """(line number, code) for each line of text that holds code."""
    out = []
    for i, ln in enumerate(text.replace("\r\n", "\n").split("\n"), 1):
        c = asm_code(ln)
        if c:
            out.append((i, c))
    return out


def compare_asm(name, built, actual):
    """Differences between the NASM file built from the map and the
    destination, line by line with comments and blank lines removed."""
    a = asm_lines(built)
    b = asm_lines(actual)
    if [x for _, x in a] == [x for _, x in b]:
        return []
    out = []
    sm = difflib.SequenceMatcher(None, [x for _, x in a], [x for _, x in b], autojunk=False)
    for op, i1, i2, j1, j2 in sm.get_opcodes():
        if op == "equal":
            continue
        want = a[i1][1] if i1 < len(a) else "(nothing)"
        got = b[j1][1] if j1 < len(b) else "(nothing)"
        line = b[j1][0] if j1 < len(b) else (b[-1][0] if b else 0)
        out.append("%s: %s near destination line %d: the map gives %r, the file has %r"
                   % (name, op, line, want, got))
        if len(out) >= MAX_ASM_REPORTED:
            out.append("%s: further differences not listed" % name)
            break
    return out


C_LITERAL = re.compile(r'/\*.*?\*/|//[^\n]*|"(?:\\.|[^"\\\n])*"|\'(?:\\.|[^\'\\\n])*\'', re.S)


def blank_literal(m):
    """A comment made one space, its line breaks kept; a literal emptied."""
    s = m.group(0)
    if s.startswith("/"):
        return " " + "\n" * s.count("\n")
    return s[0] * 2


def strip_comment(line):
    line = re.sub(r"/\*.*?\*/", "", line)
    return re.sub(r'"(\\.|[^"\\])*"', '""', line)


def overlap_errors(plan):
    errs = []
    spans = {}
    for e in plan.edits:
        if e["kind"] in ("delete", "replace"):
            key = (e["dest"], e["source"])
            for (a, b) in spans.get(key, []):
                if not (e["lines"][1] < a or e["lines"][0] > b):
                    errs.append("%s: edits overlap at %s %s" % (e["dest"], e["source"], e["lines"]))
            spans.setdefault(key, []).append(tuple(e["lines"]))
    return errs


def read_plan(map_path, repo=None):
    m = RangeMap(read_json(map_path), map_path)
    sources = {}
    local = m.get("local_sources")
    if local is None and (not repo or not m.get("source_commit")):
        raise MapError("the map needs local sources or a pinned checkout")
    for name in m["sources"]:
        if local is not None:
            path = local[name]
            if path.startswith("candidate/"):
                raw = candidate_bytes(path).decode("ascii")
            else:
                with open(os.path.join(REPO_ROOT, path), encoding="ascii") as source:
                    raw = source.read()
            sources[name] = split_lines(raw.replace("\r\n", "\n"))
        else:
            sources[name] = split_lines(git_source(repo, m["source_commit"], name))
    return Plan(m, sources)


def dest_errors(plan, dest, text_of, compare, form_errors):
    """text_of(dest) gives the destination's text or None when it does not exist."""
    actual = text_of(dest)
    if actual is None:
        return None
    errs = list(form_errors(dest, actual))
    errs.extend(compare(dest, plan.build(dest), actual.replace("\r\n", "\n")))
    return errs


def run_check(args):
    try:
        plan = read_plan(args.map, source_repo(args, read_json(args.map)))
    except MapError as e:
        print("FAIL " + str(e))
        return 1
    am, sc = load_core()
    errs = plan.source_errors() + overlap_errors(plan)
    for e in errs:
        print("FAIL " + e)
    print("source part: %d files, %d ranges, %d edits; %d failures"
          % (len(plan.m["sources"]), len(plan.ranges), len(plan.edits), len(errs)))
    rmap, paths = am.RenameMap(map_path(plan.m)), am.PathRules()

    def compare(name, a, b):
        if name.lower().endswith(ASM_EXT):
            return compare_asm(name, a, b)
        return sc.compare_c(name, a, b, rmap, paths)

    fails = len(errs)
    for d in plan.dests():
        r = dest_errors(plan, d, read_dest, compare, sc.form_errors)
        if r is None:
            print("FAIL %s: a map destination is missing" % d)
            fails += 1
            continue
        for e in r:
            print("FAIL " + e)
        fails += len(r)
        print("compared: %s, %d differences" % (d, len(r)))
    print("ranges check: %d failures" % fails)
    return 1 if fails else 0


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


def run_make(args):
    plan = read_plan(args.map, source_repo(args, read_json(args.map)))
    errs = plan.source_errors() + overlap_errors(plan)
    if errs:
        for e in errs:
            print("FAIL " + e)
        return 1
    for d in args.dests:
        d = d.replace("\\", "/")
        if d not in plan.dests():
            print("FAIL %s: not a destination of the map" % d)
            return 1
        text = rename_strings(plan.build(d), read_json(map_path(plan.m))["rows"]).replace("\n", "\r\n")
        bad = [c for c in text if ord(c) > 127]
        if bad:
            print("FAIL %s: a byte outside ASCII" % d)
            return 1
        p = os.path.join(REPO_ROOT, d)
        os.makedirs(os.path.dirname(p), exist_ok=True)
        with open(p, "wb") as f:
            f.write(text.encode("ascii"))
        print("wrote %s" % d)
    return 0


def run_report(args):
    plan = read_plan(args.map, source_repo(args, read_json(args.map)))
    for d in plan.dests():
        rs = [r for r in plan.ranges if r.get("dest") == d]
        n = sum(r["lines"][1] - r["lines"][0] + 1 for r in rs)
        ne = len([e for e in plan.edits if e["dest"] == d])
        print("%-28s %3d ranges %5d source lines %3d edits%s"
              % (d, len(rs), n, ne, "" if read_dest(d) is not None else "  (pending)"))
    out = {}
    for r in plan.ranges:
        if r.get("dest") is None:
            k = (r["source"], r["class"], r["place"])
            out[k] = out.get(k, 0) + r["lines"][1] - r["lines"][0] + 1
    for (s, c, p), n in sorted(out.items()):
        print("left out: %-14s %-12s %5d lines  %s" % (s, c, n, p))
    return 0


# -- self-tests -------------------------------------------------------------

def self_test():
    am, sc = load_core()
    rmap, paths = am.RenameMap(EMPTY_MAP), am.PathRules()
    fails = [0]

    src = ["/* head */",                      # 1
           "#include \"a.h\"",                # 2
           "static int Helper(int x)",       # 3
           "{",                              # 4
           "    return x + 1;",              # 5
           "}",                              # 6
           "int Mixed(void)",                # 7
           "{",                              # 8
           "    Helper(1);",                 # 9
           "    Excluded();",                # 10
           "    return 0;",                  # 11
           "}",                              # 12
           "int Out(void) { return Helper(2); }"]  # 13

    def rng(a, b, dest, cls="F", place=None):
        return {"source": "s.c", "lines": [a, b], "sha1": sha1_text(lines_text(src, a, b)),
                "dest": dest, "class": cls, "place": place}

    def edit(kind, dest, lines=None, at=None, text=None, linkage=False):
        e = {"kind": kind, "dest": dest, "source": "s.c", "reason": "test"}
        if kind == "insert":
            e["at"] = at
            e["sha1"] = sha1_text(lines_text(src, at[1], at[1]))
        else:
            e["lines"] = lines
            e["sha1"] = sha1_text(lines_text(src, lines[0], lines[1]))
        if text is not None:
            e["text"] = text
        if linkage:
            e["linkage"] = True
        return e

    base_ranges = [rng(1, 6, "a.c"), rng(7, 12, "b.c"), rng(13, 13, None, "X", "stays out")]

    def plan(ranges, edits, links=False):
        m = {"sources": ["s.c"], "source_commit": "x", "ranges": ranges, "edits": edits}
        if links:
            m["left_out_links"] = True
        return Plan(m, {"s.c": list(src)})

    def expect(label, p, want_fail, dests=None):
        errs = p.source_errors() + overlap_errors(p)
        for d, text in (dests or {}).items():
            errs += sc.compare_c(d, p.build(d), text, rmap, paths)
        if bool(errs) != want_fail:
            print("FAIL self-test %s: %s" % (label, errs if errs else "passed"))
            fails[0] += 1

    link = edit("replace", "a.c", [3, 3], text="int Helper(int x)", linkage=True)
    inc = edit("insert", "b.c", at=["before", 7], text="#include \"a.h\"\nint Helper(int x);")
    dele = edit("delete", "b.c", [10, 10])
    good = "#include \"a.h\"\nint Helper(int x);\nint Mixed(void)\n{\n    Helper(1);\n    return 0;\n}\n"
    expect("a complete map", plan(base_ranges, [link, inc, dele]), False, {"b.c": good})
    expect("a line not placed", plan(base_ranges[:2], [link, inc, dele]), True)
    expect("a line placed twice", plan(base_ranges + [rng(5, 5, "c.c")], [link, inc, dele]), True)
    changed = plan(base_ranges, [link, inc, dele])
    changed.sources["s.c"][4] = "    return x + 2;"
    expect("a changed source line", changed, True)
    expect("a token changed outside an edit", plan(base_ranges, [link, inc, dele]), True,
           {"b.c": good.replace("return 0", "return 1")})
    expect("an interior deletion", plan(base_ranges, [link, inc, dele]), False, {"b.c": good})
    expect("an interior deletion missing", plan(base_ranges, [link, inc]), True, {"b.c": good})
    expect("an added include missing", plan(base_ranges, [link, dele]), True, {"b.c": good})
    expect("a cross-file call with no linkage edit", plan(base_ranges, [inc, dele]), True)
    expect("a cross-file call with its linkage edit", plan(base_ranges, [link, inc, dele]), False)
    expect("an edit outside its destination's ranges",
           plan(base_ranges, [link, inc, dele, edit("delete", "a.c", [9, 9])]), True)
    expect("overlapping edits",
           plan(base_ranges, [link, inc, dele, edit("replace", "b.c", [10, 11], text="x")]), True)
    # A map whose left-out lines are the host's code (hcd-ranges.json): a
    # static of a destination that the host's lines call needs its linkage
    # edit, as one another destination calls does.
    host = [rng(1, 6, "a.c"), rng(7, 13, None, "host", "the host's h.c")]
    expect("a host call, the map not linking left-out lines", plan(host, []), False)
    expect("a host call with no linkage edit", plan(host, [], links=True), True)
    expect("a host call with its linkage edit", plan(host, [link], links=True), False)
    expect("a host range with no place", plan([rng(1, 6, "a.c"), rng(7, 13, None, "host")],
                                              [link], links=True), True)
    # A name in a comment that spans lines is no use of it, and a static's
    # declaration over two lines is no definition.
    src2 = ["static int Helper(int x)", "{", "    return x;", "}",
            "static int Later(int a,", "                 int b);",
            "/* calls", " * Helper, in a comment, and Later", " */",
            "int Out(void) { return 0; }"]

    def plan2(last):
        s2 = src2[:-1] + [last]
        rr = [{"source": "t.c", "lines": [a, b], "sha1": sha1_text(lines_text(s2, a, b)),
               "dest": d, "class": c, "place": p}
              for a, b, d, c, p in ((1, 6, "a.c", "F", None), (7, 10, None, "host", "h.c"))]
        return Plan({"sources": ["t.c"], "source_commit": "x", "ranges": rr, "edits": [],
                     "left_out_links": True}, {"t.c": s2})
    expect("a static named in a comment that spans lines", plan2(src2[-1]), False)
    expect("a static called after that comment", plan2("int Out(void) { return Helper(0); }"),
           True)
    good_a = "#include \"a.h\"\nint Helper(int x)\n{\n    return x + 1;\n}\n"
    expect("a destination with its host's lines removed", plan(host, [link], links=True),
           False, {"a.c": good_a})
    expect("a destination that kept a host line", plan(host, [link], links=True), True,
           {"a.c": good_a + "int Out(void) { return Helper(2); }\n"})
    expect("a destination that lost a moved line", plan(host, [link], links=True), True,
           {"a.c": good_a.replace("    return x + 1;\n", "")})
    # A file written new for a move: its code is the map's text, compared
    # by tokens as a destination built from ranges is.
    newf = {"dest": "n.h", "text": "int Helper(int x);", "reason": "test"}

    def nplan(files, ranges=host):
        p = plan(ranges, [link], links=True)
        p.m["new_files"] = files
        return p
    expect("a new file as the map writes it", nplan([newf]), False,
           {"n.h": "/* why */\nint Helper(int x);\n"})
    expect("a new file with a token changed", nplan([newf]), True, {"n.h": "int Helper(long x);\n"})
    expect("a new file with no reason", nplan([dict(newf, reason="")]), True)
    expect("a new file that ranges also reach", nplan([dict(newf, dest="a.c")]), True)
    # The NASM comparison of the VxD helpers' maps.
    abuilt = "; head\n        bits 32\nf:      mov eax, 1      ; one\n        ret\n"
    for label, ok in (
            ("a comment removed", asm_code("        mov ax, 1   ; one") == "mov ax, 1"),
            ("a ';' inside quotes kept", asm_code("msg db 'a;b', 0 ; c") == "msg db 'a;b', 0"),
            ("tabs and spaces made one", asm_code("\tmov\t\tax,  bx") == "mov ax, bx"),
            ("spaces inside a quoted string kept", asm_code("msg db 'a  b', 0") == "msg db 'a  b', 0"),
            ("a quoted string's spaces compared",
             bool(compare_asm("d.asm", "m db 'a  b'\n", "m db 'a b'\n"))),
            ("a tab inside double quotes kept", asm_code('m db "x\ty"  ; c') == 'm db "x\ty"'),
            ("a comment-only line empty", asm_code("   ; only") == ""),
            ("a comment or a blank line may differ",
             not compare_asm("d.asm", abuilt, "; other\r\n\r\nbits 32\r\nf: mov eax, 1\r\n  ret ; x\r\n")),
            ("a changed operand fails", bool(compare_asm("d.asm", abuilt, "bits 32\nf: mov eax, 2\nret\n"))),
            ("a missing instruction fails", bool(compare_asm("d.asm", abuilt, "bits 32\nf: mov eax, 1\n"))),
            ("an instruction hidden in a comment fails",
             bool(compare_asm("d.asm", abuilt, "bits 32\nf: mov eax, 1\n; ret\n"))),
            ("two lines exchanged fail", bool(compare_asm("d.asm", abuilt, "f: mov eax, 1\nbits 32\nret\n")))):
        if not ok:
            print("FAIL self-test: %s" % label)
            fails[0] += 1
    # rename_strings honours a row's match and preceded_by (the registry
    # key "USB" renamed after HCD_MACHINE_KEY alone, not in a trace's text)
    rows = [{"old": "USB", "new": "RdcUsb", "match": "exact", "contexts": ["c-string"],
             "preceded_by": "HCD_MACHINE_KEY"},
            {"old": "Xhci", "new": "RdcUsb", "match": "word", "contexts": ["c-string"]}]
    for label, text, want in (
            ("the key after its name renamed", '#define HCD_MACHINE_KEY "USB"',
             '#define HCD_MACHINE_KEY "RdcUsb"'),
            ("the key after another name kept", 'f(OTHER "USB")', 'f(OTHER "USB")'),
            ("a word in a trace kept by an exact row", 'DBG("on USB 2.0")', 'DBG("on USB 2.0")'),
            ("a word row still renames inside a string", 'DBG("Xhci value")', 'DBG("RdcUsb value")')):
        got = rename_strings(text, rows)
        if got != want:
            print("FAIL self-test: rename_strings, %s: %r" % (label, got))
            fails[0] += 1
    # The upstream ranges.json audit belongs to its arrival; FD wrappers
    # audit their own maps. Every generic self-test above is retained.
    print("ranges.py self-test: %d failures" % fails[0])
    return 1 if fails[0] else 0


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("command", nargs="?", choices=["check", "make", "report"])
    ap.add_argument("dests", nargs="*")
    ap.add_argument("--source-repo", default=None)
    ap.add_argument("--map")
    ap.add_argument("--self-test", action="store_true")
    args = ap.parse_args()
    if args.self_test:
        return self_test()
    if args.command and not args.map:
        ap.error("--map is required")
    if args.command == "check":
        return run_check(args)
    if args.command == "make":
        return run_make(args)
    if args.command == "report":
        return run_report(args)
    ap.print_help()
    return 2


if __name__ == "__main__":
    sys.exit(main())
