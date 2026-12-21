# Audio engine and bridges for the DOS host

Record 0105. Single build-host readings. The bridge and stream-engine tests use
the class-driver contract's fake host and lower edge. No guest reading.

## What was read

- The sound engine accepts a host's ring magic for wave and DirectSound
  streams, and keeps the WINUSB value for a zero host field. The engine and
  glue report MIDI acceptance, temporary back pressure and permanent refusal.
- The stream engine plans the default queue at both speeds and intervals
  1 through 4, the 150 ms host target, the layer's transfer bound, and the
  ring and time limits. A clean completion re-arms growth after a run of
  failures. The admission callback sees the plan and the open data and
  feedback pipes, if supplied. A refusal submits nothing, closes the pipes,
  frees the allocation and releases the alternate under pacing. A second
  Audio 2.0 start at a different rate verified that the first refusal also
  released the clock claim.
- The audio bridge chooses a format and rate and parks starts and stops.
  When a present device refuses a start, the bridge retries silently every
  1,000 ms while the direction is wanted. An ended stream on a present device stops,
  restarts after the same hold and moves frames again without a new start
  request or a ring reset. A separate playback case wrote 256 bytes during
  an underfilled hold. The engine read some of them into the glue lead
  while the glue and reported application playback positions stayed fixed.
  After restart the fake pipe received all 256 bytes in order and the
  application playback position caught up. After `AC_CLOSE` the test
  observed two retries (about +1 s and +2 s) before the engine's idle
  stop, then no more starts
  over the next four seconds.
- A start on a removed device and a stream ending with `RDCUCL_E_GONE`
  both stop the two directions and set `RF_GONE` on the open rings.
  `AC_START` answers `WINE_NODEV` for both, and four seconds of bridge work
  make no more class starts. Detach and reattach of the same bridge restores
  both directions and the previous device number. The test caught an
  altered copy that retried a start after `RDCUCL_E_GONE`.
- The fake Audio 1.0 source write delivered `Ended(RDCUCL_E_GONE)`
  during bridge work. That call stopped the class stream, set `RF_GONE`
  on the open ring and made `AC_START` answer `WINE_NODEV`. A separate
  source SET returned `RDCUCL_E_GONE` from the fake lower edge. The class
  table latched removal and the same bridge work call reported it to the
  engine. With a pending start, the fake counted the same class lock calls
  as without a start, and no transfer was submitted.
- Playback's in-flight transfers completed with `RDCUCL_E_GONE` during
  the fake lower edge's stop drain. Capture was waiting to start in
  the same bridge work pass. The bridge marked the device gone, set
  `RF_GONE` on both rings and made `AC_START` answer `WINE_NODEV`.
  The class lock count matched a pass with no pending start, and no
  capture pipe opened or transfer was submitted. Playback's recorded
  failure reason stayed `RDCUCL_OK`. The altered copy that ignores
  GONE during a stop was caught.
- The USB Audio 1.0 and 2.0 models exercise mono, stereo, wider PCM,
  converted PCM8, volume and input selection.
- The MIDI bridge pairs ports, keeps device numbers after reattach and
  respects the engine's device limit. The output vectors exercise a partial
  write followed by FIFO drain, 1,024-byte SysEx messages, a temporary
  busy reply and an oversized-message refusal. Work returned 10 ms on
  repeated calls with the core ring full. After the room notification, it
  drained queued bytes and returned 0. After ten failures the
  bridge queues bytes while waiting to retry RUN, reports busy when full,
  and sends the queued bytes in order after the 1,000 ms hold. RUN answered
  gone on removal, which discarded queued bytes and made further writes
  answer 2. A kept output pipe returned OK from RUN and GONE from a
  zero-byte write. The bridge waited one second between attempts, with
  one RUN wake per affected port at each deadline. After ten tries the
  bridge latched the port gone and messages answered 2. When reattach
  failed at RUN, the four retained engine devices answered `WINE_NODEV`.
  The fake recorded no further class lock calls from MIDI output or input.
  Detach with bytes queued also discarded them. Input open and close
  are deferred.
- The WDM start is zeroed by `RdcuAuWgRun` and the PortCls stream uses that
  entry. The WDM host suite reads the existing WDM path.

## Host suites

The commands are the default legs of each named script with altered copies
enabled. The bridge executables use the same embedded host-test manifest
and launch checks as the class-table test in `test-aucore.ps1`.

| Script | Tests and checks (each compiler) | Altered copies caught |
|---|---|---|
| `scripts/test-aues.ps1` | `rdcuautp` 1,826, MSVC 6.0 and Open Watcom 2 | 66 of 66 each |
| `scripts/test-aucore.ps1` | `rdcuautt` 705, `rdcuautb` 524, `rdcuautm` 2,347, MSVC 6.0 and Open Watcom 2 | 66 of 66 each |
| `scripts/test-audio.ps1` | 21 programs, including `rdcuaute` (242 checks) and `rdcuautg` (78 checks), on MSVC 6.0 `/Od` and `/O2` and Open Watcom 2. Code generation: 81 listings, 0 constant compares, 1 in the control. The response control matched 72 of 72 with `/Od` and reproduced the expected fault in 72 of 72 with `/O2`. | 191 of 191 |
| `scripts/test-aufe.ps1` | `rdcuautf` 167 | 26 of 26 each |
| `scripts/test-aufw.ps1` | `rdcuaups` 21 publication checks. `rdcuaufw` 929 for each of MSVC 6.0 C and `/O2`, Open Watcom 2 and WDK 7.1 amd64. | 17 of 17 |
| `scripts/test-midi.ps1` (earlier reading) | every unaltered test passed on each compiler | the full altered-copy run is still owed |

Every build had no warning. Both arrival checks answered 0 failures,
and `scripts/check-lists.ps1` passed with 74 ticked tasks.

## AUDIOWIN bridge consumer

The stand-in producer in `tests/host/rdcuaubq.c` used an in-place PCM ring
and separate fake audio, MIDI output and MIDI input devices. The fixture
read the 44.1 kHz producer at 48 kHz, restarted on a sequence change,
and checked the consumer state, output count and heartbeat. It also
read ring and peer refusals, a size change during timer service, peer
disappearance during playback, MIDI ordering
and busy replies, the MIDN request, a full input queue and the disabled bridge.

`scripts/test-aucore.ps1 -NoMutants` exited 0 with 264 checks in the bridge
fixture on each of MSVC 6.0 and Open Watcom 2. The full suite exited 0
with 85 of 85 altered copies caught on each compiler, including 19 for
the sound bridge. A reading with AUDIOWIN itself is still owed.
