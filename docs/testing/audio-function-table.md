# Audio function table and MIDI subdevices

Record 0050, section 15; roadmap task 7.12, steps 1 and 2.

Host tests and the build only; not read in a guest. Single runs.

## Results

| Run | Compiler legs | Checks and failures | Altered copies caught |
|---|---|---|---|
| `scripts/test-aufn.ps1`, `rdcuauft.c` | MSVC 6.0 /Od and /O2, Open Watcom 2, WDK 7.1 amd64 | 485 checks, 0 failures each | 12 of 12 |
| `scripts/test-aufw.ps1`, `rdcuaufw.c` | the same four | 639 checks, 0 failures each | 14 of 14 |
| `scripts/test-aucore.ps1`, `rdcuautt.c` | MSVC 6.0, Open Watcom 2 | 262 checks, 0 failures each | 38 of 38 with each compiler |
| `scripts/test-aufe.ps1`, `rdcuautf.c` | MSVC 6.0, Open Watcom 2 | 85 checks, 0 failures each | 26 of 26 with each compiler |
| `scripts/test-midi.ps1`, `rdcumdte.c`, `rdcumdtp.c`, `rdcumdtu.c` | MSVC 6.0, Open Watcom 2 | 8,857, 461,436 and 6,826 checks, 0 failures each | 104 of 104 and 28 of 28 with each compiler |
| `scripts/build-aufe.ps1`, `rdcuaud.sys` | x86 MSVC 6.0 with the Windows 2000 DDK, amd64 WDK 7.1 | built, 0 errors | x86 within its import list and both Windows 98 floors; amd64 within its list |
| `scripts/build-midi.ps1`, `rdcumidi.sys` | the same two | built, 0 errors | the same |

## What the suites hold

The fake-host script uses the audio core suite's audio units and include
order, with the MIDI engine units added, and avoids strict MSVC Windows
header parsing. The fake work stacks declare only the fiber imports;
no Windows header is needed. Both amd64 suites keep the CRT/API include
order of `test-urbad.ps1`, followed by the DDK directory.

The function suite runs the real audio and MIDI cores over the fake lower
edge bound to the fake host. Instrumented child tables forward every
entry; the restore wrappers can fail audio or a selected MIDI interface.
Reset cases use the fake host's device-reset bracket and compare actual
interface numbers, including the combined function's MIDI interface 2.
Cases cover either side failing, two MIDI interfaces with one usable,
whole-device failure, detach marked during reset and entered after its
end, MIDI-only, audio-only, an IAD MIDI function, and shared deadlines.
The Sound Blaster X4 regression uses both the captured XP MI_03
configuration without an IAD and the whole-device configuration with
one. Both must attach the UAC2 audio collection at interface 3.

The function bound is four MIDIStreaming interfaces. Instrumented attach
and detach children exercise exactly four, and refusal of five before
any child attaches, independently of the fake lower edge's pipe limit.
The bound cases exercise all four MIDI entries beside the audio slot. PortCls's
slot reservation is two audio slots plus four times the maximum MIDI
port count. The MIDI core's header supplies that port constant.

Work cases combine IDLE, PASS_DONE and PARKED in both deadline orders:
PARKED wins whenever present and the earliest non-idle deadline survives.
The function settings array is the audio side's five rows followed by
MIDI rows (none yet). `RDCUAU_FN_SET_MIDI_BASE` reserves that boundary.
An extra test-only setting after the audio rows proves a real MIDI child
reads its own index zero through `RdcuMdConfigGet`, while standalone
Attach still reads index zero with base zero. Future MIDI engine setting
reads use this helper. No registry setting or contract entry is added.

The glue suite covers MIDI-only and combined functions, with and without
suspend/resume before stop. It checks the MIDI gate is live before audio
stop and has a NULL host afterward, then checks RUN refusal and closed
gate cleanup. It flushes a failed stop assertion before returning from
that case, avoiding any call into a stale host in an altered copy.
The Windows 98 SE and ME remove hold remains in the audio PnP path.

The function altered copies add a reduced interface bound, a zero MIDI
settings base and a lost PARKED result. The glue's `no-midi-stop` copy
must fail the shared-gate checks.

## Still owed

Read removal with audio and MIDI streams open together
on Windows 2000, Windows 98 SE and XP, and the other guest readings of
record 0050, section 9.
