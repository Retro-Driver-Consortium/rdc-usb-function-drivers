# Worker joins on Windows 9x and NT

Readings of [record 0102](../design/0102-worker-joins-on-9x-and-nt.md).

## Build host

The host reading used base `21596f22`.

`python -B tests/host/test-join-platform.py` takes the join assignments
from the shared WDM host, storage, UAS and video. It compiles those
expressions with the real `rdcuplat.c` in host mode and supplies a
registry path, a code selector and a simulated WDM level. With NT and
9x each tried at WDM 1.0 and 1.10, that gives 16 checks.

- Pristine sources, GCC. Four failures, all on 9x reporting WDM 1.10,
  one at each site. The test returned 1.
- Changed sources, GCC and MSVC 6.0. Sixteen checks on each, zero
  failures. The image audit found nine build scripts with affected
  sources and checked that they name `rdcuplat.c` and initialize the
  platform from the registry path in their entries. An altered source
  list and an entry with the call commented out each failed the audit.

`test-videosm.ps1` simulated normal uninitialize and failed startup
on 9x with both WDM answers. It held each worker in the kernel
terminator and observed completion with the handle closed and no wait
on the thread. The NT object and handle paths still waited for the
thread. MSVC 6.0 and Open Watcom 2 each passed 583 checks and caught
all 59 altered copies. The Windows 2000 DDK compile check passed.
The video image and both architecture legs of the URB link-check image
linked and passed their import checks.

## Windows 98 SE and Me emulator readings

The combined crash rig used the level-publishing WKW120 images named by
SHA-256 in `fdjoin-uwjoin/COMBINED.md` in the test scratch. The fixed
function drivers came from `25a0c7ca`. The fixed rdc-usb-windows side of
the combined kit came from a separate branch, `wt/uwjoin` at `c6b5ba857`.

| Cell | Function drivers | rdc-usb-windows | Windows 98 SE | Windows Me |
|---|---|---|---|---|
| A | Fixed | Fixed | Reached rescan twice | Reached rescan twice |
| B | Old | Old | Faulted at disable twice | Faulted at remove twice |
| C | Fixed | Old | Reached rescan once | Reached rescan once |
| D | Old | Fixed | Faulted at disable once | Faulted at remove once |

In A and C, enable, remove and rescan returned 0 on both guests.
Disable returned 0 on SE and 2 on Me without a fault. In B and D the
fault was 0E at `0028:C00312EE` on SE and `0028:C0030BA2` on Me.
In this rig the two faults cleared with the function-driver fix alone.
C and D each had a single reading per guest. A and D used the matching
newer installer. B and C used the older one. The comparison covers disable through rescan.

At the time of the combined crash rig, the video worker's 9x end,
including the inline-asm hand-off, had only a build-host reading.
No guest had a webcam.

### Video worker join (record 0102)

**PASS.** One QEMU EHCI emulator reading on each of Windows 98 SE and
Windows Me used an emulated USB UVC webcam. QEMU's `usb-redir` connected
to the YUY2 UVC simulator (VID:PID `046D:094C`). Each guest bound
`RDCUVDU.SYS`, captured 30 frames and reopened a 160 x 120 RGB snapshot.
Physical webcam capture and unplug remain unread.

Both runs staged a test-only E9 trace `RDCUVDU.SYS` from
`b50805b710bee16ba3dbe67d69aa12e038c0dc5a`. The staged and run medium
copies had SHA-256
`d2814ef694461050200cb69138d53eb8deb81b6888172c2bf0eddf3d4cee74b5`.

On each guest the simulator logged stream stop before the pull. The
`fdreads-camera-pull.json` receipt records `stream_stopped_before_pull`,
`present_before` and `absent_after` as true. QMP removed peripheral
`camera` with `device_del`. After the pre-pull offset, `debugcon-b3.log`
showed these markers in order.

1. `FDREADS VsThread normal teardown`
2. `FDREADS VsThreadEnd WDM-at-least-1.10`
3. `FDREADS VsThreadEnd 9x tail chain`
4. `FDREADS VsJoinBody exit-event-only returned`

Both queue jobs exited 0. The offline judges (`run_camera_join.py check`)
reported `PASS VsThreadEnd-9x-join` and printed `exit 0`. Evidence paths
are relative to the `remote-usage` root on each box.

| Job and evidence host | Evidence directory | Judge stdout SHA-256 |
| --- | --- | --- |
| `fdreads-video-98se-r3` (box 3) | `scratch/lows-fix/fdreads/camera-stage-pinned/runs/fdreads-video-98se-r3/98se` | `bd407b3b9bf32e7f988228ccfc5925d92bc7e8c3fbf04808f0c666b31d1c0370` |
| `fdreads-video-me-r3` (box 2) | `scratch/lows-fix/fdreads/camera-stage-pinned/runs/fdreads-video-me-r3/me` | `7b9419aaaac03da1b68a09e035ef6c97ffb0cff7e28156878a9e81c9a04879b6` |

| Evidence file | Windows 98 SE SHA-256 | Windows Me SHA-256 |
| --- | --- | --- |
| `fdreads-camera-pull.json` | `78fa7de7d110c8f5ff114ecab77c0c1a1d3bd3d10c7c060f8414df4b9790fe0b` | `b525586a7b0384ee5d21c739677db479f98d7d783b1a1eb8e16ebd0f83f04dfd` |
| `debugcon-b3.log` | `1dd8226c0b1df247e889d499eee90ff9c8cd0156d1b17f3bccae94ff75fdf9ec` | `befd491d0b8befd821bdfb28c4605060dccc4298e9441340b3ea8d97701f6903` |
| `uvcsim.jsonl` | `5262da9dbea132efa652e261704aa5afa36938f7616c437c9905b71fbb95488a` | `554a61b647a816dee3489dd96ab88e8291cd606f840697a8ec00260af2bd1bc4` |
| `result.json` | `b66913562b6e5efcff7f45b7e4d91b4bcd858f19c84bf842eeb650b1aa194be4` | `5890fa0383adaac51fd96f67f0b495307e57ba8f16f6e124b11bd1c59972a51b` |

The earlier NOT READ attempts, `fdreads-video-98se-r2` (box 3) and
`fdreads-video-me-r2` (box 2), were rig slips. The setup runner omitted
the required `mode` argument to `setup_watcher()`. Both exited 1 before
camera plug, capture or teardown.

## Windows XP SP3 and Windows 2000 SP4 emulator readings

The final comparison in `fdjoin/LEGS.md` in the test scratch records one
patched and one unpatched reading per guest. The `rdcuas.sys` SHA-256
values identify the two images.

- Patched: `b228b00c3dbbebd3cf9541cdf01fefed02800732c279cf975176f2dfacc7396d`
- Unpatched: `177e2d3a13a9e5663d2a3b63b7bf0bfc4c8596bb46ca4b66f32fb785d02da94d`

Both builds behaved the same on surprise removal under I/O. Each
passed 16 checks on XP and 17 on 2000. The sole failing check was
`rdcuas-module-after`: the module stays loaded for the session by
design. The NT legs did not show which wait primitive ran or show
that the storage power worker ran.

### Instrumented NT joins (record 0102)

**PASS.** One QEMU EHCI emulator reading on each guest used a two-LUN
UAS device and a test-only `RDCUAS.SYS` from
`b50805b710bee16ba3dbe67d69aa12e038c0dc5a`
(SHA-256 `6cca82c7b896017be0f1d87ebacee8c5f6205702bf54f6103882a3a55e44eaf7`).
On each guest, `FdThreadEnd` and `WhJoin` each showed `exit-event returned`
followed by `thread-object returned`. `RDCUAS.SYS` was loaded before and
after surprise removal. Both judges marked `queued`, `content` and
`abort-task` as `not_read`.

Both offline judges (`run-join.py check wdm uas2rm`) reported `exit 0`.
Their input paths are relative to the `remote-usage` root on each box.

- `fdreads-nt-xp` (box 2), `vm/fdreads/fdreads-nt-xp/xp`. Judge stdout
  SHA-256 `33fd7bee6411d4a8bffb10d9c97830c7e779ce7c80048b11fd19e756cd2096c7`.
- `fdreads-nt-2000` (box 3), `vm/fdreads/fdreads-nt-2000/2000`. Judge stdout
  SHA-256 `0ebe406dc3cc4dc1131318c257173fa05ef589d81c453e30ed3e663c9a7faf6e`.

## Storage power-worker emulator reading

**PASS.** `fdreads-storage-power-r3` (box 3) was a single QEMU emulator
reading on Windows 95 OSR2 with RDC xHCI under `WINWDM.386` and an
emulated StoreJet UAS device. The test-only E9 trace `RDCUMSC.SYS`
and the uninstrumented `RDCUMSIO.PDR` were built from
`b50805b710bee16ba3dbe67d69aa12e038c0dc5a`.

| Staged file | SHA-256 |
| --- | --- |
| `RDCUMSC.SYS` | `4f817851965b044b9e4d15967a10bda2a4536245d7145ff282661467e0ef4acf` |
| `RDCUMSIO.PDR` | `fdf467733bbb11494844a82c2a4d639fe1498eaa4b64e4f3877b06ddc1f2c9dd` |
| `WINWDM.386` (rdc-winwdm v1.2 desktop shim) | `6fab3ddf82a68b520bd73a1de91d02ba9d19fb51a581c3eddcf5b68bc39d0044` |

The storage driver bound UAS on the IOS upper side, and RST95 passed
the read and write comparisons. The host read back matching data.
The queue log records the QMP pull of `dev1` at `pull_line` 393 with
`present_before` and `pulled` both true. The E9 log shows
`WdPowerThread entered` before the pull, then `signaling PowerEnded`,
`WdPowerEnd exit-event returned` and `WdPowerEnd joined` after it.

The queue and the offline judge both exited 0. The judge
(`run_clswdm.py check w95 uas-sj <run> --system 95osr2 --controller xhci`)
reported `PASS  0102 StoreJet-pull` and
`PASS  0102 storage-power-worker-joined`. Judge stdout SHA-256
`5a915b5a7f9a45e1558d1706cb06ba7084be2b45c7d3fff7c3a16a76bb6cd1cf`.

The evidence directory on box 3, relative to `remote-usage`, is
`scratch/lows-fix/fdreads/storage-stage/runs/fdreads-storage-power-r3`.
`result.json` has SHA-256
`64c27be0b2223bace06364c8e188c495f031dcb4e80cbcb25089ad25066b4ddc`.
`run-debugcon.log` has SHA-256
`8240b4d6a197ffd90e3675d97ffcd60a8dfb92a50b972a15975973636434d42a`.

The earlier NOT READ attempts were setup slips. The
`fdreads-storage-power` wrapper created a `tmp` subfolder inside the run
directory before the runner's empty-directory check. It exited 4 before
guest boot. In `fdreads-storage-power-r2`, a stale `WINWDM.386` lacked
the `ntoskrnl.exe!ZwLoadDriver` binding. The guest booted, but the shim
rejected the storage driver before DriverEntry. Neither attempt
exercised the power-worker join.
