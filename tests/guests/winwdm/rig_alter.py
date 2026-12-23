"""Altered copies of run_clswdm.py's checks: each copy has one rule of a
check broken. Its named selftest assertion must fail. The unaltered copy must pass.

  rig_alter.py --work DIR --windows DIR

Each copy is written to DIR\\NN\\run_clswdm.py with REPO pointing at this
repository (the selftest reads the historical chipemu.py
there) and its selftest run with no package, host only. Exit 0 when the
unaltered copy passes and every named assertion fails in its copy.
"""
from concurrent.futures import ThreadPoolExecutor, as_completed
import argparse
import os
import shutil
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
RIG = os.path.join(HERE, "run_clswdm.py")
REPO_LINE = 'REPO = os.path.normpath(os.path.join(HERE, "..", "..", ".."))'

# (name, expected failing assertion, original text, replacement text)
ALTER = [
    ("serial-overlap-short-accepted", "ser-ftdi: sync expectation rejects short overlap",
     'primary == ["SR OVL read ret=1 error=0 got=64 pending=0"]',
     'bool(primary and primary[0].startswith("SR OVL read ret=1 error=0 got="))', "stochecks.py"),
    ("serial-acm-slow-burst-accepted", "ser-acm 98se: altered burst-64 fails",
     "valid = ms <= 500", "valid = ms <= 1000", "stochecks.py"),
    ("serial-acm-throughput-ignored", "ser-acm 98se: altered stream-524288 fails",
     "ms > 0 and int(reading[3]) == size * 1000 // ms", "ms > 0", "stochecks.py"),
    ("serial-cp210x-wrong-inf-id",
     "ser-cp210x: test INF binds CP2102 only", 'template.replace(CASES["ser-ftdi"]["hwid"], CASES[case]["hwid"])',
     'template'),

    ("serial-bridge-no-reconnect",
     "ser-pl2303: missing bridge reconnect", 'bridge_connected(t.get("chip-replug", ""))', 'True'),
    ("serial-cp210x-rts-ignored",
     "ser-cp210x: RTS never cleared", '{e.get("rts") for n, e in names if n == "line_state"} >= {0, 1}', 'True'),
    ("serial-wow-ms-win32-ignored",
     "ser-wow-ms: Win32 fails with Win16 echo", 'return nt_session_checks(com, "COM2") + [', 'return ['),
    ("serial-wow-ignored",
     "ser-ftdi: missing WOW SR16 OPEN COM3 ok=1", 'steps == ["SR16 " + op + " ok=1" for op in SR16_STEPS]', 'True'),
    ("serial-fallback-reads-after-close",
     "ser-ftdi: COM3 disappears only after close", 'gone_snapshot = com.partition("SR GONE-CLOSE ")[0]',
     'gone_snapshot = com.partition("SR GONE-CLOSE ")[2]'),
    ("serial-two-phase-order-ignored", "ser-two: reordered phase markers",
     "markers == expected", "sorted(markers) == sorted(expected)"),
    ("serial-two-third-takes-com3", "ser-two: wrong number in BC",
     "ports == set(want)", '(expect == "keep" and phase == "BC") or ports == set(want)'),
    ("serial-two-first-number-ignored", "ser-two: wrong number in A-BACK",
     "ports == set(want)", 'phase == "A-BACK" or ports == set(want)'),
    ("serial-two-reverse-number-ignored", "ser-two: wrong number in B-FIRST",
     "ports == set(want)", '(expect == "keep" and phase == "B-FIRST") or ports == set(want)'),
    ("serial-two-swapped-ownership", "ser-two: swapped COM ownership",
     "seen == [assigned]", "len(seen) == 1 and seen[0] in ports"),
    ("serial-two-skipped-free-number", "ser-two: skipped free number",
     "ports == set(want)", '(expect == "lowest" and phase == "BC") or ports == set(want)'),
    ("serial-two-echo-ignored",
     "ser-two: missing second far-end echo", 'for key in (("echo", "echo2") if c.get("two") else ("echo",)):', 'for key in ("echo",):'),
    ("serial-acm-manual-bind",
     "ser-acm: bind through package INF", r'"/inf a:\\rdcuserw.inf" if c.get("acm") else', r'"/inf a:\\rdcuserw.inf" if False else'),

    ("boot-host-fallback-newer-only",
     "nt nt31 msc-boot: host without the boot module fallback refused", "if BOOT_MODULE_FALLBACK not in host:",
     'if system in ("nt351", "nt40") and BOOT_MODULE_FALLBACK not in host:'),
    ("nt-demand-combo-skips-scan",
     "nt nt351 combo ehci: the stick retains its discovery and file checks", 'else "msc-stick"\n        sto = sto_evaluate',
     'else "combo"\n        sto = sto_evaluate'),
    ("nt-boot-combo-demands-scan",
     "nt nt351 combo xhci: the stick retains its discovery and file checks", '"msc-boot" if combo_boot(system, CONTROLLER[0]) else "msc-stick"',
     '"msc-stick"'),
    ("storejet-double-start",
     "uas-sj: SETUP.REG starts STRUN.BAT minimized at logon, critical errors failed (COMMAND.COM /F)", r'% W95_STRUN_CMD.replace("\\", "\\\\"), ""]' + '\n    if "ser" in dev_cls:',
     r'% ("C:\\WINDOWS\\COMMAND\\START.EXE /M " + W95_STRUN_CMD if c.get("uas") else W95_STRUN_CMD).replace("\\", "\\\\"), ""]'
     + '\n    if "ser" in dev_cls:'),
    ("storejet-relay-before-helper",
     "uas-sj: only DOS relay opens COM1, after the waited launch",
     r'"echo attempted>C:\\ST\\ATTEMPT.TXT",' + "\n" + r'            "C:\\WINDOWS\\COMMAND\\START.EXE /W /M',
     r'"echo attempted>C:\\ST\\ATTEMPT.TXT", "echo early>COM1",' + "\n" + r'            "C:\\WINDOWS\\COMMAND\\START.EXE /W /M'),
    ("storejet-no-relay",
     "uas-sj: attempt and completion bracket a waited launch", r'"type C:\\ST\\PROBE.LOG >COM1", ":end", ""])',
     r'"type C:\\ST\\PROBE.LOG >NUL", ":end", ""])'),
    ("storejet-no-safe-probe",
     "uas-sj: Win32 runner staged", '"RST95.EXE": "WINWDM"', '"RST95.EXE": "SYSTEM"'),
    ("storejet-no-ios-child",
     "uas-sj: IOS child prebound", '\'"PortDriver"="RDCUMSIO.PDR"\', \'"PreloadDrivers"=""\'',
     '\'"PortDriver"="MISSING.PDR"\', \'"PreloadDrivers"=""\''),
    ("storejet-firmware-bot-counted",
     "uas-sj nt40 xhci: firmware BOT ignored", 'trace=early + sample["trace"])))', 'trace=sample["trace"] + early)))'),
    ("storejet-wrong-port",
     "uas-sj: raw one-drive StoreJet on selected port", 'port = 3 if CONTROLLER[0] == "xhci" else 1', 'port = 1'),
    ("storejet-bot-device",
     "uas-sj: raw one-drive StoreJet on selected port", '"usb-uas-storejet,id=dev1,bus=x1.0,port=%d,drive=stk,serial=%s"',
     '"usb-storage,id=dev1,bus=x1.0,port=%d,drive=stk,serial=%s"'),
    ("storejet-ehci-force-kept",
     "uas-sj: controller medium DWORD allows UAS", 'text = re.sub(pattern,', 'text = re.sub(r"(?!)",'),
    ("storejet-no-boot-policy",
     "uas-sj nt40: offline controller allows UAS Services\\WDMHOST\\Drivers\\rdcuehci\\AddReg\\PCI#CC_0C0320\\Driver", '[("RdcUsbForceBulkOnly", nb.REG_DWORD, 0)]', '[("RdcUsbForceBulkOnly", nb.REG_DWORD, 1)]'),
    ("storejet-no-w95-policy",
     "uas-sj: controller allows UAS", "values += ['\"RdcUsbForceBulkOnly\"=hex:00,00,00,00']",
     "values += []"),
    ("storejet-xhci-force-accepted",
     "uas-sj: shipped xHCI force rejected 0x00010003,0", 'CONTROLLER[0] == "xhci" and value !=', 'False and value !='),
    ("storejet-no-prot62",
     "uas-sj: function advertises bus UAS choice", 'text = text.replace("Class_08&SubClass_06&Prot_50", "Class_08&SubClass_06&Prot_62")', 'text = text'),
    ("storejet-trace-dropped",
     "uas-sj nt40 xhci: complete made-up reading", 'dict(s, trace=t.get("qtrace", "")))\n                      if CASES',
     'dict(s, trace=""))\n                      if CASES'),

    ("upper-side-line-wanted",
     "w95 hid-buttons: the contrary line 'hidclass: no upper side on this system (platform 00280101): ' fails a check", "not _has(log, NO_UPPER))",
     '_has(log, r"^hidclass: no upper side on this system"))'),
    ("e0-bit-ignored",
     "w95 hid-keys: an E0 key with no extended bit fails a check", "bool(_kd(p(2), vk, sc, 1))", "bool(_kd(p(2), vk, sc))"),
    ("marks-ignored",
     "w95 hid-keys: taking away 'HT MARK n=1' fails a check", "    p = lambda n: ph.get(n, [])  # noqa: E731\n    chars", "    p = lambda n: evs  # noqa: E731\n    chars"),
    ("repeat-bit-ignored",
     "w95 hid-keys: the held key's downs with no previous-state bit fails a check", 'reps = [e for e in _kd(p(6), 0x58) if e.d("p") == 1]',
     "reps = [e for e in _kd(p(6), 0x58)]"),
    ("any-setup-request",
     "w95 hid-keys: a GET_REPORT in place of the SET_REPORT fails a check", "if p & 0xFFFF == 0x0921 and (p >> 24) & 0xFF == 0x02:", "if p:"),
    ("tablet-anywhere",
     "w95 hid-tablet: the pointer 10 % off the tablet fails a check", "    tol = max(8, w * 3 // 100)\n    return any(", "    tol = max(8, w)\n    return any("),
    ("any-screen-full",
     "w95 hid-mouse: a full screen never reached fails a check", "return size is not None and size[1] == 400 and size[0] in (640, 720)",
     "return size is not None"),
    ("cad-usb-change-ignored",
     "w95 hid-keys: Close Program check fails with no change after USB Ctrl+Alt+Del", " and usb != before", ""),
    ("cad-ps2-change-ignored",
     "w95 hid-keys: Close Program check fails with no change after PS/2 Ctrl+Alt+Del", " and ps2 != ps2_before", ""),
    ("cad-usb-before-missing",
     "w95 hid-keys: Close Program check fails with missing pre-chord USB screenshot", "bool(before and ps2_before", "bool(ps2_before"),
    ("cad-ps2-before-missing",
     "w95 hid-keys: Close Program check fails with missing pre-chord PS/2 screenshot", "bool(before and ps2_before", "bool(before"),
    ("cad-usb-presence-ignored",
     "w95 hid-keys: Close Program check fails with no USB or PS/2 Close Program screenshot", "and usb and ", "and "),
    ("cad-control-mismatch-ignored",
     "w95 hid-keys: Close Program check fails with USB Ctrl+Alt+Del differs from the PS/2 control", " and usb == ps2", ""),
    ("cad-usb-mark-ignored",
     "w95 hid-keys: Close Program check fails with missing mark 10", "10 in ph and 13 in ph and close_program_seen", "13 in ph and close_program_seen"),
    ("cad-ps2-mark-ignored",
     "w95 hid-keys: Close Program check fails with missing mark 13", "10 in ph and 13 in ph and close_program_seen", "10 in ph and close_program_seen"),
    ("cad-usb-baseline-not-captured",
     "steps_keys captures each screen before and after its Close Program chord", '    d.shot("cad-before")\n', ""),
    ("cad-usb-result-not-captured",
     "steps_keys captures each screen before and after its Close Program chord", '    d.shot("cad-usb")\n', ""),
    ("cad-ps2-baseline-not-captured",
     "steps_keys captures each screen before and after its Close Program chord", '    d.shot("cad-ps2-before")\n', ""),
    ("cad-ps2-result-not-captured",
     "steps_keys captures each screen before and after its Close Program chord", '    d.shot("cad-ps2")\n', ""),
    ("dos-window-presence-ignored",
     "w95 hid-keys: took it full screen fails with missing window and return captures", "window is not None and ", ""),
    ("dos-window-mode-ignored",
     "w95 hid-keys: took it full screen fails with a full screen never began windowed", "not _text_mode(window) and ", ""),
    ("dos-full-mode-ignored",
     "w95 hid-keys: no screen dos-full fails a check", ' and _text_mode(shots.get("dos-full"))', ""),
    ("display-retry-skipped",
     "HID display capture reaches full screen", "or time.monotonic() >= deadline):", "or True):"),
    ("display-mode-ignored",
     "HID display capture reaches full screen", "(size is not None and _text_mode(size) == full_screen)", "(size is not None)"),
    ("display-deadline-ignored",
     "HID display capture times out on the wrong size", "or time.monotonic() >= deadline):", "or False):"),
    ("display-deadline-shortened",
     "HID display capture times out on the wrong size", "deadline = time.monotonic() + 30\n        while True:",
     "deadline = time.monotonic() + 29\n        while True:"),
    ("display-mode-omission-ignored",
     "HID display capture captures once without a mode request", "full_screen is None or (size", "(size"),
    ("display-failed-capture-read",
     "HID display capture retries a failed capture", "png_size(path) if captured else None", "png_size(path)"),
    ("dos-keys-full-poll-skipped",
     "steps_keys waits for the DOS display transitions", 'd.shot("dos-full", full_screen=True)\n    d.sendkey("2")',
     'd.shot("dos-full")\n    d.sendkey("2")'),
    ("dos-keys-back-poll-skipped",
     "steps_keys waits for the DOS display transitions", 'd.shot("dos-back", full_screen=False)', 'd.shot("dos-back")'),
    ("dos-mouse-full-poll-skipped",
     "steps_mouse waits for the DOS display transitions", 'd.shot("dos-full", full_screen=True)\n    for _ in range(6):',
     'd.shot("dos-full")\n    for _ in range(6):'),
    ("dos-tablet-full-poll-skipped",
     "steps_tablet waits for the DOS display transitions", 'd.shot("dos-full", full_screen=True)\n    d.offset("full-begin")',
     'd.shot("dos-full")\n    d.offset("full-begin")'),
    ("dos-grey-any",
     "w95 hid-keys: a DOS grey key with no E0 fails a check", "(0x48, 0xE0) in win and (0x52, 0xE0) in win",
     "any(k[0] == 0x48 for k in win) and any(k[0] == 0x52 for k in win)"),
    ("buttons-any-order",
     "w95 hid-buttons: the second press arriving first fails a check", "_order(downs, [first, second])", "set(downs) >= {first, second}"),
    ("vcomm-added-twice",
     "w95 ser-ftdi: the contrary line 'rdcusrvp: COM4 added to VCOMM: 00000001' fails a check", '_count(log, r"added to VCOMM") == 1', '_count(log, r"added to VCOMM") >= 1'),
    ("refused-any-error",
     "w95 ser-ftdi: the name refused with another error fails a check", r'r"^SR GONE-REFUSED error=31$"', r'r"^SR GONE-REFUSED error=\d+$"'),
    ("ftdi-order-ignored",
     "w95 ser-ftdi: the line requests reaching the device in reverse fails a check", "_run_in(ftdi_line_states(q), [", "set(ftdi_line_states(q)) >= set(["),
    ("ftdi-gaps-allowed",
     "w95 ser-ftdi: RTS raised again before DTR on the device fails a check", "_run_in(ftdi_line_states(q), [", "_order(ftdi_line_states(q), ["),
    ("ftdi-snapshot-per-line",
     "w95 ser-ftdi: both lines dropped and raised together, with no DTR-only or RTS-only step fails a check", "            d = v & 1", "            d = v & 1; out.append((d, r))"),
    ("full-span-whole-log",
     "w95 hid-tablet: a position at 0.6, 0.6 written after full-end is not read as the full screen's", "        return log[at[\"full-begin\"]:at[\"full-end\"]]", "        return log"),
    ("nt-cd-empty",
     "nt combo: QEMU arguments hold a CD with a medium at IDE index 2, so no drive is empty for IF EXIST", '"file=%s,media=cdrom,if=ide,index=2,readonly=on" % nt_cd_image(ntvm, run)]',
     '"media=cdrom,if=ide,index=2"]'),
    ("boot-controller-ignored",
     "uas-sj: SuperSpeed or EHCI controller", 'for d in ctl()["dev"]:', 'for d in NT_CTL["xhci"]["dev"]:'),
    ("ehci-companion-port-ignored",
     "nt nt40 ehci: three companions share the six ports and the stick is high speed", 'firstport=4,addr=1d.2,multifunction=on"], "kbd_bus"', 'firstport=0,addr=1d.2,multifunction=on"], "kbd_bus"'),
    ("ehci-stick-port",
     "nt nt40 ehci: three companions share the six ports and the stick is high speed", 'dev[-1] += ",port=1"', 'dev[-1] += ",port=3"'),
    ("nt31-error-mode-bypassed",
     "nt nt31 msc-boot: typed command", 'q.type("a:\\\\errmode a:\\\\run.cmd\\n" if errmode_case(a.system, a.case) else "a:\\\\run\\n")',
     'q.type("a:\\\\run\\n")'),
    ("nt31-cd-error-mode-dropped",
     "nt nt31 msc-cd-nocd: the floppy carries ERRMODE.EXE on NT 3.1 alone, and RUN.CMD is typed under it there",
     'or CASES[case].get("cd", False))', ')'),
    ("usb-cd-ide-default-kept",
     "nt msc-cd-nocd: QEMU arguments hold qemu-xhci at 00:05.0 and a usb-bot on it with one read-only scsi-cd",
     '        extra += ["-nodefaults"]', '        extra += []'),
    ("usb-cd-writable",
     "nt msc-cd: QEMU arguments hold qemu-xhci at 00:05.0 and a usb-bot on it with one read-only scsi-cd",
     '["-blockdev", "driver=raw,node-name=usbcd,read-only=on,', '["-blockdev", "driver=raw,node-name=usbcd,'),
    ("usb-cd-mark-ignored",
     "nt msc-cd: RUN.CMD finds the volume by the optical medium's mark, reads the known file, writes nothing to it "
     "and asks for no plug",
     'st_find("DRIVE", "f1", 18, USB_CD_MARK if c.get("cd") else "TESTDATA.BIN")',
     'st_find("DRIVE", "f1", 18)'),
    ("usb-cd-atapi-unread",
     "nt msc-cd: RUN.CMD reads the ATAPI CD drive's mark after the USB drive",
     '    if atapi_cd(case):', '    if False:'),
    ("install-gate-ignored",
     "nt31 phase zero: installation shutdown and quit precede the case start", 'if a.system == "nt31" and a.case == "msc-boot" and not self.install_boot(disk):',
     'if a.system == "nt31" and False:'),
    ("install-success-anywhere",
     "nt31 installation: incomplete or failed output refused b'BOOTINST OK\\r\\npartial'", 'data.splitlines()[-1] == b"BOOTINST OK"', 'b"BOOTINST OK" in data'),
    ("install-no-shutdown",
     "nt31 phase zero: logon, Program Manager Run, success, shutdown, quit in order", 'self.settle("shutdown-end", 30, 240, 10)\n                stopped =',
     'self.settle("installed-end", 30, 240, 10)\n                stopped ='),
    ("absent-no-dependency",
     "nt hid-absent: taking away 'host: rdcuhdu.sys: dependency hidclass.sys not found' fails a check", r'_has(log, r"^host: rdcuhdu\.sys: dependency hidclass\.sys not found")', "True"),
    # --msbv (design record 0049, U2 and U3)
    ("msbv-any-case",
     "msbv: --msbv is taken for usbboot-base, usbboot-xhci and msc-stick and for no other case", "return case in MSBV_CASES", "return True"),
    ("msbv-ini-line-last",
     "msbv: device=rdcumsbv.vxd is the first line of [386Enh] (any case), every other line kept, CRLF", "        rows.insert(at, line)", "        rows.append(line)"),
    ("msbv-ini-line-twice",
     "msbv: SYSTEM.INI already holding the line is not changed", 'elif sec == "[386enh]" and s.lower().replace(" ", "") == want:', "elif False:"),
    ("msbv-fat-dir-as-file",
     "msbv: a missing file, a file taken as a directory and a directory taken as a file read as none", "if bool(found[11] & 0x10) == last:", "if False:"),
    ("msbv-order-reversed",
     "msbv: U2, the order: Init_Complete, the controller's START_DEVICE, SYSSTATE_VXDINITCOMPLETED, the inquiry", "return None if fa is None or fb is None else fa < fb",
     "return None if fa is None or fb is None else fa > fb"),
    ("msbv-inquiry-state-ignored",
     "msbv: U2, an inquiry that reports 40000000h is after VXDINITCOMPLETED though the poll's line comes later", '(int(states[0], 16) >= 0x40000000) if states else None',
     'before("msbv-vxdinit-completed", "side-inquiry")'),
    ("msbv-return-carry-ignored",
     "msbv: the BIOS's answers counted, the failed ones (carry set) listed, 41h's version and 15h's type in AH with the carry clear not failures", 'if msbv_field(l, "cf") != "0"][:40]', 'if msbv_field(l, "ah") != "00"][:40]'),
    ("msbv-compare-writes-ignored",
     "msbv: read compare, a sector a logged write touched before is not compared, nor another drive's read", "if any(d == drive and s <= lba < s + k for d, s, k in written):",
     "if False:"),
    ("msbv-chs-cylinder-low",
     "msbv: CHS to LBA by the scan's geometry: cylinder bits 8-9 from CL, a sector 0 or past the track refused", "cyl = ((cx >> 8) & 0xFF) | ((cx & 0xC0) << 2)", "cyl = (cx >> 8) & 0xFF"),
    ("msbv-hold-not-ended-uncounted",
     "msbv: a hold begun and never ended, and no inquiry, read as such", '"u3_begun_not_ended": len(', '"u3_begun_not_ended": 0 * len('),
    # the HID class stand-in's status record (task 6.6-R)
    ("status-stored-used-ignored",
     "nt hid-status: STORED_USED clear fails a check", 'bool(flags & HS_FLAGS["STORED_USED"]) == used),', "True),"),
    ("status-path-tail-only",
     "nt hid-status: the right key's path after a prefix of more fails a check", "path.lower() == path_want.lower()", "path.lower().endswith(path_want.lower()[-30:])"),
    ("status-order-ignored",
     "nt hid-status: the second minidriver's DriverEntry first fails a check", '_after(log, r"^host: rdcuhdu DriverEntry -> 0$", r"^host: rdcupad DriverEntry -> 0$"))]',
     '_has(log, r"^host: rdcupad DriverEntry -> 0$"))]'),
    ("status-seed-not-read",
     "nt hid-status: seed.txt 36 and the record's 35 fails a check", r'seed = int(text.strip()) if re.match(r"^[0-9]{1,10}\s*$", text or "") else None',
     'seed = own'),
    ("status-order-of-lines-ignored",
     "nt hid-status: two fields swapped fails a check", "             words == list(HS_ORDER)),", "             True),"),
    ("status-harness-exit-ignored",
     "nt hid-status: a run the harness did not finish (exit 2) fails a check", 'got %s)" % rc, rc == 0))', 'got %s)" % rc, True))'),
    ("status-host-path-fixed",
     "nt hid-status: the host's path and the record's both on ControlSet002 pass (the path the run logged)", 'return m.group(1) + "\\\\Drivers\\\\rdcuhdu" if m else None',
     'return "\\\\REGISTRY\\\\Machine\\\\System\\\\ControlSet001\\\\Services\\\\WDMHOST\\\\Drivers\\\\rdcuhdu"'),
    ("status-host-path-any-prefix",
     "nt hid-status: the host's path and the record's both under \\other fail a check (no control set's key)", r"(\\REGISTRY\\Machine\\System\\(?:CurrentControlSet|ControlSet[0-9]{3})\\Services",
     r"(\\\S+\\Services"),
    ("status-seed-any-length",
     "nt hid-status: a seed.txt of 12 digits is no evidence and fails a check", r'if re.match(r"^[0-9]{1,10}\s*$", text or "") else None',
     r'if re.match(r"^[0-9]+\s*$", text or "") else None'),
    ("status-field-any-length",
     "nt hid-status: a StoredMs of 12 digits fails a check", 'r"^[0-9]{1,10}$", v)', 'r"^[0-9]+$", v)'),
    ("status-harness-exit-false",
     'check: a result.json of {"harness_exit": false} is an exit of 2', "(rc if type(rc) is int else 2)", "(2 if rc is None else rc)"),
    ("status-result-not-object",
     "check: a result.json of [] is an exit of 2", "    if not isinstance(rec, dict):\n        rec = {}\n", ""),
    ("status-rtm-import-on-floppy-dos",
     "w95 hid-status: the first release's SETUP.REG is imported by the installed disk's DOS, OSR2's at once", '(case == "ser-ports" or W95[case]["kind"] == "hidst")', 'case == "ser-ports"'),
    ("status-system-not-asked",
     "w95 hid-status: refused with no --system", 'w95_needs_system(a.case) and a.system not in W95_SYSTEMS', 'False'),
    ("status-dword-limit-ignored",
     "nt hid-status-out: a seed past the DWORD limit (4294967296) fails a check", "seed is not None and seed <= 0xFFFFFFFF and", "seed is not None and"),
    ("status-seed-range-ignored",
     "nt hid-status: a whole consistent run of 5000 taken as hid-status fails a check", "ok = seed is not None and seed <= 0xFFFFFFFF and hs_expect(seed)[1] == inside", "ok = seed is not None"),
    ("status-any-other-error",
     "nt hid-status: ERROR_INVALID_FUNCTION's place taken by another error fails a check", 'one("other") == "0 %d" % HS_ERR["other"]),', '(one("other") or "")[:2] == "0 "),'),
    ("status-any-short-error",
     "nt hid-status: ERROR_INSUFFICIENT_BUFFER's place taken by another error fails a check", 'one("short") == "0 %d" % HS_ERR["short"])]', '(one("short") or "")[:2] == "0 ")]'),
    ("status-w95-order-ignored",
     "w95 hid-status: the second minidriver's DriverEntry first fails a check", r'r"^WINWDM PnP: rdcuhdu\.sys: DriverEntry returned 00000000\s*$",',
     'r"",'),
    ("status-w95-status-unanchored",
     "w95 hid-status: a DriverEntry status 00000000BAD fails a check", r'r"^WINWDM PnP: rdcupad\.sys: DriverEntry returned 00000000\s*$"))]',
     r'r"^WINWDM PnP: rdcupad\.sys: DriverEntry returned 00000000"))]'),
]


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--work", required=True)
    ap.add_argument("--windows", required=True)
    ap.add_argument("--jobs", type=int, default=1, help="parallel host selftests")
    a = ap.parse_args()
    if a.jobs < 1:
        ap.error("--jobs must be positive")
    with open(RIG, "rb") as f:
        src = f.read().decode("ascii")
    repo = os.path.normpath(os.path.join(HERE, "..", "..", ".."))
    if src.count(REPO_LINE) != 1:
        print("FAIL  the REPO line is not in run_clswdm.py once")
        return 1
    src = src.replace(REPO_LINE, "REPO = %r" % repo)
    # The child INF is shared and read-only once the copies start.
    inf = os.path.join(os.path.abspath(a.work), "msprobe")
    os.makedirs(inf, exist_ok=True)
    shutil.copyfile(os.path.join(HERE, "..", "msprobe", "RDCUMSPC.INF"), os.path.join(inf, "RDCUMSPC.INF"))

    def check_copy(n, rule):
        name, expected, old, new, *module = rule
        target = module[0] if module else "run_clswdm.py"
        body = src
        if module:
            with open(os.path.join(HERE, target), "rb") as f:
                body = f.read().decode("ascii")
        if old is not None:
            o = old.replace("\n", "\r\n") if "\r\n" in body else old
            w = new.replace("\n", "\r\n") if "\r\n" in body else new
            if body.count(o) != 1:
                return False, "FAIL  %s: its text is in %s %d times, not once" % (name, target, body.count(o))
            body = body.replace(o, w)
        d = os.path.join(os.path.abspath(a.work), "%02d" % n)
        os.makedirs(d, exist_ok=True)
        copy = os.path.join(d, "run_clswdm.py")
        with open(copy, "wb") as f:
            f.write((src if module else body).encode("ascii"))
        # The altered copy needs the rig's sibling modules and test INFs.
        for dep in ("hubtopo.py", "mkiso.py", "ntboot.py", "realmsc.py", "serinf.py", "serports.py",
                    "stochecks.py", "stowdm.py", "test_stochecks.py", "uasburn.py", "uassetup.py",
                    "RDCUMST.INF", "RDCUSRT.INF"):
            if dep == target:
                with open(os.path.join(d, dep), "wb") as f:
                    f.write(body.encode("ascii"))
            else:
                shutil.copyfile(os.path.join(HERE, dep), os.path.join(d, dep))
        p = subprocess.run([sys.executable, "-I", "-B", copy, "selftest", "--work", os.path.join(d, "st"),
                            "--windows", a.windows], capture_output=True, text=True)
        with open(os.path.join(d, "selftest.log"), "w") as f:
            f.write(p.stdout + p.stderr)
        failed = [l[6:] for l in p.stdout.splitlines() if l.startswith("FAIL  ")]
        if old is None:
            good = p.returncode == 0
            summary = "unaltered: selftest exit %d" % p.returncode
        else:
            good = p.returncode == 1 and expected in failed
            summary = "%s: selftest exit %d, %s" % (
                name, p.returncode, expected if good else "expected failure missing: " + expected)
        return good, "%s  %s" % ("PASS" if good else "FAIL", summary)

    bad = 0
    with ThreadPoolExecutor(max_workers=a.jobs) as pool:
        jobs = [pool.submit(check_copy, n, rule)
                for n, rule in enumerate([("unaltered", None, None, None)] + ALTER)]
        for job in as_completed(jobs):
            good, summary = job.result()
            print(summary)
            bad += not good
    print("rig_alter: %d of %d not as expected" % (bad, len(ALTER) + 1))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
