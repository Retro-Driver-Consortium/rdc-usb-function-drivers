"""Host test of audcheck.py: a made-up good reading for each system and
direction passes; each line it rests on taken away, and altered copies,
must fail. Run alone (python test_audcheck.py) or by run_audg.py selftest."""

import sys

import audcheck as ac


def good(system, direction):
    com = ["E0 PHASE 1", "G STAGE ok=1 err=0 dest=x"]
    if system == "98se":
        com += ["G SETUP98 helper=ready",
                "G DRIVER service= ntmp=rdcuehci.sys problem=0 status=0000000a started=1 cr=0 desc=EHCI id=PCI\\X",
                "G FIND name=rdcuehci started=2 seconds=12",
                "G SETUP98 wait=x4 ready=1 seconds=10"]
    else:
        com += ["G INSTALL model=USB Audio 2.0 device (RDC)",
                "G INSTALL ok=1 err=0 models=2 reboot=0 need=0"]
    com += ["G DRIVER service=rdcuaud ntmp= problem=0 status=0000000a started=1 cr=0 desc=x4 id=USB\\VID_041E&PID_3278&MI_03\\1",
            "G FIND name=rdcuaud started=1 seconds=40",
            "G SHOW device_nodes=4 rdcuaud_started=1",
            "G OUTDEV 0 name=USB Audio (RDC) formats=00000000 channels=2",
            "G INDEV 0 name=USB Audio (RDC) formats=00000000 channels=2",
            "G WAVE out=1 in=1 ours_out=1 ours_in=1",
            "G REC device=0 name=USB Audio (RDC) open=0 rate=48000 channels=2",
            "G REC prepare=0 add=0 start=0 done=1 bytes=960000 expected=960000 ms=31000 reset=0 unprepare=0 close=0",
            "G REC peak=13 rms=2.1 nonzero=4000 samples=480000"]
    if direction == "both":
        com += ["G PLAY device=0 name=USB Audio (RDC) open=0 rate=48000 channels=2",
                "G PLAY begin bytes=960000 prepare=0 write=0",
                "G PLAY wait ms=5000 position=100000",
                "G PLAY end done=1 ms=40000 reset=0 unprepare=0 close=0"]
    com += ["G END"]
    return {"com": com, "host": {"libusb_ignored": 32, "libusb_other": [], "libusb_stopped": False,
                                 "play_stall": None}, "ended": True}


def verdict_of(system, direction, t):
    rows = ac.evaluate(system, direction, t)
    return ac.verdict(rows, t["ended"]), rows


def main():
    fails = 0

    def ok(name, cond):
        nonlocal fails
        print("%s  %s" % ("PASS" if cond else "FAIL", name))
        if not cond:
            fails += 1

    for system in ("98se", "xp"):
        for direction in ("rec", "both"):
            name = "%s %s" % (system, direction)
            v, rows = verdict_of(system, direction, good(system, direction))
            ok("%s: a good reading passes" % name, v == "PASS")
            ok("%s: the recorded signal is not judged" % name,
               any(r["check"] == "record-signal" and r["verdict"] == "NOTREAD" for r in rows))
            t = good(system, direction)
            needed = [i for i, l in enumerate(t["com"]) if not l.startswith(("E0 ", "G DRIVER", "G OUTDEV",
                                                                              "G INDEV", "G SHOW", "G REC peak",
                                                                              "G PLAY wait", "G INSTALL model"))]
            for i in needed:
                t2 = good(system, direction)
                gone = t2["com"].pop(i)
                if gone == "G END":
                    t2["ended"] = False
                v2, rows2 = verdict_of(system, direction, t2)
                ok("%s: without '%s' it does not pass" % (name, gone[:40]), v2 != "PASS")
                if gone == "G SETUP98 helper=ready":
                    ok("%s: missing helper fails setup-98se" % name,
                       any(r["check"] == "setup-98se" and r["verdict"] == "FAIL" and
                           r["why"] == "no G SETUP98 helper=ready line" for r in rows2))
            alters = [("G REC prepare=0 add=0 start=0 done=1", "G REC prepare=0 add=0 start=0 done=0"),
                      ("bytes=960000 expected", "bytes=100000 expected"),
                      ("ms=31000 reset=0 unprepare=0 close=0", "ms=31000 reset=0 unprepare=0 close=5"),
                      ("ours_in=1", "ours_in=0"),
                      ("G FIND name=rdcuaud started=1", "G FIND name=rdcuaud started=0")]
            if direction == "both":
                alters += [("G PLAY end done=1", "G PLAY end done=0"), ("write=0", "write=11"),
                           ("G PLAY device=0 name=USB Audio (RDC) open=0", "G PLAY device=0 name=USB Audio (RDC) open=4")]
            for old, new in alters:
                t2 = good(system, direction)
                t2["com"] = [l.replace(old, new) for l in t2["com"]]
                v2, _ = verdict_of(system, direction, t2)
                ok("%s: '%s' fails" % (name, new[:40]), v2 == "FAIL")
            t2 = good(system, direction)
            t2["host"]["libusb_other"] = ["b2: libusb_set_interface_alt_setting: -1 [IO]"]
            ok("%s: another libusb line fails" % name, verdict_of(system, direction, t2)[0] == "FAIL")
            if direction == "both":
                t2 = good(system, direction)
                t2["host"]["play_stall"] = "the guest silent 61 s with its tone's OUT transfer outstanding (b2)"
                ok("%s: a stalled tone fails" % name, verdict_of(system, direction, t2)[0] == "FAIL")
    for system, stack, controller in (("xp", "rdc-xhci", "rdcuxhci"), ("98se", "xhci98", "xhci98")):
        t = good(system, "rec")
        t["com"] = [l for l in t["com"] if not l.startswith("G FIND name=rdcuehci ")]
        t["com"].append("G FIND name=%s started=1 seconds=1" % controller)
        if stack == "rdc-xhci":
            for check, device_id in (("root-hub-started", ac.RDC_ROOT_HUB),
                                     ("composite-started", ac.RDC_X4_PARENT)):
                prefix = "G FIND id=" + device_id + " "
                rows = ac.evaluate(system, "rec", t, stack)
                ok("XP xHCI: %s fails without a device check" % check,
                   any(r["check"] == check and r["verdict"] == "FAIL" for r in rows))
                t["com"] += [prefix + "started=1 seconds=0"]
                broken = dict(t, com=t["com"] + [prefix + "started=0 seconds=120"])
                rows = ac.evaluate(system, "rec", broken, stack)
                ok("XP xHCI: %s fails when the last check reports stopped" % check,
                   any(r["check"] == check and r["verdict"] == "FAIL" for r in rows))
        if system == "98se":
            t["com"] = [l.replace("name=rdcuaud", "name=uac2wdm").replace("USB Audio (RDC)", "Sound Blaster X4 (wdm-free)")
                        for l in t["com"]]
        rows = ac.evaluate(system, "rec", t, stack)
        ok(stack + ": a good xHCI reading passes", ac.verdict(rows, True) == "PASS")
        for check, prefix in (("xhci-started", "G FIND name=" + controller),
                              ("driver-started", "G FIND name=" + ("uac2wdm" if system == "98se" else "rdcuaud")),
                              ("record", "G REC device=")):
            broken = dict(t, com=[l for l in t["com"] if not l.startswith(prefix)])
            rows = ac.evaluate(system, "rec", broken, stack)
            ok(stack + ": missing evidence fails " + check,
               any(r["check"] == check and r["verdict"] == "FAIL" for r in rows))
    for lines, why in (
        (["G SETUP98 blocked title=Unexpected setup question", "G SETUP98 fail=dialog-timeout"],
         "Unexpected setup question"),
        (["G SETUP98 fail=probe-version"], "rebuild"),
        (["G SETUP98 blocked title=Earlier timeout", "G SETUP98 fail=helper-error"], "helper-error"),
        (["G USAGE audgd show", "G AUDIO probes=skipped reason=setup-dialog"], "rebuild"),
    ):
        t = good("98se", "both")
        t["com"] += lines
        v, rows = verdict_of("98se", "both", t)
        ok("98se: setup failure reports %s" % why, v == "FAIL" and
           any(r["check"] == "setup-98se" and r["verdict"] == "FAIL" and why in r["why"] for r in rows))
    print("test_audcheck: %d failed" % fails)
    return fails


if __name__ == "__main__":
    sys.exit(1 if main() else 0)
