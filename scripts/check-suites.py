#!/usr/bin/env python3
"""check-suites.py - every host test script in scripts/ and tests/host/ is run by
the build: it is a step of scripts/build.ps1 or is named with its reason in
NOT_A_BUILD_STEP below (roadmap tasks 2.3, 6.4 and 10.2; docs/build-and-test.md,
"Building").

    python -B scripts/check-suites.py [--root DIR] [--self-test]

The steps are not read from build.ps1's text. PowerShell runs
`scripts/build.ps1 -ListSuites`, which goes through the build's steps as a build
does, but Invoke-Native, the one place the build starts a program, starts none
and prints "suite: <script>" for the PowerShell or Python host test instead. What
the build would run is therefore what PowerShell itself executes: a call in a
comment or a string, an unused variable, array or hashtable, a block nothing
invokes, a table replaced or filtered, a step skipped or its block replaced
before it is run, or a closure replaced in a pipeline is not run, so it is not
listed and not a step. Names are compared as the file system compares them (case-insensitively on
Windows). The check fails when

  (a) a host test script is neither a step nor named in NOT_A_BUILD_STEP;
  (b) a name in NOT_A_BUILD_STEP has no reason;
  (c) a name in NOT_A_BUILD_STEP does not name a host test script (a stale row);
  (d) a name in NOT_A_BUILD_STEP is also a step (the reason is stale);
  (e) build.ps1 runs a host test script that does not exist;
  (f) build.ps1 -ListSuites does not run (PowerShell is missing or the
      script fails).

A step counts only when it is listed both by `-ListSuites` and by
`-ListSuites -NoImages`: a suite moved into the block the images switch
guards is not run by every build.

--root checks another tree (the default is this repository's root, the parent
of scripts/). --self-test runs the cases over altered copies of this
repository's build.ps1 in temporary trees: each fault above planted in a copy,
and every way a step has been written that runs nothing (in a comment, a
here-string, a quoted or nested string, an unused argument array, variable or
hashtable, a block never invoked, a replaced table, a replaced closure), each
of which the check must report as a missing step, and a clean copy that must
pass. Both need PowerShell: the build is PowerShell's. Exit 0 when nothing
fails, 1 otherwise.

Python 3, standard library only.

Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
"""

import os
import re
import shutil
import subprocess
import sys
import tempfile

# Test scripts that are not steps of scripts/build.ps1, each with its reason.
# A script named here must exist and must not also be a step: the check
# reports either as a stale row.
NOT_A_BUILD_STEP = {
    "test-msnl.ps1": "Run by test-msnt.ps1 after the NT storage host tests.",
}

_SUITE_LINE = re.compile(r"suite: (\S+)\s*\Z")
_TEST_NAME = re.compile(r"(?:tests/host/)?test-[^\\/]+\.ps1\Z|tests/host/test[-_][^\\/]+\.py\Z", re.IGNORECASE)


def _suite_path(name):
    return name if name.lower().startswith("tests/host/") else "scripts/" + name


def _present_suites(root):
    for folder, prefix in (("scripts", ""), ("tests/host", "tests/host/")):
        directory = os.path.join(root, folder)
        if os.path.isdir(directory):
            for name in os.listdir(directory):
                if (os.path.isfile(os.path.join(directory, name))
                        and _TEST_NAME.fullmatch(prefix + name)):
                    yield prefix + name


def _find_powershell():
    for name in ("powershell", "powershell.exe", "pwsh", "pwsh.exe"):
        found = shutil.which(name)
        if found:
            return found
    return None


def steps_of(build_path):
    """(covered, named): the scripts that every build (with the images and
    with -NoImages) runs, and every script either build runs, as lists of
    names, or raises RuntimeError when the build cannot be asked."""
    every = _list(build_path, [])
    leaner = _list(build_path, ["-NoImages"])
    both = set(n.lower() for n in leaner)
    return ([n for n in every if n.lower() in both], every + leaner)


def _list(build_path, extra):
    ps = _find_powershell()
    if ps is None:
        raise RuntimeError("PowerShell is not on PATH: scripts/build.ps1 "
                           "cannot be asked for its steps")
    cmd = [ps, "-NoProfile", "-ExecutionPolicy", "Bypass", "-File",
           build_path, "-ListSuites"] + extra
    p = subprocess.run(cmd, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE,
                       stderr=subprocess.PIPE, timeout=120)
    out = p.stdout.decode("latin-1")
    if p.returncode != 0:
        raise RuntimeError("build.ps1 -ListSuites exited %d: %s" %
                           (p.returncode,
                            (out + p.stderr.decode("latin-1")).strip()[:400]))
    names = []
    for line in out.splitlines():
        m = _SUITE_LINE.match(line.strip())
        if m:
            names.append(m.group(1))
    return names


def check_tree(root, reasons=None):
    """The failures of the tree, each a sentence, none when it is clean."""
    if reasons is None:
        reasons = NOT_A_BUILD_STEP
    scripts = os.path.join(root, "scripts")
    build = os.path.join(scripts, "build.ps1")
    errors = []
    if not os.path.isfile(build):
        return ["scripts/build.ps1 is missing"]
    present = {os.path.normcase(name): name for name in _present_suites(root)}
    try:
        listed, named_by_build = steps_of(build)
    except (RuntimeError, OSError, subprocess.SubprocessError) as e:
        return ["scripts/build.ps1 could not be asked for its steps: %s" % e]
    steps = {}
    for name in listed:
        if _TEST_NAME.match(name):
            steps[os.path.normcase(name)] = name
    named = {}
    for name in reasons:
        named[os.path.normcase(name)] = name
    ever = {}
    for name in named_by_build:
        if _TEST_NAME.match(name):
            ever[os.path.normcase(name)] = name
    for key in sorted(present):
        if key not in steps and key not in named:
            errors.append("%s is not a step of scripts/build.ps1 and "
                          "has no reason: add the step, or name it in "
                          "check-suites.py with its reason" % _suite_path(present[key]))
    for key in sorted(named):
        name = named[key]
        reason = reasons[name]
        if key not in present:
            errors.append("check-suites.py names %s, which is not a "
                          "host test script" % name)
        elif key in ever:
            errors.append("check-suites.py names %s, which is a step of "
                          "scripts/build.ps1: the reason is stale" % name)
        if not reason or not reason.strip():
            errors.append("check-suites.py names %s with no reason" % name)
    for key in sorted(ever):
        if key not in present:
            errors.append("scripts/build.ps1 runs %s, which does not exist"
                          % _suite_path(ever[key]))
    return errors


def _write(path, text):
    parent = os.path.dirname(path)
    if not os.path.isdir(parent):
        os.makedirs(parent)
    with open(path, "w", encoding="ascii", newline="") as f:
        f.write(text)


def _copy_build_scripts(root, real_root):
    # build.ps1 dot-sources driverver.ps1, so -ListSuites needs it beside the
    # altered copy too, as the real build has it.
    shutil.copy2(os.path.join(real_root, "scripts", "driverver.ps1"),
                 os.path.join(root, "scripts", "driverver.ps1"))


def run_self_test(real_root):
    """The cases, each on a temporary tree that holds an altered copy of this
    repository's build.ps1 and an empty file for every script it names.
    Returns (failures, cases)."""
    failures = 0
    cases = 0
    real_build = _read(os.path.join(real_root, "scripts", "build.ps1"))
    try:
        base_names = steps_of(os.path.join(real_root, "scripts",
                                           "build.ps1"))[0]
    except (RuntimeError, OSError, subprocess.SubprocessError) as e:
        sys.stdout.write("self-test: the real build.ps1 gave no steps: %s\n"
                         % e)
        return 1, 1
    tests = [n for n in base_names if _TEST_NAME.match(n)]
    victim = "test-tnet.ps1"
    host_fixture = "tests/host/test-vxd-link.ps1"
    python_fixture = "tests/host/test-join-platform.py"
    for name in (victim, host_fixture, python_fixture):
        if name not in tests:
            sys.stdout.write("self-test: %s is not a step of the real build.ps1\n"
                             % name)
            return 1, 1
    # The one text of the victim's step, the same wherever it is written.
    m = re.search(r'^[ \t]*@\{ Name = "[^"\r\n]*"; Run = \(Script-Step "%s"'
                  r'[^\r\n]*\r?\n' % re.escape(victim), real_build,
                  re.MULTILINE)
    if not m:
        sys.stdout.write("self-test: the row of %s was not found in the real "
                         "build.ps1\n" % victim)
        return 1, 1
    row = m.group(0)
    row_nl = row if row.endswith("\n") else row + "\n"

    def run(what, mutate, reasons, wanted, extra=()):
        # mutate: the text of build.ps1 after the change; wanted: a substring
        # of the one expected failure, or None for a clean tree.
        nonlocal failures, cases
        cases += 1
        text = mutate(real_build)
        root = tempfile.mkdtemp(prefix="rdcu-suites-")
        try:
            _write(os.path.join(root, "scripts", "build.ps1"), text)
            _copy_build_scripts(root, real_root)
            for n in set(tests) | set(extra):
                _write(os.path.join(root, _suite_path(n)), "")
            got = check_tree(root, reasons)
        finally:
            shutil.rmtree(root, ignore_errors=True)
        if wanted is None:
            if got:
                sys.stdout.write("self-test: %s: wanted no failure, got %r\n"
                                 % (what, got))
                failures += 1
        elif len(got) != 1 or wanted not in got[0]:
            sys.stdout.write("self-test: %s: wanted one failure with %r, "
                             "got %r\n" % (what, wanted, got))
            failures += 1

    missing = "scripts/%s is not a step" % victim
    anchor = "$textArgs = @()"

    def inplace(what, new):
        # The victim's row replaced by new, inside the step table.
        run(what, lambda t: t.replace(row, new.replace("\n", "\r\n")), {},
            missing)

    def outside(what, new):
        # The victim's row removed from the table and the text new written
        # before it, outside the table.
        run(what, lambda t: t.replace(row, "").replace(
            anchor, new.replace("\n", "\r\n") + anchor, 1), {}, missing)

    line = row.strip()
    bare = line.rstrip(",")
    run("the clean build.ps1", lambda t: t, {}, None)
    inplace("a step row removed", "")
    run("a Python host step row removed",
        lambda t: re.sub(r"(?m)^.*test-join-platform[.]py.*\n", "", t), {},
        python_fixture + " is not a step")
    inplace("a step named in a comment only", "# " + line + "\n")
    inplace("a step wrapped in a block comment", "<#\n" + line + "\n#>\n")
    outside("a step in a here-string", "$note = @'\n" + line + "\n'@\n")
    outside("a step in a single-quoted string",
            "$disabledStep = '" + line.replace("'", "''") + "'\n")
    outside("a step in a double-quoted string",
            '$disabledStep = "' + line.replace("`", "``").replace(
                '"', '`"').replace("$", "`$") + '"\n')
    outside("a step in a string nested in a subexpression",
            '$note = "$(Write-Output "Script-Step `\'%s`\' @()")"\n' % victim)
    outside("an unused -File argument array",
            '$disabledArguments = @("-File", (Join-Path $PSScriptRoot '
            '"%s"))\n' % victim)
    outside("a Script-Step call kept in a variable",
            '$unused = (Script-Step "%s" @())\n' % victim)
    outside("a step row kept in a variable",
            '$unused = @{ Name = "off"; Run = (Script-Step "%s") }\n'
            % victim)
    outside("a step row in an array that is not the table",
            '$disabled = @(\n' + bare + '\n)\n')
    outside("a step table built in a function never called",
            'function NeverCalled {\n    $steps = @(\n' + bare
            + '\n    )\n}\n')
    first = '$steps = @(\r\n    @{ Name = "self-tests'
    run("a step row assigned to a variable inside the table",
        lambda t: t.replace(row, "").replace(
            first, '$steps = @(\r\n    $unused = ' + bare
            + '\r\n    @{ Name = "self-tests', 1),
        {}, missing)
    inplace("a Script-Step call in a block nothing invokes",
            '    @{ Name = "off"; Run = { Script-Step "%s" @() } },\n'
            % victim)
    inplace("a closure replaced in a pipeline",
            '    @{ Name = "off"; Run = (Script-Step "%s" | ForEach-Object '
            '{ { return 0 } }) },\n' % victim)
    consumer = "$failed = Invoke-Steps $steps"
    drop = '$_.Name -notlike "*test miniport"'
    run("a table filtered after it is built",
        lambda t: t.replace(consumer, "$steps = @($steps | Where-Object { "
                            + drop + " })\r\n" + consumer),
        {}, missing)
    run("a table filtered at the call that runs it",
        lambda t: t.replace(consumer, "$failed = Invoke-Steps @($steps | "
                            "Where-Object { " + drop + " })"),
        {}, missing)
    skip = '        if ($s.Name -like "*test miniport") { continue }\r\n'
    loop = "        $n++\r\n"
    run("a step skipped at the top of the loop that runs the steps",
        lambda t: t.replace(loop, loop + skip, 1), {}, missing)
    runs = "        $code = & $s.Run\r\n"
    run("a step skipped just before the step is run",
        lambda t: t.replace(runs, skip + runs, 1), {}, missing)
    run("a step whose block is replaced just before it is run",
        lambda t: t.replace(runs, '        if ($s.Name -like "*test miniport") '
                            '{ $s.Run = { return 0 } }\r\n' + runs, 1),
        {}, missing)
    other = ('        @{ Name = "off"; Run = { Invoke-Native %s } },\r\n')
    inplace("a script named after -File in a program that is not PowerShell",
            other % ('"cmd.exe" @("/c", "echo", "-File", "' + victim + '")'))
    inplace("a script named after -File in a PowerShell command",
            other % ('$PS @("-Command", "Write-Output", "-File", "' + victim
                     + '")'))
    inplace("a script of another folder with the suite's name",
            other % ('$PS @("-NoProfile", "-ExecutionPolicy", "Bypass", '
                     '"-File", "C:\\elsewhere\\' + victim + '")'))
    run("a suite asked for its help only",
        lambda t: t.replace(row, row.replace('@()',
                                             '@("-?")')),
        {}, missing)
    run("a reasoned script that only the default build runs",
        lambda t: t.replace(row, "").replace(
            "    $steps += @(\r\n", "    $steps += @(\r\n" + row, 1),
        {victim: "run by hand"}, "the reason is stale")
    run("a step in the images block that names a script that is not there",
        lambda t: t.replace("    $steps += @(\r\n", "    $steps += @(\r\n"
            '        @{ Name = "x"; Run = (Script-Step "test-missing.ps1") },'
            "\r\n", 1),
        {}, "runs scripts/test-missing.ps1, which does not exist")
    run("a step moved into the block the images switch guards",
        lambda t: t.replace(row, "").replace(
            "    $steps += @(\r\n", "    $steps += @(\r\n" + row, 1),
        {}, missing)
    run("a step spelt with other letter cases still counts",
        lambda t: t.replace(row, row.replace("Run =", "run =")
                            .replace("Script-Step", "script-step")
                            .replace(victim, victim.upper())),
        {}, None)
    run("a block comment between the command and its argument still counts",
        lambda t: t.replace(row, row.replace(
            "Script-Step ", "Script-Step <# note #> ")),
        {}, None)
    run("a reasoned script that is also a step",
        lambda t: t, {victim: "run by hand"}, "the reason is stale")
    run("a reason with no text",
        lambda t: t.replace(row, ""), {victim: "   "}, "with no reason")
    run("a reason naming a script that is not there",
        lambda t: t, {"test-gone.ps1": "a script that has moved"},
        "test-gone.ps1, which is not a host test script")
    run("a reasoned script that is not a step",
        lambda t: t.replace(row, ""), {victim: "run by hand"}, None)
    run("a step naming a script that is not there",
        lambda t: t.replace(row, row.replace(victim, "test-missing.ps1")
                            + row),
        {}, "runs scripts/test-missing.ps1, which does not exist")
    run("a script with no step and no reason",
        lambda t: t, {}, "scripts/test-extra.ps1 is not a step",
        extra=["test-extra.ps1"])
    # The VxD link fixture lives in tests/host, outside scripts.
    run("a tests/host step skipped",
        lambda t: t.replace(runs, '        if ($s.Name -eq '
                            '"host suite: VxD link checks") { continue }\r\n'
                            + runs, 1),
        {}, host_fixture + " is not a step")
    # The listing runs nothing and touches nothing: an image work folder
    # that is there stays, and the switch is refused with the self-test.
    cases += 1
    root = tempfile.mkdtemp(prefix="rdcu-suites-")
    try:
        _write(os.path.join(root, "scripts", "build.ps1"), real_build)
        _copy_build_scripts(root, real_root)
        sentinel = os.path.join(root, "out", "images-work", "sentinel.txt")
        _write(sentinel, "kept")
        try:
            steps_of(os.path.join(root, "scripts", "build.ps1"))
        except (RuntimeError, OSError, subprocess.SubprocessError) as e:
            sys.stdout.write("self-test: the listing failed: %s\n" % e)
            failures += 1
        if not os.path.isfile(sentinel):
            sys.stdout.write("self-test: -ListSuites removed the image work "
                             "folder\n")
            failures += 1
        ps = _find_powershell()
        p = subprocess.run(
            [ps, "-NoProfile", "-ExecutionPolicy", "Bypass", "-File",
             os.path.join(root, "scripts", "build.ps1"), "-ListSuites",
             "-SelfTest"], stdin=subprocess.DEVNULL, stdout=subprocess.PIPE,
            stderr=subprocess.PIPE, timeout=120)
        if p.returncode == 0 or b"suite: " in p.stdout:
            sys.stdout.write("self-test: -ListSuites with -SelfTest was not "
                             "refused\n")
            failures += 1
    finally:
        shutil.rmtree(root, ignore_errors=True)
    return failures, cases


def _read(path):
    with open(path, "r", encoding="latin-1", newline="") as f:
        return f.read()


def main(argv):
    root = None
    do_self_test = False
    i = 0
    while i < len(argv):
        a = argv[i]
        if a == "--root":
            i += 1
            if i >= len(argv):
                sys.stderr.write("check-suites.py: --root needs a directory\n")
                return 2
            root = argv[i]
        elif a == "--self-test":
            do_self_test = True
        elif a in ("-h", "--help"):
            sys.stdout.write(__doc__ or "")
            return 0
        else:
            sys.stderr.write("check-suites.py: unknown option %s\n" % a)
            return 2
        i += 1
    if root is None:
        root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    if do_self_test:
        failures, cases = run_self_test(root)
        if failures:
            sys.stdout.write("check-suites self-test: %d case(s), %d "
                             "failure(s)\n" % (cases, failures))
            return 1
        sys.stdout.write("check-suites self-test: %d cases, no failures\n"
                         % cases)
        return 0
    errors = check_tree(root)
    for e in errors:
        sys.stdout.write("FAIL: " + e + "\n")
    if errors:
        return 1
    count = sum(1 for name in _present_suites(root))
    sys.stdout.write("check-suites: every host test script in scripts/ and "
                     "tests/host/ is a step of "
                     "scripts/build.ps1 or has its reason (%d scripts, %d "
                     "reasoned)\n" % (count, len(NOT_A_BUILD_STEP)))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
