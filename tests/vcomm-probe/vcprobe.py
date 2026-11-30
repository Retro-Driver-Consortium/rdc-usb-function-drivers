"""The readings of the VCOMM probe build of rdcuser.sys (design record 0013,
section 7.1; docs/testing/serial-vcomm-probe.md) in QEMU guests of Windows
98 first edition, 98 SE, ME, 2000 and XP. Every run is an emulator reading.

The machine, the keys and the screen dumps are rdc-usb-windows's
tests/guests/rdcu-9x/vm9x.py, imported from a checkout of that repository
(--vm9x, else RDCU_WINDOWS\\tests\\guests\\rdcu-9x, else the sibling
..\\rdc-usb-windows beside this repository) and only read. The machine is
vm9x.MACHINE with no USB controller, standard VGA, no network, COM1 to
serial-<tag>.log and QEMU's isa-debugcon at 0xE9 to debugcon-<tag>.log,
where the probe image writes every line of its log.

  python vcprobe.py new   --base IMG --dir DIR --build OUT
  python vcprobe.py --port N start --dir DIR --tag T [--icount S] [--cdrom ISO] [--floppy]
  python vcprobe.py --port N install [--wait S] [--me] the Add New Hardware wizard (9x)
  python vcprobe.py --port N run "LINE" [--wait S]     Start, Run, LINE, Enter
  python vcprobe.py --port N step --dir DIR --tag T "ARGS"   D:\\VPSTEP.BAT ARGS, waited for
  python vcprobe.py --port N diag --dir DIR --tag T NAME     D:\\VPDIAG.BAT NAME, waited for
  python vcprobe.py --port N ntstep --dir DIR --tag T STEP   A:\\VPNT.CMD STEP, waited for (NT)
  python vcprobe.py --port N keys CHORD... | type TEXT | shot PNG | quit

new makes DIR (outside any synchronised folder): a qcow2 overlay of the
base image (only read), the medium folder (D: on the guest, QEMU's vvfat,
its writes discarded) with this folder's guest scripts and the build's
rdcuser.sys, rdcuvpt.exe and rdcuvp.inf, and reading.json with their
SHA-256. The overlay is the caller's to delete. Python 3, standard library
only; qemu-system-x86_64 on PATH, or --qemu.
"""

import argparse
import json
import os
import shutil
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))


def load_vm9x(path):
    cands = [path] if path else []
    if os.environ.get('RDCU_WINDOWS'):
        cands.append(os.path.join(os.environ['RDCU_WINDOWS'], 'tests', 'guests', 'rdcu-9x'))
    cands.append(os.path.join(HERE, '..', '..', '..', 'rdc-usb-windows', 'tests', 'guests', 'rdcu-9x'))
    for c in cands:
        if os.path.exists(os.path.join(c, 'vm9x.py')):
            sys.path.insert(0, os.path.abspath(c))
            import vm9x
            return vm9x
    raise SystemExit('vm9x.py not found; name rdc-usb-windows\'s tests/guests/rdcu-9x with --vm9x')


def new(a, vm9x):
    d = os.path.abspath(a.dir)
    if os.path.exists(d):
        raise SystemExit('%s exists already: a reading starts from a new folder' % d)
    os.makedirs(os.path.join(d, 'screens'))
    qi = vm9x.qemu_img(a.qemu)
    info = json.loads(subprocess.run([qi, 'info', '--force-share', '--output=json', a.base],
                                     capture_output=True, text=True, check=True).stdout)
    subprocess.run([qi, 'create', '-f', 'qcow2', '-b', os.path.abspath(a.base), '-F', info['format'],
                    os.path.join(d, 'disk.qcow2')], check=True, capture_output=True)
    m = os.path.join(d, 'medium')
    os.makedirs(m)
    for f in os.listdir(os.path.join(HERE, 'guest')):
        shutil.copy(os.path.join(HERE, 'guest', f), m)
    files = ('rdcuser.sys', 'rdcuvpt.exe', 'rdcuvp.inf')
    for f in files:
        shutil.copy(os.path.join(a.build, f), os.path.join(m, f.upper()))
    rec = {'base': os.path.abspath(a.base), 'base_format': info['format'],
           'sha256': {f.upper(): vm9x.sha256(os.path.join(m, f.upper())) for f in files}}
    with open(os.path.join(d, 'reading.json'), 'w') as f:
        json.dump(rec, f, indent=1)
    print(json.dumps(rec, indent=1))


def start(a, vm9x):
    d = os.path.abspath(a.dir)
    vnc = a.port + 1 - 5900
    args = list(vm9x.MACHINE) + [
        '-name', 'rdcuvp-' + a.tag, '-nic', 'none',
        '-vga', 'none', '-device', 'VGA,id=rdvga,addr=0x2',
        '-display', 'none', '-vnc', '127.0.0.1:%d' % vnc,
        '-qmp', 'tcp:127.0.0.1:%d,server=on,wait=off' % a.port,
        '-monitor', 'none', '-parallel', 'none',
        '-serial', 'file:' + os.path.join(d, 'serial-%s.log' % a.tag),
        '-chardev', 'file,id=dbg,path=' + os.path.join(d, 'debugcon-%s.log' % a.tag),
        '-device', 'isa-debugcon,iobase=0xe9,chardev=dbg',
        '-action', 'reboot=shutdown',
        '-drive', 'if=none,id=hd0,format=qcow2,file=' + os.path.join(d, 'disk.qcow2'),
        '-device', 'ide-hd,drive=hd0,bus=ide.0,unit=0',
        '-boot', 'order=c']
    if a.floppy:
        # Windows 2000 did not open the medium as an IDE disk; the floppy it does.
        args += ['-drive', 'if=floppy,index=0,format=raw,snapshot=on,file=fat:floppy:12:' + os.path.join(d, 'medium')]
    else:
        args += ['-drive', 'if=none,id=md0,format=raw,snapshot=on,file=fat:16:' + os.path.join(d, 'medium'),
                 '-device', 'ide-hd,drive=md0,bus=ide.0,unit=1']
    if a.icount is not None:
        args += ['-icount', 'shift=%d' % a.icount]
    if a.cdrom:
        args += ['-drive', 'if=none,id=cd0,format=raw,readonly=on,media=cdrom,file=' + os.path.abspath(a.cdrom),
                 '-device', 'ide-cd,drive=cd0,bus=ide.1,unit=0']
    with open(os.path.join(d, 'cmdline-%s.txt' % a.tag), 'w') as f:
        f.write(subprocess.list2cmdline([a.qemu] + args) + '\n')
    out = open(os.path.join(d, 'qemu-%s.out' % a.tag), 'wb')
    flags = 0x00000008 | 0x00000200 if os.name == 'nt' else 0
    p = subprocess.Popen([a.qemu] + args, stdout=out, stderr=subprocess.STDOUT,
                         stdin=subprocess.DEVNULL, creationflags=flags)
    with open(os.path.join(d, 'qemu.pid'), 'a') as f:
        f.write('%s %d\n' % (a.tag, p.pid))
    t = time.time()
    while time.time() - t < 30:
        try:
            vm9x.qmp(a.port, 'query-status', timeout=5)
            break
        except Exception:
            if p.poll() is not None:
                raise SystemExit('QEMU ended at start; see qemu-%s.out' % a.tag)
            time.sleep(0.5)
    print('started %s pid %d' % (a.tag, p.pid), flush=True)


def keys(vm9x, port, chord, wait):
    vm9x.send_codes(port, vm9x.chord_codes(chord))
    time.sleep(wait)


# US Dvorak as the keys of a US keyboard type it (the XP image's layout):
# the key to press for each character Dvorak gives.
_QW = "qwertyuiop[]asdfghjkl;'zxcvbnm,./-="
_DV = "',.pyfgcrl/=aoeuidhtns-;qjkxbmwvz[]"
DVORAK = None


def dvorak_key(c):
    lower = c.lower() if c.isalpha() else c
    shifted = {'"': "'", ':': ';', '<': ',', '>': '.', '?': '/', '_': '-', '+': '=', '{': '[', '}': ']'}
    base = shifted.get(c, lower)
    if base in _DV:
        k = _QW[_DV.index(base)]
        if c.isupper() or c in shifted:
            k = {"'": '"', ';': ':', ',': '<', '.': '>', '/': '?', '-': '_', '=': '+', '[': '{', ']': '}'}.get(k, k.upper())
        return k
    return c


def type_text(vm9x, port, text, wait):
    if DVORAK:
        text = ''.join(dvorak_key(c) for c in text)
    for c in text:
        vm9x.send_codes(port, vm9x.char_codes(c))
        time.sleep(0.12)
    time.sleep(wait)


CTRLESC = False


def run(vm9x, port, text, wait):
    # The 2000 and XP images took no Windows key from QEMU's PS/2 keyboard:
    # there the Start menu's Run is used (--ctrlesc). On XP's menu R moves
    # between All Programs and Printers and Faxes; Run is three below the
    # latter. On 2000's, Run is second from the bottom.
    if CTRLESC == 'xp':
        keys(vm9x, port, 'ctrl-esc', 3)
        for k in ('r', 'r', 'down', 'down', 'down', 'ret'):
            keys(vm9x, port, k, 1)
        time.sleep(5)
    elif CTRLESC:
        keys(vm9x, port, 'ctrl-esc', 3)
        for k in ('up', 'up', 'ret'):
            keys(vm9x, port, k, 1)
        time.sleep(5)
    else:
        keys(vm9x, port, 'meta_l-r', 6)
    keys(vm9x, port, 'ctrl-a', 0.5)
    type_text(vm9x, port, text, 1)
    keys(vm9x, port, 'ret', wait)


def serial_text(d, tag):
    p = os.path.join(d, 'serial-%s.log' % tag)
    if not os.path.exists(p):
        return ''
    with open(p, 'rb') as f:
        return f.read().decode('latin-1')


def wait_serial(d, tag, text, limit, after=0):
    t = time.time()
    while time.time() - t < limit:
        if text in serial_text(d, tag)[after:]:
            return True
        time.sleep(2)
    print('no "%s" on COM1 of %s within %d s' % (text, tag, limit), flush=True)
    return False


def install(vm9x, port, wait, me):
    """The Add New Hardware wizard as tests/guests/ntwdm/wdm98.py of
    rdc-usb-windows drives it: Next; Next (the search for Plug and Play
    devices); No, the device is not in the list; No, select it from a list;
    Other devices; Have Disk, D:\\; the first model (the probe device sorts
    before the probe port); Next; Finish. ME's wizard has no page between
    the model and Finish (--me)."""
    run(vm9x, port, 'rundll32.exe shell32.dll,Control_RunDLL sysdm.cpl @1', 15)
    keys(vm9x, port, 'ret', 8)
    keys(vm9x, port, 'ret', 45)
    keys(vm9x, port, 'alt-n', 2)
    keys(vm9x, port, 'ret', 10)
    keys(vm9x, port, 'alt-n', 2)
    keys(vm9x, port, 'ret', 12)
    type_text(vm9x, port, 'O', 2)
    keys(vm9x, port, 'ret', 15)
    keys(vm9x, port, 'alt-h', wait)
    type_text(vm9x, port, 'D:' + chr(92), 1)
    keys(vm9x, port, 'ret', 10)
    if not me:
        keys(vm9x, port, 'ret', 10)
    keys(vm9x, port, 'ret', 20)


def batch(vm9x, a, line, end, limit, close=True):
    before = len(serial_text(a.dir, a.tag))
    run(vm9x, a.port, line, 4)
    ok = wait_serial(a.dir, a.tag, end, limit, before)
    time.sleep(4)
    # On 9x the finished box keeps COM1 open and the next step's writes
    # would fail; on NT the window closes itself.
    if close:
        keys(vm9x, a.port, 'alt-f4', 3)
    print(serial_text(a.dir, a.tag)[before:], flush=True)
    return ok


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--qemu', default=os.environ.get('RDCU_QEMU', 'qemu-system-x86_64'))
    ap.add_argument('--vm9x', default='')
    ap.add_argument('--port', type=int)
    ap.add_argument('--dvorak', action='store_true', help='the guest types US Dvorak (the XP image)')
    ap.add_argument('--ctrlesc', choices=('2000', 'xp'), help="Run through the Start menu (2000, XP)")
    sub = ap.add_subparsers(dest='cmd', required=True)
    s = sub.add_parser('new')
    s.add_argument('--base', required=True)
    s.add_argument('--dir', required=True)
    s.add_argument('--build', required=True)
    s = sub.add_parser('start')
    s.add_argument('--dir', required=True)
    s.add_argument('--tag', required=True)
    s.add_argument('--icount', type=int)
    s.add_argument('--floppy', action='store_true', help='the medium as floppy A: (2000, XP)')
    s.add_argument('--cdrom', help="the system's CD, read-only (HyperTerminal's install)")
    s = sub.add_parser('install')
    s.add_argument('--wait', type=int, default=5)
    s.add_argument('--me', action='store_true')
    s = sub.add_parser('run')
    s.add_argument('line')
    s.add_argument('--wait', type=float, default=4)
    for n in ('step', 'diag', 'ntstep'):
        s = sub.add_parser(n)
        s.add_argument('--dir', required=True)
        s.add_argument('--tag', required=True)
        s.add_argument('--limit', type=int, default=180)
        s.add_argument('args')
    s = sub.add_parser('keys')
    s.add_argument('chords', nargs='+')
    s.add_argument('--wait', type=float, default=1)
    s = sub.add_parser('type')
    s.add_argument('text')
    s = sub.add_parser('shot')
    s.add_argument('png')
    sub.add_parser('quit')
    a = ap.parse_args()
    vm9x = load_vm9x(a.vm9x)
    global CTRLESC, DVORAK
    CTRLESC = a.ctrlesc
    DVORAK = a.dvorak
    if a.cmd == 'new':
        new(a, vm9x)
    elif a.cmd == 'start':
        start(a, vm9x)
    elif a.cmd == 'install':
        install(vm9x, a.port, a.wait, a.me)
    elif a.cmd == 'run':
        run(vm9x, a.port, a.line, a.wait)
    elif a.cmd == 'step':
        a.dir = os.path.abspath(a.dir)
        return 0 if batch(vm9x, a, 'D:' + chr(92) + 'VPSTEP.BAT ' + a.args,
                          'RD STEP-END ' + a.args.split()[0], a.limit) else 1
    elif a.cmd == 'diag':
        a.dir = os.path.abspath(a.dir)
        return 0 if batch(vm9x, a, 'D:' + chr(92) + 'VPDIAG.BAT ' + a.args,
                          'RD LOG-END ' + a.args, a.limit) else 1
    elif a.cmd == 'ntstep':
        a.dir = os.path.abspath(a.dir)
        return 0 if batch(vm9x, a, 'A:' + chr(92) + 'VPNT.CMD ' + a.args,
                          'RD STEP-END ' + a.args.split()[0], a.limit, close=False) else 1
    elif a.cmd == 'keys':
        for c in a.chords:
            keys(vm9x, a.port, c, a.wait)
    elif a.cmd == 'type':
        type_text(vm9x, a.port, a.text, 0.5)
    elif a.cmd == 'shot':
        vm9x.shot(a.port, a.png)
    elif a.cmd == 'quit':
        vm9x.qmp(a.port, 'quit', allow_error=True)
    return 0


if __name__ == '__main__':
    sys.exit(main())
