# The adapter's isochronous slice on the host contract: host test

Moved to rdc-usb-dos with the adapter (record 0051); kept here as the record of these readings.

What was run for record 0008, section 21: the isochronous slice of `src/adapt/rdcuclad.c` (the adapter's contract form), the twin's tick (`src/adapt/rdcuclch.c`), and the fake lower edge's contract rows (`tests/host/rdcuclfl.c`, `FakeLe.IsoContract`). Host-only: not visible in a guest. No driver links the stream engine over the contract yet, and no host of the contract runs (rdc-usb-core's record 0056, step 10, is rdc-usb-dos's).

## What it ran against

- This repository at branch `wt/adiso`: `wt/glue` (`c02debe`) with `wt/austr` (`6c9ecc5`) merged as class batch 16 merged it, then class batch 16 itself (`wt/batch16` at `83d110e`) merged in. The readings below name the commit they were taken at.
- rdc-usb-core at `85fbb29` (`dev` when the branch began, the commit `scripts/core.commit` names; contract 0.17, its record 0063's steps 1 and 2), read from a detached checkout of that commit: `src/common/rdcufront.c`, `rdcudev.c`, `rdcuctl.c`, `rdcukept.c`, `usbxfer.c`, `usbenum.c`, `usbhub.c`, `usbclass.c`, `usbutil.c`, `dmapool.c`, `usbsched.c`, `usblogw.c`, `usbiso.c`, `rdcuiso.c` and `tests/host/fakehost.c`. rdc-usb-core's `dev` has since moved to `bd57739` (contract 0.18, its UHCI core's step 3u); nothing here was run against it.

## The tests

`tests/host/rdcuclcd.c`, `TestIsoSlice` (new): the model core of `rdcuclcd.c` is given `HCD_OPS.FrameRead` (an 11-bit frame counter the test sets), `USB_HC.IsoMaxPackets` 8, and a placement in its submit through rdc-usb-core's own `RdcuIsoPlace` with the three cores' window, lead, restart lead and span (`usbnt.h`'s `USB_ISO_*`), late packets marked `USB_ERR_FRAME` and not sent; its table names `UsbDlCtlFrame` and `UsbDlPipeIsoInfo`. A function of interface 1 (isochronous IN, 64 bytes, a frame apart at full speed) is bound beside the probe. The case reads: an open stating more packets than the core's 8 refused `RDCUCL_E_PARAM`, the core's pipe closed again and its memory given back; with no controller given and no isochronous pipe open the frame not supplied (0); the frame from the open pipe's limits, equal to `RdcuCtlFrame`'s with the counter's low bits; a function with no isochronous pipe not supplied until the host gives the controller (`RdcuClAcSetCtl`), then the frame 5 on after the counter moves 5; an ASAP transfer placed at the restart lead, 8 frames on, `StartFrame` given back, and the next continuing after it; a stated start placed at its frame; a start a frame behind with its first three packets late (`RDCUCL_E_IO`, nothing moved) and the fourth sent; starts 901 ahead and 1,025 behind accepted, not completed inside the submit nor by the core's deferred run, a cancel of one changing nothing, a fourth transfer refused `RDCUCL_E_BUSY` while they hold their slots, then completed by the twin's tick in deferred context, `RDCUCL_E_BAD_FRAME` with every packet so and `Actual` 0, `StartFrame` as given, in the order refused, once; a refused start whose completion submits another refused start, the second left for the next tick and completed by it; a refused one completed inside the pipe's cancel (work context) and two transfers held in the core cancelled with every packet `RDCUCL_E_CANCELLED`; a refused one completed inside the pipe's close, its three slots given back; the frame refused `RDCUCL_E_BUSY` inside a restore entry of a port reset and `RDCUCL_E_GONE` once the device left. `TestIso` (the model with no frame axis) adds: `StartFrame` left as the class gave it, and the frame not supplied with the controller given and the pipe open. The fake host's context and lock checks stay on.

`tests/host/rdcucltl.c`, `test_frame_contract` (new): the fake lower edge with `FakeLe.IsoContract` at full speed: a start 100 frames ahead taken; a start inside the chain still ahead refused, `StartFrame` as given and every packet `RDCUCL_E_BAD_FRAME`; the chain's next frame taken; a start a frame behind with three late packets; every packet late refused; 1,025 behind and 901 ahead refused, one packet 900 ahead taken; four packets from 900 ahead refused for the span and from 897 ahead taken; at `bInterval` 2 one packet a frame ahead refused (late), two packets two frames ahead taken, a start before the chain's next position refused and at it taken; at high speed four packets in one frame taken, a start in the frame the chain ends inside refused and the next frame taken, four packets from 900 ahead refused (the last in microframe 3) and one taken, and at `bInterval` 12 two packets from 700 ahead refused and from 644 ahead taken.

Altered copies: 13 new in `scripts/test-ctadapt.ps1` (12 of `rdcuclad.c`: the refused start answered by the submit, never completed outside a drain, the deferred entry taking refusals made by its own completions, left by a drain, a late packet answered as a refused start, a failed transfer's packets left, `StartFrame` not given back, a core's own count given back, the core's `MaxPackets` not checked, the frame read inside a reset's gate, the controller given not read, the open pipe's frame not read; 1 of `rdcuclch.c`: the tick leaving the refused starts), 54 in all; 7 new in `scripts/test-contract.ps1` of `rdcuclfl.c` (the span, the span's last microframe, the start inside the chain, the chain's next position inside a frame, every packet late, the lead, the interval), 204 in all.

## Readings

At `f9eefec` (the sources the same at the commit that adds these readings), on the build host, rdc-usb-core at `85fbb29`, the kits linked into the worktree's `tools` folder, each script run from the lane's own empty working folder.

GCC 15.2.0 (Ubuntu, WSL), 32-bit (`-m32 -std=c89 -pedantic -Wall -Wextra -Werror -DRDCU_ON_CONTRACT`):

```
rdcuclcd: all 372 checks passed
rdcuclgd: all 171 checks passed
rdcucltl: 372 checks, 0 failures        (-Wno-missing-field-initializers: the file's own two caps tables, not of this change)
```

`rdcuclcd` with `-fsanitize=address,undefined`: all 372 checks passed, no sanitizer report, with the leak report off; with it on (read at an earlier commit of this branch), the one leak reported is the core's pipe kept by `TestDrains`'s held transfer (140 bytes from `UsbDlPipeOpen`), as `adapter-over-contract.md` records it. The altered copies of `scripts/test-ctadapt.ps1`, each built in place of its file with the same GCC flags and run: 54 of 54 caught (the deferred entry's five again at `f9eefec`, the rest at `26e0e6e`, whose sources differ only in that entry); the 7 new copies of `rdcuclfl.c` and section 20's five with `rdcucltl.c`: 12 of 12 caught. These GCC readings were read from the runs' output, not kept as files.

MSVC 6.0 and Open Watcom 2 (`-Rebuild`, each run bounded at 120 s):

```
scripts/test-ctadapt.ps1:  msvc6 rdcuclcd: exit 0, 0 build warnings (all 372 checks passed); msvc6 mutants: 54 of 54 caught
                           ow rdcuclcd: exit 0, 0 build warnings (all 372 checks passed);    ow mutants: 54 of 54 caught
scripts/test-ctglue.ps1:   msvc6 and ow rdcuclgd: exit 0, 0 build warnings (all 171 checks passed); mutants: 31 of 31 caught under each
scripts/test-contract.ps1: rdcuclth 953, rdcuclnt 1647, rdcucltl 372, rdcuclct 1497 checks, 0 failures, exit 0, 0 build warnings, under each;
                           mutants: 204 of 204 caught under each; headers: 15 of 15 compiled, 5 of 5 planted clashes caught
scripts/test-aues.ps1:     rdcuautp 207 checks, rdcuclsft 4 checks, 0 failures, exit 0, 0 build warnings, under each; mutants: 33 of 33 caught under each
```

The new copies of both scripts were caught by failed checks under every compiler. Under MSVC 6.0 `kept-twice`, `select-kill` and `dead-close-core` were caught by a fault and `ch-owed-now` by the bound; under Open Watcom 2 those four by the bound, as before this change. A copy that drops the fake's 900-ahead window was tried and left out: the span and the lateness refuse every start it would let through.

## What was found and fixed while it was written

- `scripts/test-ctglue.ps1` and `test-ctadapt.ps1` need rdc-usb-core's `usbiso.c` and `rdcuiso.c` from its record 0063's step 2, which `rdcudev.c` calls; they now refuse a checkout without it, named.
- The deferred entry first completed every refused start on the list until it was empty, so a completion that submits a refused start could keep the tick from ending; it now completes those refused before the call began, each taken off the list only as it is completed, so that a drain still finds the rest.
- The fake's contract rows first placed packets a frame apart whatever the interval, took no span, and compared the chain by frames alone; they now place each packet at its interval in microframes, refuse a last packet after microframe 0 of the bus frame + 900, and keep the chain's next position with its microframe.
- The model core of `rdcuclcd.c` first decided by the test's own flag whether to place by frame, which the case clears after its set-up; it now asks its own table (`FrameRead`).

