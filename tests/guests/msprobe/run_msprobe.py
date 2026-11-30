"""The storage probe on Windows 98 and ME (design record 0027, section 5,
U1 to U8; design record 0034, sections 2.9 and 2.12): the probe build of
rdcumsc.sys and of its port driver file rdcumsio.pdr (scripts/build-msfe.ps1
-Probe) installed on an overlay of an installed Windows 98 Second Edition or
ME, QEMU's USB storage devices put on the in-box UHCI stack, and each
crossing between the I/O Supervisor, the port driver file and the image
read from QEMU's debug console. See README.md.

  python run_msprobe.py leg --leg disk|scsi|bios --system 98se|me
         --base <image> --pkg <folder> --e0cm <E0CM.EXE> --run <folder>
         --windows <rdc-usb-windows> [--cdimage <iso>] [--qemu <exe>] [--port N]
  python run_msprobe.py check --run <folder>
  python run_msprobe.py selftest --windows <rdc-usb-windows> [--work <folder>]

The rig is rdc-usb-windows's reading E0 (tests/guests/run_e0.py, its poller,
its answers to the dialogs, its guest helpers), imported from a checkout of
that repository and only read; what is its own is the controller, the
devices, the leg's guest batch file, the test INF and the checks.
"""

import argparse
import hashlib
import json
import os
import random
import re
import shutil
import struct
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
GUEST = os.path.join(HERE, 'guest')
INF = os.path.join(HERE, 'RDCUMSP.INF')
CINF = os.path.join(HERE, 'RDCUMSPC.INF')

LEGS = {'disk': 'MPDISK.BAT', 'scsi': 'MPSCSI.BAT', 'bios': 'MPBIOS.BAT'}
SYSTEMS = ('98se', 'me')
SERIAL = 'MSPROBE0001'

# IOR functions of the Windows 95 DDK's INC32\IOR.H, by number, for the
# record's tables (names only; the side's own constants are rdcumsip.h's).
IOR_NAMES = {0: 'READ', 1: 'WRITE', 2: 'VERIFY', 3: 'CANCEL', 4: 'WRITEV', 5: 'MEDIA_CHECK',
             6: 'MEDIA_CHECK_RESET', 7: 'LOAD_MEDIA', 8: 'EJECT_MEDIA', 9: 'LOCK_MEDIA',
             10: 'UNLOCK_MEDIA', 11: 'REQUEST_SENSE', 12: 'COMPUTE_GEOM', 13: 'GEN_IOCTL',
             14: 'FORMAT', 15: 'SCSI_PASS_THROUGH', 16: 'CLEAR_QUEUE', 17: 'DOS_RESET',
             18: 'SCSI_REQUEST', 0x22: 'SET_WRITE_STATUS', 0x23: 'RESTART_QUEUE', 0x24: 'ABORT_QUEUE',
             0x25: 'SPIN_DOWN', 0x26: 'SPIN_UP', 0x27: 'FLUSH_DRIVE', 0x28: 'FLUSH_DRIVE_AND_DISCARD',
             0x29: 'FSD_EXT', 0x2A: 'FLOPTICAL_MODE_SENSE', 0x2B: 'IDE_PASS_THROUGH',
             0x2C: 'FLOPTICAL_INQUIRY', 0x2D: 'ENUMERATE_DEVICES', 0x2E: 'ASYNCHRONOUS_DRIVE_SPINUP'}


def load_windows(path):
    g = os.path.join(os.path.abspath(path), 'tests', 'guests')
    if not os.path.exists(os.path.join(g, 'run_e0.py')):
        raise SystemExit('no tests/guests/run_e0.py in ' + path)
    if g not in sys.path:
        sys.path.insert(0, g)
    import run_e0           # noqa: E402
    import qemuguest        # noqa: E402
    import screens          # noqa: E402
    guard_dialogs(screens)
    return run_e0, qemuguest, g


# ------------------------------------------------- the dialogs, guarded

def title_colour(c):
    # the active title colour of rdc-usb-windows's screens.titlebar
    return c[0] < 60 and c[2] > 100 and c[2] > c[1]


def face_colour(c):
    # the grey face of a 98 SE or ME dialog (192,192,192 in the palette,
    # a few steps off in QEMU's screen)
    return min(c) >= 170 and max(c) <= 225 and max(c) - min(c) <= 24


def guarded_titlebar(s):
    """An active title bar (y, x0, x1) as rdc-usb-windows's screens.titlebar
    finds one (a run of at least 100 pixels of the title colour), taken only
    where the row above that run is mostly not of the title colour, so that
    a window's frame lies above it. A desktop painted navy or blue (98 SE
    showed one at a later start of reading 16) is of the title colour row
    after row and is no title bar; the rig answered it as a wizard and then
    typed into the poller's own window."""
    for y in range(1, s.h - 40):
        x = 0
        while x < s.w:
            if not title_colour(s.px(x, y)):
                x += 1
                continue
            a = x
            while x < s.w and title_colour(s.px(x, y)):
                x += 1
            b = x - 1
            if b - a + 1 >= 100:
                above = sum(1 for xx in range(a, b + 1) if title_colour(s.px(xx, y - 1)))
                if above * 5 < b - a + 1:
                    return y, a, b
    return None


def face_share(s, y0, x0, x1):
    """The share of a 4-pixel grid under a title bar (120 rows down) that is
    a dialog's grey face. The wizard, the file copy and the boxes are mostly
    grey; a console window (black), Explorer (white) are not."""
    n = m = 0
    for y in range(y0 + 20, min(s.h, y0 + 140), 4):
        for x in range(x0, x1 + 1, 4):
            m += 1
            if face_colour(s.px(x, y)):
                n += 1
    return float(n) / m if m else 0.0


def guard_dialogs(screens):
    """rdc-usb-windows's screens.dialog98, which every look of its Watcher and
    run_e0 calls through the module, replaced for this rig by one that sees
    a dialog only under a title bar with a frame above it and a grey face
    below it; otherwise its answers are the same ('wizard', 'copy-files',
    'box', 'other', 'unknown'). Keys the rig sends to a window that is no
    dialog reach whatever has the focus: in reading 16 they reached the
    poller's CHOICE, which then did not return."""
    if getattr(screens, 'msprobe_guarded', False):
        return

    def dialog98(s):
        if s is None:
            return 'unknown'
        t = guarded_titlebar(s)
        if t is None:
            return 'other'
        y, x0, x1 = t
        if y > s.h - 60:
            return 'other'
        if face_share(s, y, x0, x1) < 0.35:
            return 'other'
        white = screens.white_field(s, y, x0, x1)
        if white and screens.teal_left(s, y, x0, x1) < 1500:
            return 'copy-files'
        if x1 - x0 + 1 >= 420:
            return 'wizard'
        if white:
            return 'copy-files'
        return 'box'

    screens.dialog98 = dialog98

    # The system's own messages in text mode ("Disk Write Error ... Press
    # any key to continue", which a write to a pulled stick meets): the
    # Watcher acts only on a screen that reads the same at two looks in a
    # row, and the text cursor's blinking makes these differ, so it never
    # answered them (reading 17 waited on one). Answered here with Escape
    # once two looks in a row show one, as the passing readings of
    # rdc-usb-windows's rigs answered them.
    look9x = screens.Watcher.look9x

    def look9x_guarded(self, s):
        if blue_message(s):
            self.msprobe_messages = getattr(self, 'msprobe_messages', 0) + 1
            if self.msprobe_messages >= 2:
                self.msprobe_messages = 0
                name = self.keep(s, 'message')
                screens.q.send_chord(self.port, 'esc')
                self.log('9x message: Escape (%s)' % name)
                time.sleep(3)
            return
        self.msprobe_messages = 0
        look9x(self, s)

    screens.Watcher.look9x = look9x_guarded
    screens.msprobe_guarded = True


def blue_message(s):
    """A screen of the system's text-mode messages: 80 by 25 characters of
    9 by 16 pixels (720 by 400), at least 60 per cent of an 8-pixel grid
    the message's blue, and a grey band (the message's title or a box)."""
    if s is None or (s.w, s.h) != (720, 400):
        return False
    n = m = grey = 0
    for y in range(4, s.h, 8):
        for x in range(4, s.w, 8):
            c = s.px(x, y)
            m += 1
            if c[0] < 40 and c[1] < 40 and c[2] > 120:
                n += 1
            elif min(c) >= 150 and max(c) <= 200 and max(c) - min(c) <= 10:
                grey += 1       # the text mode's light grey, 168,168,168 in QEMU
    return n * 10 >= m * 6 and grey >= 10


def text_rows(dump):
    """QEMU's 'xp /2000hx 0xb8000' (80 by 25 words of character and
    attribute) as 25 rows: each the 80 characters (others than printable
    ASCII as '.'), then ' | ' and the attributes as 80 hex pairs."""
    words = []
    for line in dump.splitlines():
        if ':' not in line:
            continue
        for t in line.split(':', 1)[1].split():
            if t.startswith('0x'):
                words.append(int(t, 16))
    rows = []
    for r in range(25):
        w = words[r * 80:(r + 1) * 80]
        ch = ''.join(chr(x & 0xFF) if 32 <= (x & 0xFF) < 127 else '.' for x in w)
        at = ''.join('%02x' % (x >> 8) for x in w)
        rows.append(ch.ljust(80) + ' | ' + at)
    return rows


def sha256(path):
    h = hashlib.sha256()
    with open(path, 'rb') as f:
        for b in iter(lambda: f.read(1 << 20), b''):
            h.update(b)
    return h.hexdigest()


# ---------------------------------------------------------------- the checks

PROBE = re.compile(r'msprobe: (\S+)(.*)$')
KV = re.compile(r'(\w+)=(\S+)')


def parse_probe(text):
    """Every line of the probe and of the image in a debug console's text,
    in order: (kind, dict of its values, the line). kind is the probe's
    word after 'msprobe:', or 'image' for the image's own lines (rdcums*)."""
    out = []
    for raw in text.splitlines():
        line = raw.strip().replace('\x00', '')
        m = PROBE.search(line)
        if m:
            kind = m.group(1)
            vals = dict(KV.findall(m.group(2)))
            if kind == 'ctx':
                parts = m.group(2).split()
                vals['where'] = parts[0] if parts else ''
            elif kind in ('isp', 'bios-walk') and m.group(2).split() and '=' not in m.group(2).split()[0]:
                vals['what'] = m.group(2).split()[0]
            out.append((kind, vals, line))
        elif 'rdcums' in line:
            out.append(('image', {}, line))
    return out


def hexv(v):
    try:
        return int(v, 16)
    except (TypeError, ValueError):
        return None


def decv(v):
    try:
        return int(v, 10)
    except (TypeError, ValueError):
        return None


def area(addr):
    """Where a linear address of Windows 9x lies (inferred from its value)."""
    if addr is None:
        return 'none'
    if addr == 0:
        return 'zero'
    if addr >= 0xC0000000:
        return 'system'
    if addr >= 0x80000000:
        return 'shared'
    if addr >= 0x00400000:
        return 'private'
    return 'low'


# The side's trace lines of a DCB configured and unconfigured (rdcumsis.c).
CONFIGURED = re.compile(r'rdcumsis: unit \d+: its DCB ([0-9a-f]{8}) configured')
UNCONFIGURED = re.compile(r'rdcumsis: unit \d+: its DCB ([0-9a-f]{8}) unconfigured')


def check(checks, name, ok, why, unknown):
    checks.append({'check': name, 'unknown': unknown,
                   'verdict': 'pass' if ok is True else ('fail' if ok is False else 'not_read'), 'why': why})


SYSTEM_VERSION = {'98se': '4.10.2222', 'me': '4.90.3000'}


def evaluate(leg, system, boots, com1, os_text='', host=None):
    """The checks of a reading from each boot's debug console text (boots:
    list of (tag, text)), the COM1 lines (com1: list), the guest's version
    block (os_text: the 'os' and 'ver' logs it sent) and what the host did
    (host: the cut's timing). Returns (checks, facts). A check is 'pass',
    'fail' or 'not_read' (the reading did not get to it), each with its
    unknown of record 0027 and the reason; facts['clauses_not_read'] names
    each clause of an unknown that no check of the leg reads."""
    checks = []
    host = host or {}
    facts = {'leg': leg, 'system': system}
    clauses = []
    facts['clauses_not_read'] = clauses
    per = [(tag, parse_probe(text)) for tag, text in boots]
    allp = [p for _, ps in per for p in ps]

    def com(prefix):
        return [l for l in com1 if l.startswith(prefix)]

    def passed(name):
        hits = com('E0 CHECK %s ' % name)
        if not hits:
            return None
        return hits[-1].split()[3] == 'PASS'

    # the install
    for c in ('install-sys', 'install-inf', 'install-pdr', 'install-cinf'):
        check(checks, c, passed(c), (com('E0 CHECK %s ' % c) or ['not run'])[-1], '-')

    # the image bound and its side chosen
    plat =[l for k, _, l in allp if k == 'image' and 'platform facts' in l]
    facts['platform_lines'] = plat
    side = [v for k, v, _ in allp if k == 'side']
    check(checks, 'image-bound', bool(plat) if com('E0 PHASE 2') else None,
          plat[0] if plat else 'no "rdcumswd: platform facts" line on port 0xE9', 'U1')
    check(checks, 'side-ios', (bool(side) and all(l.endswith('upper side ios') for l in plat))
          if plat else None, 'msprobe side lines: %d; platform lines %s' % (len(side), plat), 'U1')

    # U1: the port driver file loaded by the I/O Supervisor for a unit's
    # child devnode and registered, the side's table found, AEP_INITIALIZE
    # of the child's devnode taken by the side (record 0034, section 2.12)
    reg = [v for k, v, _ in allp if k == 'pdr-register']
    facts['register'] = reg
    kids = [v for k, v, _ in allp if k == 'child']
    facts['children'] = kids
    if reg:
        check(checks, 'u1-pdr-registered', all(hexv(v.get('a')) in (1, 2) for v in reg),
              'the port driver file\'s IOS_Register result(s) %s (1 DRP_REMAIN_RESIDENT, 2 DRP_MINIMIZE)'
              % [v.get('a') for v in reg], 'U1')
    else:
        check(checks, 'u1-pdr-registered', False if kids and leg == 'disk' else None,
              'no line of the port driver file\'s registration; %d child(ren) made' % len(kids), 'U1')
    tables = [v for k, v, _ in allp if k == 'pdr-side']
    check(checks, 'u1-side-table', any(hexv(v.get('a')) for v in tables) if (tables or reg) else None,
          'the side\'s table as the port driver file got it: %s' % [v.get('a') for v in tables], 'U1')
    inits = [v for k, v, _ in allp if k == 'aer-init' and 'rec' in v]
    facts['aep_initialize'] = inits
    answers = [v for k, v, _ in allp if k == 'aer-answer']
    facts['aep_answers'] = [(decv(v.get('func')), v.get('result')) for v in answers]
    took = [v for v in answers if decv(v.get('func')) == 0 and v.get('result') == '0']
    check(checks, 'u1-aep-initialize', (len([v for v in inits if hexv(v.get('rec'))]) >= len(took) >= 1) if reg else None,
          'AEP_INITIALIZE devnode(s) and their units %s; %d taken'
          % ([(v.get('devnode'), v.get('rec')) for v in inits], len(took)), 'U1')
    images = {}
    for tag, ps in per:
        images[tag] = [v.get('image') for k, v, _ in ps if k == 'side']
    facts['images_per_boot'] = images
    multi = {t: i for t, i in images.items() if len(i) > 1}
    if leg == 'disk':
        check(checks, 'u1-image-kept', (not multi) if any(images.values()) else None,
              'DriverEntry of the side more than once in a boot: %s' % multi if multi
              else 'one image per boot: %s' % images, 'U1')

    # U2: the DCB made at run time and given a letter (in the bios leg only
    # when the side did not leave the stick to the real-mode mapper)
    isp = {}
    for k, v, _ in allp:
        if k == 'isp':
            isp.setdefault(v.get('what'), []).append(v)
    facts['isp'] = {w: [x.get('result') for x in l] for w, l in isp.items()}
    left_rmm = leg == 'bios' and any(k == 'bios-match' for k, _, _ in allp)
    rel = [v for k, v, _ in allp if k == 'bus-relations']
    check(checks, 'u2-child-made', (all(hexv(v.get('status')) == 0 for v in kids) and
                                    any(decv(v.get('children')) for v in rel)) if kids else
          (False if plat and side and com('E0 PHASE 2') else None),
          'child device(s) made %s; bus relations answered with %s child(ren)'
          % ([v.get('status') for v in kids], [v.get('children') for v in rel]), 'U2')
    mark = len(checks)
    # the unit answered at AEP_DEVICE_INQUIRY, the DCB the I/O Supervisor
    # makes configured with the side's calldown and taken as the unit's
    inq = [v for v in answers if decv(v.get('func')) == 6]
    taken = [v for v in inq if v.get('result') == '0']
    filled = [v for k, v, _ in allp if k == 'dcb-fill']
    facts['inquiry'] = {'answers': [v.get('result') for v in inq], 'filled': len(filled)}
    check(checks, 'u2-inquiry-answered', (len(taken) >= 1 and len(filled) == len(taken)) if reg else None,
          'AEP_DEVICE_INQUIRY answers %s; %d inquiry DCB(s) filled' % ([v.get('result') for v in inq],
                                                                       len(filled)), 'U2')
    ins = isp.get('insert-calldown', [])
    check(checks, 'u2-insert-calldown', (all(x.get('result', '0') == '0' for x in ins) and len(ins) >= len(taken))
          if ins else (False if taken else None),
          'ISP_INSERT_CALLDOWN results %s (none: held already) for %d unit(s) answered'
          % ([x.get('result') for x in ins], len(taken)), 'U2')
    conf = [m.group(1) for k, _, l in allp if k == 'image' for m in [CONFIGURED.search(l)] if m]
    facts['configured'] = conf
    check(checks, 'u2-dcb-configured', (len(conf) >= len(taken)) if taken or conf else None,
          'DCB(s) configured and taken for %d unit(s) answered: %s' % (len(taken), conf), 'U2')
    if left_rmm:
        del checks[mark:]
        clauses.append('U2 in the bios leg: the stick was left to the real-mode mapper, no DCB of the side made')
    if leg == 'disk':
        for c in ('stick-write', 'stick-read', 'big'):
            check(checks, 'u2-' + c, passed(c), (com('E0 CHECK %s ' % c) or ['not run'])[-1], 'U2')

    silent = host.get('silent')
    facts['silent'] = silent
    if silent:
        check(checks, 'guest-alive', False, 'COM1 silent for %s s from %s; QEMU stopped by the rig' % (
            silent.get('seconds'), silent.get('after')), '-')

    # U3: the end of a DCB with its child devnode, the last device removed
    # and one attached again
    if leg == 'disk':
        unconf = [(i, m.group(1)) for i, (k, _, l) in enumerate(allp) if k == 'image'
                  for m in [UNCONFIGURED.search(l)] if m]
        gone = [v for k, v, _ in allp if k == 'child-deleted']
        facts['unconfigured'] = [d for _, d in unconf]
        facts['children_deleted'] = gone
        check(checks, 'u3-dcb-unconfigured', bool(unconf) if com('E0 PHASE 2.2') else None,
              'DCB(s) the I/O Supervisor unconfigured %s' % [d for _, d in unconf], 'U3')
        check(checks, 'u3-child-deleted', bool(gone) if com('E0 PHASE 2.2') else None,
              'child device(s) deleted %s' % [v.get('pdo') for v in gone], 'U3')
        late = []
        for i, d in unconf:
            for k2, v2, l2 in allp[i + 1:]:
                if k2 == 'ior-iop' and v2.get('dcb') == d:
                    late.append(l2)
                if k2 == 'image' and CONFIGURED.search(l2) and CONFIGURED.search(l2).group(1) == d:
                    break
        check(checks, 'u3-no-call-after-unconfig', (not late) if unconf else None,
              'requests on an unconfigured DCB: %s' % late[:4] if late else 'none seen', 'U3')
        for c in ('stick2-write', 'stick3-write', 'stick3-read'):
            check(checks, 'u3-' + c, passed(c), (com('E0 CHECK %s ' % c) or ['not run'])[-1], 'U3')
        cut = host.get('cut')
        facts['cut'] = cut
        facts['hold_end'] = host.get('hold_end')
        # open at the pull: announced before it, and its handle kept until the
        # guest's release after it (MPHOLD.VBS ends "released", not "timeout")
        held = bool(cut and cut.get('open')) and 'released' in (host.get('hold_end') or '')
        check(checks, 'u3-pulled-with-file-open', bool(cut.get('pulled')) if held else None,
              'a file on the stick open for writing when the host pulled it: %s; what its writes met: %s'
              % (cut, host.get('hold_end')), 'U3')
        clauses.append('U3: the order of the DCB\'s unconfiguration and the child\'s removal is logged, not '
                       'checked against a rule (record 0034, section 2.12, has none)')

    # U4: contexts
    ctx = {}
    for k, v, _ in allp:
        if k == 'ctx':
            key = '%s irql=%s if=%s sysvm=%s' % (v.get('where'), v.get('irql'), v.get('if'), v.get('sysvm'))
            ctx[key] = ctx.get(key, 0) + 1
    facts['contexts'] = ctx
    dones = sum(1 for k, _, _ in allp if k == 'done')
    backs = sum(1 for k, _, _ in allp if k == 'done-back')
    facts['callbacks'] = {'called': dones, 'returned': backs}
    wheres = {v.get('where') for k, v, _ in allp if k == 'ctx'}
    # the events come in every leg; requests, the DPC and callbacks need a
    # DCB of the side
    need = {'aer', 'req', 'dpc', 'done'} if not left_rmm else {'aer'}
    check(checks, 'u4-contexts-read', need <= wheres if reg else None,
          'contexts of %s read (%s wanted): %d distinct' % (sorted(wheres), sorted(need), len(ctx)), 'U4')
    done_irql = {v.get('irql') for k, v, _ in allp if k == 'ctx' and v.get('where') == 'done'}
    facts['callback_irqls'] = sorted(x for x in done_irql if x is not None)
    if '2' not in done_irql:
        clauses.append('U4: an IOP callback from the DPC (no callback at IRQL 2 seen)')
    if '0' not in done_irql:
        clauses.append('U4: an IOP callback from work context (none at IRQL 0 seen)')
    check(checks, 'u4-callbacks-return', (dones == backs and dones > 0) if dones else None,
          'IOP callbacks called %d, returned %d' % (dones, backs), 'U4')

    # U5: what the I/O Supervisor sends
    iors = [v for k, v, _ in allp if k == 'ior']
    hist = {}
    maxcount = 0
    for v in iors:
        f = decv(v.get('func'))
        n = IOR_NAMES.get(f, str(f))
        hist[n] = hist.get(n, 0) + 1
        if f in (0, 1):
            maxcount = max(maxcount, decv(v.get('count')) or 0)
    facts['ior_functions'] = hist
    facts['largest_read_write_count'] = maxcount
    fills = [v for k, v, _ in allp if k == 'dcb-fill']
    fills2 = [v for k, v, _ in allp if k == 'dcb-fill2']
    facts['dcbs'] = [dict(a, **b) for a, b in zip(fills, fills2)]
    if not left_rmm:
        check(checks, 'u5-requests-read', bool(iors) if reg else None,
              'IOR functions %s, largest READ/WRITE count %d' % (hist, maxcount), 'U5')
    status = {}
    for k, v, _ in allp:
        if k == 'done':
            status[v.get('status')] = status.get(v.get('status'), 0) + 1
    facts['answers_by_status'] = status
    if leg == 'disk':
        mc = hist.get('MEDIA_CHECK', 0) + hist.get('MEDIA_CHECK_RESET', 0)
        check(checks, 'u5-media-check-seen', (mc > 0) if com('E0 PHASE 2.3') else None,
              '%d media checks' % mc, 'U5')
        # the requests after the first IORS_UNCERTAIN_MEDIA (25) answer, in order:
        # what the I/O Supervisor sends to verify the volume
        seq = []
        after = None
        for i, (k, v, _) in enumerate(allp):
            if k == 'done' and v.get('status') == '25' and after is None:
                after = i
            elif after is not None and k == 'ior' and len(seq) < 12:
                seq.append(IOR_NAMES.get(decv(v.get('func')), v.get('func')))
            elif after is not None and k == 'done' and len(seq) <= 12:
                seq.append('-> %s' % v.get('status'))
        facts['after_uncertain'] = seq
        check(checks, 'u5-uncertain-answered', (after is not None) if com('E0 PHASE 2.3') else None,
              'IORS_UNCERTAIN_MEDIA answered %d time(s); then %s' % (status.get('25', 0), seq), 'U5')
        check(checks, 'u5-medium-change-delivered', passed('rstick-swap'),
              (com('E0 CHECK rstick-swap ') or ['not run'])[-1], 'U5')
        if not status.get('24'):
            clauses.append('U5: requests of a removable DCB with no medium (no IORS_NO_MEDIA answer seen while '
                           'the medium was out)')
        clauses.append('U5: when the CHANGED counts as delivered is read only as the order of the answers and '
                       'the requests after them (facts after_uncertain), not by a mark of its own')
    if leg == 'scsi':
        srbs = [v for k, v, _ in allp if k == 'srb']
        ops = {}
        for v in srbs:
            ops[v.get('op')] = ops.get(v.get('op'), 0) + 1
        facts['srb_ops'] = ops
        check(checks, 'u5-cd-srbs', (len(srbs) > 0) if com('E0 PHASE 2.1') and reg else None,
              'SRB operation codes %s' % ops, 'U5')
        check(checks, 'u5-cd-read', passed('cd-read'), (com('E0 CHECK cd-read ') or ['not run'])[-1], 'U5')
        none4k = [l for k, _, l in allp if k == 'image' and 'served as none' in l]
        k4 = [v for v in facts['dcbs'] if v.get('blk') == '4096']
        facts['block_4096'] = {'served_as_none_lines': none4k, 'dcbs_of_4096': k4}
        check(checks, 'u5-4k-side-answer', (bool(none4k) or bool(k4)) if com('E0 PHASE 2.2') else None,
              'a medium of 4096-byte blocks: %d "served as none" line(s), %d DCB(s) of 4096' % (len(none4k), len(k4)),
              'U5')
        if not k4:
            clauses.append('U5: what the I/O Supervisor sends a DCB of 4096-byte blocks (the side serves such a '
                           'medium as none, question 674, so no such DCB is made)')
        big = [v for v in facts['dcbs'] if hexv(v.get('sectorshi')) not in (None, 0)]
        hi = [v for k, v, _ in allp if k == 'ior-mem' and hexv(v.get('starthi')) not in (None, 0)]
        facts['past_2tb'] = {'dcbs': big, 'requests_with_high_start': len(hi)}
        check(checks, 'u5-past-2tb-dcb', bool(big) if com('E0 PHASE 2.2') else None,
              '%d DCB(s) with a high sector count; %d request(s) with a high start' % (len(big), len(hi)), 'U5')
        if not hi:
            clauses.append('U5: a request past 2 TB (none with a high start seen; the disk is blank)')
        clauses.append('U5: a CD\'s audio (the CD read is a data CD)')

    # U6: the data
    mems = [v for k, v, _ in allp if k == 'ior-mem']
    areas = {}
    sgd = 0
    for v in mems:
        a = area(hexv(v.get('buf')))
        areas[a] = areas.get(a, 0) + 1
        if hexv(v.get('sgd')):
            sgd += 1
    offs = sorted({v.get('expanoff') for k, v, _ in allp if k == 'ior-iop'})
    facts['buffers'] = {'areas': areas, 'with_sgd': sgd, 'expan_offsets': offs}
    if not left_rmm:
        check(checks, 'u6-buffers-read', bool(mems) if reg else None,
              'buffer areas %s (inferred from the address), %d with a scatter list, expansion offsets %s'
              % (areas, sgd, offs), 'U6')
    clauses.append('U6: whether a buffer is locked, and how the unit core gets its pages (only the addresses '
                   'are logged; the side copies through a block of its own, question 706)')

    # U7: the system this reading ran on, from the guest's own version block
    want = SYSTEM_VERSION.get(system)
    facts['os_block'] = os_text.strip()[:400]
    check(checks, 'u7-system-is', (want in os_text) if os_text.strip() else None,
          '%s wanted in the guest version block: %s' % (want, ' '.join(os_text.split())[:160]), 'U7')

    # U8: the BIOS's drives
    if leg == 'bios':
        walk = [v for k, v, _ in allp if k in ('bios-walk', 'bios-walk-phys', 'bios-walk-geom')]
        match = [v for k, v, _ in allp if k == 'bios-match']
        left = [l for k, _, l in allp if k == 'image' and 'BIOS drive' in l]
        facts['bios'] = {'walk': walk, 'match': match, 'left_lines': left}
        kinds = {k for k, _, _ in allp if k in ('bios-walk', 'bios-walk-phys')}
        check(checks, 'u8-walk-read', (len(kinds) == 2) if plat and com('E0 PHASE 2') else None,
              '%d DCB lines walked, kinds %s' % (len(walk), sorted(kinds)), 'U8')
        made_ok = any(CONFIGURED.search(l) for k, _, l in allp if k == 'image')
        check(checks, 'u8-side-decision', ((bool(match) and bool(left) and not made_ok) or
                                           (not match and made_ok)) if walk else None,
              'the side\'s decision, consistent with itself: match %s; line %s; a DCB made %s' % (match, left, made_ok),
              'U8')
        check(checks, 'u8-stick-usable', passed('bios-stick-write'),
              (com('E0 CHECK bios-stick-write ') or ['not run'])[-1], 'U8')
        clauses.append('U8: that the matched DCB is the same drive (the match is by size alone), what is done with '
                       'a second disk of the same size, and when the image starts against the hand-over of the '
                       'real-mode drives (no time is logged)')
        if left_rmm:
            gone = [c['check'] for c in checks if c['verdict'] == 'not_read' and c['check'] == 'u4-callbacks-return']
            checks[:] = [c for c in checks if c['check'] not in gone]
            if gone:
                clauses.append('%s in the bios leg: the stick was left to the real-mode mapper, so the side '
                               'made no DCB and was given no request to call back' % ', '.join(gone))

    return checks, facts


def verdict(checks, ended):
    """0 every check passed and the reading reached its end; 1 a check
    failed; 2 the reading is incomplete (not at its end, or a check not
    read)."""
    if any(c['verdict'] == 'fail' for c in checks):
        return 1
    if not ended or any(c['verdict'] == 'not_read' for c in checks):
        return 2
    return 0


# ---------------------------------------------------------------- the reading

def make_reading(run_e0, q):
    class MsReading(run_e0.Reading):
        """run_e0's reading with the in-box UHCI stack, this rig's devices
        and leg, and the probe's checks."""

        def __init__(self, a):
            run_e0.Reading.__init__(self, a)
            self.leg_name = a.leg
            self.cut = None
            self.silent = None
            self.quiet_limit = 1200
            # after the medium's swap the batch file says its next line
            # within 200 s (60 s of waiting, then 120 s of looking), so a
            # guest silent for longer than this has stopped there
            self.swap_quiet = 420

        def prepare(self):
            run_e0.Reading.prepare(self)
            m = self.medium
            for f in os.listdir(GUEST):
                shutil.copy(os.path.join(GUEST, f), m)
            shutil.copy(os.path.join(GUEST, LEGS[self.leg_name]), os.path.join(m, 'E0LEG.BAT'))
            rnd = random.Random()
            with open(os.path.join(m, 'E0DATA', 'BIG.BIN'), 'wb') as f:
                f.write(bytes(rnd.getrandbits(8) for _ in range(4 << 20)))
            # the second medium of the removable stick, with TESTDAT2.BIN
            src2 = os.path.join(self.dir, 'stick2-src')
            os.makedirs(src2)
            with open(os.path.join(src2, 'TESTDAT2.BIN'), 'wb') as f:
                f.write(bytes(rnd.getrandbits(8) for _ in range(1 << 18)))
            shutil.copy(os.path.join(src2, 'TESTDAT2.BIN'), os.path.join(m, 'E0DATA'))
            self.rstick = os.path.join(self.dir, 'rstick.qcow2')
            q.make_fat_image(self.qimg, os.path.join(self.dir, 'stick-src'), self.rstick)
            self.rstick2 = os.path.join(self.dir, 'rstick2.qcow2')
            q.make_fat_image(self.qimg, src2, self.rstick2)
            if getattr(self.a, 'distinct2', False):
                # QEMU's FAT images all carry one volume serial number and
                # label (the medium's, the stick's, both of the removable
                # stick's): the second medium given its own
                self.note('rstick2: %s' % relabel(self.qimg, self.rstick2, self.dir, DISTINCT2_SERIAL,
                                                  DISTINCT2_LABEL))
            self.k4 =os.path.join(self.dir, 'k4.qcow2')
            self.tb3 = os.path.join(self.dir, 'tb3.qcow2')
            import subprocess
            subprocess.run([self.qimg, 'create', '-f', 'qcow2', self.k4, '64M'], check=True, capture_output=True)
            subprocess.run([self.qimg, 'create', '-f', 'qcow2', self.tb3, '3T'], check=True, capture_output=True)
            self.note('medium: leg %s (%s as E0LEG.BAT), BIG.BIN 4 MiB, TESTDAT2.BIN; rstick, rstick2, k4 (64 MiB), '
                      'tb3 (3 TiB)' % (self.leg_name, LEGS[self.leg_name]))

        def qemu_args(self, tag):
            a = run_e0.Reading.qemu_args(self, tag)
            i = a.index('qemu-xhci,id=xh,p2=4,p3=0')
            a[i] = 'piix3-usb-uhci,id=uh'
            if self.leg_name == 'bios' and tag not in ('setup', '<tag>') and self.installed():
                a += ['-drive', 'if=none,id=bstk,format=qcow2,file=' + self.stick,
                      '-device', 'usb-storage,id=msstk,bus=uh.0,port=1,drive=bstk,serial=%s' % SERIAL]
            return a

        def installed(self):
            # the install's success alone (MPINST.BAT says "E0 EXIT install 0")
            return any(l.split()[:4] == ['E0', 'EXIT', 'install', '0'] for l in self.all_lines())

        def install_seen(self):
            # The controller's wizard (in-box UHCI) is walked, never escaped.
            return True

        def start(self, tag):
            if self.silent:
                raise RuntimeError('the guest went silent (%s): no further start' % self.silent)
            p = run_e0.Reading.start(self, tag)
            if tag != 'setup':
                import threading
                threading.Thread(target=self.watch, args=(p, tag), daemon=True).start()
            if self.leg_name == 'bios' and 'usb-storage' in ' '.join(self.qemu_args(tag)):
                self.plugged.add('stick')
            return p

        def watch(self, proc, tag):
            """COM1 silent for quiet_limit seconds once the guest's phase has
            begun: the guest is taken as stopped, QEMU ended, its screen kept."""
            path = os.path.join(self.dir, 'serial-%s.log' % tag)
            last, n = time.time(), 0
            while proc.poll() is None:
                time.sleep(15)
                lines = q.serial_lines(path)
                if len(lines) != n:
                    n, last = len(lines), time.time()
                    continue
                limit = self.quiet_limit
                if n and lines[-1].startswith('E0 WANT swap '):
                    limit = self.swap_quiet
                if n and time.time() - last > limit:
                    self.silent = {'boot': tag, 'after': lines[-1], 'seconds': round(time.time() - last)}
                    self.note('guest silent: %s' % self.silent)
                    try:
                        try:
                            self.shot('%s-silent' % tag)
                        except Exception:
                            pass
                        self.silent_regs(tag)
                        self.silent_probe(tag, path, n)
                    except Exception as e:
                        try:
                            self.note('%s: silent, registers not read: %s' % (tag, e))
                        except Exception:
                            pass
                    finally:
                        q.stop_qemu(proc, self.qmp)
                    return

        def silent_regs(self, tag):
            """Before a silent guest is ended: three readings of the
            processor's registers, 5 s apart, each with a screen, kept in
            silent-regs-<boot>.txt and <boot>-silent-<n>.png, with one line
            in host.log (readings 18 and 19 kept one screen only)."""
            path = os.path.join(self.dir, 'silent-regs-%s.txt' % tag)
            lines = []
            try:
                with open(path, 'w') as f:
                    for i in range(3):
                        if i:
                            time.sleep(5)
                        text = q.hmp(self.qmp, 'info registers')
                        f.write('--- reading %d\n%s\n' % (i + 1, text))
                        lines.append(q.cpu_summary(text))
                        try:
                            self.shot('%s-silent-%d' % (tag, i + 1))
                        except Exception:
                            pass
            except (OSError, q.QmpError, ValueError) as e:
                lines.append('registers not read: %s' % e)
            self.note('%s: silent, registers: %s' % (tag, ' / '.join(lines)))
            # the text mode's characters and attributes as memory holds them
            # (readings 18 to 21 showed a black text screen with no text on
            # it: whether a message is there in colours that do not show)
            rows = text_rows(q.hmp(self.qmp, 'xp /2000hx 0xb8000'))
            with open(os.path.join(self.dir, 'silent-text-%s.txt' % tag), 'w') as f:
                f.write('\n'.join(rows) + '\n')
            shown = [r[:80].rstrip() for r in rows if r[:80].strip()]
            self.note('%s: silent, text memory: %d row(s) with characters; first: %s'
                      % (tag, len(shown), shown[0] if shown else '-'))

        def silent_probe(self, tag, serial, n):
            """After the registers: the guest's whole memory kept as it stands
            (silent-ram-<boot>.bin, read offline), then keys, each followed
            by a screen and the text memory, and COM1 watched for a line: R
            (Retry, should a full-screen MS-DOS session hold a critical
            error, as the silent reading's memory showed), an Alt+Enter (a full-screen MS-DOS session back to its window, and
            what the desktop shows), Ctrl+Alt+Del (the Close Program list,
            which names a task not responding), Escape. Readings 20 to 22
            left a blank text screen after the swap, with no key sent."""
            ram = os.path.join(self.dir, 'silent-ram-%s.bin' % tag)
            try:
                r = q.hmp(self.qmp, 'pmemsave 0 0x%x %s' % (256 << 20, ram.replace('\\', '/')))
                size = os.path.getsize(ram) if os.path.exists(ram) else 0
                self.note('%s: silent, memory kept: %d bytes %s' % (tag, size, r.strip()))
            except (OSError, q.QmpError, ValueError) as e:
                self.note('%s: silent, memory not kept: %s' % (tag, e))
            for i, key in enumerate(('r', 'alt-ret', 'ctrl-alt-delete', 'esc')):
                try:
                    q.hmp(self.qmp, 'sendkey %s' % key)
                    time.sleep(10)
                    self.shot('%s-key%d-%s' % (tag, i + 1, key))
                    rows = text_rows(q.hmp(self.qmp, 'xp /2000hx 0xb8000'))
                    shown = [x[:80].rstrip() for x in rows if x[:80].strip()]
                    lines = q.serial_lines(serial)
                    self.note('%s: silent, key %s: %d text row(s); first: %s; COM1 lines %d (were %d)'
                              % (tag, key, len(shown), shown[0] if shown else '-', len(lines), n))
                except (OSError, q.QmpError, ValueError) as e:
                    self.note('%s: silent, key %s not sent: %s' % (tag, key, e))
            time.sleep(60)
            lines = q.serial_lines(serial)
            self.note('%s: silent, 60 s after the keys: COM1 lines %d (were %d)%s'
                      % (tag, len(lines), n, '; last: ' + lines[-1] if len(lines) > n else ''))

        def drop_all(self):
            for w in list(self.plugged):
                self.unplug(w)

        def plug(self, what):
            if what in self.plugged:
                return
            self.drop_all()
            dev = {'driver': 'usb-storage', 'id': 'ms' + what, 'bus': 'uh.0', 'port': '1',
                   'serial': '%s%s' % (SERIAL[:-3], {'stick': '001', 'rstick': '002', 'cd': '003',
                                                     'k4': '004', 'tb3': '005'}.get(what, '009'))}
            if what == 'cd':
                if not self.a.cdimage:
                    self.note('no --cdimage: the CD is not plugged')
                    return
                r = q.hmp(self.qmp, 'drive_add 0 if=none,id=mscdd,media=cdrom,readonly=on,format=raw,file=%s'
                          % self.a.cdimage.replace('\\', '/'))
                self.note('drive_add cd: %s' % r.strip())
                dev['drive'] = 'mscdd'
            else:
                img = {'stick': self.stick, 'rstick': self.rstick, 'k4': self.k4, 'tb3': self.tb3}.get(what)
                if img is None:
                    self.note('unknown device ' + what)
                    return
                node = 'msn' + what
                r = q.hmp(self.qmp, 'drive_add 0 if=none,id=%s,format=qcow2,file=%s' % (node, img.replace('\\', '/')))
                self.note('drive_add %s: %s' % (what, r.strip()))
                dev['drive'] = node
                if what == 'rstick':
                    dev['removable'] = True
                if what == 'k4':
                    dev['logical_block_size'] = 4096
                    dev['physical_block_size'] = 4096
            q.qmp(self.qmp, 'device_add', dev)
            self.plugged.add(what)
            time.sleep(2)
            self.note('plugged %s: %s' % (what, q.hmp(self.qmp, 'info usb').strip().replace('\r\n', ' / ')))

        def unplug(self, what):
            q.qmp(self.qmp, 'device_del', {'id': 'ms' + what}, allow_error=True)
            t = time.time()
            while time.time() - t < 30 and ('ms' + what) in q.hmp(self.qmp, 'info usb'):
                time.sleep(1)
            self.plugged.discard(what)
            self.note('unplugged %s: %s' % (what, q.hmp(self.qmp, 'info usb').strip().replace('\r\n', ' / ')))

        def swap(self):
            """The removable stick's medium taken out and, 20 s later, the
            second medium put in."""
            r1 = q.hmp(self.qmp, 'eject -f msnrstick')
            self.note('swap: eject: %s' % (r1.strip() or 'ok'))
            time.sleep(20)
            r2 = q.hmp(self.qmp, 'change msnrstick %s qcow2' % self.rstick2.replace('\\', '/'))
            self.note('swap: change to rstick2: %s' % (r2.strip() or 'ok'))

        def on_line(self, l, w):
            parts = l.split()
            if l.startswith('E0 WANT cut '):
                # MPHOLDW.BAT has said, before this line, whether a file on the
                # stick is open for writing (MPHOLD.VBS keeps it open for up to
                # two minutes); the stick is pulled either way, since the
                # phase goes on, and the record says which it was
                self.note('guest: ' + l)
                seen = q.serial_lines(self.serial)
                is_open = 'E0 NOTE hold-open' in seen and 'E0 NOTE hold-not-open' not in seen
                self.unplug(parts[3])
                self.cut = {'open': is_open, 'pulled': 'ms' + parts[3] not in q.hmp(self.qmp, 'info usb')}
                self.note('cut: %s' % self.cut)
            elif l.startswith('E0 WANT swap '):
                self.note('guest: ' + l)
                self.swap()
            elif l.startswith('E0 WANT eject '):
                self.note('guest: ' + l)
                r = q.hmp(self.qmp, 'eject -f mscdd')
                self.note('eject cd: %s' % (r.strip() or 'ok'))
            else:
                run_e0.Reading.on_line(self, l, w)

        def evaluate(self):
            boots = []
            for tag in self.boots:
                try:
                    with open(os.path.join(self.dir, 'debugcon-%s.log' % tag), 'rb') as f:
                        boots.append((tag, f.read().decode('latin-1')))
                except OSError:
                    boots.append((tag, ''))
            logs = self.logs()
            os_text = logs.get('os', '') + '\n' + logs.get('ver', '')
            return evaluate(self.leg_name, self.a.guest, boots, self.all_lines(), os_text,
                            {'cut': self.cut, 'hold_end': logs.get('hold-end', '').strip() or None,
                             'silent': self.silent})

    return MsReading


DISTINCT2_SERIAL = 0x52445532
DISTINCT2_LABEL = b'RDCU SWAP 2'


def relabel(qimg, image, work, serial, label):
    """A FAT16 image's first partition given another volume serial number
    and label: its boot sector's (offsets 27h and 2Bh) and the root's
    label entry, if it has one; the image rewritten as qcow2. Returns what
    was done."""
    import subprocess
    raw = os.path.join(work, os.path.basename(image) + '.raw')
    subprocess.run([qimg, 'convert', '-O', 'raw', image, raw], check=True, capture_output=True)
    try:
        with open(raw, 'r+b') as f:
            mbr = f.read(512)
            start = 0
            if mbr[510:512] == b'\x55\xaa' and mbr[0x1c2] in (1, 4, 6, 0x0e):
                start = struct.unpack_from('<I', mbr, 0x1c6)[0] * 512
            f.seek(start)
            bs = bytearray(f.read(512))
            if bs[0x26] != 0x29:
                raise ValueError('no extended boot record at %d' % start)
            old = struct.unpack_from('<I', bs, 0x27)[0]
            struct.pack_into('<I', bs, 0x27, serial)
            bs[0x2b:0x36] = label
            f.seek(start)
            f.write(bytes(bs))
            bps, spc, rsv, nfat, nroot = struct.unpack_from('<HBHBH', bs, 11)
            spf = struct.unpack_from('<H', bs, 22)[0]
            root = start + (rsv + nfat * spf) * bps
            done = 'boot sector'
            for i in range(nroot):
                f.seek(root + i * 32)
                e = f.read(32)
                if e[0] == 0:
                    break
                if e[0] != 0xe5 and e[11] & 0x08 and e[11] != 0x0f:
                    f.seek(root + i * 32)
                    f.write(label)
                    done += ' and root label entry'
                    break
        subprocess.run([qimg, 'convert', '-f', 'raw', '-O', 'qcow2', raw, image], check=True, capture_output=True)
    finally:
        try:
            os.remove(raw)
        except OSError:
            pass
    return 'serial %08x -> %08x, label %s (%s)' % (old, serial, label.decode('ascii'), done)


def record(run_dir, extra):
    """result.json written again with the probe's checks."""
    p = os.path.join(run_dir, 'result.json')
    rec = {}
    if os.path.exists(p):
        with open(p) as f:
            rec = json.load(f)
    rec.update(extra)
    with open(p, 'w') as f:
        json.dump(rec, f, indent=1)
    return rec


def cmd_leg(a):
    run_e0, q, gdir = load_windows(a.windows)
    if a.port is None and os.environ.get('GUESTQ_PORTBASE'):
        a.port = int(os.environ['GUESTQ_PORTBASE'])
    if a.port is None:
        a.port = 48960
    missing = [p for p in (a.base, a.pkg, a.e0cm, a.qemu, os.path.join(a.pkg, 'RDCUMSC.SYS'),
                           os.path.join(a.pkg, 'RDCUMSP.INF'), os.path.join(a.pkg, 'RDCUMSIO.PDR'),
                           os.path.join(a.pkg, 'RDCUMSPC.INF')) if not os.path.exists(p)]
    if a.leg == 'scsi' and not a.cdimage:
        missing.append('--cdimage (the scsi leg reads a CD)')
    if missing:
        print('missing: ' + ', '.join(missing))
        return 4
    if os.path.exists(a.run) and os.listdir(a.run):
        print('--run %s is not empty' % a.run)
        return 4
    os.makedirs(a.run, exist_ok=True)
    a.guest = a.system
    a.work = a.run
    a.package = a.pkg
    a.layout = None
    R = make_reading(run_e0, q)
    r = R(a)
    r.prepare()
    ok = False
    try:
        r.setup_boot()
        ok = r.leg()
    except Exception as e:
        r.note('stopped: %s' % e)
    finally:
        r.finish()
    checks, facts = r.evaluate()
    pkg = {f: sha256(os.path.join(a.pkg, f)) for f in sorted(os.listdir(a.pkg))
           if os.path.isfile(os.path.join(a.pkg, f))}
    code = verdict(checks, ok)
    rec = record(r.dir, {'rig': 'tests/guests/msprobe/run_msprobe.py', 'leg': a.leg, 'checks': checks,
                         'facts': facts, 'package_sha256': pkg, 'base_name': os.path.basename(a.base),
                         'cdimage': os.path.basename(a.cdimage) if a.cdimage else None,
                         'ended': ok, 'exit': code, 'host': {'cut': r.cut, 'hold_end': r.logs().get('hold-end', '').strip() or None,
                                  'silent': r.silent}})
    for c in rec['checks']:
        print('%-30s %-8s %-3s %s' % (c['check'], c['verdict'], c['unknown'], c['why'][:160]))
    print('exit %d' % code)
    for f in ('disk.qcow2', 'stick.qcow2', 'rstick.qcow2', 'rstick2.qcow2', 'k4.qcow2', 'tb3.qcow2', 'g.ppm'):
        try:
            os.remove(os.path.join(r.dir, f))
        except OSError:
            pass
    return code


def cmd_check(a):
    """The checks again over a finished run folder (its reading's folder)."""
    d = a.run
    rp = os.path.join(d, 'result.json')
    with open(rp) as f:
        rec = json.load(f)
    boots = []
    for tag in rec.get('boots', []):
        try:
            with open(os.path.join(d, 'debugcon-%s.log' % tag), 'rb') as f:
                boots.append((tag, f.read().decode('latin-1')))
        except OSError:
            boots.append((tag, ''))
    os_text = ''
    for n in ('os', 'ver'):
        try:
            with open(os.path.join(d, 'logs', n + '.txt'), encoding='latin-1') as f:
                os_text += f.read() + '\n'
        except OSError:
            pass
    checks, facts = evaluate(rec['leg'], rec['guest'], boots, rec.get('lines', []), os_text, rec.get('host'))
    code = verdict(checks, rec.get('ended', False))
    for c in checks:
        print('%-30s %-8s %-3s %s' % (c['check'], c['verdict'], c['unknown'], c['why'][:160]))
    print('exit %d' % code)
    return code


# ---------------------------------------------------------------- self-test

def second(tag, dcb, sectors='00010000', high='00000000'):
    """A later unit's whole arrival (record 0034, section 2.12): its child
    (the low byte `tag`), its devnode's AEP_INITIALIZE, its inquiry and its
    DCB `dcb` configured."""
    return ['msprobe: child pdo=c60000%s status=00000000 rec=c50000%s seq=2' % (tag, tag),
            'msprobe: bus-relations fe=c7000000 children=1',
            'msprobe: aer func=0 ddb=00000000 lgn=13',
            'msprobe: aer-init devnode=c29000%s dcb=c1500100 flags=0 refdata=00000000' % tag,
            'msprobe: aer-init owner devnode=c29000%s rec=c50000%s' % (tag, tag),
            'msprobe: aer-answer func=0 result=0 ddb=c10000%s' % tag,
            'msprobe: aer func=6 ddb=c10000%s lgn=13' % tag,
            'msprobe: dcb-fill dcb=c1500100 type=0 blk=512 sectors=%s' % sectors,
            'msprobe: dcb-fill2 sectorshi=%s maxxfer=65536 devflags=00008402 dmd=00100008' % high,
            'msprobe: aer-answer func=6 result=0 ddb=c10000%s' % tag,
            'msprobe: isp insert-calldown result=0 dcb=%s ddb=c10000%s lgn=13' % (dcb, tag),
            'rdcumsis: unit 0: its DCB %s configured' % dcb,
            'msprobe: aer-answer func=6 result=2 ddb=c10000%s' % tag]


def synthetic(leg):
    """A debug console and COM1 lines as a reading that answers every check
    would give them."""
    con = ['rdcumswd: platform facts 00000005, upper side ios',
           'msprobe: side image=ff123456 hold=c1234560',
           'msprobe: child pdo=c6000000 status=00000000 rec=c5000000 seq=1',
           'msprobe: bus-relations fe=c7000000 children=1',
           'msprobe: pdr-dynamic-init a=00000000 b=00000000',
           'msprobe: pdr-register a=00000001 b=c0012340',
           'msprobe: pdr-aer a=00000000 b=00000000',
           'msprobe: pdr-side a=ff123500 b=00000000',
           'msprobe: aer func=0 ddb=00000000 lgn=13',
           'msprobe: ctx aer irql=0 if=1 sysvm=1',
           'msprobe: aer-init devnode=c2900000 dcb=c1500100 flags=0 refdata=00000000',
           'msprobe: aer-init owner devnode=c2900000 rec=c5000000',
           'msprobe: aer-answer func=0 result=0 ddb=c1000000',
           'msprobe: aer func=6 ddb=c1000000 lgn=13',
           'msprobe: aer-dcb dcb=c1500100 ours=0 flags=00000000 unit=0']
    if leg == 'bios':
        # the case of no BIOS drive of the unit's size: the unit answered
        con += ['msprobe: bios-walk dcb=c1500000 flags=00000081 type=0 letter=2',
                'msprobe: bios-walk-phys int13=81 sectors=00020000 sectorshi=00000000 blk=512']
    con += ['msprobe: dcb-fill dcb=c1500100 type=0 blk=512 sectors=00010000',
            'msprobe: dcb-fill2 sectorshi=00000000 maxxfer=65536 devflags=00000003 dmd=00000003',
            'msprobe: aer-answer func=6 result=0 ddb=c1000000',
            'msprobe: aer func=3 ddb=c1000000 lgn=13',
            'msprobe: aer-dcb dcb=c1600000 ours=1 flags=00008402 unit=0',
            'msprobe: isp insert-calldown result=0 dcb=c1600000 ddb=c1000000 lgn=13',
            'rdcumsis: unit 0: its DCB c1600000 configured',
            'msprobe: aer-answer func=3 result=0 ddb=c1000000',
            'msprobe: aer-answer func=6 result=2 ddb=c1000000']
    for f, n in ((0, 1), (1, 128), (5, 0)):
        con += ['msprobe: ior func=%d flags=00000000 start=00000000 count=%d' % (f, n),
                'msprobe: ior-mem buf=c3000000 sgd=00000000 nsgd=0 starthi=00000000',
                'msprobe: ior-iop iop=c4000000 dcb=c1600000 expanoff=120 rec=c5000000',
                'msprobe: ctx req irql=0 if=1 sysvm=1', 'msprobe: ctx dpc irql=2 if=1 sysvm=1',
                'msprobe: done iop=c4000000 func=%d status=%d srbst=0' % (f, 25 if f == 5 else 0),
                'msprobe: ctx done irql=0 if=1 sysvm=1', 'msprobe: done-back iop=c4000000']
    com1 = ['E0 PHASE 1 install', 'E0 CHECK install-sys PASS', 'E0 CHECK install-inf PASS',
            'E0 CHECK install-pdr PASS', 'E0 CHECK install-cinf PASS', 'E0 EXIT install 0',
            'E0 PHASE 2.1 %s' % leg]
    if leg == 'disk':
        con += ['rdcumsis: unit 0 left, state 1', 'msprobe: child-gone pdo=c6000000 deleted=0',
                'rdcumsis: unit 0: its DCB c1600000 unconfigured',
                'msprobe: child-deleted pdo=c6000000 rec=c5000000']
        con += second('40', 'c1700000')
        com1 += ['E0 CHECK stick-write PASS F:\\RAND1.BIN', 'E0 CHECK stick-read PASS', 'E0 CHECK big PASS F:\\BIG.BIN',
                 'E0 PHASE 2.2 replug', 'E0 CHECK stick2-write PASS F:\\RAND2.BIN', 'E0 CHECK stick3-write PASS F:\\RAND3.BIN',
                 'E0 CHECK stick3-read PASS', 'E0 PHASE 2.3 media', 'E0 CHECK rstick-swap PASS F:\\TESTDAT2.BIN']
    if leg == 'scsi':
        con += ['msprobe: srb op=28 cdblen=10 len=2048 flags=00000040',
                'msprobe: srb-mem data=c3100000 sense=c3200000 senselen=18 func=0',
                'rdcumsis: unit 0: a medium of 4096-byte blocks served as none']
        con += second('80', 'c1800000', '80000000', '00000001')
        com1 += ['E0 CHECK cd-read PASS G:\\SETUP.EXE', 'E0 PHASE 2.2 disks']
    if leg == 'bios':
        com1 += ['E0 CHECK bios-stick-write PASS F:\\RAND5.BIN']
    com1 += ['E0 END']
    return '\n'.join(con) + '\n', com1


RMM = ('rdcumswd: platform facts 00000005, upper side ios\n'
       'msprobe: side image=ff123456 hold=c1234560\n'
       'msprobe: child pdo=c6000000 status=00000000 rec=c5000000 seq=1\n'
       'msprobe: bus-relations fe=c7000000 children=1\n'
       'msprobe: pdr-register a=00000001 b=c0012340\n'
       'msprobe: pdr-side a=ff123500 b=00000000\n'
       'msprobe: aer func=0 ddb=00000000 lgn=13\n'
       'msprobe: ctx aer irql=0 if=1 sysvm=1\n'
       'msprobe: aer-init devnode=c2900000 dcb=c1500100 flags=0 refdata=00000000\n'
       'msprobe: aer-init owner devnode=c2900000 rec=c5000000\n'
       'msprobe: aer-answer func=0 result=0 ddb=c1000000\n'
       'msprobe: bios-walk dcb=c1500000 flags=00002081 type=0 letter=2\n'
       'msprobe: bios-walk-phys int13=81 sectors=00010000 sectorshi=00000000 blk=0\n'
       'msprobe: bios-match dcb=c1500000\n'
       'msprobe: aer-answer func=6 result=2 ddb=c1000000\n'
       'rdcumsis: unit 0: a BIOS drive of its size stands; left to the real mode mapper\n')


def cmd_selftest(a):
    fails = []
    n = [0]

    def expect(cond, what):
        n[0] += 1
        if not cond:
            fails.append(what)

    def ev(leg, system, boots, com1, os_text=None, host=None):
        return evaluate(leg, system, boots, com1, SYSTEM_VERSION[system] if os_text is None else os_text,
                        {'cut': {'open': True, 'pulled': True}, 'hold_end': 'writes 3 error 1 x close-error 0 released'}
                        if host is None else host)

    # 1. the checks over a made-up reading of each leg: every check passes
    for leg in LEGS:
        for system in SYSTEMS:
            con, com1 = synthetic(leg)
            checks, facts = ev(leg, system, [('b1', con)], com1)
            bad = [c for c in checks if c['verdict'] != 'pass']
            expect(not bad, '%s %s: checks not passing on the made-up reading: %s' % (leg, system, bad))
            expect(verdict(checks, True) == 0, '%s %s: exit not 0' % (leg, system))
            # 2. each line taken away in turn: no check may then still pass
            #    on a line that is gone without some check changing
            base = {c['check']: c['verdict'] for c in checks}
            lines = con.splitlines()
            for i in range(len(lines)):
                cut = '\n'.join(lines[:i] + lines[i + 1:]) + '\n'
                c2, _ = ev(leg, system, [('b1', cut)], com1)
                changed = [c['check'] for c in c2 if base.get(c['check']) != c['verdict']]
                # lines the checks do not read (contexts beyond the first of a
                # kind, a second request) may go without a change
                if not changed and not re.search(r'ctx (dpc|done)|func=[015] |ior-iop|ior-mem|'
                                                 r'done|srb-mem|aer func|ctx aer|ctx req|'
                                                 r'aer-dcb|dcb-fill2|configured|aer-init devnode|'
                                                 r'aer-answer|bios-walk-phys|side image|pdr-(dynamic|aer)|'
                                                 r'bus-relations|child|left, state', lines[i]):
                    expect(False, '%s %s: line %r taken away changed no check' % (leg, system, lines[i]))
            for j in range(len(com1)):
                if not com1[j].startswith('E0 CHECK'):
                    continue
                c2, _ = ev(leg, system, [('b1', con)], com1[:j] + com1[j + 1:])
                expect(any(c['verdict'] != 'pass' for c in c2),
                       '%s %s: COM1 line %r taken away changed no check' % (leg, system, com1[j]))
            # 3. contrary lines: each must fail a check
            contrary = {'pdr-register a=00000001': 'pdr-register a=00000000',
                        'insert-calldown result=0': 'insert-calldown result=1',
                        'child pdo=c6000000 status=00000000': 'child pdo=00000000 status=c0000001',
                        'pdr-side a=ff123500': 'pdr-side a=00000000',
                        'aer-answer func=6 result=0': 'aer-answer func=6 result=2',
                        'done-back iop=c4000000': 'ior func=0 flags=0 start=0 count=1'}
            for old, new in contrary.items():
                if old not in con:
                    continue
                bad = con.replace(old, new, 1)
                if old.startswith('done-back'):
                    bad = con.replace('msprobe: ' + old + '\n', '', 1)
                c2, _ = ev(leg, system, [('b1', bad)], com1)
                expect(any(c['verdict'] == 'fail' for c in c2), '%s %s: %r -> %r failed no check' % (leg, system, old, new))
            c2, _ = ev(leg, system, [('b1', con)],
                             [l.replace(' PASS', ' FAIL') for l in com1])
            expect(any(c['verdict'] == 'fail' for c in c2), '%s %s: FAIL lines failed no check' % (leg, system))
    # a request on a DCB after its unconfiguration fails U3
    con, com1 = synthetic('disk')
    con += 'msprobe: ior-iop iop=c4000010 dcb=c1600000 expanoff=120 rec=c5000000\n'
    c2, _ = ev('disk', '98se', [('b1', con)], com1)
    expect([c['verdict'] for c in c2 if c['check'] == 'u3-no-call-after-unconfig'] == ['fail'],
           'a call after the unconfiguration not caught')
    # no DCB unconfigured after the pull fails U3
    con, com1 = synthetic('disk')
    c2, _ = ev('disk', '98se', [('b1', con.replace('rdcumsis: unit 0: its DCB c1600000 unconfigured\n', ''))], com1)
    expect([c['verdict'] for c in c2 if c['check'] == 'u3-dcb-unconfigured'] == ['fail'],
           'a pull with no DCB unconfigured passed')
    # the image begun twice in a boot fails U1
    con, com1 = synthetic('disk')
    con += 'msprobe: side image=ff200000 hold=c1234570\n'
    c2, _ = ev('disk', '98se', [('b1', con)], com1)
    expect([c['verdict'] for c in c2 if c['check'] == 'u1-image-kept'] == ['fail'], 'a second image not caught')
    # nothing read: every check not_read, exit 2
    c2, _ = ev('disk', 'me', [('b1', '')], [], '', {})
    expect(all(c['verdict'] == 'not_read' for c in c2) and verdict(c2, False) == 2, 'an empty reading not all not_read')
    # a pull with no file open leaves U3's open-file case not read (incomplete)
    con, com1 = synthetic('disk')
    c2, _ = ev('disk', '98se', [('b1', con)], com1, host={'cut': {'open': False, 'pulled': True}})
    expect([c['verdict'] for c in c2 if c['check'] == 'u3-pulled-with-file-open'] == ['not_read'] and
           verdict(c2, True) == 2, 'a pull with no file open not caught')
    c2, _ = ev('disk', '98se', [('b1', con)], com1,
               host={'cut': {'open': True, 'pulled': False}, 'hold_end': 'writes 1 error 0 close-error 0 released'})
    expect([c['verdict'] for c in c2 if c['check'] == 'u3-pulled-with-file-open'] == ['fail'], 'a stick not pulled')
    # the handle not held to the release (closed before the pull, or no end read): incomplete
    for he in ('writes 1 error 0 close-error 0 timeout', None):
        c2, _ = ev('disk', '98se', [('b1', con)], com1, host={'cut': {'open': True, 'pulled': True}, 'hold_end': he})
        expect([c['verdict'] for c in c2 if c['check'] == 'u3-pulled-with-file-open'] == ['not_read'],
               'a handle not held to the release (%s) passed' % he)
    # the real-mode mapper case with no registration line: incomplete
    rm2 = '\n'.join(l for l in RMM.splitlines() if 'pdr-register' not in l) + '\n'
    c2, _ = ev('bios', 'me', [('b1', rm2)], ['E0 CHECK install-sys PASS', 'E0 CHECK install-inf PASS',
                                             'E0 CHECK install-pdr PASS', 'E0 CHECK install-cinf PASS',
                                             'E0 PHASE 2.1 bios', 'E0 CHECK bios-stick-write PASS F:\\R.BIN', 'E0 END'])
    expect(verdict(c2, True) != 0, 'the real-mode mapper case with no registration passed')
    # no inquiry answered with the unit, and the guest silent: each fails
    noinq = '\n'.join(l for l in con.splitlines()
                      if 'func=6 result=0' not in l and 'dcb-fill' not in l and 'insert-calldown' not in l and
                      ' configured' not in l) + '\n'
    c2, _ = ev('disk', '98se', [('b1', noinq)], com1)
    expect([c['verdict'] for c in c2 if c['check'] == 'u2-inquiry-answered'] == ['fail'],
           'a registration with no inquiry answered passed')
    c2, _ = ev('disk', '98se', [('b1', con)], com1, host={'cut': {'open': True, 'pulled': True},
                                                         'hold_end': 'released', 'silent': {'seconds': 1300}})
    expect([c['verdict'] for c in c2 if c['check'] == 'guest-alive'] == ['fail'], 'a silent guest passed')
    # the port driver file not given the side's table fails U1
    c2, _ = ev('disk', '98se', [('b1', con.replace('pdr-side a=ff123500', 'pdr-side a=00000000', 1))], com1)
    expect([c['verdict'] for c in c2 if c['check'] == 'u1-side-table'] == ['fail'], 'no table passed')
    # no child made, with the image's side taken: fails U2
    nokid = '\n'.join(l for l in con.splitlines() if 'msprobe: child ' not in l) + '\n'
    c2, _ = ev('disk', '98se', [('b1', nokid)], com1)
    expect([c['verdict'] for c in c2 if c['check'] == 'u2-child-made'] == ['fail'], 'no child passed')
    # a calldown held already counts as inserted
    held = con.replace('msprobe: isp insert-calldown result=0 dcb=c1600000 ddb=c1000000 lgn=13',
                       'msprobe: isp insert-calldown held dcb=c1600000', 1)
    c2, _ = ev('disk', '98se', [('b1', held)], com1)
    expect([c['verdict'] for c in c2 if c['check'] == 'u2-insert-calldown'] == ['pass'], 'a held calldown failed')
    # the other system's version block fails U7
    c2, _ = ev('disk', '98se', [('b1', con)], com1, os_text='4.90.3000')
    expect([c['verdict'] for c in c2 if c['check'] == 'u7-system-is'] == ['fail'], 'a wrong system not caught')
    # the stick left to the real-mode mapper: U8 passes, nothing of U1, U2 or U4 left unread, exit 0
    com1 = ['E0 CHECK install-sys PASS', 'E0 CHECK install-inf PASS', 'E0 CHECK install-pdr PASS',
            'E0 CHECK install-cinf PASS', 'E0 EXIT install 0', 'E0 PHASE 2.1 bios',
            'E0 CHECK bios-stick-write PASS F:\\RAND5.BIN', 'E0 END']
    c2, _ = ev('bios', 'me', [('b1', RMM)], com1)
    expect(verdict(c2, True) == 0 and [c['verdict'] for c in c2 if c['check'] == 'u8-side-decision'] == ['pass'],
           'the real-mode mapper case: %s' % [c for c in c2 if c['verdict'] != 'pass'])
    # a match and a DCB made both: U8 fails
    c2, _ = ev('bios', 'me', [('b1', RMM + 'rdcumsis: unit 0: its DCB c1600000 configured\n')], com1)
    expect([c['verdict'] for c in c2 if c['check'] == 'u8-side-decision'] == ['fail'], 'a match with a DCB not caught')

    # 4. the guest batch files: every label they go to is there, every file
    #    they call is on the medium (this folder's or run_e0's guest folder)
    e0g = None
    if a.windows:
        _, _, gdir = load_windows(a.windows)
        e0g = os.path.join(gdir, 'guest')
    have = set(os.listdir(GUEST)) | (set(os.listdir(e0g)) if e0g else set())
    for f in sorted(os.listdir(GUEST)):
        with open(os.path.join(GUEST, f), 'rb') as h:
            raw = h.read()
        expect(b'\r\n' in raw and b'\n' not in raw.replace(b'\r\n', b''), '%s: not CRLF' % f)
        expect(all(b < 128 for b in raw), '%s: not ASCII' % f)
        text = raw.decode('ascii', 'replace')
        labels = set(re.findall(r'(?im)^:(\w+)', text))
        for g in re.findall(r'(?i)\bgoto (\w+)', text):
            expect(g.lower() in {x.lower() for x in labels}, '%s: goto %s has no label' % (f, g))
        for c in re.findall(r'(?i)%XC%:\\(\w+\.(?:BAT|EXE|VBS))', text):
            if c.upper() == 'E0CM.EXE':
                continue
            expect(c.upper() in {x.upper() for x in have} or not e0g, '%s: calls %s, not on the medium' % (f, c))
        for w in re.findall(r'E0 WANT (\w+) (\w+)', text):
            expect(w[0] in ('plug', 'cut', 'swap', 'eject'), '%s: WANT %s unknown to the host' % (f, w[0]))
            expect(w[1] in ('stick', 'rstick', 'cd', 'k4', 'tb3'), '%s: device %s unknown to the host' % (f, w[1]))
    # 5. the INF: CRLF, its model the usb-storage ids, the image named
    with open(INF, 'rb') as h:
        raw = h.read()
    expect(b'\n' not in raw.replace(b'\r\n', b''), 'RDCUMSP.INF: not CRLF')
    t = raw.decode('ascii')
    expect('USB\\VID_46F4&PID_0001' in t, 'RDCUMSP.INF: no usb-storage id')
    expect('NTMPDriver,,RDCUMSC.SYS' in t and '*NTKERN' in t, 'RDCUMSP.INF: loader rows')
    with open(CINF, 'rb') as h:
        raw = h.read()
    expect(b'\n' not in raw.replace(b'\r\n', b''), 'RDCUMSPC.INF: not CRLF')
    t = raw.decode('ascii')
    expect('RDCUMS\\GenDisk' in t and 'RDCUMS\\GenCdRom' in t, 'RDCUMSPC.INF: no child ids')
    expect('DevLoader,,*IOS' in t and 'PortDriver,,RDCUMSIO.PDR' in t, 'RDCUMSPC.INF: loader rows')
    # 6. the reading's QEMU arguments and devices, with QMP and HMP faked
    if a.windows:
        run_e0, q, _ = load_windows(a.windows)
        R = make_reading(run_e0, q)
        calls = []
        q_qmp, q_hmp = q.qmp, q.hmp
        q.qmp = lambda port, cmd, args=None, **k: calls.append((cmd, args)) or {}
        q.hmp = lambda port, line, **k: calls.append(('hmp', line)) or ''
        try:
            for leg in LEGS:
                ns = argparse.Namespace(guest='98se', work=a.work or '.', port=48990, qemu='qemu-system-i386',
                                        layout=None, base='b', package='p', e0cm='e', leg=leg, cdimage='cd.iso')
                r = R(ns)
                r.stick, r.rstick, r.rstick2, r.k4, r.tb3 = 's.qcow2', 'r.qcow2', 'r2.qcow2', 'k.qcow2', 't.qcow2'
                r.disk = 'd.qcow2'
                r.medium = 'm'
                args = r.qemu_args('b1')
                expect('piix3-usb-uhci,id=uh' in args and not any('qemu-xhci' in x for x in args),
                       '%s: the controller is not UHCI alone' % leg)
                expect('isa-debugcon,iobase=0xe9,chardev=dbg' in args, '%s: no debug console' % leg)
                r.boots_lines = []
                r.all_lines = lambda: ['E0 EXIT install 0']
                args2 = r.qemu_args('b2')
                expect(('usb-storage' in ' '.join(args2)) == (leg == 'bios'),
                       '%s: the stick at power-on only in the bios leg' % leg)
                r.all_lines = lambda: ['E0 EXIT install 1']
                expect('usb-storage' not in ' '.join(r.qemu_args('b3')),
                       '%s: the stick at power-on after a failed install' % leg)
                r.note = lambda t: None
                for d in ('stick', 'rstick', 'cd', 'k4', 'tb3'):
                    calls[:] = []
                    r.plug(d)
                    adds = [c for c in calls if c[0] == 'device_add']
                    expect(len(adds) == 1 and adds[0][1]['bus'] == 'uh.0' and adds[0][1]['id'] == 'ms' + d,
                           '%s: plug %s gave %s' % (leg, d, adds))
                    if d == 'k4':
                        expect(adds and adds[0][1].get('logical_block_size') == 4096, 'k4 not 4096-byte blocks')
                    if d == 'rstick':
                        expect(adds and adds[0][1].get('removable') is True, 'rstick not removable')
                    if d == 'cd':
                        expect(any(c[0] == 'hmp' and 'media=cdrom' in c[1] for c in calls), 'cd not a CD drive')
                    expect(r.plugged == {d}, '%s: plugged %s after %s' % (leg, r.plugged, d))
        finally:
            q.qmp, q.hmp = q_qmp, q_hmp
    # 6b. the text memory as QEMU's xp gives it: rows of characters and attributes
    dump = '\n'.join('%016x: %s' % (0xb8000 + i * 16, ' '.join('0x%04x' % (0x0700 | ord('AB'[(i + k) % 2]))
                                                            for k in range(8))) for i in range(250))
    rows = text_rows(dump)
    expect(len(rows) == 25 and rows[0][:4] == 'ABAB' and rows[0][80:85] == ' | 07', 'text rows: %r' % rows[0][:90])
    expect(text_rows('')[0][:80].strip() == '', 'text rows: an empty dump gives blank rows')
    # 7. the guarded dialogs, on made-up 640x480 screens: what rdc-usb-windows's
    #    classifier answers and what the guarded one answers
    if a.windows:
        load_windows(a.windows)
        import screens      # noqa: E402

        class Scr(object):
            def __init__(self, ground):
                self.w, self.h = 640, 480
                self.p = [[ground] * 640 for _ in range(480)]

            def fill(self, x0, y0, x1, y1, c):
                for y in range(y0, y1):
                    for x in range(x0, x1):
                        self.p[y][x] = c

            def px(self, x, y):
                return self.p[y][x]

            def digest(self):
                return hashlib.sha256(repr(self.p).encode('ascii')).hexdigest()

        navy, teal, grey, white, black = (0, 0, 168), (87, 168, 168), (192, 199, 200), (255, 255, 255), (0, 0, 0)

        def window(s, x0, y0, x1, body, field=False, panel=False):
            s.fill(x0 - 3, y0 - 3, x1 + 4, y0 + 223, grey)      # the window's frame
            s.fill(x0, y0, x1 + 1, y0 + 18, navy)               # the title bar
            s.fill(x0, y0 + 18, x1 + 1, y0 + 220, body)
            if field:
                s.fill(x0 + 20, y0 + 150, x0 + 260, y0 + 170, white)
            if panel:
                s.fill(x0 + 5, y0 + 25, x0 + 150, y0 + 250, teal)

        cases = []
        s = Scr(navy)
        s.fill(0, 455, 640, 480, grey)                          # the task bar
        cases.append(('a navy desktop', s, 'other'))
        s2 = Scr(navy)
        window(s2, 30, 30, 430, black)
        cases.append(('a console window on a navy desktop', s2, 'other'))
        s3 = Scr(teal)
        window(s3, 30, 30, 430, black)
        s3.fill(40, 70, 420, 71, white)                         # a console's white edge
        cases.append(('a console window', s3, 'other'))
        s4 = Scr(navy)
        window(s4, 100, 100, 400, grey, field=True)
        cases.append(('the file copy on a navy desktop', s4, 'copy-files'))
        s5 = Scr(teal)
        window(s5, 100, 100, 400, grey)
        cases.append(('a box', s5, 'box'))
        s6 = Scr(teal)
        window(s6, 60, 60, 540, grey, panel=True)
        cases.append(('the wizard', s6, 'wizard'))
        orig = getattr(screens, 'dialog98')
        for what, scr, want in cases:
            got = orig(scr)
            expect(got == want, 'guarded dialogs: %s read as %s, not %s' % (what, got, want))
        expect(getattr(screens, 'msprobe_guarded', False), 'the classifier not guarded after load_windows')
        # the system's text-mode message: seen at two looks in a row, one
        # Escape; a desktop is no message
        m = Scr(navy)
        m.w, m.h = 720, 400
        m.p = [[navy] * 720 for _ in range(400)]
        m.fill(279, 176, 441, 192, (168, 168, 168))
        expect(blue_message(m), 'a text-mode message not seen')
        expect(not blue_message(s), 'a navy desktop taken for a text-mode message')
        sent, logged = [], []
        send = screens.q.send_chord
        screens.q.send_chord = lambda port, chord, *x, **k: sent.append(chord)
        try:
            w = screens.Watcher(48990, 'qwerty', '9x', a.work or '.', logged.append)
            w.keep = lambda scr, what: what
            t_sleep = time.sleep
            time.sleep = lambda x: None
            try:
                w.look9x(m)
                expect(sent == [], 'a text-mode message answered at its first look')
                w.look9x(m)
                expect(sent == ['esc'], 'a text-mode message at two looks: keys %s' % sent)
                sent[:] = []
                w.look9x(s)
                w.look9x(s)
                expect(sent == [], 'a navy desktop answered with %s' % sent)
            finally:
                time.sleep = t_sleep
        finally:
            screens.q.send_chord = send
    for f in fails:
        print('FAIL ' + f)
    print('selftest: %d checks, %d failed' % (n[0], len(fails)))
    return 1 if fails else 0


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest='cmd', required=True)
    p = sub.add_parser('leg')
    p.add_argument('--leg', required=True, choices=sorted(LEGS))
    p.add_argument('--system', required=True, choices=SYSTEMS)
    p.add_argument('--base', required=True, help='the installed system, only read')
    p.add_argument('--pkg', required=True, help='RDCUMSC.SYS and RDCUMSIO.PDR (probe build), RDCUMSP.INF and RDCUMSPC.INF')
    p.add_argument('--e0cm', required=True, help="rdc-usb-windows's E0CM.EXE")
    p.add_argument('--run', required=True, help='an empty folder')
    p.add_argument('--windows', required=True, help='a checkout of rdc-usb-windows (only read)')
    p.add_argument('--cdimage', help='a CD image for the scsi leg (the system CD)')
    p.add_argument('--qemu', default=shutil.which('qemu-system-i386') or 'qemu-system-i386')
    p.add_argument('--port', type=int, help='QMP port (VNC on the next); else GUESTQ_PORTBASE')
    p.add_argument('--distinct2', action='store_true',
                   help="the removable stick's second medium given a volume serial number and label of its own")
    p = sub.add_parser('check')
    p.add_argument('--run', required=True, help="a reading's folder (<run>/<system>)")
    p = sub.add_parser('selftest')
    p.add_argument('--windows', help='a checkout of rdc-usb-windows, for the medium and argument checks')
    p.add_argument('--work', help='unused folder name for the made-up readings')
    a = ap.parse_args()
    return {'leg': cmd_leg, 'check': cmd_check, 'selftest': cmd_selftest}[a.cmd](a)


if __name__ == '__main__':
    sys.exit(main())
