# Audio engine and bridges for the DOS host

Record 0105, on its branch after commit `05667d8e`. Single build-host
readings. The bridge and stream-engine tests use
the class-driver contract's fake host and lower edge. No guest reading.

## What was read

- The sound engine accepts a host's ring magic for wave and DirectSound
  streams, and keeps the WINUSB value for a zero host field. The engine and
  glue report MIDI acceptance, temporary back pressure and permanent refusal.
- The stream engine plans the default queue at both speeds and intervals
  1 through 4, the 150 ms host target, the layer's transfer bound, and the
  ring and time limits. A clean completion re-arms growth after a run of
  failures. The admission callback sees the allocation and its refusal
  leaves no selection or submission.
- The audio bridge chooses a format and rate, parks starts and stops,
  gates start retries and stops ended streams. The USB Audio 1.0 and 2.0
  models exercise mono, stereo, wider PCM, converted PCM8, volume and
  input selection. Reattaching uses the engine's previous device number.
- The MIDI bridge pairs ports, keeps device numbers after reattach and
  respects the engine's device limit. The output vectors exercise a partial
  write followed by FIFO drain, 1,024-byte SysEx messages, a temporary
  busy reply and an oversized-message refusal. Input open and close are
  deferred. A failed pipe and a detach discard queued bytes.
- The WDM start is zeroed by `RdcuAuWgRun` and the PortCls stream uses that
  entry. The WDM host suite reads the existing WDM path.

## Host suites

The commands are the default legs of each named script with altered copies
enabled. The bridge executables use the same embedded host-test manifest
and launch checks as the class-table test in `test-aucore.ps1`.

| Script | Tests and checks (each compiler) | Altered copies caught |
|---|---|---|
| `scripts/test-aues.ps1` | `rdcuautp` 1,791, MSVC 6.0 and Open Watcom 2 | 65 of 65 each |
| `scripts/test-aucore.ps1` | `rdcuautt` 705, `rdcuautb` 181, `rdcuautm` 1,905, MSVC 6.0 and Open Watcom 2 | 55 of 55 each |
| `scripts/test-audio.ps1` | `rdcuaute` 242, `rdcuautg` 80 and the rest of the suite, MSVC 6.0 `/Od` and `/O2` and Open Watcom 2; the code generation control as before | 192 of 192 |
| `scripts/test-aufe.ps1` | `rdcuautf` 167 | 26 of 26 each |
| `scripts/test-aufw.ps1` | `rdcuaufw` 929, MSVC 6.0, Open Watcom 2 and WDK 7.1 amd64 | 17 of 17 |
| `scripts/test-midi.ps1` | every unaltered test passed on each compiler; the MIDI core is not changed by record 0105 | not rerun to the end |

Every build had no warning. The audio and MIDI arrival checks answered 0 failures, and `scripts/check-lists.ps1` passed.
