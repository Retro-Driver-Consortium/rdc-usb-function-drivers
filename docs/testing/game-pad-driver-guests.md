# The game pad driver on Windows 98 SE, ME, 2000 and XP, in QEMU

Readings of design record 0018, section 7, with its changes C1 to C3 in. Every one is an emulator reading, in QEMU 11.1.0 under TCG, with the simulator `tests/pads/rdcupdem.py` over usbredir at Full Speed; no real pad and no real machine. Each is single unless it says otherwise.

## What was read

Branch `wt/padsrd`, commit `62024c3`: `rdcupad.sys` x86, 26,848 bytes, SHA-256 `d4a4814b54110be800ac2f17ae819ac0ca10dd99236e7ed76f50c4714dfbe942`; the trace build `fa918c8ac1787b206661719f172de92a3044fb29d0e1d87665053223ecaa4567`; `JOYTEST.EXE` `647f126b696835ec5f3015618d3c020f76a8514dbdd87c031817f2ea675097a2`.

| System | Image (xHCI98's, an overlay, deleted after) | USB host driver |
|---|---|---|
| Windows 98 SE 4.10.2222 A, NUSB 3.3 | `t26/win98-clean.qcow2` | rdc-usb-windows's `rdcuxhci.sys` (515,532 bytes, SHA-256 `a0620e63c9b238645eb60ca5b021d8bb76b5a75b3ffc59e5c57675ff295c910f`) on `qemu-xhci` |
| Windows ME 4.90.3000 | `t37me/winme-stock-base.qcow2` | Windows' own UHCI driver, on `piix3-usb-uhci` |
| Windows 2000 SP4 | `t26/win2k-clean.qcow2` | the same |
| Windows XP SP3 | `t28pre/winxp-base.qcow2` | the same |

On 98 SE the INF of the build before C1 to C3 made the first install (its image passed `JOYTEST` too) and the corrected image was copied over it; on the other three the corrected build was installed from its INF.

## Observed

`JOYTEST` PASS means every button, both ends of every axis and every POV direction of the simulator's pattern seen through WinMM.

| Reading | 98 SE | ME | 2000 | XP |
|---|---|---|---|---|
| Install from the INF | `rdcupad9.inf`, "Game Pad (RDC)"; the CD asked for `joyhid.vxd` at the first pad and again at another kind's | `rdcupad9.inf`, nothing asked for | `rdcupad2.inf`, the unsigned-driver question | `rdcupadx.inf`, the logo question |
| Wired 360-protocol pad (`2DC8:3106`) | PASS | PASS | PASS | not bound, as meant; not tried |
| Xbox One pad (`045E:02EA`) | PASS | PASS | PASS | PASS |
| Receiver (`045E:0719`), two pads of four slots | Two ids PASS, two empty | Two ids PASS in the second run; one in the first (below) | not served, as then meant; not tried (read after question 337, below) | not served; not tried |
| Unplugged while `JOYTEST` read, plugged again | No stop; `JOYTEST` PASS after | the same | the same | the same, and that run itself PASS |
| `HIDTEST` | Every report read, every axis within range | not run | Reports read | Reports read |
| The six settings in the driver's key | As the INF writes them, for three pads | not read | As the INF writes them | As the INF writes them |
| `045E:028E`, before the answer to question 337 (below) | No driver: "Windows was unable to locate a driver" with the INF's folder given | No driver bound by itself (the wizard came up); the search of the INF's folder was not completed | No driver, code 28 | No driver: "could not find the software", the INF's folder given; no Internet |

- The right stick is on R and U on 98 SE, ME and XP, and on U and V on 2000. WinMM's name for the pad is "Game Pad (RDC)" on 2000 and "Microsoft PC-joystick driver" on the others.
- `rdcuxhci.sys` took the wired pad's whole configuration (four interfaces, seven endpoints) and the receiver's; the fallback to the pad's own interfaces was not needed.
- The trace on 98 SE shows no activation or deactivation request from `hidclass.sys` at a start or while a program reads, so C3 was not exercised there; nor was C1, as no guest was suspended.
- 98 SE's `hidclass.sys` and `hidparse.sys` were on the disk before the first pad. The image has NUSB and is not a system that never had a HID device, so that question stays open.

**Found.**

1. **An axis nothing has moved yet reads 0 and not its middle** on an empty slot of the receiver, 98 SE and ME: the driver gives the state at rest once, to the first read, before a program has the collection open. Whether a wired pad at rest shows it too was not read: the simulator moves from its start. Not changed here; issue 11.
2. **On ME, in the first receiver run, readings stood still** for up to 4.2 s, for both pads (17.9 to 22.0 s) and for one alone (10.4 to 14.6 s), right after the receiver was first plugged; the second run, 40 s, had none, and no other system showed it. Not isolated: the driver, ME's joystick parts, Windows' UHCI driver, the simulator and the host's load are all possible. Issue 12.

Void: a 98 SE start whose medium was changed on the host while it ran (a program on it could not be loaded, and was taken from the disk after), and one plug whose simulator had not started.

## After question 337

The maintainers' answer to question 337 claims the ids of `x360c`'s list that have a row in the device table, `045E:028E` among them, in `rdcupad9.inf` and `rdcupad2.inf`, and the receiver in `rdcupad2.inf` (record 0018, section 1). Read again with that build, each system from a new overlay of the image above, deleted after; every system under Windows' own UHCI driver on `piix3-usb-uhci`, 98 SE too. Each reading is single.

Branch `wt/padsrd`, commit `c1c2277`: `rdcupad.sys` x86, 27,072 bytes, SHA-256 `226b676142b58d40ce8497ee91a6ad0f2785e64f376113121d60569bfa3f32cd`; `rdcupad9.inf` `03fb96468f141e2925a0c2e1be3bc6a6a4b121071f4a4802b6d40a97f1e4c032`; `rdcupad2.inf` `e875413263021d81d6e30139e13af81e5d546ec0605a8d21717d595b9a6727ad`; `rdcupadx.inf` `e4bf662e8babbe8aff59ea9ee4b87c69c85e8dba4cc7909b52fa01131e24a351`; `JOYTEST.EXE` `23304bd97cd4e5330e10cdb7f307dd55bb43529c2a5d4b4c802d9a0538dee85b`. The simulator's `x360` profile as `045E:028E` (`--vid 045E --pid 028E`), and its `receiver` profile (`045E:0719`) with two pads.

| Reading | 98 SE | ME | 2000 | XP |
|---|---|---|---|---|
| `045E:028E`, install | The wizard offered "Game Pad (RDC)" from the folder of `rdcupad9.inf`; no CD asked for | The same | The wizard found `rdcupad2.inf` in its folder, "Game Pad (RDC)", the unsigned-driver question | Not bound by itself; the folder of `rdcupadx.inf` given, "could not find the software", as meant |
| `045E:028E`, `JOYTEST` 25 s | PASS, one id | PASS, one id | PASS, one id, "Game Pad (RDC)", MID 1118 (`045E`) PID 654 (`028E`) | not run |
| Receiver, two pads of four slots, `JOYTEST` 25 s | not read | not read | Installed from the INF already there ("Wireless Game Pad Receiver (RDC)", the unsigned-driver question); four ids, the two pads PASS, the two empty slots at rest (so `JOYTEST`'s whole verdict is FAIL, 2 of 4 passed, as on 98 SE) | not read |

- On 2000 the pad was plugged twice before the install: the first simulator was started with a pattern too slow for `JOYTEST` (`--hold`), and unplugged with the wizard still open.
- On 98 SE and ME the install is as the reading's notes have it; their screens were not kept. Their `JOYTEST` logs name the pad "Microsoft PC-joystick driver", as above.
- On 2000 the empty slots read 32767 on every axis, not 0 (compare issue 11 on 98 SE and ME).
- The first receiver run on 2000 gave one pad, not two: `rdcupad.sys` sent slot 0's presence inquiry before QEMU had started receiving on its IN endpoint, and the simulator dropped its answer (its log: the inquiry logged before `interrupt_receiving` on `81`, `dropped_in` 1), so slot 0 was never told it had a pad. A device keeps such an answer in its endpoint until it is polled; usb-wdm-free's `xpademu.py` at `8f8ad83` drops it. The simulator now keeps the receiver's status answers until receiving starts (an edit of the range map, with a test of its own in `rdcupdsm.py`), and the run of the table is the second, with the receiver plugged again. In that run the inquiries came after receiving had started, so the kept answer was not exercised in a guest; whether the driver would ask again of a real receiver that gave no answer was not read.

## Not read

Vista, XP x64 and Vista x64; ME, 2000 and XP under rdc-usb-windows's drivers; standby and resume; the other layouts; two wired pads at once; a slot joined or left; a real pad.
