# 0010. Windows 98 SE stops at a replug of a USB audio device under QEMU

**State.** Open. Seen only under QEMU so far. Not new: the released
0.1.9.0 audio driver stops in the same way, and so does the 0.2.0.0 one.

**Observed.** Windows 98 SE guests (`w98se-nonusb.qcow2`, TCG, EHCI
with `rdcuehci.sys`, QEMU's USB Audio 3.0 BADD model) on the rig of
`tests/guests/audio/run_audg.py leg --keep` in the function drivers'
work on a kept playback level (record 0043, section 13.5; task 7.13; not
in release 1). The model is plugged, set in the mixer, unplugged and
plugged again, plugged again while a level is being set, then plugged on
another port. At a replug, or at the arrival on the other port, the guest
printed nothing more: no line for 300 s after the plug (for 480 s after
the driver had started, at the other port). Its DOS box stood in a
5-second `ping`, the desktop was drawn, and the processor was busy at ring
0 in the VMM (`C000A881`, `C0003621`, `C000A7BF`, `C000CC49`), not halted.
Each reading ended there by the rig's limit for no progress.

**Readings** (`rdcuaud.sys` x86, SHA-256; queue job names):

| Driver | Stopped | Went through |
|---|---|---|
| The 0.2.0.0 release head's, `6149b4d0...` | 3 of 8: `audlevel-ctl-98se-c7`, `-c8` at the first replug, `-c6` at the other port | `-c1` to `-c4`, `-c5b` |
| The released 0.1.9.0, `6a69a0cf...` with its own INF | 1 of 2: `audlevel-old-98se-o1` at the first replug | `-o2` |
| Task 7.13's, keeping the level, `f23bfbc9...` and `923f042e...` | 3 of 4: `audlevel-keep-98se-r8`, `-r9b` at the first replug, `-r9` at the other port | `-r7` |
| Task 7.13's, keeping nothing on 98 SE, `a7c6c465...` | 1 of 2: `audlevel-nt-98se-n2` at the first replug, the model told nothing after the plug | `-n1` |

Windows ME (`audlevel-keep-me-r9`, `-r9b`) and Windows XP SP3
(`audlevel-keep-xp-r7`, `-r9`, `audlevel-nt-xp-n1`) went through the same
steps with task 7.13's drivers.

**Suspect, not shown.** A fault of the audio driver's arrival or removal
on Windows 98 SE, of the EHCI stack, or of the Windows 98 SE base under
QEMU with TCG. Whether the kept level makes it more frequent is not known
from so few readings. To be read with the VMM's state at the stop, with
another USB device's replug as a control, and on a real machine.
