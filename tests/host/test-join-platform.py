"""Host regression for the four WDM worker-join decisions.

Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
SPDX-License-Identifier: GPL-2.0-or-later
"""

import argparse
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys


SITES = [
    ("src/adapt/rdcuclwh.c", "host", "JoinThread"),
    ("src/basic/storage/rdcumswd.c", "d", "PowerJoin"),
    ("src/basic/uas/rdcuasfd.c", "fdo", "JoinThread"),
    ("src/class/video/rdcuvdsm.c", "d", "WaitThread"),
]

PREAMBLE = r"""
#include <stdio.h>
#include "rdcuplat.h"

typedef unsigned char BOOLEAN;

static unsigned int wdm_minor;

static int IoIsWdmVersionAvailable(unsigned int major, unsigned int minor)
{
    return major == 1 && minor <= wdm_minor;
}

static unsigned short path[64];

static void set_platform(const char *key, unsigned int cs, unsigned int level)
{
    unsigned int n;

    for (n = 0; key[n] != '\0'; n++) {
        path[n] = (unsigned short)(unsigned char)key[n];
    }
    RdcuPlatHostSelector = cs;
    RdcuPlatInit(path, n * 2U);
    wdm_minor = level;
}
"""

TESTS = r"""
int main(void)
{
    static const struct {
        const char *name;
        const char *key;
        unsigned int selector;
        unsigned int level;
        int join_object;
    } cases[] = {
        {"NT + WDM 1.10", "\\REGISTRY\\MACHINE\\SYSTEM", 0x08, 0x10, 1},
        {"NT + WDM 1.00", "\\REGISTRY\\MACHINE\\SYSTEM", 0x08, 0x00, 0},
        {"9x + WDM 1.10", "System\\CurrentControlSet", 0x28, 0x10, 0},
        {"9x + WDM 1.00", "System\\CurrentControlSet", 0x28, 0x00, 0},
    };
    unsigned int i, j, checks = 0, failures = 0;

    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        set_platform(cases[i].key, cases[i].selector, cases[i].level);
        for (j = 0; j < sizeof(sites) / sizeof(sites[0]); j++) {
            checks++;
            if (!!sites[j].decide() != cases[i].join_object) {
                failures++;
                printf("FAIL: %s: %s\n", sites[j].name, cases[i].name);
            }
        }
    }
    printf("test-join-platform: %u checks, %u failures\n", checks, failures);
    return failures != 0;
}
"""


def test_source(root):
    wrappers = []
    entries = []
    for i, (rel, obj, field) in enumerate(SITES):
        source = (root / rel).read_text(encoding="ascii")
        matches = re.findall(rf"\b{obj}->{field}\s*=(?!=)\s*([^;]+);", source)
        if len(matches) != 1:
            raise ValueError(f"{rel}: expected one assignment to {obj}->{field}")
        wrappers.append(f"static int site{i}(void) {{ return {matches[0]}; }}\n")
        entries.append(f'    {{"{rel}", site{i}}},\n')
    return (
        PREAMBLE + "".join(wrappers)
        + "\nstatic const struct { const char *name; int (*decide)(void); } sites[] = {\n"
        + "".join(entries) + "};\n" + TESTS
    )


def check_images(root):
    # The image scripts name their inputs as .c/.cpp paths. Linkers also
    # reject missing rdcuplat.c on individual architecture legs.
    guarded = {Path(rel).name for rel, _, _ in SITES}
    sources = {}
    for directory in (root / "src", root / "tests" / "wdm"):
        for path in directory.rglob("*"):
            if path.suffix in (".c", ".cpp"):
                sources.setdefault(path.name.lower(), []).append(path)
    checked = 0
    failures = []
    for script in sorted((root / "scripts").glob("build-*.ps1")):
        code = re.sub(r"<#.*?#>|(?m:^\s*#[^\n]*)", "", script.read_text(encoding="ascii"),
                      flags=re.DOTALL)
        names = set(re.findall(r'(?i)[\\/]([\w-]+\.c(?:pp)?)["\']', code.lower()))
        if not names & guarded:
            continue
        checked += 1
        if "rdcuplat.c" not in names:
            failures.append(f"{script.name}: missing rdcuplat.c")
        entries = []
        for name in sorted(names):
            for path in sources.get(name, ()):
                source = re.sub(r"/\*.*?\*/|//[^\n]*", "", path.read_text(encoding="ascii"),
                                flags=re.DOTALL)
                entries.extend(re.findall(
                    r"\bDriverEntry\s*\([^;{}]*\)\s*\{(.*?)^\}",
                    source, flags=re.MULTILINE | re.DOTALL,
                ))
        if not entries or any(
            not re.search(r"\bRdcuPlatInit\s*\([^;]*->Buffer[^;]*->Length[^;]*\);", entry)
            for entry in entries
        ):
            failures.append(f"{script.name}: DriverEntry must initialize the platform from its path")
    if not checked:
        failures.append("no image build scripts found for the join sites")
    for failure in failures:
        print(f"FAIL: {failure}")
    print(f"test-join-platform: {checked} image build scripts, {len(failures)} failures")
    return bool(failures)


def build(root, out, cc):
    source = out / "test-join-platform.c"
    binary = out / "test-join-platform.exe"
    source.write_bytes(test_source(root).replace("\n", "\r\n").encode("ascii"))
    common = root / "src" / "common"
    inputs = [str(source), str(common / "rdcuplat.c")]
    scripts = root / "scripts"
    cc = cc or os.environ.get("CC") or shutil.which("gcc")
    env = os.environ.copy()
    # Put compiler helpers and their DLLs on PATH even for an explicit --cc.
    if cc:
        cc = shutil.which(cc)
        if not cc:
            raise ValueError("GCC-compatible compiler from --cc or CC was not found")
        env["PATH"] = str(Path(cc).parent) + os.pathsep + env["PATH"]
        if os.name == "nt":
            resource = out / "host-test.o"
            windres = subprocess.check_output([cc, "-print-prog-name=windres"], env=env,
                                             text=True).strip()
            subprocess.run([windres, "-I", str(scripts), "host-test.rc", str(resource)],
                           cwd=scripts, env=env, check=True)
            inputs.append(str(resource))
        # Model the x86 probe even when the host compiler targets amd64.
        command = [cc, "-std=c89", "-Wall", "-Wextra", "-Werror", "-U_WIN64",
                   "-U__stdcall", "-D__stdcall=", "-DRDCU_PLAT_HOST", "-I", str(common),
                   *inputs, "-o", str(binary)]
    else:
        kits = [root / "tools" / name for name in ("MSVC600", "msvc6")]
        if env.get("RDCU_MSVC6"):
            kits = [Path(env["RDCU_MSVC6"]).resolve()]
        kit = next((kit for kit in kits if (kit / "VC98/BIN/CL.EXE").is_file()), None)
        if not kit:
            raise ValueError("no GCC on PATH or MSVC 6.0 in RDCU_MSVC6 or tools")
        vc = kit / "VC98"
        msdev = kit / "Common/MSDev98/Bin"
        env["PATH"] = os.pathsep.join([str(vc / "BIN"), str(msdev), env["PATH"]])
        env["INCLUDE"] = str(vc / "INCLUDE")
        env["LIB"] = str(vc / "LIB")
        resource = out / "host-test.res"
        subprocess.run([str(msdev / "RC.EXE"), "/fo", str(resource),
                        "host-test.rc"], cwd=scripts, env=env, check=True)
        command = [str(vc / "BIN/CL.EXE"), "/nologo", "/W4", "/WX", "/DRDCU_PLAT_HOST",
                   "/I" + str(common), "/Fe" + str(binary), *inputs, str(resource)]
    subprocess.run(command, env=env, cwd=out, check=True)
    if os.name == "nt":
        subprocess.run([sys.executable, "-I", "-B", str(scripts / "check_host_manifest.py"),
                        str(binary)], check=True)
    return binary


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("repo", type=Path, nargs="?", default=Path(__file__).resolve().parents[2])
    parser.add_argument("--out", type=Path)
    parser.add_argument("--cc", help="GCC-compatible compiler (also settable through CC)")
    args = parser.parse_args()

    root = args.repo.resolve()
    out = (args.out or root / "out" / "join-platform-test").resolve()
    out.mkdir(parents=True, exist_ok=True)
    try:
        binary = build(root, out, args.cc)
        result = subprocess.run([str(binary)], check=False)
        return result.returncode or int(check_images(root))
    except (OSError, ValueError, subprocess.CalledProcessError) as err:
        parser.exit(1, f"test-join-platform: {err}\n")


if __name__ == "__main__":
    raise SystemExit(main())
