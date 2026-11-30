#!/usr/bin/env python3
"""Check the local WINUSB 1.4-pre video candidate and range map.

Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
"""
import argparse
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "arrival-audio"))
sys.dont_write_bytecode = True
import audio_arrival as aud  # noqa: E402

base = aud.base
PLAN = os.path.join(HERE, "video-files.json")
RANGE_MAP = os.path.join(HERE, "video-ranges.json")

# audio_arrival's engine functions read the plan and the maps by these names
aud.ENGINE_PLAN = PLAN
aud.ENGINE_MAP = RANGE_MAP
aud.MAPS = [RANGE_MAP]


def cmd_check(args):
    rc = aud.engine_check(args)
    for path in aud.MAPS:
        print("map: %s" % os.path.basename(path))
        m = base.read_json(path)
        sources = aud.read_sources(m)
        errs = aud.map_errors(m, sources)
        for e in errs:
            print("FAIL " + e)
        rc |= 1 if errs else 0
        rc |= base.range_check(m, sources)
    print("video arrival: %s" % ("FAILED" if rc else "0 failures"))
    return rc


def cmd_self_test(args):
    rc = aud.cmd_self_test(args)
    fails = 0
    plan = base.read_json(PLAN)
    if len(plan["files"]) != plan["count"] or len(set(f["source"] for f in plan["files"])) != plan["count"]:
        print("FAIL self-test: video-files.json does not list %d distinct files" % plan["count"])
        fails += 1
    for it in plan["files"]:
        for h in it["held"]:
            if not h.get("question") or not h.get("what"):
                print("FAIL self-test: a held range of %s with no question or no description" % it["source"])
                fails += 1
    m = base.read_json(RANGE_MAP)
    for r in m["ranges"]:
        if not r.get("class") or (not r.get("dest") and not r.get("place")):
            print("FAIL self-test: video-ranges.json %s %s lacks its class or place" % (r["source"], r["lines"]))
            fails += 1
    for e in m.get("edits", []):
        if not e.get("reason"):
            print("FAIL self-test: video-ranges.json edit %s %s lacks its reason" % (e["source"], e["lines"]))
            fails += 1
    print("video_arrival.py self-test: %d failures beyond audio_arrival.py's" % fails)
    return 1 if (rc or fails) else 0


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("command", choices=['check', 'make-src', 'report', 'self-test'])
    ap.add_argument("dests", nargs="*")
    args = ap.parse_args()
    return ({"check": cmd_check, "make-src": aud.cmd_make_src,
            "report": aud.cmd_report, "self-test": cmd_self_test})[args.command](args)


if __name__ == "__main__":
    sys.exit(main())
