"""Host test of vidcheck.py: a made-up good reading for each system passes;
each line it rests on taken away, and altered copies, must fail. Run alone
(python test_vidcheck.py) or by run_vidg.py selftest."""

import sys

import vidcheck as vc


def yrows():
    return ["G YROW %d %s" % (r, "".join("%02x" % ((r * 7 + c * 3) & 0xff) for c in range(40)))
            for r in range(30)]


def good(system, w=160, h=120):
    com = ["E0 PHASE 1", "G STAGE ok=1 err=0 dest=x"]
    if system == "98se":
        com += ["G DRIVER service= ntmp=rdcuehci.sys problem=0 status=0000000a started=1 cr=0 desc=EHCI id=PCI\\X",
                "G FIND name=rdcuehci started=2 seconds=12"]
    com += ["G DRIVER service=rdcuvdu ntmp= problem=0 status=0000000a started=1 cr=0 desc=cam id=USB\\VID_046D&PID_094C&MI_00\\1",
            "G FIND name=rdcuvdu started=1 seconds=40",
            "G CAMNODE service=rdcuvdu ntmp= problem=0 status=0000000a started=1 cr=0 desc=cam id=USB\\VID_046D&PID_094C&MI_00\\1",
            "G SHOW camera_nodes=2 rdcuvdu_started=1",
            "G KS interface 0 service=rdcuvdu ntmp= started=1",
            "G KS filter=1 interfaces=2 ours=1 open_error=0",
            "G RANGE 0 YUY2 %dx%d sample=%d interval=333333" % (w, h, w * h * 2),
            "G KS ranges=38 yuy2=19 mjpg=19 other=0 asked=%dx%d advertised=1" % (w, h),
            "G KS INTERSECT ok=1 bytes=200 error=0 format=%dx%d bits=16 compression=32595559 sample=%d interval=333333"
            % (w, h, w * h * 2),
            "G KS PIN result=0 bytes=%d" % (w * h * 2)]
    for n in (1, 2, 3):
        com.append("G FRAME %d ok=1 data=%d expected=%d ms=900 fnv=0000000%d zero=10 ymin=16 ymax=200 ymean=90 "
                   "ydistinct=120 picture=%d drops=0 error=0" % (n, w * h * 2, w * h * 2, n, n))
        if n == 1:
            com += yrows()
    com += ["G KS STATE 1 ok=1 error=0", "G KS frames=3 good=3 plausible=3 changed=2 closed=1", "G KS PASS",
            "G END", "E0 END"]
    host = {"device": "brio", "libusb_ignored": 32, "libusb_other": [], "libusb_stopped": False}
    return {"com": com, "host": host, "ended": True}


def verdict_of(system, t, size=(160, 120)):
    rows = vc.evaluate(system, size, t)
    return vc.verdict(rows, t["ended"]), rows


def main():
    fails = 0

    def ok(name, cond):
        nonlocal fails
        print("%s  %s" % ("PASS" if cond else "FAIL", name))
        if not cond:
            fails += 1

    for system in ("98se", "2000", "xp"):
        v, rows = verdict_of(system, good(system))
        ok("%s: a good reading passes" % system, v == "PASS")
        ok("%s: the MJPEG row is not read" % system,
           any(r["check"] == "mjpeg" and r["verdict"] == "NOTREAD" for r in rows))
        t = good(system)
        needed = [i for i, l in enumerate(t["com"])
                  if l.startswith(("G STAGE", "G FIND", "G CAMNODE", "G SHOW", "G KS filter", "G KS ranges",
                                   "G KS INTERSECT", "G KS PIN", "G FRAME", "G KS frames", "G KS PASS",
                                   "G YROW 7", "G END"))]
        for i in needed:
            t2 = good(system)
            gone = t2["com"].pop(i)
            if gone.startswith("G END"):
                t2["ended"] = False
            v, _ = verdict_of(system, t2)
            ok("%s: without '%s' it does not pass" % (system, gone[:40]), v != "PASS")

    formats = [("UYVY", 16, "59565955", 38400),
               ("NV12", 12, "3231564e", 28800),
               ("I420", 12, "30323449", 28800),
               ("M420", 12, "3032344d", 28800),
               ("Y800", 8, "30303859", 19200)]
    for fourcc, bits, compression, sample in formats:
        t = good("2000")
        t["host"]["fourcc"] = fourcc
        t["com"] = [line.replace("YUY2", fourcc).replace("bits=16 compression=32595559",
                    "bits=%d compression=%s" % (bits, compression)).replace("38400", str(sample))
                    for line in t["com"]]
        ok(f"{fourcc}: exact format passes", verdict_of("2000", t)[0] == "PASS")
        wrong_range = dict(t, com=[line.replace(fourcc, "YUY2") if line.startswith("G RANGE ")
                                  else line for line in t["com"]])
        ok(f"{fourcc}: a YUY2 range fails", verdict_of("2000", wrong_range)[0] == "FAIL")
        t["com"] = [line.replace("compression=" + compression, "compression=32595559")
                    for line in t["com"]]
        ok(f"{fourcc}: a YUY2 intersection fails", verdict_of("2000", t)[0] == "FAIL")

    t = good("2000")
    t["host"]["fourcc"] = "BAD!"
    ok("unknown raw format fails", verdict_of("2000", t)[0] == "FAIL")

    alter = [
        ("the driver not started", "G FIND name=rdcuvdu started=1", "G FIND name=rdcuvdu started=0"),
        ("the filter another driver's", "ours=1", "ours=0"),
        ("the size not advertised", "advertised=1", "advertised=0"),
        ("another size intersected", "format=160x120", "format=320x240"),
        ("an MJPEG intersection", "compression=32595559", "compression=47504a4d"),
        ("the pin refused", "G KS PIN result=0", "G KS PIN result=87"),
        ("a short frame", "good=3", "good=2"),
        ("a blank frame", "plausible=3", "plausible=2"),
        ("a close failed", "closed=1", "closed=0"),
        ("the stage failed", "G STAGE ok=1", "G STAGE ok=0"),
    ]
    for name, old, new in alter:
        t = good("2000")
        t["com"] = [l.replace(old, new) for l in t["com"]]
        v, _ = verdict_of("2000", t)
        ok("altered: %s fails" % name, v == "FAIL")
    t = good("98se")
    t["com"] = [l.replace("name=rdcuehci started=2", "name=rdcuehci started=0") for l in t["com"]]
    ok("altered: 98 SE without rdcuehci started fails", verdict_of("98se", t)[0] == "FAIL")
    t = good("2000")
    t["host"]["libusb_other"] = ["b2: libusb_set_interface_alt_setting: -1 [IO]"]
    ok("altered: a libusb line other than the ignored one fails", verdict_of("2000", t)[0] == "FAIL")
    t = good("2000")
    t["host"]["libusb_stopped"] = True
    ok("altered: the libusb stop fails", verdict_of("2000", t)[0] == "FAIL")
    t = good("2000")
    t["com"] = [l for l in t["com"] if not l.startswith("G YROW")]
    ok("altered: no luma rows fails", verdict_of("2000", t)[0] == "FAIL")
    t = good("2000", 320, 240)
    ok("320x240: a good reading passes at its size", verdict_of("2000", t, (320, 240))[0] == "PASS")
    ok("320x240: read as 160x120 it fails", verdict_of("2000", t, (160, 120))[0] == "FAIL")
    print("test_vidcheck: %d failed" % fails)
    return fails


if __name__ == "__main__":
    sys.exit(1 if main() else 0)
