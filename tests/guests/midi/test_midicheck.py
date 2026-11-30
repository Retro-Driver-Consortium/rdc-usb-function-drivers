"""Host tests of midicheck.py: a made-up reading for each system that must
pass, then altered copies that must not (and one line taken away at a
time). Standard library only; run as

  python tests/guests/midi/test_midicheck.py

or through `run_midig.py selftest`.
"""

import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
if HERE not in sys.path:
    sys.path.insert(0, HERE)
import midicheck as mc  # noqa: E402

COMMON = [
    "G PHASE 1 install",
    "G STAGE ok=1 err=0",
    "G WANT plug",
    "G PHASE1 END",
    "G PHASE 2 run",
    "G WANT plug",
    "G DEVICE service=rdcumidi ntmp= problem=0 status=00000008 started=1 cr=0 desc=USB MIDI (RDC) id=USB\\VID_1209&PID_0001\\5&2A3B",
    "G SVC name=rdcumidi image=\\SystemRoot\\system32\\drivers\\rdcumidi.sys",
    "G PORT IN 0: USB MIDI (RDC)",
    "G PORT OUT 0: USB MIDI (RDC)",
    "G PORTS in=1 out=1",
    "G LOOP received=354 expected=354 short=32 long=1 errors=0 outputDone=1",
    "G LOOP final=354 errors=0 cleanup=complete",
    "G LOOP PASS",
    "G STOP reset=0 ms=2013 close=0 closems=0 held=1",
    "G STOP PASS",
    "G POWER acpi=1 s3=1",
    "G POWER armed=1",
    "G POWER marked=1",
    "G WANT wake",
    "G SUSPEND",
    "G RESUMED",
    "G POWER resumed received=3 errors=0",
    "G POWER PASS",
    "G HOLD opened=1",
    "G WANT remove",
    "G HOLD gone=1 inclose=0 outclose=0 ms=12000 how=count after=1 closems=40",
    "G HOLD PASS",
    "G END",
]

# Windows 98 SE: the INF copied, no service registered by its Loader9x
# section, the devnode's own driver key holding NTMPDriver, and no ACPI.
COMMON9X = [
    "G PHASE 1 install",
    "G STAGE ok=1 err=0 dest=C:\\WINDOWS\\INF\\rdcumidi.inf",
    "G PHASE 2 run",
    "G WANT plug",
    "G PHASE 3 run",
    "G WANT plug",
    "G DEVICE service= ntmp=rdcumidi.sys problem=0 status=00000008 started=1 cr=0 desc=USB MIDI (RDC) id=USB\\VID_1209&PID_0001\\5&2A3B",
    "G PORT IN 0: USB MIDI (RDC)",
    "G PORT OUT 0: USB MIDI (RDC)",
    "G PORTS in=1 out=1",
    "G LOOP received=354 expected=354 short=32 long=1 errors=0 outputDone=1",
    "G LOOP final=354 errors=0 cleanup=complete",
    "G LOOP PASS",
    "G STOP reset=0 ms=2013 close=0 closems=0 held=1",
    "G STOP PASS",
    "G POWER acpi=0 s3=0",
    "G HOLD opened=1",
    "G WANT remove",
    "G HOLD gone=1 inclose=0 outclose=0 ms=12000 how=count after=1 closems=40",
    "G HOLD PASS",
    "G END",
]

_SUSPEND = ("G POWER acpi=", "G POWER armed=", "G POWER marked=", "G WANT wake", "G SUSPEND",
            "G RESUMED", "G POWER resumed ", "G POWER PASS")
NO_ACPI = [l for l in COMMON if not l.startswith(_SUSPEND)]
NO_ACPI.insert(NO_ACPI.index("G STOP PASS") + 1, "G POWER acpi=0 s3=0")
MANUAL = [l for l in COMMON if not l.startswith("G STAGE")]
# The STOP's held OUT and then the power leg: one input request the device
# held before the guest's power SysEx (ident 11, before the model's
# power_mark), its cancellation during the transition, and the note read
# back on the same streams after the resume (ident 12).
PM = {"event": "power_mark", "ident": 20, "endpoint": 2, "length": 8}
MODEL = [{"event": "held_out", "ident": 7}, {"event": "held_cancelled", "ident": 7},
         {"event": "bulk_in_request", "ident": 11, "length": 1024, "pending": 1},
         PM,
         {"event": "cancelled", "ident": 11, "endpoint": 0x82},
         {"event": "bulk_in", "ident": 12, "requested": 1024, "length": 3},
         {"event": "bulk_in_request", "ident": 13, "length": 256, "pending": 1},
         {"event": "cancelled", "ident": 13, "endpoint": 0x82},
         {"event": "stop_mark", "ident": 14},
         {"event": "disconnected"}]
MODEL_NO_POWER = [MODEL[0], MODEL[1], MODEL[-2], MODEL[-1]]
# The reviewer's reproduction: the request the device held is never
# cancelled; only the post-resume cleanup's own request (ident 12) is.
CLEANUP_ONLY = [MODEL[0], MODEL[1], MODEL[2], PM,
                {"event": "bulk_in", "ident": 11, "requested": 1024, "length": 3},
                {"event": "bulk_in_request", "ident": 12, "length": 256, "pending": 1},
                {"event": "cancelled", "ident": 12, "endpoint": 0x82},
                {"event": "disconnected"}]
# A cancellation of the right request, but after the resumed note: it is
# the cleanup's, not the power transition's.
LATE_CANCEL = [MODEL[0], MODEL[1], MODEL[2], PM,
               {"event": "bulk_in", "ident": 11, "requested": 1024, "length": 3},
               {"event": "cancelled", "ident": 11, "endpoint": 0x82},
               {"event": "disconnected"}]
# An earlier connection left an input request unsettled (the connection
# just ended); QEMU numbers packets per connection, so this boot's cancel
# can carry the same ident. Only this connection's request may count.
STALE = [MODEL[0], MODEL[1],
         {"event": "connected"},
         {"event": "bulk_in_request", "ident": 11, "length": 1024, "pending": 1},
         {"event": "connected"},
         PM,
         {"event": "cancelled", "ident": 11, "endpoint": 0x82},
         {"event": "bulk_in", "ident": 12, "requested": 1024, "length": 3},
         {"event": "disconnected"}]

# The same ident cancelled by an earlier connection, none by this one: the
# earlier connection's cancellation is not the power transition's.
OLD_CANCEL = [MODEL[0], MODEL[1],
              {"event": "connected"},
              {"event": "bulk_in_request", "ident": 11, "length": 1024, "pending": 1},
              {"event": "cancelled", "ident": 11, "endpoint": 0x82},
              {"event": "connected"},
              {"event": "bulk_in_request", "ident": 11, "length": 1024, "pending": 1},
              PM,
              {"event": "bulk_in", "ident": 12, "requested": 1024, "length": 3},
              {"event": "disconnected"}]


def made(system, manual=False):
    if system in ("98se", "me"):
        com, model, mark = COMMON9X, MODEL_NO_POWER, None
    elif system == "2000":
        com, model, mark = NO_ACPI, MODEL_NO_POWER, None
    else:
        com, model, mark = (MANUAL if manual else COMMON), MODEL, 3
    return {"com": list(com), "model": list(model), "host": {"removed": True, "power_mark": mark},
            "ended": True}


def rows(system, manual, t):
    return mc.evaluate(system, manual, t)


def verdict(system, manual, t):
    return mc.verdict(rows(system, manual, t), t["ended"])


ALLOW = ("G WANT ", "G PHASE ", "G PHASE1 ", "G POWEROFF")


def main():
    fails = []

    def ok(what, cond):
        print("%s  %s" % ("PASS" if cond else "FAIL", what))
        if not cond:
            fails.append(what)

    cases = (("98se", False), ("2000", False), ("xp", True), ("xp64", True))
    for system, manual in cases:
        t = made(system, manual)
        ok("%s%s: the made-up reading passes" % (system, " manual" if manual else ""),
           verdict(system, manual, t) == "PASS")
        v = {r["check"]: r["verdict"] for r in rows(system, manual, t)}
        ok("%s: the power row is %s" % (system, "NOTREAD without ACPI" if system in ("98se", "2000")
                                        else "read"), v["power"] == ("NOTREAD" if system in ("98se", "2000")
                                                                     else "PASS"))
        ok("%s: the INF-staging row is %s" % (system, "not read when picked by hand" if manual else "read"),
           v["inf-staged"] == ("NOTREAD" if manual else "PASS"))
        if system == "98se":
            ok("98se: the decorated [Manufacturer] line reads as accepted by the 9x-registered driver",
               v["98se-manufacturer"] == "PASS")
            ok("98se: no NT service is required",
               v["driver-service"] == "NOTREAD")

        # One line taken away at a time: every line that carries a reading
        # must matter. A line already in the list twice is skipped: taking
        # one copy away leaves the other.
        for line in t["com"]:
            if line.startswith(ALLOW) or t["com"].count(line) > 1:
                continue
            t2 = dict(t, com=[l for l in t["com"] if l != line], ended=t["ended"] and line != "G END")
            ok("%s: taking away %r fails a check" % (system, line[:60]),
               verdict(system, manual, t2) != "PASS")

    # A real device's port names carry the RDC mark without saying MIDI.
    t = made("2000", False)
    t["com"] = [l.replace("G PORT IN 0: USB MIDI (RDC)", "G PORT IN 0: UM-ONE (RDC)")
                 .replace("G PORT OUT 0: USB MIDI (RDC)", "G PORT OUT 0: UM-ONE (RDC)") for l in t["com"]]
    v = {r["check"]: r["verdict"] for r in rows("2000", False, t)}
    ok("2000: a real device's names, UM-ONE (RDC), are this driver's ports", v["port-name"] == "PASS")
    t = made("2000", False)
    t["com"] = [l.replace("G PORT IN 0: USB MIDI (RDC)", "G PORT IN 0: ThirdCo Port")
                 .replace("G PORT OUT 0: USB MIDI (RDC)", "G PORT OUT 0: ThirdCo Port") for l in t["com"]]
    v = {r["check"]: r["verdict"] for r in rows("2000", False, t)}
    ok("2000: a name holding the letters rdc without the mark is not this driver's port", v["port-name"] != "PASS")

    # On 2000 the ports stay listed while the streams are open: the
    # device's leaving read by its absence, the ports gone after the close.
    t = made("2000", False)
    t["com"] = [l.replace("how=count", "how=left") for l in t["com"]]
    ok("2000: the leaving read by the device's absence passes", verdict("2000", False, t) == "PASS")

    # 2000's MIDI path takes the SysEx at once: the close is the STOP timed.
    t = made("2000", False)
    t["com"] = [l.replace("G STOP reset=0 ms=2013 close=0 closems=0 held=1",
                          "G STOP reset=0 ms=10 close=0 closems=2011 held=0") for l in t["com"]]
    ok("2000: the close's STOP timed with the header done passes", verdict("2000", False, t) == "PASS")
    # A system that offers no standby: the power row is not read.
    t = made("xp", True)
    t["com"] = [l for l in t["com"] if not l.startswith(_SUSPEND) or l.startswith("G POWER acpi=")]
    t["com"] = [l.replace("G POWER acpi=1 s3=1", "G POWER acpi=1 s3=0") for l in t["com"]]
    v = {r["check"]: r["verdict"] for r in rows("xp", True, t)}
    ok("xp: no standby offered, the power row is NOTREAD for that reason",
       v["power"] == "NOTREAD" and "offers no standby" in
       [r for r in rows("xp", True, t) if r["check"] == "power"][0]["why"])

    # 2000 on QEMU's UHCI: the STOP rows are not read (the emulator keeps the
    # aborted OUT packet); on another controller a failed STOP still fails.
    t = made("2000", False)
    t["com"] = [l.replace("G STOP reset=0 ms=2013 close=0 closems=0 held=1",
                          "G STOP reset=0 ms=10 close=0 closems=5508 held=0").replace("G STOP PASS", "G STOP FAIL")
                for l in t["com"]]
    t["model"] = [e for e in t["model"] if e.get("event") not in ("held_cancelled", "stop_mark")]
    at = [i for i, l in enumerate(t["com"]) if l.startswith("G STOP reset=")][0]
    t["com"].insert(at, "G STOP marked=1")
    t2 = dict(t, controller="uhci")
    v = {r["check"]: r["verdict"] for r in rows("2000", False, t2)}
    ok("2000 on UHCI: the STOP rows not read, the reading passes otherwise",
       v["stop-returned"] == "NOTREAD" and v["stop-device-cancel"] == "NOTREAD" and
       verdict("2000", False, t2) == "PASS")
    t3 = dict(t2, com=[l.replace("G STOP reset=0 ms=10 close=0 closems=5508 held=0",
                                 "G STOP reset=1 ms=0 close=1 closems=0 held=0 open failed") for l in t2["com"]])
    ok("2000 on UHCI: a STOP whose port did not open still fails", verdict("2000", False, t3) != "PASS")
    t3 = dict(t2, model=[e for e in t2["model"] if e.get("event") != "held_out"])
    ok("2000 on UHCI: a STOP the device held nothing of still fails", verdict("2000", False, t3) != "PASS")
    t3 = dict(t2, com=[l for l in t2["com"] if not l.startswith("G STOP marked=")])
    ok("2000 on UHCI: a STOP with no boundary sent still fails", verdict("2000", False, t3) != "PASS")
    t2 = dict(t, controller="ohci")
    ok("2000 on OHCI: the failed STOP fails", verdict("2000", False, t2) != "PASS")
    ok("2000 with no controller named: the failed STOP fails", verdict("2000", False, t) != "PASS")

    # 2000 on QEMU's OHCI: no OUT reaches the device while it holds an input
    # request; the loop and STOP rows are not read, and only then.
    t = made("2000", False)
    t["com"] = [l.replace("G LOOP received=354", "G LOOP received=0").replace("final=354", "final=0")
                .replace("G STOP reset=0 ms=2013 close=0 closems=0 held=1", "G STOP reset=0 ms=0 close=0 closems=5508 held=0")
                .replace("G LOOP PASS", "G LOOP FAIL").replace("G STOP PASS", "G STOP FAIL") for l in t["com"]]
    t["model"] = [{"event": "bulk_in_request", "ident": 3}] + [e for e in t["model"] if e.get("event") not in ("held_out", "held_cancelled", "stop_mark")]
    t["com"].insert([i for i, l in enumerate(t["com"]) if l.startswith("G STOP reset=")][0], "G STOP marked=1")
    t2 = dict(t, controller="ohci")
    t3 = dict(t2, com=[l.replace("G STOP reset=0 ms=0 close=0 closems=5508 held=0", "G STOP reset=1 ms=0 close=1 closems=0 held=0 open failed") for l in t2["com"]])
    ok("2000 on OHCI with the STOP's port not opened: fails", verdict("2000", False, t3) != "PASS")
    v = {r["check"]: r["verdict"] for r in rows("2000", False, t2)}
    ok("2000 on OHCI with no OUT reaching the device: loop and STOP rows not read",
       v["loop"] == "NOTREAD" and v["stop-returned"] == "NOTREAD" and v["stop-device-cancel"] == "NOTREAD")
    t3 = dict(t2, model=t2["model"] + [{"event": "bulk_out", "ident": 4}])
    ok("2000 on OHCI with an OUT that reached the device: the loop fails", verdict("2000", False, t3) != "PASS")
    t3 = dict(t2, com=[l.replace("cleanup=complete", "cleanup=failed") for l in t2["com"]])
    ok("2000 on OHCI with the loop's cleanup failed: the loop fails", verdict("2000", False, t3) != "PASS")
    ok("2000 on UHCI with no OUT reaching the device: the loop fails", verdict("2000", False, dict(t, controller="uhci")) != "PASS")
    # XP: a stream the system closed with the departed device answers 6
    t = made("xp", True)
    t["com"] = [l.replace("G HOLD gone=1 inclose=0", "G HOLD gone=1 inclose=6") for l in t["com"]]
    ok("xp: the input close answering MMSYSERR_NODRIVER after the removal passes", verdict("xp", True, t) == "PASS")

    # Altered copies: each must fail.
    def altered(what, system, manual, com=None, model=None, host=None, ended=True):
        t = made(system, manual)
        if com is not None:
            t["com"] = com(t["com"])
        if model is not None:
            t["model"] = model
        if host is not None:
            t["host"] = host
        t["ended"] = ended
        ok("%s %s: fails" % (system, what), verdict(system, manual, t) != "PASS")

    def rep(old, new):
        return lambda com: [l.replace(old, new) for l in com]

    def nt_service_only(com):
        out = [l.replace("ntmp=rdcumidi.sys", "ntmp=") for l in com]
        at = [i for i, l in enumerate(out) if l.startswith("G PORT IN ")][0]
        out.insert(at, "G SVC name=rdcumidi image=\\SystemRoot\\system32\\drivers\\rdcumidi.sys")
        return out

    altered("the audio driver bound instead", "2000", False, com=rep("G DEVICE service=rdcumidi",
                                                                     "G DEVICE service=usbaudio"))
    altered("the device not started", "2000", False, com=rep("problem=0 status=00000008 started=1",
                                                              "problem=28 status=0 started=0"))
    altered("no service image", "2000", False,
            com=rep("image=\\SystemRoot", "x=\\SystemRoot"))
    altered("no output port", "2000", False, com=rep("G PORT OUT 0: USB MIDI (RDC)",
                                                     "G PORT OUT 0: Microsoft GS Wavetable SW Synth"))
    altered("only the system MIDI Mapper", "2000", False,
            com=rep("G PORT OUT 0: USB MIDI (RDC)", "G PORT OUT 0: Microsoft MIDI Mapper"))
    altered("a port name without the RDC mark", "2000", False,
            com=rep("G PORT IN 0: USB MIDI (RDC)", "G PORT IN 0: USB MIDI loopback"))
    altered("no PORTS line", "2000", False, com=rep("G PORTS in=1 out=1", "G PORTS"))
    altered("a note lost", "2000", False, com=rep("received=354", "received=353"))
    altered("an error counted", "2000", False, com=rep("errors=0", "errors=1"))
    altered("output not done", "2000", False, com=rep("outputDone=1", "outputDone=0"))
    altered("the final count lost", "2000", False, com=rep("final=354", "final=353"))
    altered("a final error counted", "2000", False,
            com=rep("G LOOP final=354 errors=0", "G LOOP final=354 errors=2"))
    altered("cleanup failed", "2000", False, com=rep("cleanup=complete", "cleanup=failed"))
    altered("no final line", "2000", False,
            com=lambda com: [l for l in com if not l.startswith("G LOOP final=")])
    altered("no loop PASS line", "2000", False, com=rep("G LOOP PASS", "G LOOP"))
    t = made("2000", False)
    t["com"] = [l.replace("held=1", "held=0") for l in t["com"]]
    ok("2000: the header done, the reset's STOP in time, passes (XP's path)", verdict("2000", False, t) == "PASS")
    altered("the header done and the close not timed", "2000", False,
            com=rep("ms=2013 close=0 closems=0 held=1", "ms=10 close=0 closems=0 held=0"))
    altered("the STOP returned too soon", "2000", False, com=rep("ms=2013", "ms=50"))
    altered("the STOP returned too late", "2000", False, com=rep("ms=2013", "ms=6001"))
    altered("the model saw no cancel", "2000", False, model=MODEL[:1])
    altered("only an earlier connection cancelled the ident", "xp", True, model=OLD_CANCEL)
    altered("the model held nothing", "2000", False, model=MODEL[1:])
    altered("the held transfer cancelled only after the STOP's boundary", "2000", False,
            model=[MODEL[0], MODEL[-2], MODEL[1]] + MODEL[2:-2] + MODEL[-1:])
    altered("no STOP boundary", "2000", False, model=MODEL[:-2] + MODEL[-1:])
    altered("the device was not removed", "2000", False, host={"removed": False, "power_mark": None})
    altered("the stream did not close", "2000", False, com=rep("inclose=0", "inclose=1"))
    altered("the close took too long", "2000", False, com=rep("ms=12000", "ms=31000"))
    altered("no hold PASS line", "2000", False, com=rep("G HOLD PASS", "G HOLD"))
    altered("the ports still listed after the close", "2000", False, com=rep("after=1", "after=0"))
    altered("no way the leaving was read", "2000", False, com=rep("how=count", "how=none"))
    altered("the streams' close took too long", "2000", False, com=rep("closems=40", "closems=45000"))
    altered("no SVC line", "2000", False, com=rep("G SVC name=rdcumidi", "G SVC"))
    altered("the reading did not end", "2000", False, ended=False)
    altered("a resume without the suspend", "xp", True, com=rep("G SUSPEND", "G SUSPENDED"))
    altered("the power line absent", "xp", True, com=rep("G POWER acpi=1 s3=1", "G POWER"))
    altered("the resumed note was not read", "xp", True,
            com=rep("G POWER resumed received=3", "G POWER resumed received=0"))
    altered("the guest did not arm before the suspend", "xp", True,
            com=rep("G POWER armed=1", "G POWER armed=0"))
    altered("the post-resume note failed", "xp", True, com=rep("G POWER PASS", "G POWER FAIL"))
    altered("no cancelled IN transfer after the suspend", "xp", True, model=MODEL[:2] + MODEL[4:])
    altered("only the cleanup cancelled the held request", "xp", True, model=CLEANUP_ONLY)
    altered("the cancellation came after the resumed note", "xp", True, model=LATE_CANCEL)
    altered("no input request was pending at the boundary", "xp", True,
            model=[MODEL[0], MODEL[1], PM] + MODEL[2:3] + MODEL[4:])
    altered("the model saw no power boundary", "xp", True, model=[e for e in MODEL if e is not PM])
    altered("the guest did not send the boundary", "xp", True,
            com=rep("G POWER marked=1", "G POWER marked=0"))
    altered("the boundary came after the cancellation", "xp", True,
            model=MODEL[:3] + MODEL[4:5] + [PM] + MODEL[5:])
    # The race the host's own mark had: the host read the request line
    # after the device had already cancelled the held request. The model's
    # boundary does not move with the host, so the reading still passes.
    for late in (None, 2, 5, 9):
        t = dict(made("xp", True), host={"removed": True, "power_mark": late})
        ok("xp: a host mark of %r, read early, late or never, changes nothing" % (late,),
           verdict("xp", True, t) == "PASS")
    altered("an earlier boot's request ident is not this boot's", "xp", True, model=STALE,
            host={"removed": True, "power_mark": 5})
    altered("98 SE did not bind the driver", "98se", False,
            com=rep("ntmp=rdcumidi.sys", "ntmp=usbaudio.sys"))
    altered("98 SE: the devnode never started", "98se", False,
            com=rep("problem=0 status=00000008 started=1", "problem=28 status=0 started=0"))
    altered("98 SE: no driver key value", "98se", False, com=rep("ntmp=rdcumidi.sys", "ntmp="))
    altered("98 SE: an NT service is not 9x evidence", "98se", False, com=nt_service_only)
    altered("the INF was not staged", "2000", False, com=rep("G STAGE ok=1", "G STAGE ok=0"))

    # The STOP bounds themselves.
    for ms, want in ((999, False), (1000, True), (3000, True), (3001, False)):
        com = [l.replace("ms=2013", "ms=%d" % ms) if l.startswith("G STOP") else l for l in NO_ACPI]
        t = dict(made("2000"), com=com)
        ok("a STOP of %d ms %s" % (ms, "passes" if want else "fails"),
           (verdict("2000", False, t) == "PASS") == want)

    for system in ("98se", "me", "2000", "xp", "xp64"):
        manual = system in ("xp", "xp64")
        for shape, driver in (("lone", "rdcumidi"), ("umtab", "rdcuaud"),
                              ("combo", "rdcuaud")):
            t = made(system, manual)
            t["shape"] = shape
            t["com"] = [l.replace("rdcumidi", driver) for l in t["com"]]
            ok("%s %s: expected %s binds" % (system, shape, driver),
               verdict(system, manual, t) == "PASS")
            wrong = "rdcumidi" if driver == "rdcuaud" else "rdcuaud"
            bad = dict(t, com=[l.replace(driver, wrong) for l in t["com"]])
            ok("%s %s: wrong driver rejected" % (system, shape),
               verdict(system, manual, bad) != "PASS")
            if system not in ("98se", "me"):
                bad = dict(t, com=[l.replace(driver + ".sys", wrong + ".sys") for l in t["com"]])
                ok("%s %s: correct service with wrong image rejected" % (system, shape),
                   verdict(system, manual, bad) != "PASS")

    t = made("2000")
    t["shape"] = "ump"
    t["com"].append("G UMP setting=1 ok=1 err=0")
    ump_events = [dict(event="alternate", interface=0, alternate=1),
                  dict(event="control", request=6, request_type=0x81, value=0x2601,
                       index=0, status=0, actual=18),
                  dict(event="ump_endpoint_discovery", filters=31),
                  dict(event="ump_function_discovery", block=255, filters=3)]
    t["model"] += ump_events
    ok("ump: setting readback and alternate-1 discovery pass", verdict("2000", False, t) == "PASS")
    for event in ump_events:
        bad = dict(t, model=[e for e in t["model"] if e is not event])
        ok("ump: missing %s fails" % event["event"], verdict("2000", False, bad) != "PASS")
    for changed in (dict(ump_events[1], status=4), dict(ump_events[1], index=1),
                    dict(ump_events[1], actual=5), dict(ump_events[0], alternate=0),
                    dict(ump_events[2], filters=0), dict(ump_events[3], block=1),
                    dict(ump_events[3], filters=0)):
        original = next(e for e in ump_events if e["event"] == changed["event"])
        bad = dict(t, model=[changed if e is original else e for e in t["model"]])
        ok("ump: wrong descriptor/alternate/discovery fields fail", verdict("2000", False, bad) != "PASS")
    for replacement in ("G UMP setting=0 ok=1 err=0", "G UMP setting=1 ok=0 err=5", "G UMP"):
        bad = dict(t, com=[l if not l.startswith("G UMP") else replacement for l in t["com"]])
        ok("ump: absent or failed setting readback fails", verdict("2000", False, bad) != "PASS")
    bad = dict(t, shape="not-a-shape")
    ok("unknown shape cannot silently use the legacy expectation", verdict("2000", False, bad) != "PASS")

    print("test_midicheck: %d failed" % len(fails))
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
