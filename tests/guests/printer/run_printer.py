"""Printer transport reading using the existing hosted class guest rig.

SPDX-License-Identifier: GPL-2.0-or-later
Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
The serial rig's file slots hold the printer image and transport probe.
These aliases are test-only; no serial session or spooler job is claimed.
Invoke only through the shared guest queue, with the ordinary class rig's
nt or w95 arguments and case ser-pl2303 or ser-ftdi respectively.
"""
import json
from pathlib import Path
import socket
import sys
import threading
import time

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent / 'winwdm'))
import run_clswdm as rig
from model import Printer, selftest as model_test

class PrinterPeer(threading.Thread):
    def __init__(self, port, path):
        super().__init__(daemon=True)
        self.port, self.path, self.stop = port, path, False
    def run(self):
        conn = None
        for _ in range(120):
            try:
                conn = socket.create_connection(('127.0.0.1', self.port), 5)
                break
            except OSError:
                if self.stop: return
                time.sleep(1)
        if conn is None: return
        conn.settimeout(None)
        with conn, (Path(self.path).parent / 'printer.jsonl').open('x') as trace:
            try: Printer(conn, trace).run()
            except (EOFError, ConnectionResetError, BrokenPipeError): pass

def outcome(com, events, rc):
    checks = {'harness_ended': rc == 0, 'probe': 'PR END failures 0' in com}
    for request in (0, 1, 2):
        checks['class_%d' % request] = any(e.get('event') == 'printer_control' and
            e.get('request') == request and e.get('status') == 0 for e in events)
    for direction in ('bulk_out', 'bulk_in'):
        checks[direction] = any(e.get('event') == direction and e.get('length', 0) > 0 for e in events)
    return checks

def finish(kind, a, rc, hashes):
    run = Path(a.run)
    com = rig.read(str(run / ('com1.log' if kind == 'nt' else 'run-serial.log')))
    path = run / ('chipemu.jsonl' if kind == 'nt' else 'printer.jsonl')
    events = [json.loads(x) for x in path.read_text().splitlines()] if path.exists() else []
    checks = outcome(com, events, rc)
    record = {'system': a.system, 'kind': kind, 'checks': checks, 'harness_exit': rc,
              'package': hashes, 'not_read': ['spooler job', 'physical printer output',
              'unplug during a job', 'sleep during a job']}
    (run / 'printer-result.json').write_text(json.dumps(record, indent=2))
    for name, passed in checks.items(): print(('PASS ' if passed else 'FAIL ') + name)
    return 0 if all(checks.values()) else 1

def configure():
    rig.CHIPEMU = str(HERE / 'model.py')
    rig.CASES['ser-pl2303']['hwid'] = r'USB\VID_1209&PID_0001'
    rig.CASES['ser-pl2303']['chip'] = 'printer'
    rig.Echo = PrinterPeer
    old_args = rig.w95_run_args
    def args(*a, **kw):
        return [x.replace('usb-serial,id=dev1,', 'usb-redir,id=dev1,') for x in old_args(*a, **kw)]
    rig.w95_run_args = args
    old_reg = rig.w95_setup_reg
    def registry(*a, **kw):
        return old_reg(*a, **kw).replace('VID_0403&PID_6001', 'VID_1209&PID_0001').replace('&REV_0400', '&REV_0100')
    rig.w95_setup_reg = registry
    old_instance = rig.w95_instance
    def instance(case, part=None):
        part = part or rig.w95_parts(case)[0]
        if part == 'ser':
            return r'USB\VID_1209&PID_0001\1'
        return old_instance(case, part)
    rig.w95_instance = instance
    rig.finish = finish

def selftest():
    model_test()
    events = [dict(event='printer_control', request=i, status=0) for i in (0, 1, 2)]
    events += [dict(event=x, length=27) for x in ('bulk_out', 'bulk_in')]
    assert all(outcome('PR END failures 0', events, 0).values())
    for i in range(len(events)):
        assert not all(outcome('PR END failures 0', events[:i] + events[i+1:], 0).values())
    assert not all(outcome('PR END failures 1', events, 0).values())
    assert not all(outcome('PR END failures 0', events, 2).values())
    configure()
    reg = rig.w95_setup_reg('ser-ftdi')
    assert 'VID_0403' not in reg
    assert r'[HKEY_LOCAL_MACHINE\Enum\USB\VID_1209&PID_0001\1]' in reg
    assert r'VID_1209&PID_0001\1-0000' not in reg
    assert rig.CASES['ser-pl2303']['hwid'] == r'USB\VID_1209&PID_0001'
    print('printer rig: all checks passed')

if __name__ == '__main__':
    if sys.argv[1:] == ['--self-test']:
        selftest()
    else:
        configure()
        sys.exit(rig.main())
