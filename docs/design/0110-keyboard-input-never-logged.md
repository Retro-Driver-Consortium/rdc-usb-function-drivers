# 0110 - Keyboard input stays out of logs

Proposed under the blanket agreement (AGENTS.md): agreed once an independent review of this branch agrees it. The rule itself is the maintainers' instruction, given before the code.

Keyboard input is never logged at any level in any build. The HID core
first reduced its keyboard report trace to the event, length and time,
and its typematic trace to the event and time. The gamepad trace then
limited byte dumps to transfers for which a family parser returned a
pad-data event. That event describes the state the parser accepted. The
rest of the transfer may contain other data. The gamepad interrupt-IN
packet trace now records only the transfer length, regardless of the
parser result. Configuration and gamepad report descriptors and reports
built from pad state can still be traced.

The source check guards against accidentally bringing back a log of
keyboard data in shipped sources under `src/`. It checks logging calls in
input code against an allow-list, checks debug-port writes, and looks
for key-naming formats throughout the shipped sources. It follows
logging aliases and local formatted values that feed a log. Its source
patterns and explicit exceptions provide a regression guard. The rule
still applies to logging paths the check cannot recognize, so a pass
does not prove that keyboard input can never reach a log.

The check does not catch these shapes: a statement-style macro that
wraps a sink, a port write through a local port variable, a call through a
function pointer, a local set from a report byte and then passed as a length,
a byte of a buffer logged from shared transport code with no keyboard
vocabulary, and output routines it has not been told about. A construction
nobody would write by accident is not a gap of the check. A real logging
line in `src/` that it misses is.

The host tests compare the complete keyboard and typematic log lines
and capture every trace field for a rejected and an admitted gamepad
packet. Each of those completions is expected to trace only the transfer
length. The source check's regression cases cover the old keyboard
log lines and packet data in a gamepad completion trace. Guest probes
and other test sources fall outside the shipped-source check.
