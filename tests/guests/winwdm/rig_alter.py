"""Altered copies of run_clswdm.py's checks: each copy has one rule of a
check broken, and its selftest must fail; the unaltered copy's must pass.

  rig_alter.py --work DIR --windows DIR

Each copy is written to DIR\\NN\\run_clswdm.py with REPO pointing at this
repository (the selftest reads candidate/usb-wdm-free/usbcom/chipemu.py
there) and its selftest run with no package, host only. Exit 0 when the
unaltered copy passes and every altered copy fails; 1 otherwise.
"""
import argparse
import os
import shutil
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
RIG = os.path.join(HERE, "run_clswdm.py")
REPO_LINE = 'REPO = os.path.normpath(os.path.join(HERE, "..", "..", ".."))'

# (name, the text in run_clswdm.py, found once, and what it becomes)
ALTER = [
    ("boot-host-fallback-newer-only", "if BOOT_MODULE_FALLBACK not in host:",
     'if system in ("nt351", "nt40") and BOOT_MODULE_FALLBACK not in host:'),
    ("nt-demand-combo-skips-scan", 'else "msc-stick"\n        sto = sto_evaluate',
     'else "combo"\n        sto = sto_evaluate'),
    ("nt-boot-combo-demands-scan", '"msc-boot" if combo_boot(system, CONTROLLER[0]) else "msc-stick"',
     '"msc-stick"'),
    ("storejet-double-start", r'% W95_STRUN_CMD.replace("\\", "\\\\"), ""]' + '\n    if "ser" in dev_cls:',
     r'% ("C:\\WINDOWS\\COMMAND\\START.EXE /M " + W95_STRUN_CMD if c.get("uas") else W95_STRUN_CMD).replace("\\", "\\\\"), ""]'
     + '\n    if "ser" in dev_cls:'),
    ("storejet-relay-before-helper",
     r'"echo attempted>C:\\ST\\ATTEMPT.TXT",' + "\n" + r'            "C:\\WINDOWS\\COMMAND\\START.EXE /W /M',
     r'"echo attempted>C:\\ST\\ATTEMPT.TXT", "echo early>COM1",' + "\n" + r'            "C:\\WINDOWS\\COMMAND\\START.EXE /W /M'),
    ("storejet-no-relay", r'"type C:\\ST\\PROBE.LOG >COM1", ":end", ""])',
     r'"type C:\\ST\\PROBE.LOG >NUL", ":end", ""])'),
    ("storejet-no-safe-probe", '"RST95.EXE": "WINWDM"', '"RST95.EXE": "SYSTEM"'),
    ("storejet-no-ios-child", '"PortDriver"="RDCUMSIO.PDR"', '"PortDriver"="MISSING.PDR"'),
    ("storejet-firmware-bot-counted", 'trace=early + sample["trace"])))', 'trace=sample["trace"] + early)))'),
    ("storejet-wrong-port", 'port = 3 if CONTROLLER[0] == "xhci" else 1', 'port = 1'),
    ("storejet-bot-device", '"usb-uas-storejet,id=dev1,bus=x1.0,port=%d,drive=stk,serial=%s"',
     '"usb-storage,id=dev1,bus=x1.0,port=%d,drive=stk,serial=%s"'),
    ("storejet-ehci-force-kept", 'text = re.sub(pattern,', 'text = re.sub(r"(?!)",'),
    ("storejet-no-boot-policy", '[("RdcUsbForceBulkOnly", nb.REG_DWORD, 0)]', '[("RdcUsbForceBulkOnly", nb.REG_DWORD, 1)]'),
    ("storejet-no-w95-policy", "values += ['\"RdcUsbForceBulkOnly\"=hex:00,00,00,00']",
     "values += []"),
    ("storejet-xhci-force-accepted", 'CONTROLLER[0] == "xhci" and value !=', 'False and value !='),
    ("storejet-no-prot62", 'text = text.replace("Class_08&SubClass_06&Prot_50", "Class_08&SubClass_06&Prot_62")', 'text = text'),
    ("storejet-trace-dropped", 'dict(s, trace=t.get("qtrace", "")))\n                      if CASES',
     'dict(s, trace=""))\n                      if CASES'),

    ("upper-side-line-wanted", "not _has(log, NO_UPPER))",
     '_has(log, r"^hidclass: no upper side on this system"))'),
    ("e0-bit-ignored", "bool(_kd(p(2), vk, sc, 1))", "bool(_kd(p(2), vk, sc))"),
    ("marks-ignored", "    p = lambda n: ph.get(n, [])  # noqa: E731\n    chars", "    p = lambda n: evs  # noqa: E731\n    chars"),
    ("repeat-bit-ignored", 'reps = [e for e in _kd(p(6), 0x58) if e.d("p") == 1]',
     "reps = [e for e in _kd(p(6), 0x58)]"),
    ("any-setup-request", "if p & 0xFFFF == 0x0921 and (p >> 24) & 0xFF == 0x02:", "if p:"),
    ("tablet-anywhere", "    tol = max(8, w * 3 // 100)\n    return any(", "    tol = max(8, w)\n    return any("),
    ("any-screen-full", "return size is not None and size[1] == 400 and size[0] in (640, 720)",
     "return size is not None"),
    ("cad-usb-change-ignored", " and usb != before", ""),
    ("cad-ps2-change-ignored", " and ps2 != ps2_before", ""),
    ("cad-usb-before-missing", "bool(before and ps2_before", "bool(ps2_before"),
    ("cad-ps2-before-missing", "bool(before and ps2_before", "bool(before"),
    ("cad-usb-presence-ignored", "and usb and ", "and "),
    ("cad-control-mismatch-ignored", " and usb == ps2", ""),
    ("cad-usb-mark-ignored", "10 in ph and 13 in ph and close_program_seen", "13 in ph and close_program_seen"),
    ("cad-ps2-mark-ignored", "10 in ph and 13 in ph and close_program_seen", "10 in ph and close_program_seen"),
    ("cad-usb-baseline-not-captured", '    d.shot("cad-before")\n', ""),
    ("cad-usb-result-not-captured", '    d.shot("cad-usb")\n', ""),
    ("cad-ps2-baseline-not-captured", '    d.shot("cad-ps2-before")\n', ""),
    ("cad-ps2-result-not-captured", '    d.shot("cad-ps2")\n', ""),
    ("dos-window-presence-ignored", "window is not None and ", ""),
    ("dos-window-mode-ignored", "not _text_mode(window) and ", ""),
    ("dos-full-mode-ignored", ' and _text_mode(shots.get("dos-full"))', ""),
    ("display-retry-skipped", "or time.monotonic() >= deadline):", "or True):"),
    ("display-mode-ignored", "(size is not None and _text_mode(size) == full_screen)", "(size is not None)"),
    ("display-deadline-ignored", "or time.monotonic() >= deadline):", "or False):"),
    ("display-deadline-shortened", "deadline = time.monotonic() + 30\n        while True:",
     "deadline = time.monotonic() + 29\n        while True:"),
    ("display-mode-omission-ignored", "full_screen is None or (size", "(size"),
    ("display-failed-capture-read", "png_size(path) if captured else None", "png_size(path)"),
    ("dos-keys-full-poll-skipped", 'd.shot("dos-full", full_screen=True)\n    d.sendkey("2")',
     'd.shot("dos-full")\n    d.sendkey("2")'),
    ("dos-keys-back-poll-skipped", 'd.shot("dos-back", full_screen=False)', 'd.shot("dos-back")'),
    ("dos-mouse-full-poll-skipped", 'd.shot("dos-full", full_screen=True)\n    for _ in range(6):',
     'd.shot("dos-full")\n    for _ in range(6):'),
    ("dos-tablet-full-poll-skipped", 'd.shot("dos-full", full_screen=True)\n    d.offset("full-begin")',
     'd.shot("dos-full")\n    d.offset("full-begin")'),
    ("dos-grey-any", "(0x48, 0xE0) in win and (0x52, 0xE0) in win",
     "any(k[0] == 0x48 for k in win) and any(k[0] == 0x52 for k in win)"),
    ("buttons-any-order", "_order(downs, [first, second])", "set(downs) >= {first, second}"),
    ("vcomm-added-twice", '_count(log, r"added to VCOMM") == 1', '_count(log, r"added to VCOMM") >= 1'),
    ("refused-any-error", r'r"^SR GONE-REFUSED error=31$"', r'r"^SR GONE-REFUSED error=\d+$"'),
    ("ftdi-order-ignored", "_run_in(ftdi_line_states(q), [", "set(ftdi_line_states(q)) >= set(["),
    ("ftdi-gaps-allowed", "_run_in(ftdi_line_states(q), [", "_order(ftdi_line_states(q), ["),
    ("ftdi-snapshot-per-line", "            d = v & 1", "            d = v & 1; out.append((d, r))"),
    ("full-span-whole-log", "        return log[at[\"full-begin\"]:at[\"full-end\"]]", "        return log"),
    ("nt-cd-empty", '"file=%s,media=cdrom,if=ide,index=2,readonly=on" % nt_cd_image(ntvm, run)]',
     '"media=cdrom,if=ide,index=2"]'),
    ("boot-controller-ignored", 'for d in ctl()["dev"]:', 'for d in NT_CTL["xhci"]["dev"]:'),
    ("ehci-companion-port-ignored", 'firstport=4,addr=1d.2,multifunction=on"], "kbd_bus"', 'firstport=0,addr=1d.2,multifunction=on"], "kbd_bus"'),
    ("ehci-stick-port", 'dev[-1] += ",port=1"', 'dev[-1] += ",port=3"'),
    ("nt31-error-mode-bypassed", 'q.type("a:\\\\errmode a:\\\\run.cmd\\n" if a.system == "nt31" and a.case == "msc-boot" else "a:\\\\run\\n")',
     'q.type("a:\\\\run\\n")'),
    ("install-gate-ignored", 'if a.system == "nt31" and a.case == "msc-boot" and not self.install_boot(disk):',
     'if a.system == "nt31" and False:'),
    ("install-success-anywhere", 'data.splitlines()[-1] == b"BOOTINST OK"', 'b"BOOTINST OK" in data'),
    ("install-no-shutdown", 'self.settle("shutdown-end", 30, 240, 10)\n                stopped =',
     'self.settle("installed-end", 30, 240, 10)\n                stopped ='),
    ("absent-no-dependency", r'_has(log, r"^host: rdcuhdu\.sys: dependency hidclass\.sys not found")', "True"),
    # --msbv (design record 0049, U2 and U3)
    ("msbv-any-case", "return case in MSBV_CASES", "return True"),
    ("msbv-ini-line-last", "        rows.insert(at, line)", "        rows.append(line)"),
    ("msbv-ini-line-twice", 'elif sec == "[386enh]" and s.lower().replace(" ", "") == want:', "elif False:"),
    ("msbv-fat-dir-as-file", "if bool(found[11] & 0x10) == last:", "if False:"),
    ("msbv-order-reversed", "return None if fa is None or fb is None else fa < fb",
     "return None if fa is None or fb is None else fa > fb"),
    ("msbv-inquiry-state-ignored", '(int(states[0], 16) >= 0x40000000) if states else None',
     'before("msbv-vxdinit-completed", "side-inquiry")'),
    ("msbv-return-carry-ignored", 'if msbv_field(l, "cf") != "0"][:40]', 'if msbv_field(l, "ah") != "00"][:40]'),
    ("msbv-compare-writes-ignored", "if any(d == drive and s <= lba < s + k for d, s, k in written):",
     "if False:"),
    ("msbv-chs-cylinder-low", "cyl = ((cx >> 8) & 0xFF) | ((cx & 0xC0) << 2)", "cyl = (cx >> 8) & 0xFF"),
    ("msbv-hold-not-ended-uncounted", '"u3_begun_not_ended": len(', '"u3_begun_not_ended": 0 * len('),
]


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--work", required=True)
    ap.add_argument("--windows", required=True)
    a = ap.parse_args()
    src = open(RIG, "rb").read().decode("ascii")
    repo = os.path.normpath(os.path.join(HERE, "..", "..", ".."))
    if src.count(REPO_LINE) != 1:
        print("FAIL  the REPO line is not in run_clswdm.py once")
        return 1
    src = src.replace(REPO_LINE, "REPO = %r" % repo)
    bad = 0
    for n, (name, old, new) in enumerate([("unaltered", None, None)] + ALTER):
        body = src
        if old is not None:
            o = old.replace("\n", "\r\n") if "\r\n" in src else old
            w = new.replace("\n", "\r\n") if "\r\n" in src else new
            if body.count(o) != 1:
                print("FAIL  %s: its text is in run_clswdm.py %d times, not once" % (name, body.count(o)))
                bad += 1
                continue
            body = body.replace(o, w)
        d = os.path.join(os.path.abspath(a.work), "%02d" % n)
        os.makedirs(d, exist_ok=True)
        copy = os.path.join(d, "run_clswdm.py")
        with open(copy, "wb") as f:
            f.write(body.encode("ascii"))
        # The altered copy needs the rig's sibling modules and test INFs.
        for dep in ("hubtopo.py", "mkiso.py", "ntboot.py", "realmsc.py", "stochecks.py", "stowdm.py",
                    "test_stochecks.py", "RDCUMST.INF", "RDCUSRT.INF"):
            shutil.copyfile(os.path.join(HERE, dep), os.path.join(d, dep))
        # and the child's test INF the Windows 95 storage case stages, where
        # run_clswdm.py looks for it (CHILD_INF: ..\msprobe beside its folder)
        inf = os.path.join(os.path.dirname(d), "msprobe")
        os.makedirs(inf, exist_ok=True)
        shutil.copyfile(os.path.join(HERE, "..", "msprobe", "RDCUMSPC.INF"), os.path.join(inf, "RDCUMSPC.INF"))
        p = subprocess.run([sys.executable, "-I", "-B", copy, "selftest", "--work", os.path.join(d, "st"),
                            "--windows", a.windows], capture_output=True, text=True)
        with open(os.path.join(d, "selftest.log"), "w") as f:
            f.write(p.stdout + p.stderr)
        failed = [l[6:] for l in p.stdout.splitlines() if l.startswith("FAIL  ")]
        if old is None:
            good = p.returncode == 0
            print("%s  unaltered: selftest exit %d" % ("PASS" if good else "FAIL", p.returncode))
        else:
            good = p.returncode == 1 and bool(failed)
            print("%s  %s: selftest exit %d, %d checks failed%s" % ("PASS" if good else "FAIL", name, p.returncode,
                                                                   len(failed), (", first: " + failed[0][:90]) if failed else ""))
        bad += 0 if good else 1
    print("rig_alter: %d of %d not as expected" % (bad, len(ALTER) + 1))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
