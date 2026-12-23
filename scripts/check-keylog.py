#!/usr/bin/env python3
"""Check shipped sources under src/ for keyboard input in logs.

This check guards against a log of key data coming back by accident in the
shipped sources. It does not guard against code written to hide one. The shapes
it does not catch: a statement-style (do/while) macro that wraps a sink, a port
write through a local port variable, a call through a function pointer, a local
set from a report byte and then passed as a length, a byte of a buffer logged
from shared transport code that carries no keyboard vocabulary, and output
routines it has not been told about.

The tests/ tree is never shipped. Its guest input probes deliberately read
input to prove delivery. The maintainers decide separately whether they stay:
  tests/guests/winwdm/rdcuhit.c (keyboard messages and translated characters)
  tests/guests/winwdm/run_clswdm.py (runs the keyboard delivery probe)
  tests/pads/hidtest.c (HID input reports)
  tests/pads/joytest.c (joystick input)

    python scripts/check-keylog.py [--root DIR] [--self-test]

Exit 0 on success, 1 on a finding or failed self-test, 2 on bad arguments.

Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
"""

import argparse
import re
from pathlib import Path

C_EXTENSIONS = {".c", ".h", ".cpp", ".hpp"}
ASM_EXTENSIONS = {".asm", ".s", ".inc"}

# Zero-based format positions. None means the sink takes unformatted data.
SINKS = dict.fromkeys("""
    RdcuClLogLine WriteFile OutputDebugString OutputDebugStringA OutputDebugStringW
    _outp outp __outbyte outb Put PutHex XpTraceBytes WhLogE9 WhLogDrain
    TrByte TrPrint TrDump TR_DUMP WgTraceLines WgTraceHalt WgTraceXfer
    TracePinResult LogDevices LogView LogResult AwTraceIsoIn
    IvLog IvTrace IoOut BvPut RdcuMsBkByte PdMapperLog RdcuMsBhLog RdcuMsSlLog
    IsTraceIngress IsTracePiece IsTraceWaitEnd LogFailure NtLogVolumeOpen
    WdLogUnit WdLogArrived WdLogChanged WdLogLeaving WdLogLeft
    uasLogHex uasLogFieldSettings uasRecoveryTrace
""".split())
SINKS.update(dict.fromkeys("""
    DbgPrint KdPrint TN_LOG AW_P Log Trace printf vprintf puts fputs
    RdcuClStartTrace XpTrace XPT XPTB UacTrace UAC_TRACE UsbLog PmTrace
""".split(), 0))
SINKS.update(dict.fromkeys("RdcuClUtLog fprintf vfprintf".split(), 1))
SINKS.update(dict.fromkeys("DbgPrintEx KdPrintEx vDbgPrintEx".split(), 2))
SINKS["vDbgPrintExWithPrefix"] = 3
TUPLE_MACROS = {"KdPrint", "KdPrintEx", "TN_LOG", "TR_DUMP", "UAC_TRACE"}

# These format or copy into a destination. Their inputs matter when it is logged.
FORMATTERS = dict.fromkeys("""
    RdcuClUtFormat RdcuClUtFormatV snprintf vsnprintf _snprintf _vsnprintf
    RtlStringCbPrintfA RtlStringCchPrintfA
""".split(), 2)
FORMATTERS.update(dict.fromkeys("""
    sprintf vsprintf wsprintf wsprintfA wsprintfW wvsprintf wvsprintfA wvsprintfW
""".split(), 1))
FORMATTERS["RdcuHcLogText"] = None

STRICT_PATH = re.compile(r"hid|kbd|key|input|^src/adapt/rdcuclaw\.c$", re.I)
STRICT_CONTENT = re.compile(
    r"\b(?:\w*(?:KbdReport|KeyboardReport|ScanCode|KeyCode|MakeCode|RepUsage)\w*|"
    r"UKEY_\w+|RDCUKBD_\w+|KEYBOARD_INPUT_DATA|KEYBOARD_REPORT)\b", re.I
)
KEY_FORMAT = re.compile(
    r"\b(?:(?:kbd|keyboard)[\s_-]+report|typematic|(?:scan|key|make)[\s_-]*code|modifier)s?\b", re.I
)
CONVERSION = re.compile(
    r"%%|%(?:\d+\$)?[-+ #0']*(?:\d+|\*(?:\d+\$)?)?"
    r"(?:\.(?:\d+|\*(?:\d+\$)?))?(?:hh|ll|I32|I64|[hlLjztwI])?[a-zA-Z]"
)
QUOTED = r"""(?:u8|[LuU])?(?:"(?:\\.|[^"\\])*"|'(?:\\.|[^'\\])*')"""
COMMENT = r"/\*.*?\*/|//[^\n]*"
TOKEN = re.compile(r"%s|\.\.\.|->|==|!=|>=|<=|>>|<<|\w+|[^\s]" % QUOTED, re.S)
STRING = re.compile(r'(?:u8|[LuU])?"(.*)"$', re.S)
ESCAPE = re.compile(r"\\(?:x([0-9a-fA-F]+)|([0-7]{1,3})|(.))", re.S)
IDENT = re.compile(r"[a-zA-Z_]\w*")
NUMBER = re.compile(r"(?:0x[0-9a-f]+|0b[01]+|\d+)(?:u(?:ll?|i64)?|ll?u?|i64)?", re.I)
PORT = re.compile(r"(?:0x0*e9[ul]*|0*e9h|233)", re.I)
PORT_LAST = {"outb", "outw", "outl"}
PORT_CALLS = PORT_LAST | {
    "_outp", "outp", "_outpw", "_outpd", "__outbyte", "__outword", "__outdword",
    "__outbytestring", "__outwordstring", "__outdwordstring",
}
MACRO = re.compile(r"^\s*#\s*define\s+(\w+)(\([^)]*\))?[ \t]*(.*)$")
SAFE_NAMES = {"Len", "Length", "vid", "pid", "Vendor", "Product", "iface", "Now", "now"}
SAFE_FIELDS = {"Len", "Length", "Vendor", "Product", "TransferBufferLength"}
NUMERIC_TYPES = set("unsigned signed char short int long UCHAR USHORT UINT ULONG LONG size_t".split())

PAD_PREFIX = "src/manufacturer/gamepad/"
PAD_USB = PAD_PREFIX + "rdcupad/rdcupdub.c"
PAD_WDM = PAD_PREFIX + "rdcupad/rdcupdmd.c"
# These files bind a supported gamepad family at start. The USB completion's
# interrupt-IN trace carries the transfer length only, whatever the parser said.

# Each direct port writer is named at its defining path.
PORT_WRITERS = {
    ("src/adapt/rdcuclwh.c", "WhLogE9"): "Emits a finished host diagnostic line.",
    ("src/basic/storage/rdcumsbv.c", "BvPut"): "Emits a finished boot disk probe line.",
    ("src/basic/storage/rdcumsbk.c", "RdcuMsBkByte"): "Boot disk diagnostic character.",
    ("src/basic/storage/rdcumsio.c", "IoOut"): "IOS disk probe diagnostic character.",
    ("src/basic/storage/rdcumsiv.c", "IvRequestEntry"): "The storage request probe emits a fixed marker.",
    ("src/test/audio/common/uacusb.c", "TrByte"): "Emits a character from the audio diagnostic.",
    (PAD_WDM, "Put"): "Emits gamepad trace text.",
    (PAD_WDM, "PutHex"): "Emits gamepad trace numbers.",
    (PAD_WDM, "XpTrace"): "Emits gamepad trace fields.",
    (PAD_WDM, "XpTraceBytes"): "Emits bytes that the gamepad call sites admit.",
}
# Match the full call so changing an argument invalidates its exception.
EXEMPT_CALLS = {
    (path, " ".join(TOKEN.findall(call))): reason
    for path, entries in {
        'src/adapt/rdcuclaw.c': (
            ('Image hold status.',
             'RdcuClStartTrace("image hold ntstatus", status, 0, 0, 0)'),
            ('URB function and completion status fields.',
             'RdcuClStartTrace("urb complete fn nt usbd status", urb->UrbHeader.Function, '
             'nt, urb->UrbHeader.Status, s)'),
            ('Descriptor type, request length, returned length and status.',
             'RdcuClStartTrace("descriptor type request actual status", type, length, *got, s)'),
            ('Selected interface, alternate setting, pipe count and status.',
             'RdcuClStartTrace("select interface number alt pipes status", number, alt, count, s)'),
            ('Interface number and requested pipe count.',
             'RdcuClStartTrace("select config request interface pipes", dev->If[i].Number, counts[i], 0, 0)'),
            ('Interface number, remaining descriptor length, header size and pipe count.',
             'RdcuClStartTrace("select config bad interface info", dev->If[i].Number, '
             '(ULONG)(end - at), head, counts[i])'),
            ('Interface number and pipe counts, including unfilled slots.',
             'RdcuClStartTrace("select config interface expected returned missing", dev->If[i].Number, '
             'counts[i], dev->If[i].Count, AwUnfilled(&dev->If[i], counts[i]))'),
            ('Interface number, returned and missing pipe counts, and selection status.',
             'RdcuClStartTrace("reselect interface returned missing status", dev->If[i].Number, '
             'dev->If[i].Count, AwUnfilled(&dev->If[i], counts[i]), s)'),
            ('Configuration interface count, descriptor length and selection status.',
             'RdcuClStartTrace("config interfaces bytes status", dev->IfCount, dev->ConfigLength, s, 0)'),
            ('USB configuration descriptor bytes, before any input transfer.',
             'RdcuClStartTrace("config bytes", words[0], words[1], words[2], words[3])'),
            ('Configuration selection result.',
             'RdcuClStartTrace("select config status", s, 0, 0, 0)'),
            ('Transfer slot address, endpoint and requested length.',
             'AW_P("not-sent slot=%08lx ep=%02lx len=%lu x=%lu", s, s->Pipe->Address, s->Xfer != NULL ? s->Xfer->Length : 0, 0)'),
            ('Held transfer slot and endpoint addresses.',
             'AW_P("held slot=%08lx ep=%02lx", s, p->Address, 0, 0)'),
            ('Transfer slot address, completion statuses and actual length.',
             'AW_P("done slot=%08lx irp=%08lx urb=%08lx len=%lu", s, s->Irp->IoStatus.Status, s->Urb->UrbHeader.Status, '
             's->Urb->UrbBulkOrInterruptTransfer.TransferBufferLength)'),
            ('Transfer slot address, endpoint, transfer length and URB flags.',
             'AW_P("send slot=%08lx ep=%02lx len=%lu flags=%lx", s, p->Address, '
             's->Urb->UrbBulkOrInterruptTransfer.TransferBufferLength, s->Urb->UrbBulkOrInterruptTransfer.TransferFlags)'),
            ('Transfer slot address and submission result.',
             'AW_P("sent slot=%08lx call=%08lx", s, called, 0, 0)'),
            ('Endpoint, request length and refusal status.',
             'AW_P("refused ep=%02lx len=%lu r=%ld", p->Address, x->Length, (long)r, 0)'),
            ('Isochronous frame, packet count, transfer length and error count.',
             'RdcuClStartTrace("iso in frame packets bytes errors", iso->StartFrame, iso->NumberOfPackets, '
             'iso->TransferBufferLength, iso->ErrorCount)'),
            ('Isochronous packet index, offset, length and status.',
             'RdcuClStartTrace("iso in index offset bytes status", i, packet->Offset, packet->Length, '
             '(ULONG)packet->Status)'),
            ('The helper logs only isochronous transaction metadata.',
             'AwTraceIsoIn(s)'),
        ),
        'src/basic/hid/rdcuhdco.c': (
            ('Interface subclass and protocol from the descriptor.',
             'RdcuClUtLog(RDCUCL_UT_INFO, "hid %04x:%04x interface %u (%u/%u) not supported\\n", vid, pid, iface, sub, proto)'),
            ('SET_PROTOCOL result.',
             'RdcuClUtLog(RDCUCL_UT_DBG, "hid %04x:%04x interface %u: SET_PROTOCOL failed (%d)\\n", vid, pid, iface, r)'),
            ('Tablet mode control request result.',
             'RdcuClUtLog(RDCUCL_UT_INFO, "hid %04x:%04x interface %u: PenPartner tablet mode not set (%d)\\n", '
             'vid, pid, iface, r)'),
            ('Configured mouse polling interval.',
             'RdcuClUtLog(RDCUCL_UT_INFO, "hid %04x:%04x interface %u: mouse polled every %u ms (RdcUsbHidMouseInterval)\\n", '
             'vid, pid, iface, ms)'),
            ('Pointer capabilities from the report descriptor.',
             'RdcuClUtLog(RDCUCL_UT_INFO, "hid %04x:%04x interface %u: %s, %u buttons%s%s\\n", vid, pid, iface, '
             'h->Layout.X.Relative ? "mouse" : "absolute pointer", '
             'HidButtonCount(&h->Layout), '
             'h->Layout.Wheel.Valid ? ", wheel" : "", h->Layout.Pan.Valid ? ", pan" : "")'),
            ('Collection types inferred from the report descriptor.',
             'RdcuClUtLog(RDCUCL_UT_INFO, "hid %04x:%04x: reports of a %s%s\\n", Vendor, Product, '
             'h->Kind == HID_KBD ? "keyboard" : h->Kind == HID_TOUCHPAD ? "touchpad" : "pointer", '
             'h->KbdToo ? " and a keyboard" : "")'),
            ('Report descriptor length.',
             'RdcuClUtLog(RDCUCL_UT_INFO, "hid %04x:%04x interface %u: a report descriptor of %u bytes not read\\n", '
             'vid, pid, iface, rlen)'),
            ('Report descriptor read status.',
             'RdcuClUtLog(RDCUCL_UT_ERR, "hid %04x:%04x interface %u: its report descriptor not read whole (%d)\\n", '
             'vid, pid, iface, r)'),
            ('Report descriptor length.',
             'RdcuClUtLog(RDCUCL_UT_INFO, "hid %04x:%04x interface %u: passed up whole, a report descriptor of %u bytes\\n", '
             'vid, pid, iface, rlen)'),
        ),
        'src/basic/hid/rdcuhdmw.c': (
            ('HID core bind status.',
             'RdcuClUtLog(RDCUCL_UT_ERR, "rdcuhdmw: the HID core was not bound, status %d\\n", (int)s)'),
        ),
        'src/basic/hid/rdcuhdtp.c': (
            ('Touchpad descriptor capabilities.',
             'RdcuClUtLog(RDCUCL_UT_INFO, "ptp: touchpad, %d contact slot(s), %lu x %lu mm, report %u%s\\n", p->nslot, p->xum / 1000, '
             'p->yum / 1000, p->repid, p->mode.off >= 0 ? "" : ", no input mode feature")'),
            ('Touchpad gesture button.',
             'RdcuClUtLog(RDCUCL_UT_TRACE, "ptp: three-finger swipe, button %d\\n", p->tapbtn)'),
            ('Touchpad physical buttons.',
             'RdcuClUtLog(RDCUCL_UT_TRACE, "ptp: buttons %d\\n", p->curbtn)'),
            ('Touchpad button held.',
             'RdcuClUtLog(RDCUCL_UT_TRACE, "ptp: pad button, button %d\\n", p->btnheld)'),
            ('Touchpad contact count on button release.',
             'RdcuClUtLog(RDCUCL_UT_TRACE, "ptp: pad button up, %d contact(s)\\n", n)'),
            ('Touchpad tap button.',
             'RdcuClUtLog(RDCUCL_UT_TRACE, "ptp: tap, button %d\\n", p->tapbtn)'),
            ('Touchpad scroll deltas.',
             'RdcuClUtLog(RDCUCL_UT_TRACE, "ptp: wheel %d %d\\n", dz, dw)'),
            ('Touchpad contact count and pointer deltas.',
             'RdcuClUtLog(RDCUCL_UT_TRACE, "ptp: touch ends, %d finger(s), pointer %ld %ld\\n", p->maxn, p->tdx, p->tdy)'),
        ),
        'src/basic/standin/hidclass/rdcuhcsp.c': (
            ('Minidriver revision.',
             'RdcuClUtLog(RDCUCL_UT_ERR, "hidclass: a minidriver of revision %u refused\\n", Revision)'),
            ('Fixed minidriver limit.',
             'RdcuClUtLog(RDCUCL_UT_ERR, "hidclass: more than %u minidrivers, one refused\\n", (ULONG)RDCUHC_MAX_MINI)'),
            ('Request operation number.',
             'RdcuClUtLog(RDCUCL_UT_ERR, "hidclass %04x:%04x: request %u not ended, left\\n", Dev->Vendor, Dev->Product, Op)'),
            ('Read failure status and fixed retry delay.',
             'RdcuClUtLog(RDCUCL_UT_ERR, "hidclass %04x:%04x: a read failed, %x; sent again after %u ms\\n", vid, pid, '
             '(ULONG)Status, RDCUHC_RETRY_MS)'),
            ('HID descriptor request status.',
             'RdcuClUtLog(RDCUCL_UT_ERR, "hidclass: its HID descriptor not given, %x\\n", (ULONG)st)'),
            ('HID descriptor length.',
             'RdcuClUtLog(RDCUCL_UT_ERR, "hidclass: its HID descriptor of %u bytes names no report descriptor\\n", got)'),
            ('Report descriptor length.',
             'RdcuClUtLog(RDCUCL_UT_ERR, "hidclass: a report descriptor of %u bytes not read\\n", rlen)'),
            ('Attributes request status.',
             'RdcuClUtLog(RDCUCL_UT_ERR, "hidclass: its attributes not given, %x\\n", (ULONG)st)'),
            ('Attributes response length.',
             'RdcuClUtLog(RDCUCL_UT_ERR, "hidclass: attributes of %u bytes\\n", got)'),
            ('Report descriptor read status.',
             'RdcuClUtLog(RDCUCL_UT_ERR, "hidclass %04x:%04x: its report descriptor not given whole, %x\\n", Dev->Vendor, '
             'Dev->Product, (ULONG)st)'),
            ('Count of accepted collections.',
             'RdcuClUtLog(RDCUCL_UT_INFO, "hidclass %04x:%04x: %u collection(s) served, any other\'s reports dropped\\n", '
             'Dev->Vendor, Dev->Product, *NTook)'),
        ),
        'src/basic/standin/hidclass/rdcuhcwd.c': (
            ('Appends a newline to the already checked log text.',
             'RdcuHcLogText(line, sizeof(line), text)'),
            ('Sends the already checked log text to the debugger.',
             'DbgPrint("%s", line)'),
            ('Count of dropped queue entries.',
             'RdcuClUtLog(RDCUCL_UT_INFO, "hidclass: %lu keys lost to a full queue so far\\n", (unsigned long)n)'),
            ('VMM version.',
             'RdcuClUtLog(RDCUCL_UT_INFO, "hidclass: VMM %u.%02u: no upper side below 4.00; devices read, nothing given upward\\n", '
             '(unsigned)(v >> 8), (unsigned)(v & 0xFF))'),
            ('NT version.',
             'RdcuClUtLog(RDCUCL_UT_INFO, "hidclass: NT %u.%02u\\n", (unsigned)(v >> 8), (unsigned)(v & 0xFF))'),
            ('Port kind and count of dropped queue entries.',
             'RdcuClUtLog(RDCUCL_UT_INFO, "hidclass: %s port: %u records lost to a full queue so far\\n", '
             'p == RDCUNT_PORT_KEYBOARD ? "keyboard" : "pointer", (unsigned)lost)'),
            ('Fixed port name and registry setting diagnostic.',
             'RdcuClUtLog(RDCUCL_UT_INFO, "hidclass: %s ConnectMultiplePorts is not 1: the port gets a class device of its own\\n", '
             'Name)'),
            ('Port kind and creation status.',
             'RdcuClUtLog(RDCUCL_UT_ERR, "hidclass: the %s port device not made (%08lx)\\n", p == 0 ? "keyboard" : "pointer", '
             '(unsigned long)st)'),
            ('Status device creation status.',
             'RdcuClUtLog(RDCUCL_UT_ERR, "hidclass: the status device not made (%08lx)\\n", (unsigned long)st)'),
            ('Status device link creation status.',
             'RdcuClUtLog(RDCUCL_UT_ERR, "hidclass: the status device\'s link not made (%08lx)\\n", (unsigned long)st)'),
            ('Platform capability flags.',
             'RdcuClUtLog(RDCUCL_UT_INFO, "hidclass: no upper side on this system (platform %08lx): devices read, nothing given upward\\n", '
             '(unsigned long)RdcuPlatFacts())'),
        ),
    }.items()
    for reason, call in entries
}


def split_args(tokens, start):
    """Split a parenthesized list, keeping nested calls and expressions whole."""
    depth = 0
    args = [[]]
    for i in range(start + 1, len(tokens)):
        token = tokens[i]
        if token == ")" and depth == 0:
            return args, i
        if token == "," and depth == 0:
            args.append([])
            continue
        if token in ("(", "[", "{"):
            depth += 1
        elif token in (")", "]", "}"):
            depth -= 1
        if depth < 0 or (token == ";" and depth == 0):
            break
        args[-1].append(token)
    return [], start


def decode_string(token):
    match = STRING.fullmatch(token)
    if not match:
        return None

    def unescape(m):
        if m[1] is not None:
            return chr(int(m[1], 16) & 255)
        if m[2] is not None:
            return chr(int(m[2], 8) & 255)
        return {"n": "\n", "r": "\r", "t": "\t"}.get(m[3], m[3])

    return ESCAPE.sub(unescape, match[1])


def preprocess(source, asm):
    source = source.replace("\r\n", "\n")
    logical_lines = re.split(r"(?<!\\)\n", source)
    original_lines = []
    number = 1
    for line in logical_lines:
        original_lines.append(number)
        number += 1 + line.count("\n")
    source = "\n".join(re.sub(r"\\\n", "", line) for line in logical_lines)
    pattern = COMMENT + (r"|;[^\n]*" if asm else "") + "|" + QUOTED

    def clean(match):
        value = match[0]
        if value.startswith(("//", "/*", ";")):
            return re.sub(r"[^\n]", " ", value)
        return value

    code = re.sub(pattern, clean, source, flags=re.S)
    macros = []
    lines = code.splitlines(keepends=True)
    for i, line in enumerate(lines):
        match = MACRO.match(line)
        if match:
            params = TOKEN.findall(match[2][1:-1]) if match[2] else None
            params = [p for p in params if p != ","] if params is not None else None
            macros.append((original_lines[i], match[1], params, TOKEN.findall(match[3])))
        if line.lstrip().startswith("#"):
            lines[i] = "\n"
    return "".join(lines), macros, original_lines


def strip_parens(arg):
    while arg[:1] == ["("] and split_args(arg, 0)[1] == len(arg) - 1:
        arg = arg[1:-1]
    return arg


def format_text(arg):
    parts = [decode_string(t) for t in strip_parens(arg)]
    return "".join(parts) if parts and None not in parts else None


def macro_target(body):
    body = strip_parens(body)
    if body[:3] == ["(", "void", ")"]:
        body = strip_parens(body[3:])
    if body[:1] == ["("]:
        args, end = split_args(body, 0)
        if end and len(args) == 1:
            name, rest = macro_target(args[0])
            if not rest:
                return name, body[end + 1:]
    if body[:1] == ["*"]:
        body = body[1:]
    if body[:3] in (["Env", "->", "Log"], ["Env", ".", "Log"]):
        return "Log", body[3:]
    return (body[0], body[1:]) if body else ("", [])


def aliases(units, names):
    """Resolve object and function macros, including chains across headers."""
    found = {}
    pending = [m for unit in units for m in unit.macros]
    while pending:
        deferred = []
        for line, name, params, body in pending:
            target, rest = macro_target(body)
            if target in names or target in found:
                variant = (params, target, rest)
                entries = found.setdefault(name, [])
                if variant not in entries:
                    entries.append(variant)
            else:
                deferred.append((line, name, params, body))
        if len(pending) == len(deferred):
            break
        pending = deferred
    return found


def expand(name, args, macros, seen=()):
    """Yield the sink calls a macro can make in the possible build variants."""
    if name in seen:
        return
    if name not in macros:
        yield name, args
    for params, target, rest in macros.get(name, ()):
        if not rest:
            forwarded = args
        elif params is None:
            forwarded, _ = split_args(rest, 0)
        else:
            bindings = dict(zip(params, args))
            if params[-1:] == ["..."]:
                bindings["__VA_ARGS__"] = [
                    token for i, arg in enumerate(args[len(params)-1:])
                    for token in ([","] if i else []) + arg
                ]
            replacement = [token for part in rest for token in bindings.get(part, [part])]
            forwarded, _ = split_args(replacement, 0)
        if forwarded:
            yield from expand(target, forwarded, macros, seen + (name,))


def port_constants(units):
    constants = set()
    definitions = [(name, "".join(strip_parens(body))) for unit in units
                   for _, name, params, body in unit.macros if params is None]
    while True:
        found = {name for name, value in definitions if PORT.fullmatch(value) or value in constants}
        if found == constants:
            return constants
        constants = found


def is_debug_port(port, constants):
    return PORT.fullmatch(port) or port in constants


def port_call(name, args, constants):
    if name not in PORT_CALLS or not args:
        return False
    arg = without_numeric_casts(args[-1] if name in PORT_LAST else args[0])
    return is_debug_port("".join(arg), constants)


class Source:
    def __init__(self, source, path):
        self.path = path
        self.asm = Path(path).suffix.lower() in ASM_EXTENSIONS
        self.code, self.macros, original_lines = preprocess(source, self.asm)
        self.tokens = []
        self.lines = []
        for line, text in zip(original_lines, self.code.splitlines()):
            tokens = TOKEN.findall(text)
            self.tokens.extend(tokens)
            self.lines.extend([line] * len(tokens))
        self.strict = STRICT_PATH.search(path) or STRICT_CONTENT.search(self.code)
        self.scopes, self.declarations = self.function_scopes()

    def function_scopes(self):
        scopes = {}
        declarations = set()
        blocks = []
        function = None
        tokens = self.tokens
        if self.asm:
            for i, token in enumerate(tokens):
                if token.lower() == "proc" and i:
                    function = (tokens[i - 1], i)
                scopes[i] = function
                if token.lower() == "endp":
                    function = None
            return scopes, declarations

        # Keep enough structure to distinguish calls from declarations and
        # identify the routine containing a direct port write.
        parens = []
        for i, token in enumerate(tokens):
            scopes[i] = function
            if token == "(":
                parens.append(i)
            elif token == ")" and parens:
                start = parens.pop()
                if blocks or start == 0 or not IDENT.fullmatch(tokens[start - 1]):
                    continue
                name = tokens[start - 1]
                following = tokens[i + 1:i + 2]
                preceding = tokens[start - 2] if start >= 2 else ""
                if following == ["{"]:
                    function = (name, start - 1)
                    declarations.add(start - 1)
                elif following == [";"] and IDENT.fullmatch(preceding):
                    declarations.add(start - 1)
            elif token == "{":
                blocks.append(i)
            elif token == "}" and blocks:
                blocks.pop()
                if not blocks:
                    function = None
        return scopes, declarations

    def calls(self, names, macros):
        tokens = self.tokens
        asm_names = {name.lower(): name for name in names} if self.asm else {}
        for i, token in enumerate(tokens):
            if self.asm and i and tokens[i - 1].lower() in {"invoke", "call"}:
                name = asm_names.get(token.lower())
                if name:
                    end = i + 1
                    while end < len(tokens) and self.lines[end] == self.lines[i]:
                        end += 1
                    operands = tokens[i + 1:end]
                    args, _ = split_args(["("] + operands[1:] + [")"], 0) if operands[:1] == [","] else ([], 0)
                    yield i, end, name, args
                continue
            if token not in names or i in self.declarations:
                continue
            start = i + 1
            if tokens[start:start + 2] == [")", "("]:
                start += 1
            if tokens[start:start + 1] == ["("]:
                args, end = split_args(tokens, start)
                if end != start:
                    if token in TUPLE_MACROS and len(args) == 1 and args[0][:1] == ["("] and token not in macros:
                        args, _ = split_args(args[0], 0)
                    yield i, end + 1, token, args
            elif token in macros and any(params is None and rest for params, _, rest in macros[token]):
                yield i, start, token, []

    def assembly_ports(self, constants):
        for i, token in enumerate(self.tokens):
            if token.lower() not in {"out", "outb"}:
                continue
            port, comma = (self.tokens[i + 1:i + 3] + ["", ""])[:2]
            if comma == "," and (is_debug_port(port, constants) or port.lower() == "dx"):
                yield i

    def routine(self, i):
        scope = self.scopes[i]
        return scope[0] if scope else ""


def without_numeric_casts(arg):
    arg = strip_parens(arg)
    while arg[:1] == ["("]:
        types, end = split_args(arg, 0)
        if len(types) != 1 or not types[0] or not set(types[0]) <= NUMERIC_TYPES:
            break
        arg = strip_parens(arg[end + 1:])
    return arg


def allowed_arg(arg, conversion=""):
    arg = without_numeric_casts(arg)
    text = " ".join(arg)
    if arg and all(re.fullmatch(QUOTED, t) for t in arg):
        return True
    if NUMBER.fullmatch("".join(arg)) and (len(arg) == 1 or arg[:1] in (["+"], ["-"])):
        return True
    if arg[:2] == ["sizeof", "("] and split_args(arg, 1)[1] == len(arg) - 1:
        return True
    if text in SAFE_NAMES or text == "RdcuClClockMs ( )":
        return True
    member = r"[a-zA-Z_]\w*(?: (?:->|\.) [a-zA-Z_]\w*)*"
    if len(arg) >= 3 and arg[-1] in SAFE_FIELDS and re.fullmatch(member, text):
        return True
    if conversion == "p":
        pointer = re.sub(r"^\( (?:const )?void \* \) ", "", text)
        return bool(re.fullmatch(r"& " + member + r"(?: \[ \w+ \])?", pointer) or
                    re.fullmatch(r"(?i:(?:rep(?:ort)?|buf(?:fer)?)(?:addr(?:ess)?|ptr)?|NULL)", pointer))
    return False


def conversions(fmt):
    """Map conversion arguments in order, including width/precision arguments."""
    result = []
    for match in CONVERSION.finditer(fmt):
        if match[0] != "%%":
            result.extend([""] * match[0].count("*"))
            result.append(match[0][-1] if "$" not in match[0] else "")
    return result


def keyboard_metadata(fmt, args):
    if re.fullmatch(r"(?:kbd|keyboard) report of %u bytes(?: at %u ms)?\n?", fmt, re.I):
        count = 2 if " at " in fmt else 1
        return len(args) == count and all(allowed_arg(arg) for arg in args)
    return fmt.rstrip("\n") == "typematic at %u ms" and args in (
        [["Now"]], [["now"]], [["RdcuClClockMs", "(", ")"]],
    )


def call_reason(args, positions, strict):
    if positions is None:
        values = args
        kinds = []
    else:
        fmt = format_text(args[positions]) if positions < len(args) else None
        values = args[positions + 1:]
        kinds = conversions(fmt or "")
        if fmt and KEY_FORMAT.search(fmt) and kinds and not keyboard_metadata(fmt, values):
            return "format can print keyboard input"
        if strict and fmt is None:
            return "format is not a literal"
    if strict:
        for i, arg in enumerate(values):
            if not allowed_arg(arg, kinds[i] if i < len(kinds) else ""):
                return "argument is not approved log metadata: " + " ".join(arg)
    return None


def feeds_log(args, uses):
    if not args:
        return False
    dest = strip_parens(args[0])
    return bool(dest and any(
        dest == arg[i:i + len(dest)]
        for arg in uses for i in range(len(arg))
    ))


def inspect(units):
    names = set(SINKS) | set(FORMATTERS)
    writers = set()
    constants = port_constants(units)
    port_macros = aliases(units, PORT_CALLS)
    for unit in units:
        for i in unit.assembly_ports(constants):
            if unit.routine(i):
                writers.add(unit.routine(i))
        for i, _, name, args in unit.calls(PORT_CALLS | port_macros.keys(), port_macros):
            if unit.routine(i) and any(sink in PORT_CALLS for sink, _ in expand(name, args, port_macros)):
                writers.add(unit.routine(i))
    names |= writers
    macros = aliases(units, names)
    names |= macros.keys()
    for unit in units:
        for line, sink, why in scan(unit, names, macros, constants):
            yield unit.path, line, sink, why


def scan(unit, names, macros, constants):
    pad = unit.path.startswith(PAD_PREFIX)
    strict = unit.strict and not pad
    calls = []
    uses = {}
    for i, end, name, args in unit.calls(names, macros):
        for sink, actual in expand(name, args, macros):
            calls.append((i, end, sink, actual))
            if sink not in FORMATTERS:
                uses.setdefault(unit.scopes[i], []).extend(actual)
    # Follow local destinations back through successive formatters.
    feeding = set()
    pending = [call for call in calls if call[2] in FORMATTERS]
    while pending:
        deferred = []
        for i, end, sink, args in pending:
            live = uses.get(unit.scopes[i], [])
            if feeds_log(args, live):
                feeding.add((i, end, sink))
                uses.setdefault(unit.scopes[i], []).extend(args[1:])
            else:
                deferred.append((i, end, sink, args))
        if len(pending) == len(deferred):
            break
        pending = deferred
    for i in unit.assembly_ports(constants):
        if (unit.path, unit.routine(i)) not in PORT_WRITERS:
            yield unit.lines[i], "OUT", "debug port write outside the named routines"
    for line, name, _, body in unit.macros:
        for i, token in enumerate(body):
            if (token.lower() in {"out", "outb"} and body[i+2:i+3] == [","] and
                    (is_debug_port(body[i+1], constants) or body[i+1].lower() == "dx")):
                yield line, name, "direct debug port write in a macro"
            if token in PORT_CALLS and body[i+1:i+2] == ["("]:
                args, _ = split_args(body, i + 1)
                if port_call(token, args, constants):
                    yield line, name, "direct debug port write in a macro"
    for i, end, sink, args in calls:
        line = unit.lines[i]
        approved_port = (unit.path, unit.routine(i)) in PORT_WRITERS
        if port_call(sink, args, constants):
            if not approved_port:
                yield line, sink, "debug port write outside the named routines"
            continue
        if sink in FORMATTERS and (i, end, sink) not in feeding:
            continue
        if unit.path == PAD_USB:
            call = unit.tokens[i:end]
            if unit.routine(i) == "InComplete":
                if sink not in {"XPT", "XpTrace"} or call not in (
                    TOKEN.findall('XPT("in-len", x->Urb.Int.TransferBufferLength, 0, 0)'),
                    TOKEN.findall('XPT("in-error", status, x->Urb.Int.Hdr.Status, x->Errors)'),
                ):
                    yield line, sink, "interrupt completion trace can use only transfer metadata"
            elif sink in {"XPTB", "XpTraceBytes"} and (
                unit.routine(i) != "XpUsbStart" or
                call != TOKEN.findall('XPTB("config", cfg, got > 64 ? 64 : got)')
            ):
                yield line, sink, "only the configuration descriptor can be dumped here"
        if sink == "RdcuHcLogText":
            args = args[2:]
        why = call_reason(args, FORMATTERS.get(sink, SINKS.get(sink)),
                          strict or unit.tokens[i] == "AW_P")
        if strict and unit.asm and not args:
            why = "sink called with unchecked assembler arguments"
        key = (unit.path, " ".join(unit.tokens[i:end]))
        if why and key not in EXEMPT_CALLS:
            yield line, sink, why


def check(root):
    units = [
        Source(path.read_text(encoding="latin1"), path.relative_to(root).as_posix())
        for path in sorted((root / "src").rglob("*"))
        if path.suffix.lower() in C_EXTENSIONS | ASM_EXTENSIONS and path.is_file()
    ]
    for path, line, sink, why in inspect(units):
        yield "%s:%d: %s: %s" % (path, line, sink, why)


def self_test():
    hid = "src/basic/hid/rdcuhdco.c"
    core = "src/basic/storage/test.c"
    asm = "src/basic/hid/port.asm"
    cases = [
        ("old report line", hid, True,
         r'RdcuClUtLog(RDCUCL_UT_TRACE, "kbd report %02x %02x %02x at %u ms\n", cur[0], cur[2], cur[3], RdcuClClockMs());'),
        ("old typematic line", hid, True,
         r'RdcuClUtLog(RDCUCL_UT_TRACE, "typematic %02x at %u ms\n", h->RepUsage, Now);'),
        ("fixed report line", hid, False,
         r'RdcuClUtLog(RDCUCL_UT_TRACE, "kbd report of %u bytes at %u ms\n", Len, RdcuClClockMs());'),
        ("fixed typematic line", hid, False,
         r'RdcuClUtLog(RDCUCL_UT_TRACE, "typematic at %u ms\n", Now);'),
        ("local report byte", hid, True,
         'unsigned x = Rep[0]; DbgPrint("value %u", x);'),
        ("object and function aliases", hid, True,
         '#define LOG_MORE(f, v) LOG(f, v)\n#define LOG DbgPrint\nLOG_MORE("value %u", cur[0]);'),
        ("variadic alias", hid, True,
         '#define NOTE(...) DbgPrint(__VA_ARGS__)\nNOTE("value %u", x);'),
        ("tuple alias", hid, True,
         '#define NOTE(a) DbgPrint a\nNOTE(("value %u", x));'),
        ("AW_P", "src/adapt/rdcuclaw.c", True,
         '#define AW_P(f,a,b,c,d) RdcuClUtLog(1, "probe " f, (unsigned long)(a), b, c, d)\n'
         'AW_P("value %u", Rep[0], 0, 0, 0);'),
        ("member sink alias", hid, True,
         '#define NOTE(f,v) Env->Log(f,v)\nNOTE("value %u", x);'),
        ("parenthesized member alias", hid, True,
         '#define NOTE (*Env->Log)\nNOTE("value %u", x);'),
        ("line splice", hid, True,
         'DbgPr\\\nint("value %u", x);'),
        ("content selects strict checks", core, True,
         'void KbdReport(void) { unsigned x = Rep[0]; DbgPrint("value %u", x); }'),
        ("port after nop", asm, True, "mov al, [Rep]\nnop\nout 0E9h, al"),
        ("port outside strict", core, True, 'void Emit(unsigned x) { _outp(0xE9, x); }'),
        ("lowercase invoke", asm, True, 'invoke dbgprint, "value %u", x'),
        ("lowercase call", asm, True, 'push eax\ncall dbgprint'),
        ("port constant and alias", core, True,
         '#define PORT (0xe9)\n#define WRITE _outp\nvoid Emit(void) { WRITE(PORT, 0); }'),
        ("port writer call", hid, True,
         'void Emit(unsigned x) { outp(0x80, x); }\nvoid Read(void) { Emit(Rep[0]); }'),
        ("assembly writer call", asm, True,
         'LogByte proc\nout 0E9h, al\nLogByte endp\ninvoke logbyte, [Rep]'),
        ("global format rule", core, True, 'KdPrint(("scan" /* gap */ " code %u", x));'),
        ("formatter reaching a log", core, True,
         'RdcuClUtFormat(line, sizeof(line), "modifier %u", x); RdcuClLogLine(line);'),
        ("formatter alias", hid, True,
         '#define FMT RdcuClUtFormat\nFMT(line, sizeof(line), "%u", x); DbgPrint("%s", line);'),
        ("formatter feeding another formatter", core, True,
         'sprintf(line, "modifier %u", x); RdcuHcLogText(out, sizeof(out), line); RdcuClLogLine(out);'),
        ("comment and escaped percent", hid, False,
         '/* DbgPrint("modifier %02x", Key); */ DbgPrint("modifier %%");'),
        ("spelled-out keyboard length", hid, False, 'DbgPrint("keyboard report of %u bytes", Len);'),
        ("sizeof length", hid, False, 'DbgPrint("len %u", sizeof(Rep));'),
        ("field length", hid, False, 'DbgPrint("len %u", Report->Length);'),
        ("report address", hid, False, 'DbgPrint("report %p", (void *)Report);'),
        ("indexed report address", hid, False, 'DbgPrint("report %p", &Report[0]);'),
        ("private formatter", hid, False,
         'RdcuClUtFormat(private, sizeof(private), "key code %u", Rep[0]); Consume(private);'),
        ("pad-only report", PAD_WDM, False, 'XPTB("report", irp->UserBuffer, n);'),
        ("raw pad packet trace", PAD_USB, True,
         'void InComplete(void) { XPTB("in", x->Buf, len); }'),
        ("direct pad byte trace", PAD_USB, True,
         'void InComplete(void) { XpTraceBytes("config", x->Buf, len); }'),
        ("pad length trace with packet data", PAD_USB, True,
         'void InComplete(void) { XPT("in-len", x->Buf[0], 0, 0); }'),
        ("pad numeric trace with another tag", PAD_USB, True,
         'void InComplete(void) { XPT("packet", ev, 0, 0); }'),
        ("pad packet number in another sink", PAD_USB, True,
         'void InComplete(void) { DbgPrint("value %u", x->Buf[0]); }'),
        ("pad length trace", PAD_USB, False,
         'void InComplete(void) { XPT("in-len", x->Urb.Int.TransferBufferLength, 0, 0); }'),
        ("pad transfer error trace", PAD_USB, False,
         'void InComplete(void) { XPT("in-error", status, x->Urb.Int.Hdr.Status, x->Errors); }'),
        ("pad configuration descriptor trace", PAD_USB, False,
         'void XpUsbStart(void) { XPTB("config", cfg, got > 64 ? 64 : got); }'),
    ]
    failed = 0
    for name, path, expected, source in cases:
        if bool(list(inspect([Source(source, path)]))) != expected:
            print("check-keylog self-test: %s: expected %s" %
                  (name, "a finding" if expected else "a pass"))
            failed += 1
    if not failed:
        print("check-keylog self-test: ok (%d cases)" % len(cases))
    return 1 if failed else 0


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--root", type=Path, default=Path(__file__).resolve().parents[1])
    parser.add_argument("--self-test", action="store_true")
    args = parser.parse_args()
    if args.self_test:
        return self_test()
    if not (args.root / "src").is_dir():
        parser.error("--root must contain src/")
    findings = list(check(args.root))
    for finding in findings:
        print(finding)
    return 1 if findings else 0


if __name__ == "__main__":
    raise SystemExit(main())
