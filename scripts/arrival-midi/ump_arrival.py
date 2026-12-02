#!/usr/bin/env python3
"""WINUSB UMP arrival: candidate ranges, complete map and engine regions.
Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
"""
import argparse
import hashlib
import json
from pathlib import Path
import re
import sys
import midi_arrival as arrival

ROOT = Path(__file__).resolve().parents[2]


def function(text, name):
    match = re.search(r'^(?:static )?(?:BOOLEAN|void|ULONG|RDCUCL_STATUS) ' + name + r'\([^;{}]*\)\s*\{', text, re.M)
    if match is None:
        return []
    start = match.start()
    a = text.index('{', match.start())
    depth, b = 1, a + 1
    while depth:
        if text[b] == '{':
            depth += 1
        if text[b] == '}':
            depth -= 1
        b += 1
    return text[start:b].splitlines()


def check(altered=None):
    m = json.loads((Path(__file__).parent / 'ump-ranges.json').read_text())
    src = {f: arrival.candidate_bytes(m["candidate"] + "/" + f).decode("ascii").splitlines()
           for f in ('uavnd.h', 'usbaudio.c')}
    mp = arrival.Map(m, src)
    errors = mp.source_errors()
    for row in m['source_files']:
        raw = arrival.candidate_bytes(row['candidate'])
        errors += arrival.text_rule_errors(row['candidate'], raw)
        if hashlib.sha256(raw).hexdigest() != row['candidate_sha256']:
            errors.append('candidate hash: ' + row['candidate'])
    engine = (ROOT / 'src/class/midi/rdcumden.c').read_text()
    for dest in mp.dests():
        if dest in m['engine_regions']:
            got = function(engine, m['engine_regions'][dest])
        else:
            raw = (ROOT / dest).read_bytes()
            errors += arrival.text_rule_errors(dest, raw)
            got = raw.decode('ascii').splitlines()
        if altered and dest == altered:
            got = list(got)
            got[0] += ' altered'
        if got != mp.build(dest):
            errors.append('destination differs: ' + dest)
    for name, want in m['support'].items():
        if function(engine, name) != want:
            errors.append('support differs: ' + name)
    return errors, len(mp.dests())


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('command', choices=['check', 'self-test'])
    args = ap.parse_args()
    errors, count = check()
    if args.command == 'self-test':
        m = json.loads((Path(__file__).parent / 'ump-ranges.json').read_text())
        for dest in arrival.Map(m, {}).dests():
            bad, _ = check(dest)
            if not any(e == 'destination differs: ' + dest for e in bad):
                errors.append('alteration not caught: ' + dest)
        print('ump arrival altered destinations: %d checked' % count)
    for error in errors:
        print('FAIL ' + error)
    print('ump arrival: %d destinations, %d failures' % (count, len(errors)))
    return bool(errors)


if __name__ == '__main__':
    sys.exit(main())
