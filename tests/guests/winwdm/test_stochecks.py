"""Host test of stochecks.py, the storage cases' checks: no guest, no file
but this folder's. Each check is held to made-up readings: a reading that
gives every line passes every check it reads; each line the checks read,
taken away, fails a check; contrary lines fail; the verdict's exit codes.
Then altered copies of stochecks.py, each with one check weakened, must
each be caught by the test.

  python test_stochecks.py            the test, then the altered copies
  python test_stochecks.py --plain    the test alone
"""

import importlib.util
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
SRC = os.path.join(HERE, "stochecks.py")


def load(text=None, name="stochecks"):
    if text is None:
        with open(SRC, encoding="ascii") as f:
            text = f.read()
    spec = importlib.util.spec_from_loader(name, loader=None)
    m = importlib.util.module_from_spec(spec)
    exec(compile(text, SRC, "exec"), m.__dict__)
    return m


TREE_OK = "3 | status=0180600A | problem=0 | USB\\VID_46F4&PID_0001\\RDCSTOR0001 | QEMU USB HARDDRIVE"
# A problem code with the started bit still set: the problem alone must fail the check.
TREE_10 = "3 | status=0180240A | problem=10 | USB\\VID_46F4&PID_0001\\RDCSTOR0001 | QEMU USB HARDDRIVE"
MSC_LINE = "msc 46f4:0001 interface 0: mass storage, subclass 06 protocol 50, %d LUN(s), 64 KB per command"
TRACE = ["1@1.0:usb_set_config dev 1, config 1, ret 0",
         "1@1.1:usb_msd_maxlun %d",
         "1@1.2:usb_msd_cmd_submit lun 0, tag 0x1, flags 0x00000080, len 31, data-len 36",
         "1@1.3:usb_msd_cmd_submit lun 0, tag 0x2, flags 0x00000080, len 31, data-len 65536"]


def wdm_msc(system, case="msc"):
    side = {"98se": "ios", "me": "ios", "2000": "nt", "xp": "nt"}[system]
    luns = 2 if case == "msc2" else 1
    img = ["rdcumswd: platform facts 00000005, upper side %s" % side, MSC_LINE % luns]
    if side == "nt":
        img.append("msc 0 lun 0: slot 0, type 0, 'QEMU     QEMU HARDDISK   '")
    com = ["E0 CHECK install-sys PASS", "E0 CHECK install-inf PASS", "E0 EXIT install 0",
           "E0 CHECK st1-write PASS F:\\RAND1.BIN", "E0 CHECK st1-read PASS"]
    tree = {"tree-st1": TREE_OK}
    trace = list(TRACE)
    trace[1] = trace[1] % (luns - 1)
    if case == "msc":
        img += ["slot 0: device removed"] if side == "nt" else []
        img.append(MSC_LINE % 1)
        com += ["E0 CHECK st1-gone PASS", "E0 CHECK st2-write PASS F:\\RAND2.BIN", "E0 CHECK st2-read PASS"]
        tree.update({"tree-gone": "0 | status=0180200A | problem=0 | ROOT\\x | x", "tree-st2": TREE_OK})
        trace.append("1@2.0:usb_set_config dev 1, config 1, ret 0")
    return {"debugcon": "\n".join(img) + "\n", "trace": "\n".join(trace) + "\n", "com": com, "tree": tree,
            "host": {"cut": {"pulled": True} if case == "msc" else None, "silent": None}, "ended": True}


def rtsx():
    return {"debugcon": "rdcumswd: platform facts 00000005, upper side ios\n"
                          "rtsx 0bda:0129: Realtek RTS5129 card reader (LQFP package)\n",
            "com": ["E0 CHECK install-sys PASS", "E0 CHECK install-inf PASS", "E0 CHECK install-pdr PASS",
                    "E0 CHECK install-cinf PASS", "E0 EXIT install 0",
                    "E0 NOTE st1 drive F: after 0 tens of seconds", "E0 CHECK st1-write PASS F:\\RAND1.BIN",
                    "E0 CHECK st1-read PASS", "E0 WANT cut card", "E0 CHECK card-absent PASS",
                    "E0 WANT plug card", "E0 NOTE st2 drive F: after 0 tens of seconds",
                    "E0 CHECK st2-write PASS F:\\RAND2.BIN", "E0 CHECK st2-read PASS", "E0 END"],
            "tree": {"tree-" + phase: TREE_OK.replace("46F4&PID_0001", "0BDA&PID_0129")
                     for phase in ("st1", "gone", "st2")},
            "host": {"silent": None, "card": {"removed": True, "inserted": True,
                     "empty_log": "Realtek RTS5129: card removed\n",
                     "after_log": "Realtek RTS5129: card inserted\n",
                     "readback": {n: {"equal": True} for n in ("RAND1.BIN", "RAND2.BIN")}}}, "ended": True}


def uas(system, controller, luns=1, parsed=False):
    img = ["rdcuasfd: platform facts 00000005, unit devices %s" % ("none" if system in ("98se", "me") else "pdo"),
           "rdcuasfd: UAS engine bound, %d units, largest command 65536, streams" % luns]
    tr = []
    for i in range(luns):
        tr += ["1@1.%d:usb_uas_command dev 1, tag 0x%x, lun %d, lun64 0x00000000-0x00000000" % (i, i + 1, i)]
        if parsed:
            tr.append("1@1.%d:scsi_req_parsed target 0 lun %d tag %d command 0 dir 0 length 0" % (i, i, i + 1))
    native_letter = system in ("2000", "xp", "xp64", "vista", "7")
    if controller != "xhci":
        # READY events only without streams (QEMU's dev-uas.c)
        tr += ["1@2.1:usb_uas_read_ready dev 1, tag 0x1"]
        if native_letter:
            tr += ["1@2.2:usb_uas_write_ready dev 1, tag 0x1"]
    if controller == "xhci":
        tr.append("1@2.3:usb_xhci_ep_kick slotid 1, epid 4, streamid 1")
    tr += ["1@3.0:usb_uas_scsi_complete dev 1, tag 0x1, status 0x0, residue 0"]
    com = ["E0 CHECK install-sys PASS", "E0 CHECK install-inf PASS", "E0 EXIT install 0"]
    if controller == "xhci":
        com.append("E0 EXIT winpkg 0")
    tree = [UAS_TREE_OK]
    if native_letter:
        com += ["E0 CHECK st1-write PASS F:\\RAND1.BIN", "E0 CHECK st1-read PASS"]
        tree += [UAS_UNIT_OK % i for i in range(luns)]
    return {"debugcon": "\n".join(img) + "\n", "trace": "\n".join(tr) + "\n", "com": com,
            "tree": {"tree-st1": "\n".join(tree) + "\n"}, "host": {"cut": None, "silent": None}, "ended": True}


SER_TREE_OK = "6 | status=0180600A | problem=0 | USB\\VID_0403&PID_6001\\1-0000:00:03.0-1 | USB Serial Converter"


def ser(system, controller="uhci", logged=True):
    """A full serial reading: rdcuser.sys on QEMU's usb-serial, the session's lines, the trace, the echo's count."""
    nine = system in ("98se", "98fe", "me")
    img = []
    if logged and nine:
        img = ["rdcusrwd: platform facts 00000005, upper side vcomm", "rdcusrvp: COM3 added to VCOMM: 00000001",
               "rdcusrvp: COM3 served again"]
    elif logged:
        img = ["rdcusrwd: platform facts 00000005, upper side nt", "rdcusrnt: COM3 is a serial port",
               "rdcusrnt: COM3 is a serial port"]
    com = ["E0 CHECK install-sys PASS", "E0 CHECK install-inf PASS", "E0 EXIT install 0"]
    if controller == "xhci":
        com.append("E0 EXIT winpkg 0")
    com += ["SR WAIT COM3 ok=1 after=4", "SR OPEN COM3 ok=1",
            "SR ECHO baud=9600 sent=4096 got=4096 sumsent=0007f800 sumgot=0007f800 bad=0 ms=5000 ok",
            "SR ECHO baud=115200 sent=4096 got=4096 sumsent=0007f800 sumgot=0007f800 bad=0 ms=900 ok",
            "SR TIMEOUT ok=1 got=0 ms=2003", "SR CLOSE ok=1",
            "SR MODEM after=open read=1 status=000000b0 cts=1 dsr=1 ring=0 dcd=1"]
    for op in ("setdtr", "setrts", "clrdtr", "clrrts", "setdtr2", "setrts2"):
        com += ["SR ESCAPE %s ok=1" % op, "SR MODEM after=%s read=1 status=000000b0 cts=1 dsr=1 ring=0 dcd=1" % op]
    if nine:
        com += ["SR GONE-READ ok=0 error=31 got=0 ms=4000", "SR GONE-CLOSE ok=1", "SR GONE-REFUSED error=31",
                "SR GONE-REOPEN ok=1 after=12", "SR RUN-END"]
        # the session's line requests as they reach the device: both on, DTR off, both off, DTR on, both on
        ctl = [0x303, 0x100, 0x300, 0x101, 0x303]
    else:
        com += ["SR SERIALCOMM \\Device\\RdcuSerial0=COM3",
                "SR GONE-READ ok=0 error=31 got=0 ms=4000", "SR GONE-LINK COM3 absent ", "SR GONE-CLOSE ok=1",
                "SR GONE-REOPEN ok=1 after=12", "SR REOPEN-SERIALCOMM \\Device\\RdcuSerial0=COM3", "SR RUN-END"]
        ctl = [0x303, 0x300]
    tr = ["1@1.0:usb_serial_set_baud dev 1:1 baud rate 9600", "1@1.1:usb_serial_set_baud dev 1:1 baud rate 115384"]
    tr += ["1@2.%d:usb_serial_handle_control dev 1:1 got control 0x4001, value 0x%x" % (i, v)
           for i, v in enumerate(ctl)]
    return {"debugcon": "\n".join(img) + "\n" if img else "", "trace": "\n".join(tr) + "\n", "com": com,
            "echo": "12:00:00 echoed 8192 bytes in all, sum 000ff000\n", "tree": {"tree-ser": SER_TREE_OK + "\n"},
            "host": {"cut": None, "silent": None}, "ended": True}


def ser_acm(system):
    import stochecks as sc
    t = ser(system)
    t["debugcon"] = t["debugcon"].replace("COM3", "COM4")
    t["com"] = [line.replace("COM3", "COM4") for line in t["com"]]
    t["com"].insert(2, "E0 CHECK install-port-driver PASS")
    i = next(i for i, line in enumerate(t["com"]) if line.startswith("SR GONE-READ"))
    t["com"][i:i] = [
        "SR BURST baud=115200 bytes=64 block=64 sent=64 got=64 sumsent=00001fe0 sumgot=00001fe0 bad=0 ms=50 ok",
        "SR BURST baud=115200 bytes=128 block=128 sent=128 got=128 sumsent=00003fc0 sumgot=00003fc0 bad=0 ms=55 ok",
        "SR STREAM baud=115200 bytes=65536 block=64 sent=65536 got=65536 "
        "sumsent=007f8000 sumgot=007f8000 bad=0 ms=1500 bps=43690 ok",
        "SR STREAM baud=4294967295 bytes=524288 block=64 sent=524288 got=524288 "
        "sumsent=03fc0000 sumgot=03fc0000 bad=0 ms=2000 bps=262144 ok",
    ]
    i = next(i for i, line in enumerate(t["com"]) if line.startswith("SR GONE-READ"))
    t["com"][i:i] = ["SR GONE-OPEN COM4 ok=1", "SR GONE-WAIT"]
    i = t["com"].index("SR GONE-CLOSE ok=1") + 1
    t["com"].insert(i, "SR GONE-REOPEN-WAIT")
    t["acm"] = ["userial: line %d 8N1" % rate for rate in (9600, 115200, 4294967295)]
    t["acm"] += ["userial: dtr=%d rts=%d" % p for p in ((1, 1), (1, 1), (0, 1), (0, 0), (1, 0), (1, 1))]
    t["com"] = [line.replace("GONE-REFUSED error=31", "GONE-REFUSED error=2") for line in t["com"]]
    t["trace"] = ""
    t["echo"] = "echoed 598208 bytes in all\n"
    t["tree"]["tree-ser"] = t["tree"]["tree-ser"].replace(sc.SER_IDS, sc.ACM_IDS)
    t["tree"]["tree-ser"] += "7 | status=0180600A | problem=0 | RDCUSER\\PORT\\ACM | USB Serial Port (COM4)\n"
    return t


def uas2rm():
    """A full U2 reading on XP and EHCI: the uas case's two units, then the removal."""
    t = uas("xp", "ehci", 2)
    t["com"] = t["com"] + ["E0 NOTE inflight drive G: of 2 unit(s)", "E0 CHECK uas-gone PASS"]
    t["host"] = {"cut": {"pulled": True, "device": "stdev"}, "silent": None}
    t["tree"] = dict(t["tree"], **{"tree-gone": "0 | status=0180200A | problem=0 | ROOT\\x | x\n"})
    t["logs"] = {"sc-rdcuas": "SERVICE_NAME: rdcuas\n        TYPE               : 1  KERNEL_DRIVER\n"
                              "        STATE              : 1  STOPPED\n"}
    return t


PT_OK = "\n".join([
    "PT open S: ok",
    "PT scsi-inquiry-buffered ioctl=1 err=0 scsi=00 type=00 vendor=QEMU.... product=QEMU.HARDDISK...",
    "PT scsi-inquiry-direct ioctl=1 err=0 scsi=00 type=00 vendor=QEMU.... product=QEMU.HARDDISK...",
    "PT ata-identify ioctl=1 err=0 error=04 status=51 count=00 returned=40",
    "PT ata-identify-direct ioctl=1 err=0 error=04 status=51 count=00 returned=40",
    "PT smart-status ioctl=1 err=0 error=04 status=51 count=00 returned=40",
    "PT smart-version ioctl=0 err=50 drive=2 returned=0"]) + "\n"


def uasf2():
    """A full F2 reading on XP and xHCI: the uas case's, then the third phase's."""
    t = uas("xp", "xhci")
    t["com"] = t["com"] + ["E0 CHECK f2-set PASS", "E0 EXIT pt 0"]
    t["debugcon"] += "rdcuasfd: setting RdcUsbUasNoAtaPassThrough 0\nrdcuasfd: setting RdcUsbUasNoAtaPassThrough 1\n"
    t["logs"] = {"pt": PT_OK, "reg-device-parameters3": "    RdcUsbUasNoAtaPassThrough    REG_DWORD    0x1\n"}
    t["traces"] = [t["trace"], "1@9.0:scsi_req_parsed target 0 lun 0 tag 0x1 command 0x12 dir 1 length 96\n"
                   "1@9.1:scsi_req_parsed target 0 lun 0 tag 0x2 command 0x28 dir 1 length 4096"]
    return t


UAS_TREE_OK = "6 | status=0180600A | problem=0 | USB\\VID_46F4&PID_0003\\27842-0000:00:03.0-1 | USB Attached SCSI HBA"
# The first XP reading's row: problem 1, not started.
UAS_TREE_1 = "6 | status=01806400 | problem=1 | USB\\VID_46F4&PID_0003\\27842-0000:00:03.0-1 | USB Attached SCSI HBA"
UAS_UNIT_OK = ("7 | status=0180200A | problem=0 | RDCUUAS\\DISK&VEN_QEMU&PROD_QEMU_HARDDISK&REV_2.5+\\%d | "
               "QEMU QEMU HARDDISK UAS Device")
# The firmware's part of a trace of usb-uas present from power-on, as the first XP reading traced it: its
# commands with the firmware's tag, a CHECK CONDITION among them, then the system's reset of the device.
UAS_FIRMWARE = ["0@0.1:usb_set_config dev 1, config 1, ret 0",
                "0@0.2:usb_uas_command dev 1, tag 0xadde, lun 0, lun64 0x00000000-0x00000000",
                "0@0.3:usb_uas_read_ready dev 1, tag 0xadde",
                "0@0.4:usb_uas_scsi_complete dev 1, tag 0xadde, status 0x0, residue 0",
                "0@0.5:usb_uas_command dev 1, tag 0xadde, lun 0, lun64 0x00000000-0x00000000",
                "0@0.6:usb_uas_scsi_complete dev 1, tag 0xadde, status 0x2, residue 0",
                "0@0.7:usb_uas_sense dev 1, tag 0xadde, status 0x2",
                "0@0.8:usb_uas_command dev 1, tag 0xadde, lun 0, lun64 0x00000000-0x00000000",
                "0@0.9:usb_uas_write_ready dev 1, tag 0xadde",
                "0@0.95:usb_uas_scsi_complete dev 1, tag 0xadde, status 0x0, residue 0",
                "0@1.0:usb_uas_reset dev 1"]


def nt(system, case):
    log = ["host: mapped rdcumsc.sys at 80a00000", "rdcumswd: platform facts 00000400, upper side nt",
           "rdcumsnp: SCSI port 1 created, 4 slot(s)", MSC_LINE % 1,
           "msc 0 lun 0: slot 0, type 0, 'QEMU     QEMU HARDDISK   '", "host: node 3 rdcumsc start device -> 0"]
    com = ["ST BEGIN", "ST DRIVE D ok", "ST READ ok", "ST WRITE ok"]
    if case == "msc-boot":
        log = ["host: rdcuxhci.sys from the boot provider (664733 bytes)",
               "host: rdcumsc.sys from the boot provider (80032 bytes)"] + log
    if case == "msc-stick" and system == "nt351":
        log += [r"rdcumsnp: Harddisk0 Partition0 skipped, owner \Driver\Atdisk",
                "rdcumsnp: no SCSI class disk to rescan",
                "rdcumsnp: disk class Scsidisk load status c000010e",
                "rdcumsnp: disk class image already loaded without a SCSI class disk",
                "rdcumsnp: disk class alias key create status 00000000",
                "rdcumsnp: disk class alias Type status 00000000",
                "rdcumsnp: disk class alias Start status 00000000",
                "rdcumsnp: disk class alias ErrorControl status 00000000",
                "rdcumsnp: disk class alias ImagePath status 00000000",
                "rdcumsnp: disk class alias link create status 00000000",
                "rdcumsnp: disk class alias Scsidisk result 00000000",
                "rdcumsnp: disk class alias retained for this boot",
                "rdcumsnp: Harddisk1 Partition0 appeared after disk class load",
                "rdcumsnp: SCSI class disk found after disk class load",
                "rdcumsnp: disk rescan issued for SCSI port 1, status c000000e",
                "rdcumsnp: DOS letter E: assigned to Harddisk1 Partition1"]
        com[1] = "ST DRIVE E ok"
    if case == "msc-stick" and system == "nt40":
        log.append("rdcumsnp: disk rescan issued for SCSI port 1, status 00000000")
    if case == "msc-stick" and system in ("nt31", "nt35"):
        log += ["rdcumsnp: Harddisk1 Partition0 appeared after disk class load",
                "rdcumsnp: Harddisk1 is SCSI port 1 target 0"]
    if case.startswith("msc-cd"):
        log[4] = "msc 0 lun 0: slot 4, type 5, 'QEMU     QEMU CD-ROM     '"
        com = com[:3]
        service = "Cdrom" if system == "nt40" else "Scsicdrm"
        n = 0
        if case == "msc-cd-nocd":
            log += ["rdcumsnp: CD class %s load status 00000000" % service]
        else:
            n = 0 if case == "msc-cd-ide-only" else 1
            log += ["rdcumsnp: CD class %s load status c000010e" % service,
                    "rdcumsnp: CD class alias %s result 00000000" % service]
        if not n:
            log += ["rdcumsnp: CD file system load status 00000000"]
        log += ["rdcumsnp: CdRom%d serves slot 4 (SCSI port 1 target 4)" % n,
                "rdcumsnp: DOS letter D: assigned to CdRom%d" % n]
        if n:
            com += ["ST ATAPI E ok", "RDC class rig CD"]
        if case.startswith("msc-cd-autorun"):
            log.append("rdcumsnp: CD class alias Autorun status 00000000")
            host = "x TEST UNIT READY at POLL-BEGIN: 7\nx TEST UNIT READY at POLL-END: %d\n" % (
                16 if case.endswith("1") else 7)
            return {"debugcon": "\n".join(log) + "\n", "com": com + ["ST END"], "rc": 0, "host-log": host}
    if case == "msc-replug":
        log += ["slot 0: device removed", "msc 0 lun 0: slot 0, type 0, 'QEMU     QEMU HARDDISK   '",
                "slot 0: medium changed, 1 mounted volume(s) marked for verification"]
        com += ["ST PULL-WAIT", "ST PLUG-WAIT", "ST DRIVE2 D ok", "ST REREAD ok"]
    com.append("ST END")
    return {"debugcon": "\n".join(log) + "\n", "com": com, "rc": 0}


def w95(system, probe=True):
    log = ["WINWDM: stage 2 started", "rdcumswd: platform facts 00000095, upper side ios",
           "WINWDM PnP: USB\\VID_46F4&PID_0001\\RDCSTOR0001: START_DEVICE 00000000"]
    if probe:
        log += ["msprobe: side image=ff04e0d2 hold=c14c66b8 host=2",
                "msprobe: pdr-register a=00000001 b=c003c270",
                "msprobe: pdr-init-route a=00000002 b=00000002",
                "msprobe: pdr-side a=ff04fc50 b=00000002",
                "msprobe: isp create-ddb result=0 ptr=c1700000 devnode=c1882c60",
                "msprobe: aer-answer func=0 result=0 ddb=c1700000",
                "msprobe: isp insert-calldown result=0 dcb=c1600000 ddb=c1700000 lgn=13",
                "msprobe: ctx req irql=0 if=1 sysvm=1", "msprobe: ctx dpc irql=2 if=1 sysvm=1",
                "msprobe: ctx done irql=0 if=1 sysvm=1", "msprobe: ctx done irql=2 if=1 sysvm=1",
                "msprobe: aer func=4 ddb=c1700000 lgn=13",
                "msprobe: aer-dcb dcb=c1600000 ours=1 flags=00000001 unit=0"]
    com = ["ST BEGIN", "ST DRIVE E ok", "ST DIR ok", "ST READ ok", "ST WRITE ok", "ST PULL-WAIT", "ST GONE ok",
           "ST PLUG-WAIT", "ST DRIVE2 E ok", "ST END"]
    return {"debugcon": "\n".join(log) + "\n", "com": com, "rc": 0,
            "host": {"readback": {"equal": True, "bytes": 65536}, "cut": {"pulled": True}}}


def sj(kind, controller):
    log = ["rdcumswd: UAS path bound", "rdcumswd: platform facts 00000095, upper side " + ("nt" if kind == "nt" else "ios")]
    log += (["host: node 2 rdcumsc start device -> 0", "msc 0 lun 0: slot 0, type 0, 'StoreJet Transcend'"] if kind == "nt" else
            ["WINWDM PnP: USB\\VID_174C&PID_5106\\RDCSTOR0001: START_DEVICE 00000000"])
    trace = ["usb_set_interface dev 1, interface 0, altsetting 1, ret 0",
             "usb_uas_command dev 1, tag 0x1, lun 0, lun64 0x00000000-0x00000000",
             "usb_uas_sense dev 1, tag 0x1, status 0x0"]
    trace += (["usb_xhci_xfer_start 0x100: slotid 1, epid 7, streamid 2"] if controller == "xhci" else
              ["usb_uas_read_ready dev 1, tag 0x1", "usb_uas_write_ready dev 1, tag 0x2"])
    return {"debugcon": "\n".join(log) + "\n", "trace": "\n".join(trace) + "\n",
            "com": ["ST DRIVE D ok", "ST READ ok", "ST WRITE ok", "ST END"], "rc": 0,
            "host": {"readback": {"equal": True}}}


def run(sc, say):
    """The test; returns the failures as a list of strings."""
    fails = []
    counts = [0]

    def expect(cond, what):
        counts[0] += 1
        if not cond:
            fails.append(what)
            say("FAIL " + what)

    def verdicts(checks):
        return {(c["job"], c["check"]): c["verdict"] for c in checks}

    def failed(checks):
        return [k for k, v in verdicts(checks).items() if v == "fail"]

    for kind in ("nt", "w95"):
        for controller in ("xhci", "ehci"):
            t = sj(kind, controller)
            fn = lambda t: sc.sj_checks(kind, controller, t)
            expect(not failed(fn(t)), "StoreJet %s %s complete reading" % (kind, controller))
            for key in ("debugcon", "trace", "com"):
                lines = t[key] if key == "com" else t[key].splitlines()
                for i, line in enumerate(lines):
                    rest = lines[:i] + lines[i + 1:]
                    changed = dict(t, **{key: rest if key == "com" else "\n".join(rest) + "\n"})
                    expect(failed(fn(changed)), "StoreJet missing " + line)
            for key, old, new in (("debugcon", "UAS path bound", "UAS path failed"),
                                  ("trace", "altsetting 1, ret 0", "altsetting 0, ret 0"),
                                  ("trace", "altsetting 1, ret 0", "altsetting 1, ret -1"),
                                  ("trace", "status 0x0", "status 0x2")):
                expect(failed(fn(dict(t, **{key: t[key].replace(old, new)}))), "StoreJet wrong " + old)
            expect(failed(fn(dict(t, debugcon=t["debugcon"] + MSC_LINE % 1 + "\n"))), "StoreJet BOT attach")
            expect(failed(fn(dict(t, trace=t["trace"] + "usb_msd_cmd_submit lun 0\n"))), "StoreJet BOT trace")
            early = "usb_msd_cmd_submit lun 0, tag 0x3e7\n"
            expect(not failed(fn(dict(t, trace=early + t["trace"]))), "StoreJet firmware BOT ignored")
            expect(failed(fn(dict(t, trace=early + t["trace"] + early))), "StoreJet late BOT rejected")
            fallback = dict(t, trace=early)
            expect(verdicts(fn(fallback))[("5.7-R", "no-bulk-only")] == "pass", "StoreJet OS log boundary excludes firmware trace")
            twice = t["trace"] + early + t["trace"]
            expect(verdicts(fn(dict(t, trace=twice)))[("5.7-R", "no-bulk-only")] == "fail", "StoreJet uses first switch")
            expect(not failed(fn(dict(t, debugcon=MSC_LINE % 1 + "\n" + t["debugcon"]))), "StoreJet pre-driver log excluded")
            no_boundary = dict(t, debugcon="", trace=early)
            expect(verdicts(fn(no_boundary))[("5.7-R", "no-bulk-only")] == "fail", "StoreJet no boundary is not evidence")
            expect(failed(fn(dict(t, rc=2))), "StoreJet failed run")
            expect(failed(fn(dict(t, com=["ST DRIVE D ok", "ST READ ok", "ST WRITE fail", "ST END"]))), "StoreJet write compare")
            expect(failed(fn(dict(t, com=["ST DRIVE none", "ST READ ok", "ST WRITE ok", "ST END"]))), "StoreJet no letter")
            if controller == "xhci":
                expect(failed(fn(dict(t, trace=t["trace"].replace("streamid 2", "streamid 0")))), "StoreJet zero stream")
            else:
                expect(failed(fn(dict(t, trace=t["trace"] + "usb_xhci_xfer_start 0x1: slotid 1, epid 7, streamid 2\n"))), "StoreJet stream on HS")
            if kind == "w95":
                for value in (False, None):
                    expect(failed(fn(dict(t, host={"readback": {"equal": value}}))), "StoreJet host readback")

    readings = []
    for system in ("98se", "me", "2000", "xp"):
        for case in ("msc", "msc2"):
            readings.append(("wdm %s %s" % (system, case),
                             (lambda s=system, c=case: lambda t: sc.wdm_msc_checks(s, "uhci", c, t))(),
                             wdm_msc(system, case)))
    for system, ctl in (("xp", "xhci"), ("xp", "ehci"), ("98se", "ehci"), ("2000", "xhci"), ("2000", "ehci"),
                        ("xp64", "xhci"), ("xp64", "ehci"), ("vista", "xhci"), ("vista", "ehci"), ("7", "xhci"),
                        ("7", "ehci")):
        for luns in (1, 2):
            readings.append(("uas %s %s %d" % (system, ctl, luns),
                             (lambda s=system, c=ctl, n=luns: lambda t: sc.uas_checks(s, c, n, t))(),
                             uas(system, ctl, luns)))
    for system, ctl in (("98fe", "uhci"), ("98se", "ohci"), ("me", "uhci"), ("2000", "ehci"), ("xp", "ehci"),
                        ("2000", "xhci"), ("xp", "xhci")):
        readings.append(("ser %s %s" % (system, ctl),
                         (lambda s=system, c=ctl: lambda t: sc.ser_checks(s, c, t))(), ser(system, ctl)))
    for system in ("nt40", "nt351"):
        for case in ("msc-stick", "msc-replug", "msc-pass", "msc-boot", "msc-cd", "msc-cd-nocd", "msc-cd-ide-only"):
            readings.append(("nt %s %s" % (system, case),
                             (lambda s=system, c=case: lambda t: sc.nt_msc_checks(s, c, t))(), nt(system, case)))
    for system in ("nt31", "nt35"):
        readings.append(("nt %s msc-stick" % system,
                         (lambda s=system: lambda t: sc.nt_msc_checks(s, "msc-stick", t))(), nt(system, "msc-stick")))
        bare = nt(system, "msc-stick")
        bare["debugcon"] = "\n".join(l for l in bare["debugcon"].splitlines() if "appeared after" not in l) + "\n"
        expect(("N1", "late-disk-class") in failed(sc.nt_msc_checks(system, "msc-stick", bare)),
               "nt %s msc-stick: a letter without the late Scsidisk discovery passed" % system)
        lines = nt(system, "msc-stick")["debugcon"].splitlines()
        early = [l for l in lines if "appeared after" in l] + [l for l in lines if "appeared after" not in l]
        expect(("N1", "late-disk-class") in failed(sc.nt_msc_checks(system, "msc-stick",
                                                                    dict(bare, debugcon="\n".join(early) + "\n"))),
               "nt %s msc-stick: a discovery before the slot was ready passed" % system)
        for old, new, what in (("Harddisk1 is SCSI", "Harddisk2 is SCSI", "another disk's address"),
                               ("port 1 target 0", "port 0 target 0", "another port's address"),
                               ("port 1 target 0", "port 1 target 1", "another slot's address")):
            t = nt(system, "msc-stick")
            t["debugcon"] = t["debugcon"].replace(old, new)
            expect(("N1", "late-disk-class") in failed(sc.nt_msc_checks(system, "msc-stick", t)),
                   "nt %s msc-stick: %s passed" % (system, what))
        readings.append(("nt %s msc-cd-nocd" % system, (lambda s=system: lambda t: sc.nt_msc_checks(
            s, "msc-cd-nocd", t))(), nt(system, "msc-cd-nocd")))
    for case in ("msc-cd", "msc-cd-nocd", "msc-cd-ide-only"):
        t = nt("nt40", case)
        disk_slot = dict(t, debugcon=t["debugcon"].replace("type 5, 'QEMU     QEMU CD-ROM     '",
                                                           "type 0, 'QEMU     QEMU HARDDISK   '"))
        expect(("N1", "slot") in failed(sc.nt_msc_checks("nt40", case, disk_slot)),
               "nt %s: a disk slot passed as the optical drive" % case)
        expect(verdicts(sc.nt_msc_checks("nt40", case, t))[("N1", "write-read-back")] == "not_read",
               "nt %s: the read-only medium's write is not read" % case)
        expect(("N1", "drive") in failed(sc.nt_msc_checks("nt40", case, dict(t, com=["ST BEGIN", "ST DRIVE none"]))),
               "nt %s: no letter passed" % case)
        expect(("N1", "drive") in failed(sc.nt_msc_checks("nt40", case, dict(t, com=["ST BEGIN", "ST DRIVE C fail",
                                                                                    "ST READ ok"]))),
               "nt %s: a drive line without ok passed" % case)
        for old, new, check in (
                ("class Cdrom load", "class Scsicdrm load", "cd-class"),
                ("load status c000010e", "load status c0000034", "cd-class") if case != "msc-cd-nocd" else
                ("load status 00000000", "load status c0000034", "cd-class"),
                ("SCSI port 1 target 4", "SCSI port 0 target 4", "cd-device"),
                ("serves slot 4 (SCSI port 1 target 4)", "serves slot 5 (SCSI port 1 target 5)", "cd-device"),
                ("DOS letter D: assigned to CdRom", "DOS letter F: assigned to CdRom", "cd-letter"),
                ("assigned to CdRom", "assigned to CdRom2", "cd-letter")):
            wrong = dict(t, debugcon=t["debugcon"].replace(old, new))
            expect(("N1", check) in failed(sc.nt_msc_checks("nt40", case, wrong)),
                   "nt %s: %r read as %r passed %s" % (case, old, new, check))
        lines = t["debugcon"].splitlines()
        served = [l for l in lines if "serves slot" in l]
        early = dict(t, debugcon="\n".join(served + [l for l in lines if l not in served]) + "\n")
        expect(("N1", "cd-device") in failed(sc.nt_msc_checks("nt40", case, early)),
               "nt %s: a CD device before the load passed" % case)
        away = dict(t, debugcon="slot 4: device removed\n" + t["debugcon"])
        expect(("N1", "slot") in failed(sc.nt_msc_checks("nt40", case, away)),
               "nt %s: an optical slot read only after a removal passed" % case)
        line = "rdcumsnp: CD file system load status 00000000\n"
        other = t["debugcon"] + line if case == "msc-cd" else t["debugcon"].replace(line, "")
        expect(("N1", "cd-file-system") in failed(sc.nt_msc_checks("nt40", case, dict(t, debugcon=other))),
               "nt %s: the CD file system's load read wrongly passed" % case)
        other = t["debugcon"].replace(line, "") + "rdcumsnp: CD file system not loaded (c0000034)\n"
        expect(("N1", "cd-file-system") in failed(sc.nt_msc_checks("nt40", case, dict(t, debugcon=other))),
               "nt %s: a failed load of the CD file system passed" % case)
        twice = dict(t, debugcon=t["debugcon"] + "rdcumsnp: DOS letter G: assigned to CdRom0\n")
        expect(("N1", "cd-letter") in failed(sc.nt_msc_checks("nt40", case, twice)),
               "nt %s: a second CD letter passed" % case)
    t = nt("nt40", "msc-cd")
    for log, com, check, what in (
            (t["debugcon"].replace("CdRom1", "CdRom0"), t["com"], "cd-device", "CdRom0 beside an ATAPI drive"),
            (t["debugcon"].replace("load status c000010e", "load status 00000000"), t["com"], "cd-class",
             "a class that had no drive at boot"),
            (t["debugcon"], [l.replace("ATAPI E", "ATAPI D") for l in t["com"]], "atapi-cd-read", "one letter for both"),
            (t["debugcon"], [l for l in t["com"] if l != "RDC class rig CD"], "atapi-cd-read", "an unread ATAPI medium")):
        expect(("N1", check) in failed(sc.nt_msc_checks("nt40", "msc-cd", dict(t, debugcon=log, com=com))),
               "nt msc-cd: %s passed" % what)
    for case, wrong in (("msc-cd-autorun0", "msc-cd-autorun1"), ("msc-cd-autorun1", "msc-cd-autorun0")):
        t = nt("nt40", case)
        readings.append(("nt nt40 %s" % case, (lambda c=case: lambda t: sc.nt_msc_checks("nt40", c, t))(), t))
        for other in (nt("nt40", wrong)["host-log"], ""):
            expect(("N1", "cd-autorun-polls") in failed(sc.nt_msc_checks("nt40", case, dict(t, **{"host-log": other}))),
                   "nt %s: polls that do not follow the value passed" % case)
    expect(sc.unit_ready_count("scsi_req_parsed target 0 lun 0 tag 1 command 0 dir 0 length 0\n"
                               "scsi_req_parsed target 0 lun 0 tag 2 command 40 dir 1 length 2048\n") == 1,
           "TEST UNIT READY alone is counted")
    expect(("N1", "slot") in failed(sc.nt_msc_checks("nt40", "msc-stick", dict(t, com=nt("nt40", "msc-stick")["com"]))),
           "nt msc-stick: an optical slot passed as the stick")
    for system in ("nt31", "nt35", "nt351", "nt40"):
        for ctl in ("xhci", "ehci", "uhci", "ohci"):
            t = nt(system, "msc-boot")
            if ctl != "xhci":
                t["debugcon"] = t["debugcon"].replace("rdcuxhci.sys", "rdcuehci.sys")
            readings.append(("nt boot %s %s" % (system, ctl),
                             (lambda s=system, c=ctl: lambda t: sc.nt_msc_checks(s, "msc-boot", t, c))(), t))
            wrong = dict(t, debugcon=t["debugcon"].replace(
                "rdcuxhci.sys" if ctl == "xhci" else "rdcuehci.sys",
                "rdcuehci.sys" if ctl == "xhci" else "rdcuxhci.sys"))
            expect(bool(failed(sc.nt_msc_checks(system, "msc-boot", wrong, ctl))),
                   "nt boot %s %s: wrong controller provider accepted" % (system, ctl))
    for system in ("95rtm", "95osr2"):
        for probe in (True, False):
            readings.append(("w95 %s probe %s" % (system, probe),
                             (lambda s=system: lambda t: sc.w95_msc_checks(s, t))(), w95(system, probe)))

    for system in ("98se", "me"):
        for ctl in ("uhci", "ohci", "ehci"):
            readings.append(("rtsx %s %s" % (system, ctl),
                             (lambda s=system, c=ctl: lambda t: sc.rtsx_checks(s, c, t))(), rtsx()))

    for name, fn, t in readings:
        checks = fn(t)
        bad = failed(checks)
        expect(not bad, "%s: the full reading fails %s" % (name, bad))
        expect(sc.verdict(checks, True) == 0, "%s: exit not 0" % name)
        expect(sc.verdict(checks, False) == 2, "%s: a reading not at its end is not exit 2" % name)
        base = verdicts(checks)
        # each line taken away: some check that passed must no longer pass
        for key in ("debugcon", "trace"):
            if key not in t:
                continue
            lines = [l for l in t[key].splitlines() if l]
            for i, l in enumerate(lines):
                if l.startswith(("WINWDM: stage", "msprobe: isp broadcast-config begin", "rdcuasfd: platform")):
                    continue        # read by no check: informative only
                if "usb_msd_cmd_submit" in l:
                    continue        # a fact (the largest command), not a check
                if name.endswith("msc2") and "usb_set_config" in l:
                    continue        # G1-G9 are read on the msc case alone
                if name == "nt nt351 msc-stick" and l.startswith((
                        "rdcumsnp: Harddisk0 Partition0 skipped", "rdcumsnp: no SCSI class disk",
                        "rdcumsnp: disk class ", "rdcumsnp: SCSI class disk found",
                        "rdcumsnp: DOS letter ")):
                    continue        # context for the class load, not discovery evidence
                t2 = dict(t, **{key: "\n".join(lines[:i] + lines[i + 1:]) + "\n"})
                after = verdicts(fn(t2))
                changed = [k for k, v in base.items() if v == "pass" and after.get(k) != "pass"]
                expect(changed, "%s: %s line %r taken away changed no check" % (name, key, l))
        for i, l in enumerate(t["com"]):
            if l in ("E0 EXIT install 0", "ST BEGIN", "ST PULL-WAIT", "ST PLUG-WAIT", "ST END"):
                continue
            if name.startswith(("wdm 2000", "wdm xp")) and l.startswith("E0 CHECK st"):
                continue        # under NT 5 the storage image gives no letter: the drive is not read
            t2 = dict(t, com=t["com"][:i] + t["com"][i + 1:])
            after = verdicts(fn(t2))
            changed = [k for k, v in base.items() if v == "pass" and after.get(k) != "pass"]
            expect(changed, "%s: COM1 line %r taken away changed no check" % (name, l))
        # COM1's PASS lines turned to FAIL, ok to fail: a check fails
        flipped = [l.replace(" PASS", " FAIL").replace(" ok", " fail") for l in t["com"]]
        expect(failed(fn(dict(t, com=flipped))), "%s: failing guest lines failed no check" % name)

    # The reader checks: every host fact, interval line and tree row is required.
    for name in ("install-pdr", "install-cinf"):
        for system in ("98se", "me"):
            for replacement in (None, "E0 CHECK %s FAIL" % name):
                t = rtsx()
                t["com"] = [replacement if l == "E0 CHECK %s PASS" % name else l
                            for l in t["com"] if replacement is not None or l != "E0 CHECK %s PASS" % name]
                expect(("R1", name) in failed(sc.rtsx_checks(system, "uhci", t)),
                       "rtsx missing or failed " + name + " on " + system)
    t = rtsx()
    fn = lambda t: sc.rtsx_checks("98se", "uhci", t)
    for field in ("removed", "inserted", "empty_log", "after_log", "readback"):
        for value in (None, False, ""):
            card = dict(t["host"]["card"], **{field: value})
            if field in ("empty_log", "after_log") and value is not None:
                card[field] = str(value)
            elif field in ("empty_log", "after_log"):
                card[field] = ""
            if field == "readback":
                card[field] = {}
            expect(failed(fn(dict(t, host=dict(t["host"], card=card)))), "rtsx missing/false " + field)
    for name in ("RAND1.BIN", "RAND2.BIN"):
        back = dict(t["host"]["card"]["readback"], **{name: {"equal": False}})
        card = dict(t["host"]["card"], readback=back)
        expect(("R1", "host-" + name) in failed(fn(dict(t, host=dict(t["host"], card=card)))),
               "rtsx unequal host file " + name)
    for phase in ("st1", "gone", "st2"):
        for row in ("", TREE_10.replace("46F4&PID_0001", "0BDA&PID_0129"), TREE_OK):
            tree = dict(t["tree"], **{"tree-" + phase: row})
            expect(("R1", "reader-" + phase) in failed(fn(dict(t, tree=tree))), "rtsx invalid tree " + phase)
    for line, check in (("rdcumswd: no storage core was bound, status -1", "no-bind-failure"),
                        ("BUGCHECK 0e", "no-fault"), ("Fatal exception 0E", "no-fault"),
                        ("blue screen", "no-fault")):
        expect(("R1", check) in failed(fn(dict(t, debugcon=t["debugcon"] + line + "\n"))),
               "rtsx contrary line " + line)
    expect(("R1", "reader-bound") in failed(fn(dict(t, debugcon=t["debugcon"].replace("0129", "0139")))),
           "rtsx wrong reader id")
    expect(("R1", "image-loaded") in failed(fn(dict(t, debugcon=""))), "rtsx missing image log")
    expect(("R1", "no-fault") in failed(fn(dict(t, ended=False))), "rtsx no END")
    expect(("R1", "no-fault") in failed(fn(dict(t, host=dict(t["host"], silent={"seconds": 1300})))),
           "rtsx silent guest")
    swapped = list(t["com"])
    a, b = swapped.index("E0 WANT cut card"), swapped.index("E0 WANT plug card")
    swapped[a], swapped[b] = swapped[b], swapped[a]
    expect(("R1", "card-order") in failed(fn(dict(t, com=swapped))), "rtsx reversed card actions")
    # Initial card lines cannot satisfy the observations from the live intervals.
    for field in ("empty_log", "after_log"):
        card = dict(t["host"]["card"], **{field: ""})
        t2 = dict(t, host=dict(t["host"], card=card),
                  debugcon=t["debugcon"] + t["host"]["card"][field])
        expect(failed(fn(t2)), "rtsx boot line substituted for " + field)
    ios = dict(t, debugcon=t["debugcon"] + "rdcumsis: the I/O Supervisor refused the registration\n")
    expect(not failed(fn(ios)), "rtsx informative IOS line changed the verdict")
    expect(verdicts(fn(t))[("R1", "unit-log")] == "not_read", "rtsx invented unit notice under ios")

    # contrary lines
    t = wdm_msc("98se")
    t2 = dict(t, debugcon=t["debugcon"] + "rdcumswd: the ios side did not begin, status c0000001\n")
    expect(("S3", "side-began") in failed(sc.wdm_msc_checks("98se", "ohci", "msc", t2)), "a side that did not begin")
    t2 = dict(t, debugcon=t["debugcon"].replace("upper side ios", "upper side log"))
    expect(("S3", "side-ios") in failed(sc.wdm_msc_checks("98se", "ohci", "msc", t2)), "the log side on 98 SE")
    t2 = dict(t, debugcon=t["debugcon"] + "rdcumsis: unit 0 not served\n")
    expect(("S3", "unit-served") in failed(sc.wdm_msc_checks("98se", "ohci", "msc", t2)), "a unit not served")
    t2 = dict(t, tree={"tree-st1": TREE_10, "tree-gone": "", "tree-st2": TREE_OK})
    expect(("S3", "device-started") in failed(sc.wdm_msc_checks("98se", "ohci", "msc", t2)), "code 10 passed")
    t2 = dict(t, tree={"tree-st1": TREE_OK, "tree-gone": TREE_OK, "tree-st2": TREE_OK})
    expect(("S3", "device-gone") in failed(sc.wdm_msc_checks("98se", "ohci", "msc", t2)), "a device not gone")
    t2 = dict(t, host={"cut": {"pulled": False}, "silent": None})
    expect(("S3", "pulled") in failed(sc.wdm_msc_checks("98se", "ohci", "msc", t2)), "a stick not pulled")
    t2 = dict(t, host={"cut": {"pulled": True}, "silent": {"seconds": 1300}})
    expect(("S1", "no-fault") in failed(sc.wdm_msc_checks("98se", "ohci", "msc", t2)) or
           ("S3", "no-fault") in failed(sc.wdm_msc_checks("98se", "ohci", "msc", t2)), "a silent guest passed")
    t2 = dict(t, debugcon="")
    f2 = failed(sc.wdm_msc_checks("98se", "ohci", "msc", t2))
    expect(("S3", "image-log") in f2 and ("S3", "image-bound") in f2, "no log at all passed")
    t2 = dict(t, debugcon=t["debugcon"].replace("protocol 50, 1 LUN", "protocol 50, 2 LUN"))
    expect(("S3", "msc-start") in failed(sc.wdm_msc_checks("98se", "ohci", "msc", t2)), "two LUNs for one")
    t2 = dict(t, trace=t["trace"].replace("config 1, ret 0", "config 1, ret -1"))
    expect(("G2", "select-config-64k") in failed(sc.wdm_msc_checks("98se", "ohci", "msc", t2)), "a failed selection")
    t2 = dict(t, trace=t["trace"].replace("usb_msd_maxlun 0", "usb_msd_maxlun 1"))
    expect(("G5", "class-request-answered") in failed(sc.wdm_msc_checks("98se", "ohci", "msc", t2)),
           "GET MAX LUN against the LUN count")
    v = verdicts(sc.wdm_msc_checks("98se", "ohci", "msc", t))
    expect(v[("G4", "reset-pipe-clears-halt")] == "not_read" and v[("G9", "port-reset")] == "not_read",
           "G4 or G9 read with no halt or reset in the reading")
    t2 = dict(t, debugcon=t["debugcon"] + "msc 46f4:0001 interface 0: reset recovery\n",
              trace=t["trace"] + "1@3:usb_uhci_packet_complete_stall token 0x1\n")
    t2 = dict(t2, trace=t2["trace"] + "1@4:usb_ehci_port_reset reset port #1 - 1\n"
              "1@5:usb_ehci_port_reset reset port #1 - 1\n")
    v2 = verdicts(sc.wdm_msc_checks("98se", "ohci", "msc", t2))
    expect(v2[("G4", "reset-pipe-clears-halt")] == "not_read" and v2[("G9", "port-reset")] == "not_read",
           "G4 or G9 passed on counts with no order or requester read")
    t2 = dict(t, tree=dict(t["tree"], **{"tree-gone": ""}))
    expect(("S3", "device-gone") in failed(sc.wdm_msc_checks("98se", "ohci", "msc", t2)),
           "no tree after the pull passed device-gone")
    tx = wdm_msc("xp")
    vx = verdicts(sc.wdm_msc_checks("xp", "ehci", "msc", tx))
    expect(vx[("S1", "drive")] == "not_read", "a letter asked of the NT side on XP")
    t2 = dict(tx, debugcon=tx["debugcon"].replace("upper side nt", "upper side ios"))
    expect(("S1", "side-nt") in failed(sc.wdm_msc_checks("xp", "ehci", "msc", t2)), "the ios side on XP")
    # UAS
    t = uas("xp", "xhci")
    t2 = dict(t, trace=t["trace"].replace("streamid 1", "streamid 0"))
    expect(("U1", "streams") in failed(sc.uas_checks("xp", "xhci", 1, t2)), "no stream on xHCI passed U1")
    t = uas("xp", "ehci")
    t2 = dict(t, trace=t["trace"] + "1@9:usb_xhci_ep_kick slotid 1, epid 4, streamid 2\n")
    expect(("U3", "streamless") in failed(sc.uas_checks("xp", "ehci", 1, t2)), "streams on EHCI passed U3")
    t2 = dict(t, debugcon=t["debugcon"].replace("bound, 1 units", "bound, 2 units"))
    expect(("U3", "units") in failed(sc.uas_checks("xp", "ehci", 1, t2)), "two units for one LUN")
    t2 = dict(t, debugcon="")
    expect(verdicts(sc.uas_checks("xp", "ehci", 1, t2))[("U3", "engine-bound")] == "not_read",
           "no log (an image without the 0xE9 copy) read as a failure of the binding")
    t2 = dict(t, trace=t["trace"] + "1@9:usb_uas_sense dev 1, tag 0x9, status 0x2\n")
    expect(("U2", "check-condition") in failed(sc.uas_checks("xp", "ehci", 1, t2)),
           "a CHECK CONDITION with no command after it passed U2")
    t3 = dict(t2, trace=t2["trace"] + "1@9.5:usb_uas_command dev 1, tag 0xa, lun 0, lun64 0x0-0x0\n")
    expect(verdicts(sc.uas_checks("xp", "ehci", 1, t3))[("U2", "check-condition")] == "pass",
           "a CHECK CONDITION and a command after it did not pass U2")
    t2 = dict(t, trace=t["trace"] + "1@9:usb_uas_tmf_abort_task dev 1, tag 0xb, task-tag 0x9\n")
    expect(verdicts(sc.uas_checks("xp", "ehci", 1, t2))[("U4", "abort-task")] == "pass", "an ABORT TASK not read")
    expect(sc.outstanding(sc.trace_events(
        "a:usb_uas_command dev 1, tag 0x1, lun 0\nb:usb_uas_command dev 1, tag 0x2, lun 0\n"
        "c:usb_uas_scsi_complete dev 1, tag 0x1, status 0x0, residue 0\n"
        "d:usb_uas_command dev 1, tag 0x3, lun 0\n")) == 2, "the depth of outstanding commands")
    v = verdicts(sc.uas_checks("98se", "ehci", 1, uas("98se", "ehci")))
    expect(v[("U3", "drive")] == "not_read", "a letter asked of rdcuas.sys under VMM")
    expect(("U3", "units-started") not in v, "unit devices asked of rdcuas.sys under VMM")

    def big_trace(op, size):
        return ("1@9:usb_uas_command dev 1, tag 0x9, lun 0\n"
                "1@9:scsi_req_parsed target 0 lun 0 tag 9 command %s dir 1 length %d\n"
                "1@9:usb_uas_xfer_data dev 1, tag 0x9, copy %d, usb-pkt 0/%d, scsi-buf 0/%d\n"
                "1@9:usb_uas_scsi_complete dev 1, tag 0x9, status 0x0, residue 0\n"
                % (op, size, size, size, size))

    def big_rows(system, controller, reading):
        return {name: value for (job, name), value in verdicts(sc.uasbig_checks(system, controller, reading)).items()
                if job == "4.7-R"}

    def policy_notes(effective, device=0):
        return {"RdcUsbUasCommandBytes": effective, "RdcUsbUasDeviceLimit": device,
                "RdcUsbUasDeviceLimitWhy": int(bool(device)),
                "RdcUsbUasCommandSource": 5 if device else 1, "RdcUsbUasCommandStatus": 0}

    def big_logs(effective, device=0):
        return {"reg-uas-policy": "\n".join("%s REG_DWORD 0x%x" % row
                                            for row in policy_notes(effective, device).items()),
                "reg-uas-bus": "RdcUsbMaxTransferKB REG_DWORD 0x800",
                "uasbig-io": "copied and compared 4194304 bytes, unbuffered request 2097152 bytes"}

    t = uas("xp", "xhci", parsed=True)
    size = 2097152
    trace = big_trace(40, size)
    t = dict(t, logs=big_logs(size), expect_bytes=size, uas_bus_kb=2048,
             com=t["com"] + ["E0 CHECK uasbig-content PASS 4194304 bytes"], trace=t["trace"] + trace)
    all_pass = {"command-bytes": "pass", "big-command": "pass", "content": "pass"}
    expect(big_rows("xp", "xhci", t) == all_pass,
           "UAS 2 MiB Command IU, matching policy and unbuffered compare")
    for op in ("0x28", "0x2A", "0x88", "0x8A"):
        t2 = dict(t, trace=big_trace(op, size))
        expect(big_rows("7", "xhci", t2)["big-command"] == "pass", "large block command " + op)
    for altered in ("", big_trace(40, size // 2), big_trace(40, size + 512), big_trace(18, size),
                    trace.split("\n", 1)[1], trace.replace("tag 9 command", "tag 8 command"),
                    trace.replace("copy 2097152", "copy 1048576"), trace.replace("status 0x0", "status 0x2"),
                    "\n".join(trace.splitlines()[:-1]), trace + big_trace(18, size + 512),
                    trace + big_trace(40, size).splitlines()[0] + "\n"):
        expect(big_rows("xp", "xhci", dict(t, trace=altered))["big-command"] == "fail",
               "missing, mismatched or incomplete UAS big trace passed: %r" % altered)
    for name in policy_notes(size):
        modified = "\n".join(line for line in t["logs"]["reg-uas-policy"].splitlines() if name + " " not in line)
        logs = dict(t["logs"], **{"reg-uas-policy": modified})
        expect(big_rows("xp", "xhci", dict(t, logs=logs))["command-bytes"] == "fail",
               "missing UAS policy note passed: " + name)
    wrong_effective = t["logs"]["reg-uas-policy"].replace("0x200000", "0x100000")
    logs = dict(t["logs"], **{"reg-uas-policy": wrong_effective})
    expect(big_rows("xp", "xhci", dict(t, logs=logs))["command-bytes"] == "fail",
           "incorrect effective command size passed")
    for bus in ("", "RdcUsbMaxTransferKB REG_DWORD 1024"):
        logs = dict(t["logs"], **{"reg-uas-bus": bus})
        expect(big_rows("xp", "xhci", dict(t, logs=logs))["command-bytes"] == "fail",
               "missing or wrong controller policy passed")
    override = size // 2
    limited = dict(t, expect_bytes=override, uas_device_bytes=override,
                   logs=big_logs(override, override), trace=big_trace(42, override))
    expect(big_rows("xp", "xhci", limited) == all_pass, "UAS override seen below bus ceiling")
    expect(big_rows("xp", "xhci", dict(limited, trace=trace))["big-command"] == "fail",
           "command at bus ceiling passed with a smaller device policy")
    expect(big_rows("xp", "xhci", dict(limited, logs=big_logs(override)))["command-bytes"] == "fail",
           "missing device override passed")
    t2 = dict(t, uas_bus_kb=None, logs=dict(t["logs"], **{"reg-uas-policy": "\n".join(
        '"%s"="%d"' % row for row in policy_notes(size).items())}))
    expect(big_rows("2000", "xhci", t2)["command-bytes"] == "pass", "E0VAL's policy not read")
    for line in ([], ["E0 CHECK uasbig-content FAIL compare differs"]):
        expect(big_rows("xp", "xhci", dict(t, com=t["com"][:-1] + line))["content"] == "fail",
               "missing or failed UAS big compare passed")
    expect(big_rows("xp", "xhci", dict(t, logs=dict(t["logs"], **{"uasbig-io": ""})))["content"] == "fail",
           "missing unbuffered compare evidence passed")
    notes9x = {"reg-uas-policy": "\n".join('"%s"=dword:%08x' % row for row in policy_notes(65536).items())}
    ios = r"7 | status=0180600A | problem=0 | RDCUUAS\IOSDISK\0 | USB Attached SCSI disk (RDC)"
    drive = "E0 CHECK uasbig-drive PASS E:"
    content = "E0 CHECK uasbig-content PASS E: 1048576 bytes"
    for system, controller, uas_job in (("98se", "ehci", "U3"), ("me", "xhci", "U1")):
        native = uas(system, controller, parsed=True)
        t2 = dict(native, logs=notes9x, expect_bytes=65536,
                  tree={"tree-st1": UAS_TREE_OK + "\n" + ios},
                  trace=native["trace"] + big_trace("0x28", 32768) + big_trace("0x2a", 65536),
                  com=native["com"] + ["E0 CHECK install-pdr PASS", "E0 CHECK install-cinf PASS", drive, content])
        rows = sc.uasbig_checks(system, controller, t2)
        expect(not failed(rows), "%s: a started IOS disk, a matching letter and 1 MiB round trip failed" % system)
        expect(big_rows(system, controller, t2) == {"command-bytes": "pass", "big-command": "pass", "content": "pass"},
               "%s: 4.7-R must report all three passed rows" % system)
        for name, value in (("RdcUsbUasCommandSource", 5), ("RdcUsbUasCommandStatus", 0xc0000001)):
            notes = dict(policy_notes(65536), **{name: value})
            logs = {"reg-uas-policy": "\n".join('"%s"=dword:%08x' % row for row in notes.items())}
            results = big_rows(system, controller, dict(t2, logs=logs))
            expect(results["command-bytes"] == results["big-command"] == "fail",
                   "%s: wrong %s passed with the expected effective size" % (system, name))
        for node in (ios.replace("problem=0", "problem=10"), ios.replace("600A", "6002"),
                     ios.replace("IOSDISK", "IOSDISKOTHER"), ""):
            rows = sc.uasbig_checks(system, controller, dict(t2, tree={"tree-st1": UAS_TREE_OK + "\n" + node}))
            affected = {(uas_job, "units-started"), (uas_job, "drive"), ("4.7-R", "content"), ("4.7-R", "big-command")}
            why = "problem=10" if "problem=10" in node else "problem=0" if "IOSDISK\\" in node else "missing from E0CM"
            expect(affected <= set(failed(rows)) and all(why in r["why"] for r in rows
                                                   if (r["job"], r["check"]) in affected),
                   "%s: missing or unstarted IOS child did not fail the dependent rows with its status" % system)
        for check, line in (("install-pdr", "E0 CHECK install-pdr PASS"),
                            ("install-cinf", "E0 CHECK install-cinf PASS")):
            expect(("-", check) in failed(sc.uasbig_checks(system, controller,
                                                          dict(t2, com=[l for l in t2["com"] if l != line]))),
                   "%s: missing bridge file staging passed" % system)
        for line in ("", "E0 CHECK uasbig-drive FAIL no drive", "E0 CHECK uasbig-drive PASS"):
            rows = sc.uasbig_checks(system, controller,
                                    dict(t2, com=[l for l in t2["com"] if l != drive] + [line]))
            expect({(uas_job, "drive"), ("4.7-R", "content")} <= set(failed(rows)),
                   "%s: missing or failed drive letter passed" % system)
        for line in ("", "E0 CHECK uasbig-content FAIL E: copy or compare failed",
                     content.replace("E:", "F:"), content.replace("1048576", "1024")):
            expect(big_rows(system, controller, dict(t2, com=t2["com"][:-1] + [line]))["content"] == "fail",
                   "%s: missing, failed, mismatched or short round trip passed" % system)
        expect(big_rows(system, controller, dict(t2, trace=big_trace(18, 255)))["big-command"] == "fail",
               "%s: inquiry-only trace passed without a block transfer" % system)
        expect(big_rows(system, controller, dict(t2, trace=big_trace(40, 0)))["big-command"] == "fail",
               "%s: zero-length block command passed" % system)
    expect(big_rows("98se", "ehci", dict(t2, trace=big_trace("0x2a", 65537)))["big-command"] == "fail",
           "oversized command passed on 9x")
    expect(big_rows("98se", "xhci", dict(t2, trace=big_trace(18, 65537) + big_trace(40, 65536)))["big-command"] == "fail",
           "oversized non-block command passed on 9x")
    expect(big_rows("me", "xhci", dict(t2, trace=""))["big-command"] == "fail",
           "a missing trace passed on 9x")
    firmware = (big_trace(40, size).replace("tag 0x9", "tag 0xadde").replace("tag 9", "tag 44510") +
                "1@2:usb_uas_reset dev 1\n")
    t2 = dict(t, traces=[firmware, firmware + big_trace(40, 65536)])
    expect(big_rows("xp", "xhci", t2)["big-command"] == "fail", "firmware commands counted as guest traffic")
    # the firmware's commands before the system took the controller are not the image's
    t = uas("xp", "ehci")
    fw = "\n".join(UAS_FIRMWARE) + "\n"
    expect(sc.firmware_part(sc.trace_events(fw)) == (len(UAS_FIRMWARE), 3), "the firmware's part not found whole")
    expect(sc.firmware_part(sc.trace_events(t["trace"])) == (0, 0), "the image's commands taken for the firmware's")
    expect(sc.firmware_part(sc.trace_events(fw.replace("tag 0xadde, lun", "tag 0x1, lun", 1))) == (0, 0),
           "a first command with the image's tag taken for the firmware's")
    expect(not failed(sc.uas_checks("xp", "ehci", 1, dict(t, trace=fw + t["trace"]))),
           "the firmware's part before a full reading failed a check")
    t2 = dict(t, trace=fw, com=[l for l in t["com"] if not l.startswith("E0 CHECK st1")] +
              ["E0 CHECK st1-write FAIL no drive with TESTDATA.BIN in 300 s", "E0 CHECK st1-read FAIL no drive"],
              tree={"tree-st1": UAS_TREE_1})
    f2 = failed(sc.uas_checks("xp", "ehci", 1, t2))
    v2 = verdicts(sc.uas_checks("xp", "ehci", 1, t2))
    expect(("U3", "commands") in f2 and ("U3", "each-lun") in f2, "the firmware's commands taken for the image's")
    expect(v2[("U2", "check-condition")] == "not_read", "the firmware's CHECK CONDITION read as the engine's")
    expect(("U3", "device-started") in f2 and ("U3", "units-started") in f2,
           "the first XP reading's tree (problem 1, no unit) passed")
    # the firmware runs again at each boot: each boot's part set aside, a CHECK CONDITION of the second's
    # firmware never read as the engine's
    t2 = dict(t, traces=[fw + t["trace"], fw])
    t2["trace"] = "\n".join(t2["traces"])
    v2 = verdicts(sc.uas_checks("xp", "ehci", 1, t2))
    expect(v2[("U2", "check-condition")] == "not_read", "the second boot's firmware CHECK CONDITION read as the engine's")
    expect(not failed(sc.uas_checks("xp", "ehci", 1, t2)), "a second boot's firmware part failed a full reading")
    # the leg's own letter and compare when no drive was found
    expect(verdicts(sc.uas_checks("xp", "ehci", 1, t))[("U3", "content")] == "not_read",
           "content read with no probe line")
    t2 = dict(t, com=t["com"] + ["E0 CHECK st1-content FAIL fc exit 1 S:\\TESTDATA.BIN"])
    expect(("U3", "content") in failed(sc.uas_checks("xp", "ehci", 1, t2)), "a content compare that differs passed")
    t2 = dict(t, com=t["com"] + ["E0 CHECK st1-content PASS S:\\TESTDATA.BIN"])
    expect(verdicts(sc.uas_checks("xp", "ehci", 1, t2))[("U3", "content")] == "pass", "a content compare not read")
    t2 = dict(t, tree={"tree-st1": UAS_TREE_OK + "\n"})
    expect(("U3", "units-started") in failed(sc.uas_checks("xp", "ehci", 1, t2)), "no unit device passed")
    t2 = dict(t, tree={"tree-st1": t["tree"]["tree-st1"].replace("status=0180200A | problem=0 | RDCUUAS",
                                                                 "status=01802400 | problem=10 | RDCUUAS")})
    expect(("U3", "units-started") in failed(sc.uas_checks("xp", "ehci", 1, t2)), "a unit with code 10 passed")
    expect(("U3", "units-started") in failed(sc.uas_checks("xp", "ehci", 2, t)), "one unit for two LUNs passed")
    # NT
    t = nt("nt40", "msc-replug")
    t2 = dict(t, debugcon=t["debugcon"].replace("1 mounted volume(s)", "0 mounted volume(s)"))
    expect(("N2", "volume-verified") in failed(sc.nt_msc_checks("nt40", "msc-replug", t2)), "no volume marked")
    t2 = dict(t, com=[l.replace("ST DRIVE D ok", "ST DRIVE none") for l in t["com"]])
    expect(("N1", "drive") in failed(sc.nt_msc_checks("nt40", "msc-replug", t2)), "no letter passed")
    t2 = dict(t, rc=3)
    expect(("N1", "no-fault") in failed(sc.nt_msc_checks("nt40", "msc-replug", t2)), "a stopped guest passed")
    t2 = dict(t, debugcon=t["debugcon"] + "host: rdcumsc.sys: unresolved ntoskrnl.exe!IoFoo\n")
    expect(("N1", "no-unresolved") in failed(sc.nt_msc_checks("nt40", "msc-replug", t2)), "an unresolved import")
    lines = t["debugcon"].splitlines()
    gone = lines.index("slot 0: device removed")
    t2 = dict(t, debugcon="\n".join(lines[:gone] + lines[gone + 2:]) + "\n")
    expect(("N2", "slot-again") in failed(sc.nt_msc_checks("nt40", "msc-replug", t2)),
           "the slot before the removal taken for the slot after it")
    expect(verdicts(sc.nt_msc_checks("nt351", "msc-pass", nt("nt351", "msc-pass")))[("N4", "pass-through-inquiry")]
           == "not_read", "N4 read with no program")
    expect(("N3", "side-nt") in verdicts(sc.nt_msc_checks("nt351", "msc-stick", nt("nt351", "msc-stick"))),
           "NT 3.51's checks not named N3")
    for system, job in (("nt351", "N3"), ("nt40", "N1")):
        t = nt(system, "msc-stick")
        status = "c000000e" if system == "nt351" else "00000000"
        scan = "rdcumsnp: disk rescan issued for SCSI port 1, status %s\n" % status
        expect(not failed(sc.nt_msc_checks(system, "msc-stick", t)), system + " complete msc-stick reading failed")
        for bad in ("", scan.replace("port 1", "port 2"), scan + scan.replace(status, "c0000010")):
            t2 = dict(t, debugcon=t["debugcon"].replace(scan, bad))
            expect((job, "late-disk-rescan") in failed(sc.nt_msc_checks(system, "msc-stick", t2)),
                   system + " a missing, misdirected or failed rescan passed")
        malformed = scan + scan.replace(status, "invalid")
        t2 = dict(t, debugcon=t["debugcon"].replace(scan, malformed))
        try:
            checks = sc.nt_msc_checks(system, "msc-stick", t2)
        except AttributeError:
            expect(False, system + " raised AttributeError on a malformed rescan")
        else:
            expect((job, "late-disk-rescan") in failed(checks), system + " a malformed rescan passed")
        for count in (3, 8, 9):
            t2 = dict(t, debugcon=t["debugcon"] + scan * (count - 1))
            expect(((job, "late-disk-rescan") in failed(sc.nt_msc_checks(system, "msc-stick", t2))) == (count > 8),
                   system + " wrong verdict for %d rescans" % count)
        t2 = dict(t, debugcon=scan + t["debugcon"].replace(scan, ""))
        expect((job, "late-disk-rescan") in failed(sc.nt_msc_checks(system, "msc-stick", t2)),
               system + " a rescan before slot arrival passed")
        t = nt(system, "msc-boot")
        t2 = dict(t, debugcon=t["debugcon"] + scan)
        expect((job, "boot-disk-scan") in failed(sc.nt_msc_checks(system, "msc-boot", t2)),
               system + " an explicit Disk rescan passed the boot route")
    t = nt("nt40", "msc-stick")
    t2 = dict(t, debugcon=t["debugcon"].replace("status 00000000", "status c000000e"))
    expect(("N1", "late-disk-rescan") in failed(sc.nt_msc_checks("nt40", "msc-stick", t2)),
           "NT 4.0 accepted a no-device rescan")
    t = nt("nt351", "msc-stick")
    log = t["debugcon"]
    appeared = "rdcumsnp: Harddisk1 Partition0 appeared after disk class load\n"
    scan = "rdcumsnp: disk rescan issued for SCSI port 1, status c000000e\n"
    success = scan.replace("c000000e", "00000001")
    rescanned = appeared.replace("disk class load", "disk rescan")
    retained = appeared.replace("disk class load", "retained disk class lookup")
    success_log = log.replace(scan, success)
    for why, reading in (
            ("missing discovery", success_log.replace(appeared, "")),
            ("discovery before the slot", appeared + success_log.replace(appeared, "")),
            ("successful rescan before the slot", success + log.replace(scan, "")),
            ("discovery after removal", success_log.replace(appeared, "slot 0: device removed\n" + appeared)),
            ("no-device rescan before discovery", log.replace(scan, "").replace(appeared, scan + appeared)),
            ("disk rescan discovery without a successful rescan", log.replace(appeared, rescanned))):
        expect(("N3", "late-disk-rescan") in failed(sc.nt_msc_checks("nt351", "msc-stick", dict(t, debugcon=reading))),
               "NT 3.51 accepted " + why)
    for why, reading in (
            ("retained disk class lookup", log.replace(appeared, retained)),
            ("successful rescan followed by a no-device rescan", log.replace(appeared, success + rescanned))):
        expect(not failed(sc.nt_msc_checks("nt351", "msc-stick", dict(t, debugcon=reading))),
               "NT 3.51 rejected " + why)
    case = "msc-ide-only"
    for system, service, job in (("nt40", "Disk", "N1"), ("nt351", "Scsidisk", "N3")):
        t = nt(system, case)
        owner = r"rdcumsnp: Harddisk0 Partition0 skipped, owner \Driver\Atdisk" + "\n"
        no_target = "rdcumsnp: no SCSI class disk to rescan\n"
        host_start = "rdcumsnp: host Start 3\n"
        load = "rdcumsnp: disk class %s load status 00000000\n" % service
        new_disk = "rdcumsnp: Harddisk1 Partition0 appeared after disk class load\n"
        found = "rdcumsnp: SCSI class disk found after disk class load\n"
        scan = "rdcumsnp: disk rescan issued for SCSI port 1, status 00000000\n"
        letter = "rdcumsnp: DOS letter D: assigned to Harddisk1 Partition1\n"
        t["debugcon"] += host_start + owner + no_target + load + new_disk + found + scan + letter
        t["com"].insert(1, "ST IDE-PLUG ")
        t["host-log"] = "00:00:00 IDE-only stick plugged\n"
        expect(not failed(sc.nt_msc_checks(system, case, t)), "complete IDE-only evidence failed for " + system)
        whole = dict(t, debugcon=t["debugcon"].replace(letter, letter.replace("D:", "Z:").replace("Partition1", "Partition0")),
                     com=[line.replace("ST DRIVE D ok", "ST DRIVE Z ok") for line in t["com"]])
        expect(not failed(sc.nt_msc_checks(system, case, whole)), "the Partition0 letter Z failed for " + system)
        for old, replacement, check in (
                (owner, "", "baseline"), (no_target, "", "baseline"), (host_start, "", "baseline"),
                (owner + no_target, no_target + owner, "baseline"),
                (no_target, scan + no_target, "baseline"),
                (load, "", "class-load"), (load, load + load, "class-load"),
                (load, load.replace("00000000", "c0000185"), "class-load"),
                (load, load.replace(service, "Other"), "class-load"),
                (found, "", "class-load"),
                (letter, "", "letter"), (letter, letter.replace("D:", "E:"), "letter"),
                (letter, letter.replace("Harddisk1", "Harddisk2"), "letter"),
                (new_disk, "", "letter")):
            bad = dict(t, debugcon=t["debugcon"].replace(old, replacement))
            expect((job, "ide-only-" + check) in failed(sc.nt_msc_checks(system, case, bad)),
                   "%s IDE-only %s accepted %r" % (system, check, replacement))
        for count in (8, 9):
            repeated = dict(t, debugcon=t["debugcon"].replace(scan, scan * count))
            expect(((job, "ide-only-rescan-limit") in failed(sc.nt_msc_checks(system, case, repeated))) == (count > 8),
                   "%s IDE-only gave the wrong verdict for %d rescans" % (system, count))
        load_only = dict(t, debugcon=t["debugcon"].replace(scan, ""))
        expect(not failed(sc.nt_msc_checks(system, case, load_only)), "class-load discovery needs no rescan")
        retained = new_disk.replace("disk class load", "retained disk class lookup")
        alias = "rdcumsnp: disk class alias %s result 00000000\n" % service
        retained_log = t["debugcon"].replace(new_disk + found + scan, alias + retained + scan)
        expect(not failed(sc.nt_msc_checks(system, case, dict(t, debugcon=retained_log))),
               "IDE-only rejected a disk found by the retained class")
        expect((job, "ide-only-letter") in failed(sc.nt_msc_checks(
            system, case, dict(t, debugcon=retained_log.replace(alias, "")))),
               "IDE-only accepted a retained class without a successful alias load")
        rescanned_disk = new_disk.replace("disk class load", "disk rescan")
        rescan_log = t["debugcon"].replace(new_disk, "").replace(scan, scan + rescanned_disk)
        expect(not failed(sc.nt_msc_checks(system, case, dict(t, debugcon=rescan_log))),
               "IDE-only rejected a disk found by rescan after class load")
        for old, replacement in ((scan, ""), (scan, scan.replace("port 1", "port 2")),
                                 (scan, scan.replace("00000000", "c0000185")),
                                 (found + scan, scan + found),
                                 (scan + rescanned_disk, rescanned_disk + scan)):
            bad = dict(t, debugcon=rescan_log.replace(old, replacement))
            expect((job, "ide-only-letter") in failed(sc.nt_msc_checks(system, case, bad)),
                   "IDE-only accepted a rescan discovery without a successful rescan in order")
        bad = dict(t, debugcon=rescan_log.replace(letter, "").replace(rescanned_disk, letter + rescanned_disk))
        expect((job, "ide-only-letter") in failed(sc.nt_msc_checks(system, case, bad)),
               "IDE-only letter must follow the disk's appearance after rescan")
        bad = dict(t, debugcon=t["debugcon"].replace(letter, "").replace(new_disk, letter + new_disk))
        expect((job, "ide-only-letter") in failed(sc.nt_msc_checks(system, case, bad)),
               "IDE-only letter must follow discovery")
        other = "nt35"
        expect(("N1", "ide-only-baseline") in failed(sc.nt_msc_checks(other, case, t)),
               "an IDE-only reading on a system outside the case passed")
        for bad in (dict(t, **{"host-log": ""}),
                    dict(t, com=[line for line in t["com"] if line.rstrip() != "ST IDE-PLUG"]),
                    dict(t, com=[line.replace("ST IDE-PLUG ", "ST IDE-PLUG failed") for line in t["com"]])):
            expect((job, "ide-only-hotplug") in failed(sc.nt_msc_checks(system, case, bad)),
                   "IDE-only case passed without both ends of the insertion handshake")
        already = dict(t, debugcon=t["debugcon"].replace(load, load.replace("00000000", "c000010e")))
        expect(not failed(sc.nt_msc_checks(system, case, already)), "already-loaded class evidence failed")
    # The NT 4.0 IDE-only xHCI emulator's guest batch pads its serial lines.
    replay = {
        "debugcon": r"""host: mapped rdcumsc.sys at 80513000 (159744 bytes, alignment 20/20)
host: node 2 rdcumsc start device -> 0
rdcumswd: platform facts 00080202, upper side nt
rdcumsnp: host registry key \REGISTRY\Machine\System\ControlSet001\Services\WDMHOST
rdcumsnp: host Start 3
rdcumsnp: SCSI port 0 created, 4 slot(s)
msc 46f4:0001 interface 0: mass storage, subclass 06 protocol 50, 1 LUN(s), 1024 KB per command
msc 0 lun 0: slot 0, type 0, 'QEMU     QEMU HARDDISK   '
rdcumsnp: Harddisk0 Partition0 skipped, owner \Driver\Atdisk
rdcumsnp: no SCSI class disk to rescan
rdcumsnp: disk class Disk load status c000010e
rdcumsnp: disk class image already loaded without a SCSI class disk
rdcumsnp: disk class alias key create status 00000000
rdcumsnp: disk class alias Type status 00000000
rdcumsnp: disk class alias Start status 00000000
rdcumsnp: disk class alias ErrorControl status 00000000
rdcumsnp: disk class alias ImagePath status 00000000
rdcumsnp: disk class alias ObjectName status 00000000
rdcumsnp: disk class alias link create status 00000000
slot 1: placeholder done (partition table read), 24 partition devices
slot 2: placeholder done (partition table read), 24 partition devices
slot 3: placeholder done (partition table read), 24 partition devices
rdcumsnp: disk class alias Disk result 00000000
rdcumsnp: disk class alias link delete status 00000000
rdcumsnp: disk class alias key delete status c0000121
rdcumsnp: Harddisk1 Partition0 appeared after disk class load
rdcumsnp: Harddisk2 Partition0 appeared after disk class load
rdcumsnp: Harddisk3 Partition0 appeared after disk class load
rdcumsnp: Harddisk4 Partition0 appeared after disk class load
rdcumsnp: SCSI class disk found after disk class load
rdcumsnp: disk rescan issued for SCSI port 0, status c000000e
rdcumsnp: DOS letter D: assigned to Harddisk1 Partition1
""",
        "com": ["ST IDE-PLUG ", "ST DRIVE D ok ", "ST READ ok ", "ST WRITE ok "],
        "host-log": "host IDE-only stick plugged",
        "rc": 0,
    }
    checks = sc.nt_msc_checks("nt40", "msc-ide-only", replay)
    expect(not failed(checks), "NT 4.0 IDE-only emulator log failed")
    boot_letter = dict(replay, debugcon=replay["debugcon"].replace(
        "DOS letter D: assigned to Harddisk1", "DOS letter D: assigned to Harddisk0").replace(
        "Harddisk1 Partition0 appeared after", "Harddisk0 Partition0 appeared after"))
    expect(("N1", "ide-only-letter") in failed(sc.nt_msc_checks("nt40", "msc-ide-only", boot_letter)),
           "IDE-only accepted a letter for Atdisk even with a conflicting discovery line")
    # Windows 95
    copy = w95("95osr2")
    copy["copy_only"] = True
    copy["host"]["cut"] = None
    copy["com"] += ["ST COPY ok", "ST READBACK ok"]
    result = verdicts(sc.w95_msc_checks("95osr2", copy))
    expect(result[("B3", "pull-replug")] == "not_read", "copy-only required a pull")
    expect(result[("B2", "copy")] == result[("B2", "readback")] == "pass", "copy-only lost its markers")
    for marker in ("COPY", "READBACK"):
        changed = dict(copy, com=[line for line in copy["com"] if line != "ST " + marker + " ok"])
        expect(("B2", marker.lower()) in failed(sc.w95_msc_checks("95osr2", changed)),
               "copy-only passed without " + marker)
    native = w95("95osr2")
    native["native_b3"] = True
    verdict = lambda t: verdicts(sc.w95_msc_checks("95osr2", t))
    expect(verdict(native)[("B3", "native-probe")] == "fail", "standard msc-stick passed with DOS-only evidence")
    for marker in ("ST B3 native", "ST B3 native ", "ST B3 native\t"):
        native["com"].insert(5, marker)
        expect(verdict(native)[("B3", "native-probe")] == "pass", "native B3 marker was refused: %r" % marker)
        native["com"].pop(5)
    native["com"].insert(5, "ST B3 native failed ")
    expect(verdict(native)[("B3", "native-probe")] == "fail", "unexpected native B3 text was accepted")
    native["com"][5] = "ST B3 native "
    expect(verdict(native)[("B3", "replugged")] == "fail", "native B3 passed without a QMP replug")
    expect(verdict(native)[("B3", "function-restarted")] == "fail", "native B3 passed without a new USB start")
    native["host"]["cut"]["replugged"] = True
    native["debugcon"] += ("WINWDM PnP: USB\\VID_46F4&PID_0001\\RDCSTOR0001: REMOVE_DEVICE 00000000\n"
                           "WINWDM PnP: USB\\VID_46F4&PID_0001\\RDCSTOR0001: START_DEVICE 00000000\n")
    expect(verdict(native)[("B3", "replugged")] == "pass", "native B3 refused a QMP replug")
    expect(verdict(native)[("B3", "function-restarted")] == "pass", "native B3 refused a USB restart after removal")
    t = w95("95rtm")
    t2 = dict(t, host={"readback": {"equal": False}, "cut": {"pulled": True}})
    expect(("A2", "host-compare") in failed(sc.w95_msc_checks("95rtm", t2)), "a host compare that differs passed")
    t2 = dict(t, host={"readback": None, "cut": {"pulled": True}})
    expect(("A2", "host-compare") in failed(sc.w95_msc_checks("95rtm", t2)), "no host compare passed")
    t2 = dict(t, debugcon=t["debugcon"].replace("pdr-register a=00000001", "pdr-register a=00000000"))
    expect(("A1", "v1-register") in failed(sc.w95_msc_checks("95rtm", t2)), "a refused registration passed")
    t2 = dict(t, debugcon=t["debugcon"].replace("host=2", "host=1"))
    expect(("A1", "v8-host") in failed(sc.w95_msc_checks("95rtm", t2)), "the NTKERN host passed under WINWDM.386")
    t2 = dict(t, debugcon=t["debugcon"].replace("pdr-init-route a=00000002 b=00000002",
                                                "pdr-init-route a=00000002 b=00000000"))
    expect(("A1", "v8-route") in failed(sc.w95_msc_checks("95rtm", t2)), "a refused route passed")
    t2 = dict(t, debugcon=t["debugcon"].replace("pdr-side a=ff04fc50", "pdr-side a=00000000"))
    expect(("A1", "v8-table") in failed(sc.w95_msc_checks("95rtm", t2)), "no table passed")
    t2 = dict(t, debugcon=t["debugcon"].replace("aer-answer func=0 result=0", "aer-answer func=0 result=ffff"))
    expect(("A1", "v1-aep-initialize") in failed(sc.w95_msc_checks("95rtm", t2)), "a refused devnode passed")
    t2 = dict(t, debugcon=t["debugcon"] + "msprobe: ior-iop iop=c4000010 dcb=c1600000 expanoff=120 rec=c5\n")
    expect(("A3", "v4-no-call-after") in failed(sc.w95_msc_checks("95rtm", t2)), "a call after the unconfiguration")
    t2 = dict(t, debugcon=t["debugcon"].replace("msprobe: aer func=4 ", "msprobe: aer func=9 "))
    expect(("A3", "v4-unconfig") in failed(sc.w95_msc_checks("95rtm", t2)), "no unconfiguration passed")
    t2 = dict(t, debugcon=t["debugcon"] + "rdcumsis: the I/O Supervisor refused the registration\n")
    expect(("A1", "side-no-failure") in failed(sc.w95_msc_checks("95rtm", t2)), "a refusal line passed")
    v = verdicts(sc.w95_msc_checks("95osr2", w95("95osr2")))
    expect(all(k[0].startswith("B") for k in v), "OSR2's checks not named B1-B5")
    t2 = dict(t, debugcon=t["debugcon"].replace("ctx dpc irql=2", "ctx dpc irql=0"))
    expect(("A5", "v3-contexts") in failed(sc.w95_msc_checks("95rtm", t2)), "a DPC context not at IRQL 2 passed")
    t2 = dict(t, debugcon=t["debugcon"].replace("ctx done irql=0", "ctx done irql=31"))
    expect(("A5", "v3-contexts") in failed(sc.w95_msc_checks("95rtm", t2)), "a callback at IRQL 31 passed")
    for gone in ("msprobe: ctx done irql=0 if=1 sysvm=1\n", "msprobe: ctx done irql=2 if=1 sysvm=1\n"):
        t2 = dict(t, debugcon=t["debugcon"].replace(gone, "", 1))
        expect(verdicts(sc.w95_msc_checks("95rtm", t2))[("A5", "v3-contexts")] == "not_read",
               "the callback in one context alone passed V3 (%s)" % gone.strip())
    t2 = dict(w95("95rtm", probe=False), probe=True)
    f2 = failed(sc.w95_msc_checks("95rtm", t2))
    expect(("A1", "v1-register") in f2 and ("A5", "v3-contexts") in f2 and ("A3", "v4-unconfig") in f2,
           "a probe image with no probe lines passed")
    for system in ("98se", "me", "xp"):
        t = ser(system)
        chk = lambda t2, s=system: sc.ser_checks(s, "uhci", t2)
        nine = system != "xp"
        gone_key = ("S5" if nine else "-", "gone-read")
        for count in (0, 1):
            completed = "SR GONE-READ ok=1 error=0 got=%d ms=4000" % count
            t2 = dict(t, com=[completed if l.startswith("SR GONE-READ") else l for l in t["com"]])
            expect((gone_key not in failed(chk(t2))) == (nine and count == 0),
                   "%s: unexpected verdict for %s" % (system, completed))
        t2 = dict(t, com=[l for l in t["com"] if not l.startswith("SR GONE-READ")])
        expect(gone_key in failed(chk(t2)), "%s: a missing pending read line passed" % system)
        t2 = dict(t, com=[l.replace("error=31 got=0", "error=0 got=0") if l.startswith("SR GONE-READ") else l
                          for l in t["com"]])
        expect(gone_key in failed(chk(t2)), "%s: a failed pending read with no error passed" % system)
        t2 = dict(t, echo="12:00:00 echoed 4096 bytes in all, sum 0007f800\n")
        expect(("S5" if nine else "-", "echo-side") in failed(chk(t2)), "%s: half the echo passed" % system)
        t2 = dict(t, tree={"tree-ser": SER_TREE_OK.replace("problem=0", "problem=10")})
        expect(("S5" if nine else "-", "device-started") in failed(chk(t2)), "%s: a serial device with code 10 passed" % system)
        t2 = dict(t, host={"cut": None, "silent": {"seconds": 1300}})
        expect(("S5" if nine else "-", "no-fault") in failed(chk(t2)), "%s: a silent guest passed" % system)
        t2 = dict(t, trace=t["trace"].replace("baud rate 115384", "baud rate 57600"))
        expect(("S5" if nine else "-", "device-rates") in failed(chk(t2)), "%s: a wrong rate on the device passed" % system)
        t2 = dict(t, debugcon="", log_e9=True)
        expect(("S5" if nine else "-", "side-vcomm" if nine else "side-nt") in failed(chk(t2)),
               "%s: an image declared to log to 0xE9 with no log passed" % system)
        v = verdicts(chk(dict(t, debugcon="")))
        expect(v[("S5" if nine else "-", "image-log")] == "not_read", "%s: no image log is not read, not failed" % system)
    read = "SR OVL read ret=1 error=0 got=64 pending=0"
    match = "SR OVL payload match=1"
    expect(sc.serial_overlapped_sync([read, match]), "synchronous matching overlapped read failed")
    for lines in ([read], [read, "SR OVL payload match=0"], [read, match, match],
                  [read.replace("got=64", "got=63"), match]):
        expect(not sc.serial_overlapped_sync(lines), "unproven overlapped payload passed")
    t = ser("98se")
    t2 = dict(t, com=[l.replace("SR GONE-REFUSED error=31", "SR GONE-REFUSED error=2") for l in t["com"]])
    expect(("S5", "gone-refused") in failed(sc.ser_checks("98se", "uhci", t2)), "a name refused with another error passed on 98 SE")
    for system in ("98se", "me"):
        ta = ser_acm(system)
        chk = lambda sample: sc.ser_checks(system, "uhci", sample, acm=True)
        expect(not failed(chk(ta)), "a complete CDC reading failed on %s" % system)
        for change, check in (
            (("GONE-OPEN COM4", "GONE-OPEN COM5"), "removal-sequence"),
            (("SR GONE-WAIT", "SR IGNORED"), "removal-sequence"),
            (("sumgot=00001fe0", "sumgot=00001fe1"), "burst-64"),
            (("ms=55", "ms=501"), "burst-128"),
            (("bps=43690", "bps=43691"), "stream-65536"),
            (("524288 block=64 sent=524288", "524288 block=64 sent=524287"), "stream-524288"),
        ):
            bad_reading = dict(ta, com=[line.replace(*change) for line in ta["com"]])
            expect(("S5", check) in failed(chk(bad_reading)), "bad CDC %s passed on %s" % (check, system))
        swapped = ta["com"].copy()
        wait, gone = swapped.index("SR GONE-WAIT"), swapped.index("SR GONE-CLOSE ok=1")
        swapped[wait], swapped[gone] = swapped[gone], swapped[wait]
        expect(("S5", "removal-sequence") in failed(chk(dict(ta, com=swapped))),
               "reordered CDC removal passed on %s" % system)
        for bad in ("31", "5"):
            t2 = dict(ta, com=[l.replace("GONE-REFUSED error=2", "GONE-REFUSED error=" + bad) for l in ta["com"]])
            expect(("S5", "gone-refused") in failed(sc.ser_checks(system, "uhci", t2, acm=True)),
                   "a CDC port's name refused with %s passed on %s" % (bad, system))
    t2 = dict(t, trace=t["trace"].replace("value 0x100", "value 0x303"))
    expect(("S5", "device-lines") in failed(sc.ser_checks("98se", "uhci", t2)),
           "line requests that never dropped DTR alone passed on 98 SE")
    t = ser("xp", "xhci")
    t2 = dict(t, com=[l for l in t["com"] if not l.startswith("E0 EXIT winpkg")])
    expect(("-", "xhci-package") in failed(sc.ser_checks("xp", "xhci", t2)), "no package install passed the serial case on xHCI")
    t2 = dict(t, com=[l.replace("winpkg 0", "winpkg 1") for l in t["com"]])
    expect(("-", "xhci-package") in failed(sc.ser_checks("xp", "xhci", t2)), "a failed package install passed")
    for code in ("2", "4", "5", "30", "3 x"):
        t2 = dict(t, com=[l.replace("winpkg 0", "winpkg " + code) for l in t["com"]])
        expect(("-", "xhci-package") in failed(sc.ser_checks("xp", "xhci", t2)),
               "a package install that exited %s passed" % code)
    t2 = dict(t, com=[l.replace("winpkg 0", "winpkg 3") for l in t["com"]])
    expect(verdicts(sc.ser_checks("xp", "xhci", t2))[("-", "xhci-package")] == "pass",
           "a package installed with a restart needed (exit 3) failed")
    t = uas("vista", "xhci")
    t2 = dict(t, com=[l for l in t["com"] if not l.startswith("E0 EXIT winpkg")])
    expect(("-", "xhci-package") in failed(sc.uas_checks("vista", "xhci", 1, t2)), "no package install passed UAS on xHCI")
    t2 = dict(t, com=[l.replace("winpkg 0", "winpkg 3") for l in t["com"]])
    expect(verdicts(sc.uas_checks("vista", "xhci", 1, t2))[("-", "xhci-package")] == "pass",
           "UAS on xHCI failed a package installed with a restart needed (exit 3)")
    expect(("-", "xhci-package") not in verdicts(sc.uas_checks("vista", "ehci", 1, uas("vista", "ehci"))),
           "the package's exit asked for on EHCI")
    for controller in ("ehci", "xhci"):
        t = uas("7", controller)
        check = ("-", "uas-stage")
        expect(check not in verdicts(sc.uas_checks("7", controller, 1, t)),
               "Windows 7 model runs keep the original staging checks")
        t["real_device"] = "storejet"
        expect(check in failed(sc.uas_checks("7", controller, 1, t)),
               "Windows 7 StoreJet requires a staging result")
        t["com"].append("E0 CHECK uas-stage PASS")
        expect(verdicts(sc.uas_checks("7", controller, 1, t)).get(check) == "pass",
               "Windows 7 StoreJet accepts successful staging")
        t["com"].append("E0 CHECK uas-stage FAIL pnputil exit 1")
        expect(check in failed(sc.uas_checks("7", controller, 1, t)),
               "Windows 7 StoreJet rejects failed staging")
        for system in ("2000", "xp"):
            expect(check not in verdicts(sc.uas_checks(system, controller, 1, t)),
                   "%s StoreJet keeps the original staging checks" % system)
        bind = ("-", "uas-bind")
        expect(bind in failed(sc.uas_checks("7", controller, 1, t)),
               "Windows 7 StoreJet requires proof of binding")
        t["com"].append("E0 CHECK uas-bind PASS")
        expect(verdicts(sc.uas_checks("7", controller, 1, t)).get(bind) == "pass",
               "Windows 7 StoreJet accepts the started driver")
        t["com"].append("E0 CHECK uas-bind FAIL rdcuas did not start")
        expect(bind in failed(sc.uas_checks("7", controller, 1, t)),
               "Windows 7 StoreJet rejects a failed bind")
    for com, expected in (([], "fail"), (["E0 CHECK ehci-usbd PASS"], "pass"),
                          (["E0 CHECK ehci-usbd PASS", "E0 CHECK ehci-usbd FAIL missing"], "fail")):
        row = sc.ehci_usbd_check(com)
        expect(row["check"] == "ehci-usbd" and row["verdict"] == expected,
               "Windows 2000 EHCI requires successful USBD repair: %r" % com)
    t2 = dict(uas("xp", "ehci"), debugcon="", log_e9=True)
    expect(("U3", "engine-bound") in failed(sc.uas_checks("xp", "ehci", 1, t2)),
           "an image declared to log to 0xE9 with no log passed")
    t2 = uas("xp", "xhci")
    t2 = dict(t2, trace=t2["trace"].replace("status 0x0", "status 0x2"))
    expect(("U1", "commands") in failed(sc.uas_checks("xp", "xhci", 1, t2)), "no good completion passed on xHCI")
    v = verdicts(sc.w95_msc_checks("95rtm", w95("95rtm", probe=False)))
    expect(v[("A1", "v1-register")] == "not_read" and v[("A5", "v3-contexts")] == "not_read",
           "the probe's checks read from an image without the probe")
    expect(v[("A4", "cd")] == "not_read", "A4 read with no CD model")
    # case uas2rm (record 0037, U2)
    t = uas2rm()
    f = sc.uas2rm_checks("xp", "ehci", t)
    expect(not [c for c in f if c["verdict"] == "fail"], "a full U2 reading failed: %s" % [
        (c["check"], c["why"][:60]) for c in f if c["verdict"] == "fail"])
    expect(verdicts(f)[("U2", "image-unloaded")] == "pass", "a stopped service not read")
    expect(("U2", "removal-by-host") in failed(sc.uas2rm_checks("xp", "ehci", dict(t, host={"cut": None, "silent": None}))),
           "no removal by the host passed")
    expect(("U2", "write-in-flight") in failed(sc.uas2rm_checks("xp", "ehci", dict(
        t, com=[l for l in t["com"] if "inflight" not in l]))), "no write begun passed")
    expect(("U2", "drives-gone") in failed(sc.uas2rm_checks("xp", "ehci", dict(
        t, com=[l.replace("uas-gone PASS", "uas-gone FAIL drive F: still there") for l in t["com"]]))),
        "a drive left after the removal passed")
    expect(("U2", "devices-gone") in failed(sc.uas2rm_checks("xp", "ehci", dict(
        t, tree=dict(t["tree"], **{"tree-gone": UAS_TREE_OK + "\n"})))), "a started UAS device after the removal passed")
    expect(("U2", "image-unloaded") in failed(sc.uas2rm_checks("xp", "ehci", dict(
        t, logs={"sc-rdcuas": "STATE              : 4  RUNNING\n"}))), "a running service passed as unloaded")
    expect(verdicts(sc.uas2rm_checks("xp", "ehci", dict(t, logs={"sc-rdcuas": "[SC] OpenService FAILED 1060:\n"})))[
        ("U2", "image-unloaded")] == "not_read", "a missing service was not 'not read'")
    expect(("U3", "no-fault") in failed(sc.uas2rm_checks("xp", "ehci", dict(t, ended=False))),
           "a run not at its end passed after the removal")
    # case uasf2 (record 0046, F2)
    t = uasf2()
    f = sc.uasf2_checks("xp", "xhci", t)
    expect(not [c for c in f if c["verdict"] == "fail"], "a full F2 reading failed: %s" % [
        (c["check"], c["why"][:60]) for c in f if c["verdict"] == "fail"])
    v = verdicts(f)
    expect(v[("F2", "no-ata-to-qemu")] == "pass" and v[("F2", "smart-version-refused")] == "pass", "F2 items missing")
    expect(("F2", "ata-identify-by-driver") in failed(sc.uasf2_checks("xp", "xhci", dict(t, logs=dict(
        t["logs"], pt=t["logs"]["pt"].replace("error=04 status=51", "error=00 status=50")))) ),
        "IDENTIFY answered by the drive passed as the driver's answer")
    expect(("F2", "setting-in-key") in failed(sc.uasf2_checks("xp", "xhci", dict(t, logs=dict(
        t["logs"], **{"reg-device-parameters3": "RdcUsbUasNoAtaPassThrough REG_DWORD 0x0"})))),
        "the setting 0 in the key passed")
    expect(("F2", "no-ata-to-qemu") in failed(sc.uasf2_checks("xp", "xhci", dict(t, traces=t["traces"] + [
        "1@9.0:scsi_req_parsed target 0 lun 0 tag 0x1 command 0x85 dir 2 length 512"]))),
        "an ATA PASS-THROUGH in the last trace passed")
    expect(("F2", "smart-version-refused") in failed(sc.uasf2_checks("xp", "xhci", dict(t, logs=dict(
        t["logs"], pt=t["logs"]["pt"].replace("smart-version ioctl=0 err=50", "smart-version ioctl=1 err=0"))))),
        "SMART's version answered passed")
    expect(("F2", "probe-open") in failed(sc.uasf2_checks("xp", "xhci", dict(t, logs=dict(t["logs"], pt="")))),
           "no probe lines passed")
    expect(("F2", "setting-logged") in failed(sc.uasf2_checks("xp", "xhci", dict(t, debugcon=t["debugcon"].replace(
        "NoAtaPassThrough 1", "NoAtaPassThrough 0")))), "the setting logged as 0 passed")
    # the verdict
    expect(sc.verdict([{"verdict": "pass"}, {"verdict": "not_read"}], True) == 0, "not_read failed the exit")
    expect(sc.verdict([{"verdict": "fail"}], True) == 1, "a fail not exit 1")
    expect(sc.verdict([{"verdict": "fail"}], False) == 1, "a fail of a reading not at its end not exit 1")
    say("stochecks assertions: %d, %d failed" % (counts[0], len(fails)))
    return fails


# Altered copies: each weakens one check; the test must catch each.
ALTERED = [
    ("StoreJet staging check suppressed", 'for c in ("uas-stage", "uas-bind"):', 'for c in ("uas-bind",):'),
    ("StoreJet binding check suppressed", 'for c in ("uas-stage", "uas-bind"):', 'for c in ("uas-stage",):'),
    ("Windows 2000 EHCI USBD repair ignored",
     'return yes("-", name, com_check(com, name), com_line(com, name))',
     'return yes("-", name, True, com_line(com, name))'),
    ("StoreJet bound log ignored", 're.search(r"^rdcumswd: UAS path bound$", log, re.M)', 'True'),
    ("StoreJet BOT allowed", 'os_log + "\\n" + os_trace, re.M)', '"", re.M)'),
    ("StoreJet streams ignored", 'check("streams", streamed,', 'check("streams", True,'),
    ("StoreJet HS streams allowed", 'check("streamless", not streamed,', 'check("streamless", True,'),
    ("StoreJet host compare ignored", '(t.get("host", {}).get("readback") or {}).get("equal") is True', 'True'),
    ("the UAS command size note", "values == [expected]", "bool(values)"),
    ("the UAS exact command size", "largest_block == expected", "largest_block > 65536"),
    ("a UAS CDB without a matching Command IU", "or int(cmd[1], 0) != iu[1]", ""),
    ("a UAS completion without all data", "copied == length and tag[3]", "tag[3]"),
    ("an incorrect controller policy", "bus == [bus_kb]", "True"),
    ("an incorrect device value", "device == [override or 0]", "True"),
    ("an incorrect UAS request size in the compare", 'and io_line in lines_of(logs.get("uasbig-io", ""))', ""),
    ("9x UAS IOS start ignored", "len(disks) == 1 and started(disks[0])", "bool(disks)"),
    ("9x UAS drive letter ignored", "ios_started and letter,", "ios_started,"),
    ("9x UAS compare ignored", "ios_started and compared,", "ios_started,"),
    ("a UAS trace without completed block I/O", "and bool(evidence), why", ", why"),
    ("9x UAS size limit ignored", "and ios_started and largest <= 65536", "and ios_started"),
    ("R1 port driver install ignored", '"install-inf", "install-pdr", "install-cinf", "st1-read",',
     '"install-inf", "install-cinf", "st1-read",'),
    ("R1 child binding install ignored", '"install-pdr", "install-cinf", "st1-read",',
     '"install-pdr", "st1-read",'),
    ("R1 image line ignored", 'p is not None, "rdcumswd: platform facts ..., upper side ..."',
     'True, "rdcumswd: platform facts ..., upper side ..."'),
    ("R1 reader id ignored", r'^rtsx 0bda:0129: Realtek RTS5129', r'^rtsx 0bda:[0-9a-f]{4}: Realtek RTS5129'),
    ("R1 binding failure ignored", '"no storage core was bound" not in text', 'True'),
    ("R1 guest compare ignored", 'yes("R1", name, com_check(com, name)', 'yes("R1", name, True'),
    ("R1 drive ignored", 'phase + "-drive", any(re.match(', 'phase + "-drive", True or any(re.match('),
    ("R1 host data ignored", 'got.get("equal") is True', 'True'),
    ("R1 pull ignored", 'card.get("removed") is True', 'True'),
    ("R1 insert ignored", 'card.get("inserted") is True', 'True'),
    ("R1 removal line ignored", '"card-detected-gone", bool(re.search(',
     '"card-detected-gone", True or bool(re.search('),
    ("R1 insertion line ignored", '"card-detected-again", bool(re.search(',
     '"card-detected-again", True or bool(re.search('),
    ("R1 ordering ignored", '"card-order", at >= 0', '"card-order", True'),
    ("R1 reader tree ignored", '"reader-" + phase, bool(rows) and all(started(r) for r in rows)',
     '"reader-" + phase, True'),
    ("R1 run end ignored", 't.get("ended") is True and not t.get("host", {}).get("silent") and not fault',
     'not t.get("host", {}).get("silent") and not fault'),
    ("R1 silence ignored", 't.get("ended") is True and not t.get("host", {}).get("silent") and not fault',
     't.get("ended") is True and not fault'),
    ("R1 blue screen ignored", 't.get("ended") is True and not t.get("host", {}).get("silent") and not fault',
     't.get("ended") is True and not t.get("host", {}).get("silent")'),
    ("the late port accepts no scan", 'yes(job, "late-disk-rescan", 1 <= len(scans) <= 8 and all(',
     'yes(job, "late-disk-rescan", len(scans) <= 8 and all('),
    ("NT 3.51 accepts zero rescans", "bool(appeared) and 1 <= len(scans) <= 8",
     "bool(appeared) and len(scans) <= 8"),
    ("NT 3.51 accepts more than eight rescans", "bool(appeared) and 1 <= len(scans) <= 8",
     "bool(appeared) and 1 <= len(scans)"),
    ("NT 3.51 accepts a rescan for another port", "int(scan.group(1)) in port and first_slot < i and",
     "first_slot < i and"),
    ("NT 3.51 accepts a rescan before the slot", "in port and first_slot < i and", "in port and"),
    ("NT 3.51 accepts a discovery after removal", "range(first_slot + 1, first_removal)",
     "range(first_slot + 1, len(img))"),
    ("NT 3.51 crashes on a malformed rescan", "scan is not None and int(scan.group(1)) in port and first_slot < i",
     "int(scan.group(1)) in port and first_slot < i"),
    ("NT 3.51 accepts no-device before disk discovery", "0xc000000e and appeared[0][0] < i", "0xc000000e"),
    ("NT 3.51 accepts any rescan error", "int(scan.group(2), 16) == 0xc000000e",
     "int(scan.group(2), 16) >= 0x80000000"),
    ("the IDE-only port limits notice-driven passes", 'len(scans) <= 8,', 'True,'),
    ("the late port limits notice-driven passes", 'yes(job, "late-disk-rescan", 1 <= len(scans) <= 8 and all(',
     'yes(job, "late-disk-rescan", bool(scans) and all('),
    ("the IDE-only case excludes Partition0", r"Partition\d+", r"Partition[1-9]\d*"),
    ("the late port accepts a different port",
     "scan is not None and int(scan.group(1)) in port and\n            int(scan.group(2), 16) < 0x80000000",
     "scan is not None and\n            int(scan.group(2), 16) < 0x80000000"),
    ("the late port accepts a failed scan", "int(scan.group(2), 16) < 0x80000000 and", "True and"),
    ("the late port accepts an early scan", "any(slot < i for slot in slots)", "bool(slots)"),
    ("IDE-only accepts an unsupported system", 'system in ("nt351", "nt40") and "rdcumsnp: host Start 3"', '"rdcumsnp: host Start 3"'),
    ("IDE-only ignores late host Start", '"rdcumsnp: host Start 3" in img', 'True'),
    ("IDE-only allows a rescan before load", '(not scans or no_target[0] < scans[0][0])', 'True'),
    ("IDE-only ignores the native service name", 'disk class %s load status (00000000|c000010e)" % service',
     r'disk class \w+ load status (00000000|c000010e)"'),
    ("IDE-only ignores repeat loads", 'len(loads) == 1 and loads[0][1]', 'loads and loads[0][1]'),
    ("IDE-only ignores the class recheck and rescan order", 'found[0] < k < j for k in rescans', 'k < j for k in rescans'),
    ("IDE-only ignores the new disk number", 'disk.group(1) == link.group(2)', 'True'),
    ("IDE-only ignores the assigned letter", 'link.group(1) == drive.group(1)', 'True'),
    ("IDE-only accepts a letter logged before discovery", 'loads[0][0] < j < i', 'loads[0][0] < j'),
    ("IDE-only rejects serial padding", '(d or "").strip()', 'd or ""'),
    ("the optical drive check accepts any drive line", '"drive", drive is not None,', '"drive", True,'),
    ("the optical slot is read as a disk's", "slot = (4, 5) if optical else (0, 0)", "slot = (0, 0)"),
    ("the optical slot's removal is read from the disk's", 'l == "slot %d: device removed" % slot[0]', 'l == "slot 0: device removed"'),
    ("the CD class load is not checked", '"cd-class", len(loads) == 1', '"cd-class", True or len(loads) == 1'),
    ("the CD device's port is not checked", "made < i and int(m.group(2)) in port and", "made < i and"),
    ("the CD device is accepted before the load", "made is not None and made < i and", "made is not None and"),
    ("CdRom0 is accepted beside an ATAPI drive", '(not atapi or int(m.group(1)) > 0)', "True"),
    ("the CD file system's load is not read", '"cd-file-system", not tried if atapi else len(fs) == 1 and', '"cd-file-system", True or'),
    ("a failed CD file system load beside an ATAPI drive is accepted", "not tried if atapi else", "not fs if atapi else"),
    ("the Autorun polls are not compared", '"cd-autorun-polls", value[1],', '"cd-autorun-polls", True,'),
    ("the alias's Autorun line is not read", '"cd-autorun-value", value[0],', '"cd-autorun-value", True,'),
    ("a second CD letter is accepted", "len(letters) == 1 and bool(good and drive)", "bool(letters and good and drive)"),
    ("another CD device's letter is accepted", "letters[0][1].group(2) == good[0][1] and", ""),
    ("the batch's letter is not compared", "== good[0][1] and letters[0][1].group(1) == drive.group(1)", "== good[0][1]"),
    ("the ATAPI drive's letter is not compared", "old.group(1) != drive.group(1) and", ""),
    ("the ATAPI medium's file is not checked", 'any(l.strip() == "RDC class rig CD" for l in com)', "True"),
    ("the NT 3.1 and 3.50 stick accepts another port's disk", "address.group(1) in late and int(address.group(2)) in port",
     "address.group(1) in late"),
    ("the NT 3.1 and 3.50 stick accepts another disk's address", "address.group(1) in late and int", "int"),
    ("the NT 3.1 and 3.50 stick accepts a discovery after removal", "range(first_slot + 1, min(first_removal, len(img)))",
     "range(0, len(img))"),
    ("the NT 3.1 and 3.50 stick ignores the late Scsidisk discovery", '"late-disk-class", bool(ours),', '"late-disk-class", True,'),
    ("IDE-only accepts an Atdisk letter", "link.group(2) not in ide_disks", "True"),
    ("IDE-only accepts a missing Atdisk owner", "any(slots[0] < disk < no_target[0] for disk in skipped)", "True"),
    ("IDE-only accepts a missing insertion acknowledgement",
     'any(line.endswith(" IDE-only stick plugged") for line in host)', 'bool(host or not host)'),
    ("the boot case accepts a class rescan", '"boot-disk-scan", not scans,', '"boot-disk-scan", True,'),
    ("the boot case's images read from files", 'if case == "msc-boot":\n', 'if False:\n'),
    ("the side never compared", "p is not None and p[1] == want,", "p is not None,"),
    ("a side that did not begin ignored", "out.append(yes(job, \"side-began\", not bad,",
     "out.append(yes(job, \"side-began\", True,"),
    ("the LUN count not read", "and int(m.group(6)) == luns]", "]"),
    ("the device's problem code not read", "return row[2] == 0 and (row[1] & DN_STARTED) != 0",
     "return (row[1] & DN_STARTED) != 0"),
    ("a pull with no tree after it", "bool(gone_tree) and not rows2", "not rows2"),
    ("a declared probe image with no lines", "probed = bool(pr) or bool(t.get(\"probe\"))", "probed = bool(pr)"),
    ("the DPC's IRQL not read", "c[1] == \"2\" if c[0] == \"dpc\" else c[1] in (\"0\", \"2\")", "True"),
    ("a declared 0xE9 log missing", "if img or t.get(\"log_e9\"):", "if img:"),
    ("U1's streams not read", "if re.search(r\"streamid [1-9]\", a)]", "]"),
    ("U2 with no command after", "out.append(yes(\"U2\", \"check-condition\", bool(later),",
     "out.append(yes(\"U2\", \"check-condition\", True,"),
    ("the firmware's commands counted", "        evs += boot[fw_end:]\n", "        evs += boot\n"),
    ("the boots' traces joined", "for text in t.get(\"traces\") or [t.get(\"trace\", \"\")]:",
     "for text in [t.get(\"trace\", \"\")]:"),
    ("the firmware's tag not read", "if not re.search(r\"\\btag %s\\b\" % FIRMWARE_TAG, a):", "if False:"),
    ("the UAS device's start not read", "out.append(yes(job, \"device-started\", bool(rows) and all(started(r) "
     "for r in rows),\n                   \"E0CM tree after the wait",
     "out.append(yes(job, \"device-started\", True,\n                   \"E0CM tree after the wait"),
    ("the content compare not read", "out.append(yes(job, \"content\", com_check(com, \"st1-content\"),",
     "out.append(yes(job, \"content\", True,"),
    ("the unit count not read", "len(units) == luns and all(started(r) for r in units)",
     "all(started(r) for r in units)"),
    ("N2's order not read", "any(i > gone[0] for i in slots)", "bool(slots)"),
    ("V4's late calls not read", "if k == \"ior-iop\" and v.get(\"dcb\") == dcb:", "if False:"),
    ("the host compare not read", "hc is not None and hc.get(\"equal\") is True", "hc is not None"),
    ("U2: the host's removal not read", "bool(cut.get(\"pulled\")) and cut.get(\"device\") == \"stdev\"", "True"),
    ("U2: the write not begun", "any(l.startswith(\"E0 NOTE inflight drive \") for l in com)", "True"),
    ("U2: a drive left", "com_check(com, \"uas-gone\"), com_line(com, \"uas-gone\")", "True, com_line(com, \"uas-gone\")"),
    ("U2: a started device left", "bool(t.get(\"tree\", {}).get(\"tree-gone\")) and not live", "True"),
    ("U2: a running service", "re.search(r\"STATE\\s*:\\s*1\\s+STOPPED\", sc_text)", "re.search(r\"STATE\", sc_text)"),
    ("F2: an ATA answer not the driver's", "p.get(\"error\") == \"04\" and p.get(\"status\") == \"51\" and \"id\" not in p",
     "True"),
    ("F2: SMART's version answered", "p.get(\"ioctl\") == \"0\" and p.get(\"err\") == str(SMART_NOT_SUPPORTED)", "True"),
    ("F2: an ATA command in QEMU's trace", "bad = [c for c in cmds if c in ATA_OPCODES]", "bad = []"),
    ("F2: the setting in the key", "bool(re.search(r\"RdcUsbUasNoAtaPassThrough\\s+REG_DWORD\\s+0x0*1\\b\", rq))", "True"),
    ("F2: the setting in the log", "yes(\"F2\", \"setting-logged\", last == 1,", "yes(\"F2\", \"setting-logged\", True,"),
    ("S5: the echo side's count", "any(int(m) >= expected_echo for m in re.findall(r\"echoed (\\d+) bytes\", t.get(\"echo\", \"\")))",
     "True"),
    ("S5: the pending read ended", "vcomm_gone_read(com),", "True,"),
    ("the NT pending read's error", "sr_has(com, r\"SR GONE-READ ok=0 error=[1-9]\\d* got=0 \")", "True"),
    ("overlapped payload matches", 'payload == ["SR OVL payload match=1"]', 'True'),
    ("CDC removal sequence", 'yes(job, "removal-sequence", ordered,', 'yes(job, "removal-sequence", True,'),
    ("CDC transfer checksums", r"sumgot=\1 bad=0 ms=", r"sumgot=[0-9a-f]{8} bad=0 ms="),
    ("CDC burst bound", "valid = ms <= 500", "valid = True"),
    ("CDC throughput", "ms > 0 and int(reading[3]) == size * 1000 // ms", "ms > 0"),
    ("CDC complete byte count", r"sent=%d got=%d sumsent=", r"sent=(?:%d|\d+) got=%d sumsent="),
    ("S5: the name refused with error 31", "sr_has(com, r\"SR GONE-REFUSED error=%d$\" % gone)", "True"),
    ("S5: the line requests' order on 98 and ME", "run_in(ftdi_line_states(trace), [(1, 1), (0, 1), (0, 0), (1, 0), (1, 1)])",
     "True"),
    ("the xHCI package's exit", "ok = bool(hits) and len(hits[-1]) == 4 and hits[-1][3] in WINPKG_OK", "ok = bool(hits)"),
    ("the xHCI package's exits that pass", "WINPKG_OK = (\"0\", \"3\")", "WINPKG_OK = (\"0\", \"3\", \"2\", \"4\")"),
    ("the serial device's start", "yes(job, \"device-started\", bool(rows) and all(started(r) for r in rows),\n"
     "                   \"E0CM tree after the session", "yes(job, \"device-started\", True,\n"
     "                   \"E0CM tree after the session"),
    ("a failed reading's exit","if any(c[\"verdict\"] == \"fail\" for c in checks):\n        return 1",
     "if False:\n        return 1"),
    ("a standard run without a native B3 marker", 'marker == "ST B3 native"', "True"),
    ("a native B3 without a replug", 'bool(cut and cut.get("replugged") is True)', "True"),
    ("a native B3 without a new start", "bool(removed and re.search(started, log[removed.end():], re.M | re.I))", "True"),
    ("a silent guest passed", "out.append(yes(job, \"no-fault\", not t.get(\"host\", {}).get(\"silent\") and "
     "t.get(\"ended\", False),\n                   \"the reading",
     "out.append(yes(job, \"no-fault\", t.get(\"ended\", False),\n                   \"the reading"),
]


def main():
    plain = "--plain" in sys.argv[1:]
    fails = run(load(), print)
    print("stochecks: %d failed" % len(fails))
    if fails or plain:
        return 1 if fails else 0
    with open(SRC, encoding="ascii") as f:
        text = f.read()
    missed = 0
    for what, old, new in ALTERED:
        if text.count(old) != 1:
            print("ALTERED %s: the text to alter is found %d times" % (what, text.count(old)))
            missed += 1
            continue
        caught = run(load(text.replace(old, new), "altered"), lambda s: None)
        print("%s  altered copy: %s (%d failure(s))" % ("CAUGHT" if caught else "MISSED", what, len(caught)))
        if not caught:
            missed += 1
    print("altered copies: %d of %d caught" % (len(ALTERED) - missed, len(ALTERED)))
    return 1 if missed else 0


if __name__ == "__main__":
    sys.exit(main())
