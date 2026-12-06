#!/usr/bin/env python3
"""test-check-settings.py - the self-test of scripts/check-settings.py.

Each case builds a synthetic tree in a temp folder and runs check-settings.py
on it, expecting it to pass or to fail with the sentence the case names:
a documented name, an undocumented name, a gap row now documented and one no
longer read (the stale rows both ways), joined literals, a name only in a
comment, a fragment, a case difference, a name only in an INF, a wide-string
macro documented as a run-time service key, and a name in docs that is not
read (fine). The mutants are altered copies of
check-settings.py, each a small change that a case must catch: the baseline
passes first, and a mutant is counted as caught only when its case then fails.

    python scripts/test-check-settings.py [--tmp DIR] [--script PATH]

--tmp names the folder the synthetic trees are made under (the default is the
system temporary folder; give the lane's scratch so they are made there).
--script names the check-settings.py to test (the default is the sibling
script; a mutant copy is passed in by the mutant step). Exit 0 when every case
passes and every mutant is caught, 1 otherwise.

Python 3, standard library only.

Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
"""

import os
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
CHECK = os.path.join(HERE, "check-settings.py")


def _write(root, rel, content):
    path = os.path.join(root, rel.replace("/", os.sep))
    d = os.path.dirname(path)
    if d and not os.path.isdir(d):
        os.makedirs(d)
    with open(path, "w", encoding="ascii", newline="") as f:
        f.write(content)


def _tree(base):
    return tempfile.mkdtemp(prefix="cs-", dir=base)


def _run(script, root):
    p = subprocess.run([sys.executable, "-I", "-B", script, "--root", root],
                       stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    return p.returncode, p.stdout.decode("latin-1")


def _expect_pass(script, root):
    code, out = _run(script, root)
    if code != 0:
        raise AssertionError("expected exit 0, got %d:\n%s" % (code, out))


def _expect_fail(script, root, needle):
    code, out = _run(script, root)
    if code != 1:
        raise AssertionError("expected exit 1, got %d:\n%s" % (code, out))
    if needle not in out:
        raise AssertionError("expected %r in the output, got:\n%s" % (needle, out))


def _case_documented(script, base):
    root = _tree(base)
    _write(root, "src/x.c", 'const char *n = "RdcUsbFoo";\n')
    _write(root, "docs/using/x.md", "`RdcUsbFoo`\n")
    _expect_pass(script, root)


def _case_undocumented(script, base):
    root = _tree(base)
    _write(root, "src/x.c", 'const char *n = "RdcUsbFoo";\n')
    _expect_fail(script, root, "not documented")


def _case_service_alias(script, base):
    root = _tree(base)
    _write(root, "src/x.c", '#define NT_CLASS_ALIAS_LEAF L"RdcUsbDiskClassAlias"\n')
    _expect_fail(script, root, "RdcUsbDiskClassAlias is read (in src/x.c) but not documented")
    _write(root, "docs/using/x.md",
           "The driver creates the volatile key `RdcUsbDiskClassAlias` under\n"
           "`HKLM\\HARDWARE`. A volatile key under `Services` stops the NT 3.50\n"
           "and 3.51 loader at the next start.\n")
    _expect_pass(script, root)


def _case_gap_covered(script, base):
    root = _tree(base)
    _write(root, "src/x.c", 'const char *n = "RdcUsbBar";\n')
    _write(root, "scripts/settings/undocumented.txt", "RdcUsbBar src/x.c\n")
    _expect_pass(script, root)


def _case_stale_documented(script, base):
    root = _tree(base)
    _write(root, "src/x.c", 'const char *n = "RdcUsbBaz";\n')
    _write(root, "docs/using/x.md", "`RdcUsbBaz`\n")
    _write(root, "scripts/settings/undocumented.txt", "RdcUsbBaz src/x.c\n")
    _expect_fail(script, root, "now documented")


def _case_stale_unread(script, base):
    root = _tree(base)
    _write(root, "src/x.c", 'const char *n = "RdcUsbDoc";\n')
    _write(root, "docs/using/x.md", "`RdcUsbDoc`\n")
    _write(root, "scripts/settings/undocumented.txt", "RdcUsbQuux src/x.c\n")
    _expect_fail(script, root, "no longer read")


def _case_joined(script, base):
    root = _tree(base)
    _write(root, "src/x.c", 'const char *n = "RdcUsb" "Foo";\n')
    _write(root, "docs/using/x.md", "`RdcUsbFoo`\n")
    _expect_pass(script, root)


def _case_comment_only(script, base):
    root = _tree(base)
    _write(root, "src/x.c", '/* "RdcUsbFoo" */\n')
    _expect_pass(script, root)


def _case_fragment(script, base):
    root = _tree(base)
    _write(root, "src/x.c", 'const char *n = "RdcUs";\n')
    _expect_fail(script, root, "fragment")


def _case_case_difference(script, base):
    root = _tree(base)
    _write(root, "src/x.c", 'const char *n = "rdcusbfoo";\n')
    _expect_fail(script, root, "only in case")


def _case_bare(script, base):
    root = _tree(base)
    _write(root, "src/x.c", 'const char *n = "RdcUsb";\n')
    _expect_fail(script, root, "bare prefix")


def _case_inf_documented(script, base):
    root = _tree(base)
    _write(root, "src/x.inf", "[AddReg]\nHKR,,RdcUsbInfOnly,0x10001,0\n")
    _write(root, "docs/using/x.md", "`RdcUsbInfOnly`\n")
    _expect_pass(script, root)


def _case_inf_undocumented(script, base):
    root = _tree(base)
    _write(root, "src/x.inf", "HKR,,RdcUsbInfOnly,0x10001,0\n")
    _expect_fail(script, root, "not documented")


def _case_docs_not_read(script, base):
    root = _tree(base)
    _write(root, "src/x.c", 'const char *n = "RdcUsbDoc";\n')
    _write(root, "docs/using/x.md", "`RdcUsbDoc`\n`RdcUsbOther`\n")
    _expect_pass(script, root)


def _case_empty(script, base):
    root = _tree(base)
    _write(root, "src/x.c", "int x;\n")
    _expect_pass(script, root)


CASES = [
    ("a documented name", _case_documented),
    ("an undocumented name", _case_undocumented),
    ("a service alias in a wide-string macro", _case_service_alias),
    ("a name in the gap list", _case_gap_covered),
    ("a gap row now documented", _case_stale_documented),
    ("a gap row no longer read", _case_stale_unread),
    ("joined literals", _case_joined),
    ("a name only in a comment", _case_comment_only),
    ("a fragment", _case_fragment),
    ("a case difference", _case_case_difference),
    ("the bare prefix", _case_bare),
    ("a name only in an INF, documented", _case_inf_documented),
    ("a name only in an INF, undocumented", _case_inf_undocumented),
    ("a name in docs but not read", _case_docs_not_read),
    ("an empty tree", _case_empty),
]

# Each mutant is one small change to check-settings.py, named by the case that
# must catch it: the case passes on the baseline and fails on the altered copy.
MUTANTS = [
    ("comments-not-stripped", "if _starts_comment(text, i):", "if False:",
     _case_comment_only),
    ("case-not-refused", 'return "case"', 'return "name"', _case_case_difference),
    ("fragment-not-refused", 'return "fragment"', 'return "none"', _case_fragment),
    ("bare-not-refused", 'return "bare"', 'return "name"', _case_bare),
    ("stale-documented-missed", "if name in documented:", "if False:",
     _case_stale_documented),
    ("stale-unread-missed", "if name not in names:", "if False:",
     _case_stale_unread),
]


def _verify_mutant(name, needle, replacement, catcher, base):
    with open(CHECK, "r", encoding="latin-1") as f:
        src = f.read()
    if needle not in src:
        raise AssertionError("mutant needle not found in check-settings.py: %r"
                             % needle)
    path = os.path.join(base, "mutant-" + name + ".py")
    with open(path, "w", encoding="ascii", newline="") as f:
        f.write(src.replace(needle, replacement, 1))
    try:
        catcher(path, base)
    except AssertionError:
        return
    raise AssertionError("mutant %s was not caught" % name)


def main(argv):
    base = None
    script = CHECK
    i = 1
    while i < len(argv):
        a = argv[i]
        if a == "--tmp":
            i += 1
            if i >= len(argv):
                sys.stderr.write("test-check-settings.py: --tmp needs a folder\n")
                return 2
            base = argv[i]
        elif a == "--script":
            i += 1
            if i >= len(argv):
                sys.stderr.write("test-check-settings.py: --script needs a path\n")
                return 2
            script = argv[i]
        elif a in ("-h", "--help"):
            sys.stdout.write(__doc__)
            return 0
        else:
            sys.stderr.write("test-check-settings.py: unknown option %s\n" % a)
            return 2
        i += 1
    if base is None:
        base = tempfile.gettempdir()
    base = tempfile.mkdtemp(prefix="check-settings-test-", dir=base)
    failures = 0
    total = 0
    for name, func in CASES:
        total += 1
        try:
            func(script, base)
            sys.stdout.write("ok: %s\n" % name)
        except AssertionError as e:
            failures += 1
            sys.stdout.write("FAIL: %s: %s\n" % (name, e))
    for name, needle, replacement, catcher in MUTANTS:
        total += 1
        try:
            _verify_mutant(name, needle, replacement, catcher, base)
            sys.stdout.write("ok: mutant %s caught\n" % name)
        except AssertionError as e:
            failures += 1
            sys.stdout.write("FAIL: mutant %s: %s\n" % (name, e))
    sys.stdout.write("test-check-settings: %d cases, %d failures\n"
                     % (total, failures))
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
