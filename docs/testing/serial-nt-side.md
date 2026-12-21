# The serial front end and its upper side on Windows NT 3.1 to 4.0, on the build host

What was run for design record 0038, step 1 (its section 9; roadmap task 9.2), on the build host: no guest, no machine, no emulator, no device. Not read yet in a guest. Sources: this branch at `f4fc772`, at the working files' bytes (CRLF):

| File | SHA-256 |
|---|---|
| `src/class/serial/rdcusrwd.c` | `47dd92b334f92d713836b5f85a77e1c0213c3a0363b8c4224014a38cf7ded022` |
| `src/class/serial/rdcusrwd.h` | `f6f3823eb242af17c39ceda652e729919c3133ccf6f7cbcf8391fea95c7aed52` |
| `src/class/serial/rdcusrnt.c` | `1b09326137476b50558fd0a7e2835a64d94ebad7b239f75cedabf6d026073c03` |
| `src/class/serial/rdcusrnp.c` | `325b0ed6ec6c5d091c40dda9261ade49897a8434299fe7c050a6a5b59ea1baf0` |
| `src/class/serial/rdcusrnp.h` | `1bf63653c9d8a6a4d7097094e0375ff3fdeb36da1e17ce06b67891e4719a5013` |
| `src/class/serial/rdcusrml.c` | `f8a64da836eb2c5e5b585aa7f08181bf8215e9e470ba4308a842d59470f6222e` |
| `tests/host/rdcusrtn.c` | `c210b7e1f775334f4e03c24005a22762eb3efb800ad31706c922e3ad783d1e2f` |
| `tests/host/rdcusrwt.c` | `876562351d7b325f30f87cd47832d5f0d86744ecd71f7d2b55c7109489c2a2a0` |
| `tests/host/srntk/ntddk.h` | `3fa5effc4b0aa96b99825d621217fdac299bc04b86d8cc6512f83e4849dee709` |
| `tests/host/srntk/ntddser.h` | `df118fdf8b438a4f821e019bf79626722e066e983dba773bc2ade593ddfc78dd` |
| `tests/host/srntk/wdm.h` | `1c61e0564c79d6b84bb05aa46df6c8be836477776dcbf58b71635a96e76c2a95` |
| `scripts/test-srnt.ps1` | `fd5c66744d59c70f304af2ab4f420f547e46e45f3ae26742ec44400536cc9bba` |
| `scripts/build-srfe.ps1` | `b40472fa5e29cc7fd8f31c5d46ac2deb16899ba4fa604e3e64f6f00b3fadbb2e` |
| `scripts/imports/rdcuser.imports` | `a247360119186ce30f9c4dd11144ebe978848092ca3f9529c2879e81f1414735` |
| `scripts/imports/rdcuser.amd64.imports` | `eda83c47301cd1ed1e50d04daa6e1ad5407d798c8af2fccebd51ade48d8922e8` |
| `scripts/imports/winwdm-surface.exports` | `51f80f86312d322ccd3e7866d0f8ffd86408a9fcc2e79092de97fe49b3610409` |

One run of each script, every leg built at the run, with the repository's kits (MSVC 6.0, Open Watcom 2, the Windows 2000 DDK, the Windows 98 DDK's import libraries, WDK 7.1) and rdc-usb-core at `ef1986f` for `rdcutypes.h` (not the pin `scripts/core.commit` names, `ff006f8`; only `rdcutypes.h` is read from it):

| Run | Result |
|---|---|
| `scripts/test-srnt.ps1`, `rdcusrtn`, MSVC 6.0 x86, C `/W4 /WX /Za /Od` | 132 checks, 0 failures |
| the same, C `/Za /O2` | 132 checks, 0 failures |
| the same, Open Watcom 2 `wcl386 -w3 -we -ox` | 132 checks, 0 failures |
| `scripts/test-srnt.ps1`, `rdcusrwt`, MSVC 6.0 `/Od`, `/O2`, and Open Watcom 2 | 2149 checks, 0 failures, each |
| altered copies of `rdcusrnp.c`, `rdcusrnt.c` and `rdcusrwd.c` (39), each built with MSVC 6.0 `/Za /Od` | 39 of 39 caught |
| `scripts/build-srfe.ps1`, x86 (MSVC 6.0, the Windows 2000 DDK) | `rdcuser.sys` 52,704 bytes, SHA-256 `7045b6c5d4f840508a0b05d23f7effe5daf72505a90bdbeb27486196862f6ed1`; its imports within `scripts/imports/rdcuser.imports` (49 rows) and both Windows 98 lists, each declared by the Windows 98 DDK's import libraries, and each row in `winwdm-surface.exports` or the one name the script adds (`ZwWaitForSingleObject`) |
| the same, amd64 (WDK 7.1) | `rdcuser.sys` 51,200 bytes, SHA-256 `7d8c1bd2dc3280d70d23774aa9ac99f497250b685f8459ba0f96744453249539`; its imports within `rdcuser.amd64.imports` (34 rows) |

The image's bytes differ from one build to the next (the link's time stamp): two builds of the sources at `93ec579` gave x86 `1d15558827e3937ca3bf14eb8f6a1a67430ead06dfd9bf4592415bcd0b8aebf8` and `0122511d937583c6cf53f65fb8012737a89e4f50e4d84c593b1603806b4f31d4`, both 52,096 bytes.

What the checks of `rdcusrtn.c` read: each read case of record 0038, section 5.3, and the write's total; the totals held at their bound rather than wrapped; the read's done rule at each boundary and across the clock's wrap; the time to the next deadline; each `SET` into the settings form, its mask, its refusals (word length, parity, stop bits, `XonChar` equal to `XoffChar`, the invalid handflow bits, both DTR bits, a negative limit) with the settings left as they were; each handflow mode's bits, a line's mode 0 setting its disable bit; the lines read and set; the errors and hold reasons in NT's values; the properties from an FTDI-like and a CDC-like port's limits; the ledger's credit; the CTS hold for each capability.

What the checks of `rdcusrwt.c` read, by group: the side chosen for each platform answer and the image pinned under NT; the function device's start, the core bound with no match rows at the first interface of the set, the lowest COM number read from the driver key, the port devices, links and `SERIALCOMM` values made, a COM name in use passed over; an open after two busy answers, a second open refused, the default settings given, the modem status before any `SERIAL_STATE`; the rate, line, handflow and characters set, refused by the side or by the core, and read back; DTR, RTS, the modem control and break, each one operation in call order, a full queue waited out and one past a second answered busy; reads ended full, by their total, at once and at the first byte, a read of 0, the ring full with the rest left to the core, a purge of the ring; writes completed only when the device has their bytes, an immediate character ahead of a write, a short `TxDone`, a write in pieces, a write timed out with its pull in flight, the next write held until that pull's `TxDone`; `EV_TXEMPTY` and `EV_RXCHAR` answered; the CTS hold and its release; a cancel of a waiting read, a cancel landing before an ender's look, a request cancelled before it was queued, a second wait on a mask refused and the first cancelled; the properties, the requests taken with no effect, an unknown code; a surprise removal with requests waiting (ended at `Gone`), requests that change the port refused after it and one that reads it answered, a close during the detach held until `Left`, the names taken away before `Gone` (none standing when the core gives it) and gone after, the device reused at the next start with no device made, the removal. Throughout, the test's kernel and core count as a failure an entry of the core called with a spin lock held or during the detach but from a callback, a request completed twice or with its cancel routine set, and a wait nothing can end.

The altered copies each change one rule: a total that wraps, the first-byte case for any constant, the interval from the start, the at-once case waiting; a line's mode 0 not setting its disable bit (DTR, RTS), both DTR bits taken, `XonChar` equal to `XoffChar` taken; the credit not taking the prefix first; the CTS hold on a chip of one mode for both, before the first report, and never set; an error's value; the rates' lower bound; an ender taking a request the cancel routine has, a request cancelled before it was queued left waiting; a write completed at its pull; a purge not asked; a read not asking for more; a refused setting kept; a full queue not waited out; a line change worked out from the caller's lines; requests that change the port taken after `Gone`; a close not held during the detach; `Leaving` admitting entries; `Gone` ending nothing; the names kept; the names left to `Left`; a second open taken; a busy open not waited out; the free list not used; the timer not set; `EV_TXEMPTY` lost; the modem status of no `SERIAL_STATE` as all lines off; the match rows kept; the NT side under VMM; the image not pinned; the stored lowest COM number ignored; no `Leaving`.

Earlier runs: builds with gcc under WSL while writing (`-m32`, C89, `-Wall -Wextra -Werror`, then with AddressSanitizer and UndefinedBehaviorSanitizer), and the altered copies there, not kept as readings. The first WDM build stopped at `RemoveHeadList` used inside an expression (it is a statement in the Windows 2000 DDK's `wdm.h`, 712-714), and the first MSVC 6.0 `/O2` leg at an unreachable branch (C4702); both fixed, and the test's kernel now has `RemoveHeadList` as a statement too.

The order of the names at a removal: the class guest rig's `ser-ftdi` reading on NT 4.0 (on the rig's own branch, single, with an x86 `rdcuser.sys` built before this change, SHA-256 `74b4e7e8ae12b0a528b45771c55d5ee7313fa2b5a9e1ed18bf5fd748b70f5423`, its source commit not recorded beside it) unplugged the adapter with a read pending and found `COM3` still naming `\Device\RdcuSerial0` after the read had ended, the `SERIALCOMM` value gone after the close. The side took the names at `Left`, after the core's `Gone` (record 0038, section 9, "Found by a guest reading"); they are now taken at `Leaving`. The check of the names standing when the fake core gives `Gone` (`rdcusrwt.c`, `g_namesAtGone`) fails on `aff7f10`'s `rdcusrnt.c` with this branch's test (one failure, under gcc in WSL while writing, not kept as a reading) and passes on `f4fc772`; the altered copy `names-at-left` is caught by it. Not read yet in a guest with the change: a rerun of the same reading is a job of the shared guest queue.

**Not read:** any system; two threads at once (a callback on another processor beside a request; the cancel routine and an ender truly at once; a removal landing between the core's open and its record; a DPC of an old port running late after the device was reused, or of an old session after a close and an open; two line changes at once): the test runs one thread, so these rest on the code as written (record 0038, sections 4 and 5.4); the real serial core and WDM host under the side (their own suites, `docs/testing/serial-engine.md` and the URB adapter's); NT 3.1 to 4.0's programs and `serial.sys`'s own behaviour; `WDMHOST.SYS` loading the image. Each is a job of the shared guest queue (NT 4.0 and NT 3.51 with QEMU's FTDI adapter, NT 4.0 with a PL2303 by `chipemu.py`; record 0038, section 7), none read yet in a guest. The text check was not run on this branch.

The upper-side corrections in record 0038 were read on the build host.
Before the changes, the handflow limit checks failed in `rdcusrtn` and the
new request checks failed in `rdcusrwt`. After the changes, `rdcusrtn`
passed 134 checks and `rdcusrwt` passed 2639 checks on each of three builds.
The test exercised the receive threshold and rejected mask, synthetic modem
levels, transmit hold and release, error counts and their clearing, and refusal
of manual line changes under handflow. The unsupported IOCTL responses
were checked at the request entry.

## Parity waits and receive statistics

The host waits combine EV_ERR with EV_PERR, then wait for EV_PERR
alone. Framing, overrun and parity satisfy EV_ERR. Parity leaves the
printer-error-only wait pending. A receive above the 80 percent mark
does not signal a second RX80FULL until the ring crosses it again.
The receive statistics count the two payload bytes both before and
after the read consumes them.

## XOFF count and status insertion

The host sends an earlier write before the XOFF byte, queues a second
counter and checks a counter behind a pending immediate character. It
checks countdown after transmit completion, finite timeouts including
the maximum value, a zero timeout, interruption by a later write,
cancellation, transmit abort and removal. It cancels a separate write
while the XOFF transfer is in flight and checks that the byte is sent.
The receive count skips consumed XON and XOFF bytes and includes
inserted status and quoted escape bytes. Cleanup closes admission to
reads, writes, waits and counters until the next open.

The receive vectors check modem changes, line errors and a quoted escape
byte. FTDI status follows the packet boundary, and parity and framing
carry their affected data bytes. A BREAK quotes a final NUL. The host
also checks synthetic overruns and rejects SET_CHARS when either flow
character equals the escape byte. CDC status comes from separate
notifications and takes effect in the stream as of arrival. The core host
test carries two FTDI packets in one transfer, holds delivery partway
through the first packet, then checks its compacted length and the
position of the second packet's status and a standalone status packet.

The NT host suite passed 134 helper, 2,225 VCOMM and 3,832 driver
checks in each of its three configurations. Its altered-copy run
caught all 91 copies, including the break on a nonzero packet tail,
the counter left pending on transmit abort and flow characters
equal to the escape byte. The serial core host suite passed 2,805
engine checks in each of its three configurations. The copy that
keeps the unfiltered FTDI packet length failed three checks.

## Native NT multi-channel PnP

The host cases exercise a child STOP with a queued read and a status
callback during close. The number lock is free at request completion
and core close. START restores the COM link before the old file closes.
The old file cannot read, and its close leaves the link present. A
native NT parent QUERY_STOP is vetoed while child ports are started,
with and without open files. CANCEL_STOP leaves the live links and
sessions active. After all children have stopped, the parent accepts
QUERY_STOP and its STOP/START pair reports the same four PDOs with
their links still withdrawn. The cases check that both accepted child
PnP queries block creates, that cancelling one leaves the other in
force, and that a sibling can open.

A failed first USB serial string read is followed by a retry before
any child is published. A stalling serial request and an empty serial
descriptor each exhaust the retry. In both cases the native NT parent
starts, reports the same instance ID as a serial-less adapter at that
location, and the serial child starts. Two simultaneous four-channel units receive distinct instances, hardware
keys and COM numbers. An overlapping same-socket replug receives new
keys while the old PDOs still answer their instance queries. Their old
files cannot access the replacement sessions. A later same-socket
replug recovers its saved keys and numbers. Moving a serial-less unit
changes its keys.

The front-end host run passed 19130 front-end, 134 NT helper and 2632
VCOMM checks in each of its three builds. It caught all 186 altered
copies. The copy that discards the location identity reproduces the
failed parent START. The copy that bypasses the veto fails the parent
query-stop check.

The busy CREATE vector stops and restarts the child during the retry
wait. The old CREATE fails and a fresh one opens the restored child.
The PDO allocation vector fails the only child of a one-port binding
and the second child of a four-port binding. In both cases START
returns the allocation status, the binding stops and BusRelations
returns no serial children. A new START returns the full set.
A BusRelations query between preparations sees no serial children on
first START or when restart reclaims a PDO before allocating another.
On both paths an altered copy that publishes the prepared PDO early
exposes a partial set to the query.

The COM link vector gives a sibling the first child's saved number
and checks that each link belongs to its intended FDO. Other cases
inject a one-shot link allocation failure for a free saved number and
attempt CREATE through the provisional link during a failing PortName
write. The allocation failure preserves the saved number for the next
START. The write failure leaves no link or open session. The altered
copies try a different number after the allocation failure or admit
CREATE before the write completes.

The front-end host builds passed 17865 driver checks in each of
three configurations. All 180 altered copies failed their checks
across the full run and the focused VCOMM notification rerun.

The admission, COM retry and partial-publication cases passed in all
three front-end builds, with 18219 driver checks in each. The full suite
caught all 184 altered copies.
