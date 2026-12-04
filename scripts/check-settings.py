#!/usr/bin/env python3
"""check-settings.py - the settings check: every setting name a driver reads
in src/ is documented in docs/using/ or is in the known gap
scripts/settings/undocumented.txt (AGENTS.md, "The rules that define this
repository"; docs/using/README.md).

A name a driver reads is a string literal 'RdcUsb<Name>' in a C source,
adjacent literals joined, and a name written in an .inf or .reg file. It is
documented when it is written out whole, backticked, in a document under
docs/using/. The gap list holds the names read but not yet documented, one
name per line with the file that reads it, so the check fails when

  (a) a name read in src/ is in neither docs/using/ nor the gap list;
  (b) a name in the gap list is now documented (a stale row);
  (c) a name in the gap list is no longer read in src/ (a stale row);
  (d) a string literal is the bare prefix RdcUsb, differs from it only in
      case, or is a fragment of it (Rdc, RdcU, RdcUs). The RdcUsb key
      passed as a path relative to RTL_REGISTRY_SERVICES is exempt.

Comments are stripped before a C source is scanned: a name in a comment is
not a read.

    python scripts/check-settings.py [--root DIR] [--missing] [--self-test]

--root checks another tree (the default is this repository's root, the parent
of scripts/). --missing lists the names read but neither documented nor
gapped, one per line with a file that reads it, for writing the first gap
list. --self-test runs the cases held in memory alone. Exit 0 when nothing
fails, 1 otherwise.

Python 3, standard library only.

Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
"""

import os
import re
import sys

PREFIX = "RdcUsb"

# A decoded C literal that is a whole name: the prefix and the rest, the rest
# any of the letters (upper or lower), digits and underscore the names use.
NAME_RE = re.compile(r"^rdcusb[a-z0-9_]*$", re.IGNORECASE)
# In an .inf or .reg file and in docs, a name is the prefix and at least one
# character more, spelt as the source spells it.
INF_NAME_RE = re.compile(r"(?<![A-Za-z0-9_])RdcUsb[A-Za-z0-9_]+")
DOC_SPAN_RE = re.compile(r"`([^`\n]+)`")
DOC_NAME_RE = re.compile(r"^RdcUsb[A-Za-z0-9_]+$")
SERVICES_PATH_ARG_RE = re.compile(
    r"\b(?:RtlQueryRegistryValues|UasReadRegistryValue)\s*"
    r"\(\s*RTL_REGISTRY_SERVICES\s*,\s*\Z"
)

C_EXTENSIONS = (".c", ".h", ".cpp", ".hpp")
INSTALL_EXTENSIONS = (".inf", ".reg")
DOC_EXTENSIONS = (".md", ".txt")

_SIMPLE = {"n": "\n", "t": "\t", "r": "\r", "a": "\a", "b": "\b", "f": "\f",
           "v": "\v"}
_HEX = "0123456789abcdefABCDEF"
_OCT = "01234567"


def classify(literal):
    """name, bare, case, fragment or none, for a decoded C literal."""
    if NAME_RE.match(literal):
        if len(literal) == len(PREFIX):
            return "bare"
        if not literal.startswith(PREFIX):
            return "case"
        return "name"
    if 3 <= len(literal) < len(PREFIX) and PREFIX.lower().startswith(literal.lower()):
        return "fragment"
    return "none"


def _splice_lines(text):
    # A backslash-newline joins a line, as the compiler's second phase joins
    # it, so a name split across lines is still the name.
    return re.sub(r"\\\r?\n", "", text)


def _string_start(text, i):
    # The index of the opening quote of the literal at i, or None: a bare
    # quote or a prefix (L, u, U, u8) followed by one.
    n = len(text)
    if i >= n:
        return None
    c = text[i]
    if c == '"':
        return i
    if c in "LuU" and i + 1 < n and text[i + 1] == '"':
        return i + 1
    if c == "u" and i + 2 < n and text[i + 1] == "8" and text[i + 2] == '"':
        return i + 2
    return None


def _decode_escape(text, i):
    # The character of the escape whose backslash is just before text[i], and
    # the index just past it.
    n = len(text)
    c = text[i]
    if c in _SIMPLE:
        return _SIMPLE[c], i + 1
    if c == "x":
        j = i + 1
        h = ""
        while j < n and text[j] in _HEX:
            h += text[j]
            j += 1
        if not h:
            return "x", j
        v = int(h, 16)
        return chr(v) if v <= 0x10FFFF else "?", j
    if c == "u":
        h = text[i + 1:i + 5]
        if len(h) == 4 and all(ch in _HEX for ch in h):
            return chr(int(h, 16)), i + 5
        return "u", i + 1
    if c == "U":
        h = text[i + 1:i + 9]
        if len(h) == 8 and all(ch in _HEX for ch in h):
            v = int(h, 16)
            return chr(v) if v <= 0x10FFFF else "?", i + 9
        return "U", i + 1
    if c in _OCT:
        j = i
        h = ""
        while j < n and j < i + 3 and text[j] in _OCT:
            h += text[j]
            j += 1
        return chr(int(h, 8)), j
    # Any other character: the character itself, as the compiler keeps it.
    return c, i + 1


def _parse_string(text, q):
    # The decoded body of the literal whose opening quote is at q, and the
    # index just past its closing quote.
    n = len(text)
    i = q + 1
    out = []
    while i < n:
        c = text[i]
        if c == '"':
            return "".join(out), i + 1
        if c == "\\":
            if i + 1 >= n:
                break
            ch, i = _decode_escape(text, i + 1)
            out.append(ch)
        elif c == "\n":
            break
        else:
            out.append(c)
            i += 1
    return "".join(out), i


def _skip_char(text, i):
    # The index just past the character constant whose quote is at i.
    n = len(text)
    i += 1
    while i < n:
        if text[i] == "\\":
            i += 2
        elif text[i] == "'":
            return i + 1
        else:
            i += 1
    return i


def _starts_comment(text, i):
    # Whether a comment starts at i.
    return text[i] == "/" and i + 1 < len(text) and text[i + 1] in ("/", "*")


def _after_comment(text, i):
    # The index just past the comment that starts at i.
    n = len(text)
    if text[i + 1] == "/":
        while i < n and text[i] != "\n":
            i += 1
        return i
    i += 2
    while i + 1 < n and not (text[i] == "*" and text[i + 1] == "/"):
        i += 1
    return i + 2


def strip_c_comments(text):
    # The text with comments removed, string and character literals kept whole.
    text = _splice_lines(text)
    n = len(text)
    out = []
    i = 0
    while i < n:
        c = text[i]
        q = _string_start(text, i)
        if q is not None:
            _, end = _parse_string(text, q)
            out.append(text[i:end])
            i = end
            continue
        if c == "'":
            end = _skip_char(text, i)
            out.append(text[i:end])
            i = end
            continue
        if _starts_comment(text, i):
            i = _after_comment(text, i)
            continue
        out.append(c)
        i += 1
    return "".join(out)


def scan_c_literals(text):
    """Each joined string literal's decoded text, in order."""
    text = strip_c_comments(text)
    n = len(text)
    i = 0
    while i < n:
        c = text[i]
        if c in " \t\r\n\f\v":
            i += 1
            continue
        q = _string_start(text, i)
        if q is not None:
            start = i
            parts = []
            while q is not None:
                s, end = _parse_string(text, q)
                parts.append(s)
                i = end
                while i < n and text[i] in " \t\r\n\f\v":
                    i += 1
                q = _string_start(text, i)
            literal = "".join(parts)
            if (literal == PREFIX and text[i:i + 1] == "," and
                    SERVICES_PATH_ARG_RE.search(text, 0, start)):
                continue
            yield literal
            continue
        if c == "'":
            i = _skip_char(text, i)
            continue
        i += 1


def strip_install_comments(text):
    # An .inf or .reg line's comment runs from ; to the end of the line, but a
    # semicolon inside a quoted string is data, not a comment.
    out = []
    n = len(text)
    i = 0
    quoted = False
    while i < n:
        c = text[i]
        if c == '"':
            quoted = not quoted
            out.append(c)
            i += 1
        elif c == ";" and not quoted:
            while i < n and text[i] != "\n":
                i += 1
        else:
            out.append(c)
            i += 1
    return "".join(out)


def _read(path):
    with open(path, "r", encoding="latin-1", newline="") as f:
        return f.read()


def _rel(root, path):
    return os.path.relpath(path, root).replace("\\", "/")


def collect_names(root):
    """names: name -> the files under src/ that read it; refusals: (file,
    literal, kind), the refused literals of rule (d)."""
    src = os.path.join(root, "src")
    names = {}
    refusals = []
    if not os.path.isdir(src):
        return names, refusals
    for dirpath, dirnames, filenames in os.walk(src):
        for fn in filenames:
            ext = os.path.splitext(fn)[1].lower()
            full = os.path.join(dirpath, fn)
            rel = _rel(root, full)
            if ext in C_EXTENSIONS:
                for literal in scan_c_literals(_read(full)):
                    kind = classify(literal)
                    if kind == "name":
                        names.setdefault(literal, []).append(rel)
                    elif kind != "none":
                        refusals.append((rel, literal, kind))
            elif ext in INSTALL_EXTENSIONS:
                text = strip_install_comments(_read(full))
                for name in INF_NAME_RE.findall(text):
                    names.setdefault(name, []).append(rel)
    return names, refusals


def collect_documented(root):
    """The names written out whole, backticked, under docs/using/."""
    using = os.path.join(root, "docs", "using")
    names = set()
    if not os.path.isdir(using):
        return names
    for dirpath, dirnames, filenames in os.walk(using):
        for fn in filenames:
            if os.path.splitext(fn)[1].lower() in DOC_EXTENSIONS:
                text = _read(os.path.join(dirpath, fn))
                for span in DOC_SPAN_RE.findall(text):
                    if DOC_NAME_RE.match(span):
                        names.add(span)
    return names


def collect_gap(root):
    """name -> the file the row names, from scripts/settings/undocumented.txt.
    A row is the name and the file, one line; blank lines and # comments skip."""
    gap = {}
    path = os.path.join(root, "scripts", "settings", "undocumented.txt")
    if not os.path.isfile(path):
        return gap
    for line in _read(path).splitlines():
        line = line.strip()
        if not line or line.startswith("#"):
            continue
        parts = line.split(None, 1)
        gap[parts[0]] = parts[1] if len(parts) > 1 else ""
    return gap


def _refusal_word(kind):
    if kind == "bare":
        return "the bare prefix RdcUsb"
    if kind == "case":
        return "differing from RdcUsb only in case"
    return "a fragment of RdcUsb"


def check(root):
    """The failures of the tree, each a sentence, none when it is clean."""
    names, refusals = collect_names(root)
    documented = collect_documented(root)
    gap = collect_gap(root)
    errors = []
    for rel, literal, kind in refusals:
        errors.append("%s: a string literal is refused: %r is %s"
                      % (rel, literal, _refusal_word(kind)))
    for name in sorted(names):
        if name not in documented and name not in gap:
            files = ", ".join(sorted(set(names[name])))
            errors.append("%s is read (in %s) but not documented in docs/using/"
                          " nor in scripts/settings/undocumented.txt"
                          % (name, files))
    for name in sorted(gap):
        if name in documented:
            errors.append("%s is in scripts/settings/undocumented.txt but is "
                          "now documented in docs/using/" % name)
        if name not in names:
            errors.append("%s is in scripts/settings/undocumented.txt but is "
                          "no longer read in src/" % name)
    return errors


def missing_rows(root):
    """The names read but neither documented nor gapped, each with a file that
    reads it, for writing the first gap list."""
    names, _ = collect_names(root)
    documented = collect_documented(root)
    gap = collect_gap(root)
    rows = []
    for name in sorted(names):
        if name not in documented and name not in gap:
            rows.append("%s %s" % (name, sorted(names[name])[0]))
    return rows


def run_self_test():
    """The cases held in memory: how a literal is classed, and the scanner."""
    failures = 0

    def eq(got, want, what):
        if got != want:
            sys.stdout.write("self-test: %s: got %r, want %r\n" % (what, got, want))
            return 1
        return 0

    failures += eq(classify("RdcUsbFoo"), "name", "a name")
    failures += eq(classify("RdcUsb"), "bare", "the bare prefix")
    failures += eq(classify("rdcusbfoo"), "case", "a case difference")
    failures += eq(classify("RdcUs"), "fragment", "a fragment")
    failures += eq(classify("other"), "none", "an unrelated literal")
    failures += eq(list(scan_c_literals('"RdcUsb" "Foo"')),
                   ["RdcUsbFoo"], "adjacent literals joined")
    failures += eq(list(scan_c_literals('/* "RdcUsbFoo" */')),
                   [], "a literal in a comment")
    failures += eq(list(scan_c_literals('L"RdcUsb\\u0042ar"')),
                   ["RdcUsbBar"], "escapes decoded")
    failures += eq(list(scan_c_literals('const char *s = "RdcUsbSerialMinPort";')),
                   ["RdcUsbSerialMinPort"], "a literal in code")
    failures += eq(list(scan_c_literals('FdReadOne(key, "RdcUsbUasMapper", &mapper);')),
                   ["RdcUsbUasMapper"], "UAS mapper hardware-key read")
    failures += eq(list(scan_c_literals(
        'UasReadRegistryValue(RTL_REGISTRY_SERVICES, L"RdcUsb", L"RdcUsbTest", &r);')),
        ["RdcUsbTest"], "the Services path is a key, not a value")
    failures += eq(list(scan_c_literals(
        'RtlQueryRegistryValues(RTL_REGISTRY_SERVICES, L"RdcUsb", table, 0, 0);')),
        [], "the direct Services path is a key")
    failures += eq(list(scan_c_literals(
        'UasReadRegistryValue(RTL_REGISTRY_SERVICES, L"RdcUsb", L"RdcUsb", &r);')),
        ["RdcUsb"], "the same literal in a value position is still refused")
    return failures


def main(argv):
    root = None
    do_self_test = False
    do_missing = False
    i = 1
    while i < len(argv):
        a = argv[i]
        if a == "--root":
            i += 1
            if i >= len(argv):
                sys.stderr.write("check-settings.py: --root needs a directory\n")
                return 2
            root = argv[i]
        elif a == "--missing":
            do_missing = True
        elif a == "--self-test":
            do_self_test = True
        elif a in ("-h", "--help"):
            sys.stdout.write(__doc__)
            return 0
        else:
            sys.stderr.write("check-settings.py: unknown option %s\n" % a)
            return 2
        i += 1
    if do_self_test:
        failures = run_self_test()
        if failures:
            sys.stdout.write("check-settings self-test: %d failure(s)\n" % failures)
            return 1
        sys.stdout.write("check-settings self-test: ok\n")
        return 0
    if root is None:
        root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    if do_missing:
        rows = missing_rows(root)
        if rows:
            sys.stdout.write("\n".join(rows) + "\n")
        return 0
    errors = check(root)
    for e in errors:
        sys.stdout.write(e + "\n")
    return 1 if errors else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
