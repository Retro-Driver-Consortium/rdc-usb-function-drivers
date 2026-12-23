"""The device legs' checks (README.md): pure functions over the guest's
LOG-BEGIN blocks and COM1 lines and the host's own record, so that the host
test can feed them made-up readings. Each check is (key, verdict, detail),
the verdict PASS, FAIL (the guest said it did not work) or NOT READ (the
guest did not say)."""

import re


NET_ID = "VID_0525&PID_A4A2"        # QEMU's usb-net
AUD_ID = "VID_46F4&PID_0002"        # QEMU's usb-audio
GATEWAY = "10.0.2.2"                # QEMU's user-mode network: the gateway answers a ping, DHCP gives 10.0.2.15
PASS, FAIL, NOTREAD = "PASS", "FAIL", "NOT READ"


def tree(text):
    """E0CM tree lines: (depth, status, problem, id, name)."""
    out = []
    for l in (text or "").splitlines():
        p = [x.strip() for x in l.split("|")]
        if len(p) < 5 or not p[0].isdigit():
            continue
        pr = int(p[2][8:]) if p[2].startswith("problem=") and p[2][8:].isdigit() else None
        out.append((int(p[0]), p[1], pr, p[3], "|".join(p[4:])))
    return out


def subtree(t, match):
    """The first node whose id holds match and the nodes under it."""
    for i, n in enumerate(t):
        if match.upper() in n[3].upper():
            sub = [n]
            for m in t[i + 1:]:
                if m[0] <= n[0]:
                    break
                sub.append(m)
            return sub
    return []


def exit_of(lines, step):
    """The code of the guest's last 'E0 EXIT <step> <code>', or None."""
    code = None
    for l in lines:
        p = l.split()
        if len(p) >= 4 and p[0] == "E0" and p[1] == "EXIT" and p[2] == step and p[3].lstrip("-").isdigit():
            code = int(p[3])
    return code


def said(lines, word):
    """The guest's last 'E0 CHECK <word> <verdict>' verdict, or None."""
    v = None
    for l in lines:
        p = l.split()
        if len(p) >= 4 and p[0] == "E0" and p[1] == "CHECK" and p[2] == word:
            v = p[3]
    return v


def rows(text, tag):
    """The fields of each 'TAG|a|b|...' line of the guest's WMI query."""
    out = []
    for l in (text or "").splitlines():
        p = l.strip().split("|")
        if p and p[0] == tag:
            out.append(p[1:])
    return out


def net_checks(logs, lines):
    c = []
    rc = exit_of(lines, "install")
    c.append(("stage", PASS if rc == 0 else NOTREAD if rc is None else FAIL,
              "the INF staged: exit %s" % rc))
    t = tree(logs.get("tree"))
    node = subtree(t, NET_ID)
    if not t:
        c.append(("bound", NOTREAD, "no device tree after the plug"))
        c.append(("started", NOTREAD, "no device tree after the plug"))
    elif not node:
        c.append(("bound", FAIL, "no device with %s in the tree" % NET_ID))
        c.append(("started", FAIL, "no device with %s in the tree" % NET_ID))
    else:
        n = node[0]
        drivers = rows(logs.get("netq"), "DRV")
        matching = [r[0] for r in drivers if len(r) >= 4
                    and r[3].casefold() == n[4].casefold()
                    and r[1].casefold() == "retro driver consortium"
                    and re.fullmatch(r"(rdcurnds|oem[0-9]+)\.inf", r[0], re.IGNORECASE)]
        if "(RDC)" not in n[4]:
            c.append(("bound", FAIL, "the device is named '%s'" % n[4]))
        elif not drivers:
            c.append(("bound", NOTREAD, "no WMI driver record for the RNDIS device"))
        elif not matching:
            c.append(("bound", FAIL, "no RDC INF in WMI for '%s'" % n[4]))
        else:
            c.append(("bound", PASS, "named '%s', WMI INF %s" % (n[4], matching[0])))
        c.append(("started", PASS if n[2] == 0 else FAIL, "problem %s" % n[2]))
    nic = [r for r in rows(logs.get("netq"), "NIC") if NET_ID in "|".join(r).upper()]
    if "netq" not in logs:
        c.append(("nic", NOTREAD, "the WMI query was not read"))
        c.append(("connected", NOTREAD, "the WMI query was not read"))
    elif not nic:
        c.append(("nic", FAIL, "no network adapter of %s" % NET_ID))
        c.append(("connected", FAIL, "no network adapter of %s" % NET_ID))
    else:
        c.append(("nic", PASS, "adapter '%s'" % nic[0][0]))
        st = nic[0][2] if len(nic[0]) > 2 else ""
        c.append(("connected", PASS if st == "2" else FAIL, "NetConnectionStatus %s (2 is connected)" % st))
    # The configuration of that adapter (the same WMI Index), got by DHCP.
    idx = nic[0][5] if nic and len(nic[0]) > 5 else None
    cfg = rows(logs.get("netq"), "CFG")
    ip = [r for r in cfg if idx is not None and len(r) > 4 and r[4] == idx and r[1] == "True"
          and any(x.startswith("10.0.2.") for x in r[2].split(","))]
    if "netq" not in logs:
        c.append(("dhcp", NOTREAD, "the WMI query was not read"))
    else:
        c.append(("dhcp", PASS if ip else FAIL, "address %s" % (ip[0][2] if ip else "none from DHCP in 10.0.2.0/24 on that adapter")))
    pg = logs.get("ping")
    prc = exit_of(lines, "ping")
    if pg is None or prc is None:
        c.append(("ping", NOTREAD, "no ping of %s was read" % GATEWAY))
    else:
        ok = prc == 0 and ("Reply from %s: bytes=" % GATEWAY) in pg and "TTL=" in pg
        c.append(("ping", PASS if ok else FAIL, "ping %s exit %s%s" % (GATEWAY, prc, "" if ok else ", no reply from it")))
    return c


def uac1_checks(logs, lines):
    c = []
    s = said(lines, "audio-uac1-stage")
    rc = exit_of(lines, "install")
    c.append(("stage", PASS if s == "PASS" and rc == 0 else NOTREAD if s is None or rc is None else FAIL,
              "the test uac1 staged: %s, phase 1 exit %s" % (s, rc)))
    t = tree(logs.get("tree"))
    sub = subtree(t, AUD_ID)
    if not t:
        c.append(("bound", NOTREAD, "no device tree after the plug"))
        c.append(("started", NOTREAD, "no device tree after the plug"))
    elif not sub:
        c.append(("bound", FAIL, "no device with %s in the tree" % AUD_ID))
        c.append(("started", FAIL, "no device with %s in the tree" % AUD_ID))
    else:
        aud = [n for n in sub if "audio" in n[4].lower()]
        names = ", ".join("'%s'" % n[4] for n in aud)
        c.append(("bound", PASS if aud and all("(RDC)" in n[4] for n in aud) else FAIL,
                  "audio functions %s (the test uac1 names its devices with (RDC); usbaudio.sys's is "
                  "'USB Audio Device')" % (names or "none")))
        bad = [n for n in sub if n[2] != 0]
        c.append(("started", PASS if not bad else FAIL,
                  "problem codes %s" % ", ".join("%s on '%s'" % (n[2], n[4]) for n in (bad or sub))))
    f = said(lines, "audio-uac1-file")
    c.append(("file", PASS if f == "PASS" else NOTREAD if f is None else FAIL,
              "rdcuuac1.sys in SYSTEM32\\DRIVERS: %s" % f))
    return c


def verdict(items, ended):
    """0 every check passed and the guest ended, 1 a check failed, 2 the rest."""
    if any(x[1] == FAIL for x in items):
        return 1
    return 0 if ended and all(x[1] == PASS for x in items) else 2


def report(items):
    return "".join("%-10s %-9s %s\n" % (k, v, d) for k, v, d in items)

# Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
def sign_checks(logs, lines, uas=False):
    import rigsign
    out = []

    def add(name, evidence, ok, detail):
        out.append((name, NOTREAD if not evidence else PASS if ok else FAIL, detail))

    phase = dict(rigsign.check_phase0(logs.get('signing-cert'), logs.get('signing-bcdedit')))
    cert_exit = [l.split()[3:] for l in lines if l.startswith('E0 EXIT signing-cert ')]
    add('certificates', 'signing-cert' in logs and bool(cert_exit),
        phase['certificates'] and cert_exit[-1] == ['0', '0'] if cert_exit else False,
        'public certificate added to Root and TrustedPublisher')
    add('testsigning', 'signing-bcdedit' in logs, phase['testsigning'], 'phase 0 boot entry shows testsigning Yes')
    current = dict(rigsign.check_phase0('', logs.get('signing-current')))['testsigning']
    add('reboot-mode', 'signing-current' in logs, current, 'next start shows testsigning Yes')
    copy = exit_of(lines, 'signing-copy')
    add('copy', copy is not None and 'signing-copy' in logs, copy == 0, 'package copied to the system disk')
    stage = exit_of(lines, 'signed-stage')
    add('stage', stage is not None and 'signed-stage' in logs, stage == 0, 'signed INF staging exit %s' % stage)
    published = re.findall(r'\boem\d+\.inf\b', logs.get('signed-stage', ''), re.I)
    pub = logs.get('signed-published')
    setup = logs.get('signed-setupapi')
    matched = logs.get('signed-inf-match')
    # A published name must belong to this staging operation, not an unrelated
    # package already in the store. The listing or setup log confirms that name.
    publication = any(re.search(r'\b' + re.escape(n) + r'\b', (pub or '') + '\n' + (setup or ''), re.I)
                      for n in published)
    if matched is not None:
        publication = any(re.fullmatch(r'oem\d+\.inf', name.strip(), re.I) for name in matched.splitlines())
    add('published', stage is not None and 'signed-stage' in logs
        and (matched is not None or pub is not None or setup is not None),
        stage == 0 and publication, 'staged OEM INF confirmed')
    create = exit_of(lines, 'signed-create')
    start = exit_of(lines, 'signed-start')
    if uas:
        check_signed_uas(add, logs, lines, copy)
    else:
        add('kernel', copy is not None and 'signing-copy' in logs and create is not None and start is not None
            and 'signed-create' in logs and 'signed-start' in logs,
            copy == 0 and create == 0 and start == 0,
            'signed service create %s, start %s' % (create, start))
    us = exit_of(lines, 'unsigned-stage')
    uc = exit_of(lines, 'unsigned-create')
    ur = exit_of(lines, 'unsigned-start')
    stage_read = us is not None and 'unsigned-stage' in logs
    start_read = uc is not None and ur is not None and 'unsigned-create' in logs and 'unsigned-start' in logs
    add('control-stage', stage_read, us != 0, 'unsigned staging exit %s' % us)
    add('control', copy is not None and 'signing-copy' in logs and start_read,
        copy == 0 and uc == 0 and ur == 577,
        'unsigned service create %s, start %s: refused with 577 (invalid image hash)' % (uc, ur))
    return out


def check_signed_uas(add, logs, lines, copy):
    tree_rc = exit_of(lines, 'signed-tree')
    service_rc = exit_of(lines, 'signed-query')
    image_rc = exit_of(lines, 'signed-image')
    keys = ('signed-tree', 'signed-nodes', 'signed-config', 'signed-service', 'signed-image')
    evidence = all(k in logs for k in keys) and None not in (copy, tree_rc, service_rc, image_rc)
    tree = devnode_tree(logs.get('signed-tree')) or {}
    query = logs.get('signed-nodes', '')
    matches = [r for r in rows(query, 'NODE') if len(r) == 5
               and r[0].upper().startswith('USB\\VID_46F4&PID_0003\\')]
    bound = False
    for instance, _, problem, driver, _ in matches:
        node = tree.get(instance.upper())
        if node and problem == '0' and driver.lower() == 'rdcuas':
            bound = node[2] == 0 and bool((node_status(node) or 0) & DN_STARTED)
            if bound:
                break
    configured = re.search(r'^\s*START_TYPE\s*:\s*3\b', logs.get('signed-config', ''), re.M)
    service = logs.get('signed-service', '')
    running = (re.search(r'^\s*SERVICE_NAME\s*:\s*rdcuas\s*$', service, re.I | re.M)
               and re.search(r'^\s*STATE\s*:\s*4\s+RUNNING\b', service, re.I | re.M))
    add('kernel', evidence, copy == tree_rc == service_rc == image_rc == 0
        and ('HOST SIGN UAS present' in lines or 'HOST SIGN UAS plug OK' in lines)
        and query.rstrip().endswith('QUERY|OK') and bound
        and configured and running,
        'UAS node started %s, demand start %s, service query %s, staged image compare %s'
        % (bound, bool(configured), service_rc, image_rc))


def sign_sample():
    cert = 'CertUtil: -addstore command completed successfully.\n'
    logs = {'signing-cert': cert * 2, 'signing-bcdedit': 'testsigning Yes\n',
            'signing-current': 'testsigning Yes\n', 'signing-copy': 'copied',
            'signed-stage': 'Driver package published: oem7.inf', 'signed-published': 'Published name: oem7.inf',
            'signed-create': '[SC] CreateService SUCCESS', 'signed-start': '[SC] SERVICE_NAME: rigsigned',
            'unsigned-stage': 'Adding the driver package failed', 'unsigned-create': '[SC] CreateService SUCCESS',
            'unsigned-start': '[SC] StartService FAILED 577'}
    codes = [('signing-cert', '0 0'), ('signing-copy', 0), ('signed-stage', 0),
             ('signed-create', 0), ('signed-start', 0), ('unsigned-stage', 1),
             ('unsigned-create', 0), ('unsigned-start', 577)]
    return logs, ['E0 BOOT nt'] + ['E0 EXIT %s %s' % p for p in codes] + ['E0 END']


def sign_selftest(want):
    logs, lines = sign_sample()
    n = 0
    for key, block, change, expected in [
            ('kernel', 'signed-start', '577', PASS),
            ('published', 'signed-published', 'oem8.inf', FAIL),
            ('reboot-mode', 'signing-current', 'testsigning No', FAIL),
            ('certificates', 'signing-cert', '', FAIL)]:
        got = dict((k, v) for k, v, _ in sign_checks(dict(logs, **{block: change}), lines))
        want(got[key] == expected, 'sign altered %s: %s' % (block, got))
        n += 1
    for step, code, key, expected in [('unsigned-start', 31, 'control', FAIL),
                                       ('unsigned-start', 0, 'control', FAIL),
                                       ('unsigned-stage', 1, 'control-stage', PASS),
                                       ('unsigned-stage', 0, 'control-stage', FAIL),
                                       ('signed-create', 5, 'kernel', FAIL),
                                       ('signed-start', 0, 'kernel', PASS),
                                       ('signed-start', 31, 'kernel', FAIL),
                                       ('signed-start', 2, 'kernel', FAIL),
                                       ('signed-start', 577, 'kernel', FAIL)]:
        altered = [l if not l.startswith('E0 EXIT '+step+' ') else 'E0 EXIT %s %s' % (step, code) for l in lines]
        got = dict((k, v) for k, v, _ in sign_checks(logs, altered))
        want(got[key] == expected, 'sign exit %s: %s' % (step, got))
        n += 1
    want(all(v == NOTREAD for _, v, _ in sign_checks({}, [])), 'missing signing evidence must be NOT READ')
    nocopy = [l for l in lines if not l.startswith('E0 EXIT signing-copy ')]
    got = dict((k, v) for k, v, _ in sign_checks(logs, nocopy))
    want(got['kernel'] == NOTREAD and got['control'] == NOTREAD, 'copy reply taken away: kernel and control are NOT READ: %s' % got)
    n += 1
    instance = r'USB\VID_46F4&PID_0003\TEST'
    logs.update({'signed-stage': 'Driver package added successfully',
                 'signed-inf-match': 'oem21.inf\n',
                 'signed-tree': '0 | status=8 | problem=0 | ROOT\\ACPI | root\n'
                                '1 | status=8 | problem=0 | %s | USB Attached SCSI Storage (RDC)\n' % instance,
                 'signed-nodes': 'NODE|%s|USB Attached SCSI Storage (RDC)|0|rdcuas|;\nQUERY|OK\n' % instance,
                 'signed-config': 'START_TYPE : 3 DEMAND_START\n',
                 'signed-service': 'SERVICE_NAME: rdcuas\n STATE : 4 RUNNING\n',
                 'signed-image': 'FC: no differences encountered\n'})
    lines += ['HOST SIGN UAS present', 'E0 EXIT signed-tree 0', 'E0 EXIT signed-query 0', 'E0 EXIT signed-image 0']
    for key, block, value, expected in [
            ('published', 'signed-inf-match', 'unrelated.inf', FAIL),
            ('published', 'signed-inf-match', '', FAIL),
            ('kernel', 'signed-tree', logs['signed-tree'].replace('status=8', 'status=0'), FAIL),
            ('kernel', 'signed-nodes', logs['signed-nodes'].replace('|rdcuas|', '|USBSTOR|'), FAIL),
            ('kernel', 'signed-config', 'START_TYPE : 4 DISABLED', FAIL),
            ('kernel', 'signed-service', 'SERVICE_NAME: rdcuas\n STATE : 1 STOPPED', FAIL),
            ('kernel', 'signed-image', None, NOTREAD)]:
        changed = dict(logs)
        if value is None:
            del changed[block]
        else:
            changed[block] = value
        got = {k: v for k, v, _ in sign_checks(changed, lines, uas=True)}
        want(got[key] == expected, 'signed UAS evidence changed: %s %s' % (block, got))
        n += 1
    got = {k: v for k, v, _ in sign_checks(logs, lines, uas=True)}
    want(got['published'] == got['kernel'] == PASS, 'signed UAS with Vista-style staging output')
    for changed in (lines[:-4] + lines[-3:], lines[:-1] + ['E0 EXIT signed-image 1']):
        got = {k: v for k, v, _ in sign_checks(logs, changed, uas=True)}
        want(got['kernel'] == FAIL, 'signed UAS missing host plug or image differs')
        n += 1
    return n + 1



DN_STARTED = 0x8


def node_status(node):
    match = re.fullmatch(r'status=(?:0x)?([0-9a-f]{1,8})', node[1], re.I)
    return int(match[1], 16) if match else None


def devnode_tree(text):
    nodes = tree(text)
    # E0CM emits a single rooted tree. Reject truncated rows, missing IDs,
    # duplicate instances and jumps that skip a parent level.
    if not nodes or len(nodes) != len((text or '').strip().splitlines()) or nodes[0][0] != 0:
        return None
    by_id = {}
    depth = -1
    for node in nodes:
        instance = node[3].upper()
        if not instance or instance in by_id or node[0] > depth + 1 or (by_id and node[0] == 0):
            return None
        by_id[instance] = node
        depth = node[0]
    return by_id


DEVNODE_BLOCKS = r'(?:tree|nodes|service|tree-after)'
DEVNODE_CYCLE = re.compile(r'^E0 (?:WANT (?:plug|unplug) dev$|'
                           r'(?:LOG-(?:BEGIN|END)|EXIT) ' + DEVNODE_BLOCKS + r'(?: |$))')


def devnode_cycle_count(lines):
    """Recover boot boundaries from the guest's boot markers in older records."""
    boot = 0
    cycles = set()
    for line in lines:
        if line.startswith('E0 BOOT'):
            boot += 1
        elif DEVNODE_CYCLE.match(line):
            cycles.add(boot)
    return len(cycles)


def outside_subtrees(nodes, roots):
    """The initial nodes that must remain after removal of the matched subtrees."""
    retained = set()
    removed_depth = None
    for instance, node in nodes.items():
        depth = node[0]
        if removed_depth is not None and depth > removed_depth:
            continue
        removed_depth = depth if instance in roots else None
        if removed_depth is None:
            retained.add(instance)
    return retained


def devnode_checks(logs, lines, hwid=NET_ID, service="usb_rndisx", binding="(RDC)",
                   nt=True, cycle_count=None):
    """Identify every matched instance before interpreting its state."""
    out = []

    def add(name, evidence, ok, detail):
        out.append((name, NOTREAD if not evidence else PASS if ok else FAIL, detail))

    stage = exit_of(lines, 'install')
    add('stage', bool(logs.get('stage', '').strip()) and stage is not None, stage == 0,
        'package staging exit %s' % stage)
    ended = any(l.startswith('E0 END') for l in lines)
    if (cycle_count not in (None, 0, 1) or devnode_cycle_count(lines) > 1
            or any(re.fullmatch(DEVNODE_BLOCKS + r'[_#][0-9]+', name) for name in logs)
            or any(lines.count(event) > 1 for event in ('E0 WANT plug dev', 'E0 WANT unplug dev',
                                                       'HOST DEV plug OK', 'HOST DEV unplug OK'))):
        for name in ('bound', 'started', 'service-running', 'removed'):
            add(name, False, False, 'device evidence spans more than one plug cycle')
        add('ended', ended, True, 'guest reached E0 END')
        return out
    before_rc = exit_of(lines, 'tree')
    before = devnode_tree(logs.get('tree')) if before_rc == 0 else None
    query = logs.get('nodes', '')
    inventory = rows(query, 'NODE')
    complete = query.rstrip().endswith('QUERY|OK') and all(len(r) == 5 and r[0] for r in inventory)
    matched = [r for r in inventory if hwid.upper() in (r[0] + ';' + r[-1]).upper()] if complete else []
    ids = {r[0].upper() for r in matched}
    plug = 'E0 WANT plug dev' in lines and 'HOST DEV plug OK' in lines
    identified = complete and plug
    covered = identified and before is not None and ids <= before.keys()
    nodes = [before[i] for i in sorted(ids)] if covered else []
    services = [r[3].strip().lower() for r in matched]
    service_read = identified and bool(ids) and all(services)
    service_bound = all(v == service.lower() for v in services)
    binding_read = covered and all(n[4] for n in nodes) and (not ids or not nt or service_read)
    add('bound', binding_read or (identified and before_rc not in (None, 0)),
        binding_read and bool(ids) and all(binding.lower() in n[4].lower() for n in nodes)
        and (not nt or service_bound),
        'matching %s: %s; services %s' % (hwid, ', '.join(n[4] for n in nodes) or 'none', services))
    status = [node_status(n) for n in nodes]
    start_read = covered and all(st is not None and n[2] is not None for st, n in zip(status, nodes))
    add('started', start_read, start_read and bool(ids) and all(st & DN_STARTED and n[2] == 0 for st, n in zip(status, nodes)),
        'instance status %s, problem codes %s' % (status, [n[2] for n in nodes]))
    state = logs.get('service', '')
    named = re.search(r'^\s*SERVICE_NAME\s*:\s*([^\r\n]+)', state, re.I | re.M)
    running = re.search(r'^\s*STATE\s*:\s*([1-7])\b', state, re.I | re.M)
    rc = exit_of(lines, 'service')
    failed = re.search(r'^\[SC\].*\bFAILED\s+\d+\b', state, re.I | re.M) or (
        'SERVICE_MISSING' in state.splitlines())
    reply = rc is not None and ((named and running) or failed)
    add('service-running', nt and service_read and (reply or not service_bound),
        service_bound and rc == 0 and not failed and named and named[1].strip().lower() == service.lower()
        and running and running[1] == '4', 'service %s, node services %s, query exit %s, state %s' %
        (service, services, rc, running[1] if running else None))
    after_rc = exit_of(lines, 'tree-after')
    after = devnode_tree(logs.get('tree-after')) if after_rc == 0 else None
    survivors = [node_status(after[i]) for i in sorted(ids & after.keys())] if after is not None else []
    unplug = 'E0 WANT unplug dev' in lines and 'HOST DEV unplug OK' in lines
    removal_read = covered and bool(ids) and start_read and unplug and (
        after_rc not in (None, 0) or (after is not None and outside_subtrees(before, ids) <= after.keys()
                                      and all(st is not None for st in survivors)))
    add('removed', removal_read, after_rc == 0 and all(st is not None and not st & DN_STARTED for st in survivors),
        'instances %s; post-unplug tree exit %s, survivor status %s' % (sorted(ids), after_rc, survivors))
    add('ended', ended, True, 'guest reached E0 END')
    return out


def hid_status_checks(logs, lines, wanted, class_size):
    """98 SE, two HID minidrivers registered and no status record (task 6.6-R). WANTED is ((hardware id, the
    minidriver its key must name), ...), this project's device first: each device started under its own minidriver,
    a started HID node of Windows' own HID class below each, and the reader finding neither name there."""
    out = []

    def add(name, evidence, ok, detail):
        out.append((name, NOTREAD if not evidence else PASS if ok else FAIL, detail))

    names = ('two-minidrivers', 'registered', 'system-class', 'no-status-record')
    if any(re.fullmatch(r'(?:tree|hidq|hs)[_#][0-9]+', name) for name in logs) or lines.count('HOST DEV2 plug OK') > 1:
        for name in names:
            add(name, False, False, 'evidence spans more than one plug cycle')
        return out
    before = devnode_tree(logs.get('tree')) if exit_of(lines, 'tree') == 0 else None
    query = logs.get('hidq', '')
    named = [r for r in rows(query, 'HID') if len(r) == 2]
    drivers = {r[0].upper(): r[1].strip().lower() for r in named}
    read = (before is not None and query.rstrip().endswith('QUERY|OK') and 'HOST DEV plug OK' in lines
            and 'HOST DEV2 plug OK' in lines and lines.count('E0 WANT plug dev2') == 1)

    def up(node):
        return bool((node_status(node) or 0) & DN_STARTED) and node[2] == 0

    bound, served, said_ = len(drivers) == len(named), True, []
    order = list((before or {}).items())
    for hwid, driver in wanted:
        at = [i for i, (ident, _) in enumerate(order) if ident.startswith('USB\\' + hwid.upper())]
        bound = bound and len(at) == 1 and up(order[at[0]][1]) and drivers.get(order[at[0]][0]) == driver.lower()
        below = []
        for i in at[:1]:
            for ident, node in order[i + 1:]:
                if node[0] <= order[i][1][0]:
                    break
                if ident.startswith('HID\\') and up(node):
                    below.append(ident)
        served = served and bool(below)
        said_.append('%s: driver %s, HID nodes %s' % (hwid, [drivers.get(order[i][0]) for i in at], below))
    add(names[0], read, bound, '; '.join(said_))
    add(names[1], read, served, '; '.join(said_))
    # HIDCLASS.SYS on the guest's disk, where Windows loads a minidriver's import from, by its size.
    image = [[x.strip() for x in r] for r in rows(query, 'CLASS')]
    add(names[2], read and bool(image), image == [[str(class_size)]],
        'HIDCLASS.SYS: size read %s, the system\'s own is %d' % (image, class_size))
    hs = [l.strip() for l in logs.get('hs', '').splitlines() if l.strip()]
    # ERROR_FILE_NOT_FOUND for both names: nothing of either name is there. Another error is no absence.
    add(names[3], bool(hs), hs == ['HS tried direct 2 gate 2', 'HS absent 2', 'HS END'],
        ' / '.join(hs) or 'no reader output')
    return out


def hid_status_sample():
    logs, lines = devnode_sample()
    usb, second = 'USB\\VID_0627&PID_0001\\1', 'USB\\VID_056A&PID_0000\\2'
    row = '%d | status=00000008 | problem=0 | %s | %s\n'
    logs['nodes'] = 'NODE|%s|USB HID (RDC)|0||\nQUERY|OK\n' % usb
    logs['tree'] = (row % (0, 'ROOT\\ACPI', 'root') + row % (1, usb, 'USB HID (RDC)')
                    + row % (2, 'HID\\VID_0627&PID_0001\\3', 'HID-compliant mouse')
                    + row % (1, second, 'USB Human Interface Device')
                    + row % (2, 'HID\\VID_056A&PID_0000\\4', 'HID-compliant mouse'))
    logs['tree-after'] = (row % (0, 'ROOT\\ACPI', 'root') + row % (1, second, 'USB Human Interface Device')
                          + row % (2, 'HID\\VID_056A&PID_0000\\4', 'HID-compliant mouse'))
    logs['hidq'] = 'HID|%s|rdcuhdu.sys\nCHILD|HID\\VID_0627&PID_0001\\3\nHID|%s|hidusb.sys\nCLASS|23520\nQUERY|OK\n' % (usb, second)
    logs['hs'] = 'HS tried direct 2 gate 2\nHS absent 2\nHS END\n'
    return logs, lines + ['E0 WANT plug dev2', 'HOST DEV2 plug OK']


def devnode_sample():
    node = 'USB\\VID_0525&PID_A4A2\\5&1'
    logs = {'stage': 'copied', 'tree': '0 | status=00000008 | problem=0 | ROOT\\ACPI | root\n'
            '1 | status=00000008 | problem=0 | ' + node + ' | Device (RDC)\n',
            'nodes': 'NODE|' + node + '|Device (RDC)|0|usb_rndisx|\nQUERY|OK\n',
            'service': 'SERVICE_NAME: usb_rndisx\n STATE : 4 RUNNING\n',
            'tree-after': '0 | status=00000008 | problem=0 | ROOT\\ACPI | root\n'}
    lines = ['E0 EXIT install 0', 'E0 WANT plug dev', 'E0 EXIT tree 0', 'E0 EXIT service 0',
             'E0 WANT unplug dev', 'E0 EXIT tree-after 0', 'E0 END', 'HOST DEV plug OK', 'HOST DEV unplug OK']
    return logs, lines


def devnode_selftest(want):
    logs, lines = devnode_sample()
    n = 0
    for block, value, key, expected in [
            ('tree', logs['tree'].replace('(RDC)', 'other'), 'bound', FAIL),
            ('tree', logs['tree'].replace('problem=0 | USB', 'problem=10 | USB'), 'started', FAIL),
            ('tree-after', logs['tree'], 'removed', FAIL),
            ('tree-after', logs['tree'].replace('status=00000008', 'status=00000000'), 'removed', PASS),
            ('tree-after', '', 'removed', NOTREAD),
            ('tree-after', 'query failed', 'removed', NOTREAD),
            ('service', 'SERVICE_NAME: other\n STATE : 4 RUNNING', 'service-running', FAIL),
            ('service', logs['service'].replace('4 RUNNING', '1 STOPPED'), 'service-running', FAIL),
            ('service', '[SC] SERVICE_NAME: other\n STATE : 4 RUNNING', 'service-running', NOTREAD),
            ('service', '[SC] EnumQueryServicesStatus:OpenService FAILED 1060:', 'service-running', FAIL),
            ('nodes', logs['nodes'].replace('|usb_rndisx', '|other'), 'service-running', FAIL),
            ('nodes', logs['nodes'].replace('QUERY|OK', ''), 'bound', NOTREAD),
            ('nodes', logs['nodes'].replace('|usb_rndisx|', '||'), 'bound', NOTREAD),
            ('nodes', logs['nodes'].replace('|usb_rndisx|', '||'), 'service-running', NOTREAD),
            ('nodes', logs['nodes'].replace('|usb_rndisx|', '|other|'), 'bound', FAIL),
            ('nodes', '', 'service-running', NOTREAD),
            ('nodes', 'QUERY|OK', 'service-running', NOTREAD),
            ('tree', logs['tree'].replace('status=00000008 | problem=0 | USB', 'status=00000000 | problem=0 | USB'), 'started', FAIL),
            ('tree', logs['tree'].replace('status=00000008 | problem=0 | USB', 'status-cr=2 | problem=- | USB'), 'started', NOTREAD),
            ('tree', logs['tree'].replace('status=00000008 | problem=0 | USB', 'status=garbage | problem=0 | USB'), 'started', NOTREAD),
            ('tree-after', logs['tree-after'] + '1 | status=00000008 |\n', 'removed', NOTREAD),
            ('tree-after', logs['tree'].replace('status=00000008 | problem=0 | USB', 'status-cr=2 | problem=- | USB'), 'removed', NOTREAD)]:
        got = dict((k, v) for k, v, _ in devnode_checks(dict(logs, **{block: value}), lines))
        want(got[key] == expected, 'devnode altered %s: %s' % (block, got))
        n += 1
    for step in ('install', 'tree', 'tree-after', 'service'):
        altered = [l.replace('E0 EXIT ' + step + ' 0', 'E0 EXIT ' + step + ' 1') for l in lines]
        key = {'install': 'stage', 'tree': 'bound', 'tree-after': 'removed', 'service': 'service-running'}[step]
        got = dict((k, v) for k, v, _ in devnode_checks(logs, altered))
        if step == 'service':
            altered_logs = dict(logs, service='[SC] OpenService FAILED 1060')
            got = dict((k, v) for k, v, _ in devnode_checks(altered_logs, altered))
        want(got[key] == FAIL, 'devnode failed query ' + step)
        n += 1
        if step == 'tree':
            want(got['removed'] == NOTREAD, 'failed initial tree cannot prove removal')
            n += 1
    row = logs['nodes'].splitlines()[0].replace('5&1', '5&2')
    partial = dict(logs, nodes=row + '\n' + logs['nodes'])
    got = dict((k, v) for k, v, _ in devnode_checks(partial, lines))
    for key in ('bound', 'started', 'removed'):
        want(got[key] == NOTREAD, 'partial initial tree cannot prove ' + key)
        n += 1
    want(all(v == NOTREAD for _, v, _ in devnode_checks({}, [])), 'devnode missing evidence')
    values = dict((k, v) for k, v, _ in devnode_checks(logs, lines, hwid='VID_OTHER'))
    want(values['bound'] == FAIL, 'devnode unrelated hardware id')
    n += 1
    class_logs = dict(logs, nodes=logs['nodes'].replace('usb_rndisx|\n', 'usb_rndisx|Class_08&SubClass_06&Prot_62\n'))
    values = dict((k, v) for k, v, _ in devnode_checks(class_logs, lines, hwid='Class_08&SubClass_06&Prot_62'))
    want(all(v == PASS for v in values.values()), 'devnode compatible hardware id')
    n += 1
    child = r'2 | status=8 | problem=0 | DISK\CHILD | child' + '\n'
    sibling = r'1 | status=8 | problem=0 | USB\OTHER | unrelated' + '\n'
    branched = dict(logs, tree=logs['tree'] + child + sibling)
    for after, expected in ((logs['tree-after'], NOTREAD),
                            (logs['tree-after'] + sibling, PASS)):
        got = dict((k, v) for k, v, _ in devnode_checks(dict(branched, **{'tree-after': after}), lines))
        want(got['removed'] == expected, 'removal must retain unrelated nodes and may drop children')
        n += 1
    resumed = ['E0 END already' if l == 'E0 END' else l for l in lines]
    want(all(v == PASS for _, v, _ in devnode_checks(logs, resumed)), 'devnode accepts E0 END already')
    n += 1
    return n + 1
