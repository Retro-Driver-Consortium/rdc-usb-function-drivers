# The serial upper side on Windows 95, 98 and ME, on the build host

What was run for design record 0038, step 2 (its section 10; roadmap task 9.2), on the build host: no guest, no machine, no emulator, no device. Not read yet in a guest. Sources: this branch at `fae45c1`, at the working files' bytes (CRLF):

| File | SHA-256 |
|---|---|
| `src/class/serial/rdcusrvx.c` | `a3ca37bb9db422c8aa68ef5866b351f625f013b7aeca18a2f366eff0febd31b5` |
| `src/class/serial/rdcusrvh.h` | `ce36955192e0b1573cd1473e8d153f481ac96300b2a6ca06cbbf315f44abf40f` |
| `src/class/serial/rdcusrvp.c` | `053c95806492cac9fd318af3b63ba24edfaae23de17c1e8532624cd7001ef244` |
| `src/class/serial/rdcusrvp.h` | `e20f2d44168596b58c7d46c3a6398c8af0c22b19a9ec45358746ef8a52f05e57` |
| `src/class/serial/rdcusrvw.c` | `196af022bc83b064d50625abb5408b5300e17a0d948429263884501476bc655b` |
| `src/class/serial/rdcusrwd.c` | `be4c07f89029e3e05f5bcf535bf5623cc635aa302c44d01b2c7530148f1685f2` |
| `src/class/serial/rdcusrwd.h` | `2c75e08ada3b7b82b8d418575adb18b98a78276207a217287928174f6956e480` |
| `tests/host/rdcusrvt.c` | `122b65888bbc8740ad8ed8f2f2185d5f2b82ae3d2bb29648a129d1eb1be57d7d` |
| `tests/host/rdcusrwt.c` | `423eba0e5263ff73c81c17c8d51a6a6112114c3c145c2ed96060be1584390070` |
| `tests/host/srntk/ntddk.h` | `14a21dd3cedfb76f5db51e62c20a8c9aaa6f13c62b3888bdff14c0b829557e86` |
| `scripts/test-srnt.ps1` | `185c03492bb1e74ab58621fdb17b80f1939057c8bd64e3cdc033c3c4bbc4a536` |
| `scripts/build-srfe.ps1` | `d7de6ea683dfe2295a4dee19ad53853816c73c65ce28d9ee613bdbe0345da77c` |
| `scripts/imports/rdcuser.imports` | `a247360119186ce30f9c4dd11144ebe978848092ca3f9529c2879e81f1414735` |
| `scripts/imports/rdcuser.amd64.imports` | `eda83c47301cd1ed1e50d04daa6e1ad5407d798c8af2fccebd51ade48d8922e8` |
| `scripts/arrival-serial/serial-engine-map.json` | `0472e2f4e160294f43b696fbe51e8d9dc2e6f9bbfc3adc2e9958ef126f8a705a` |
| `scripts/arrival-serial/serial_arrival.py` | `a9347052ae4e1cbab49e20ebda2433c296af01ffb92035d91ac8b1a3d2732b9c` |

One run of each script, every leg built at the run, with the repository's kits (MSVC 6.0, Open Watcom 2, the Windows 2000 DDK, the Windows 98 DDK's headers and import libraries, WDK 7.1) and rdc-usb-core at `ef1986f` for `rdcutypes.h` (not the pin `scripts/core.commit` names, `ff006f8`; only `rdcutypes.h` is read from it):

| Run | Result |
|---|---|
| `scripts/test-srnt.ps1`, `rdcusrvt`, MSVC 6.0 x86, C `/W4 /WX /Za /Od` | 2036 checks, 0 failures |
| the same, C `/Za /O2` | 2036 checks, 0 failures |
| the same, Open Watcom 2 `wcl386 -w3 -we -ox` | 2036 checks, 0 failures |
| `scripts/test-srnt.ps1`, `rdcusrwt`, MSVC 6.0 `/Od`, `/O2`, and Open Watcom 2 | 2267 checks, 0 failures, each |
| `scripts/test-srnt.ps1`, `rdcusrtn` (the NT side's part, unchanged), the same three legs | 132 checks, 0 failures, each |
| altered copies of `rdcusrnp.c`, `rdcusrnt.c`, `rdcusrwd.c`, `rdcusrvp.c` and `rdcusrvw.c` (71: the NT side's 38 and 33 new), each built with MSVC 6.0 `/W4 /WX /Za /Od` | 71 of 71 caught |
| `scripts/build-srfe.ps1`, x86 (MSVC 6.0, the Windows 2000 DDK; `rdcusrvx.c` with the Windows 98 DDK's `basedef.h`, `vmm.h` and `vcomm.h`, its 161 compile-time checks) | `rdcuser.sys` 62,912 bytes, SHA-256 `91fb368cde82d7fd36411f98d8d1a2447d7d953f524ba2e5ffb4454673d706d7`; its imports within `scripts/imports/rdcuser.imports` and both Windows 98 floors |
| the same, amd64 (WDK 7.1; no VCOMM side) | `rdcuser.sys` 51,200 bytes, SHA-256 `dc2c1c66b4cbd509d135f03ff59fdcad00e144f1c848312e15fa7b6328f7cac9`; its imports within `rdcuser.amd64.imports` |
| `python scripts/arrival-serial/serial_arrival.py check` (`--source-repo` usb-wdm-free at `8f8ad83`, `--core` at `fbc9177`) | correspondence map: 3 files, 161 functions; serial arrival: 0 failures |
| `python scripts/arrival-serial/serial_arrival.py self-test` | 0 failures |

The image's bytes differ from one build to the next (the link's time stamp): two builds of `0920a2b`'s sources and of `c4850b1`'s (the same `.c` files, which differ from these in `rdcusrvp.c`) gave x86 62,592 bytes, SHA-256 `0a13d92438dec200d8360950a9dc2d72fcb2448b61e747487ae076ab417942cd` and `a5e9b2997a79868469127a4fe6abb5b346fb2988fc55d40c57538aa0029da28e`.

What the checks of `rdcusrvt.c` read, over a VMM, VCOMM and serial core of the test's own (events and time-outs run when the test runs them, the interrupt lock a count, each core entry checking that the lock is not held and that the port is not leaving): `RdcuSrVxDecide` for each platform answer and value; the registration, the reference data kept only from the `DC_Initialize` call with devnode 0 made inside it, a `DriverControl` outside it or for a devnode adding nothing; names given, served again by a later device and new; an open of a name the side did not add or by number refused; the open's wait while the last close runs, a close that never ends failing the open after two seconds, the whole default settings with DTR and RTS on, a second open refused; settings checked at the call on a copy, refused outside the port's limits with the copy kept, handed to the core by the event, a Win32 DCB mapped by VCOMM; line, break and flow operations one per call in call order; the side's queue full with a setting and a line state held back and handed over first, a break dropped while something is held back, the core's queue full and the rest handed over after the retry; a line state asked inside the core's call that hands the held-back one over (the fake core calls the side there, as VCOMM may at interrupt time), both reaching the core, the newer last; a line change asked where another one's call turns interrupts back on (the fake's `RdcuVxIrqRestore` calls the side there, as a waiting interrupt would), queued after it; received bytes into VCOMM's queue, a write kicked by the event and pulled by the core, `EV_TXEMPTY` at its end, the immediate character, a peek; the read notification replaced, or turned off, at each of the three points where a receive turns interrupts back on, the test holding that the change ran at each: at most one call, its function and reference data set together, and once it is off only a call with the pair taken before; a small client queue leaving the rest with the core and the read that makes room kicking it; the CTS hold of a chip with RTS/CTS flow and a chip's data held behind operations not yet handed over; a chip's data behind a held-back line state alone, the core full at it, a pull refused during the retried hand-over and the `UCK_TX` kick after it; the properties' rates and bits; the close handing the side's queue over with `UCOP_F_CLOSING`, then the name opening again; `Gone` during the detach, a close held until `Left`, the name kept with no port behind it and an open refused, the device back on the same name with no second add.

What `rdcusrwt.c` adds for this step: the front end's choice of the VCOMM side under VMM and the device `\Device\RdcuSerialVcomm` that keeps the image; `RdcUsbSerialVcomm` absent, 0 and 2 (the device started, no registration and no name added) and 1 (registered once, two names, a VCOMM open and close reaching the core, the names kept across a removal); a second copy of the image under VMM failing its `DriverEntry`.

The 33 new altered copies each change one rule: `Leaving` admitting entries; the global event's work done without the admission; a name added a second time; an operation queued ahead of what is held back; the close's operations handed over without `UCOP_F_CLOSING`; the open not waiting for the last close; a chip's data not held behind operations; the CTS hold never set; `Gone` not marking the session; the switch taken for any value; the side chosen when the platform answer is unsure; the reference data taken outside the registration; settings not checked against the port's limits; a full core not tried again; the close not calling the core; a close not held while the port leaves; a name reused while a session holds it; `EV_TXEMPTY` with an OUT in flight; an event raised outside the client's mask; the read that makes room not kicking the core; an open taken while a session is open; an open taken with the admission shut; the default settings not sent at open; a line state or a setting held back and lost; a newer line state cleared with the one handed over; a line change queued after the lock is let go; no kick after an event that handed over only what was held back; the VCOMM side not chosen under VMM; the side serving with the switch off; the switch not read; the device that keeps the image not made; the side not pinned.

Earlier runs: builds with gcc under WSL while writing (`-m32`, C89) and the altered copies there, not kept as readings. The first run of the altered copies with MSVC 6.0, at `c4850b1`, built 63 of 68 and caught each of them; 5 of the new ones (the global event without the admission, a close not held while the port leaves, the switch taken for any value, `EV_TXEMPTY` with an OUT in flight, a full core not tried again) failed to build under `/W4 /WX` (a constant condition, an unused parameter, an unused function), so tested nothing. Each was rewritten to make the same change without the warning; at `0920a2b` all 68 were caught, at `0e97d51` 69 of 69 with `rdcusrvt` at 1947 checks. The checks of a line state asked during the hand-over, of a line change at a point where interrupts come back on, of the kick after a held-back state and of a notification changed at interrupt time, with the altered copies `newer-ctl-cleared`, `line-queued-apart` and `owed-no-kick`, came with the fixes they hold. No altered copy reverts the locking of the notifications and of the fields VCOMM sets (the event mask, the event variable, the modem status shadow, the receive time's address), and the test's one thread cannot show those races; they rest on the code as written. The first MSVC 6.0 build of that change, at a commit since replaced, stopped at C4701 (`line` in `PortSetCommState`, possibly unset); fixed by its earlier form of returns, before the run above.

**Not read:** any system; VCOMM's own calls into the side, its DCB mappings and its notifications; `NTKERN` loading the image under VMM and a second copy of it; the waits of `PortOpen`, `PortClose` and `Leaving` on 98 or 95 (record 0038, section 10.5); the callbacks at the core's deferred level in this image; Windows 95 under `WINWDM.386` (section 6, V1 to V3); the real serial core and WDM host under the side (their own suites); a port's number against the system's other ports (section 10.3). The test runs one thread: an interrupt-time port function between two steps of the event rests on the code as written (the lock, section 10.5). Each reading is a job of the shared guest queue (Windows 95 OSR2, job S4, and Windows 98 SE; record 0038, section 10.8), none read yet in a guest. The text check was not run on this branch.

The read waiting at the removal (record 0038, section 10.9; question 1250), run on the build host with the change: `scripts/test-srnt.ps1`, `rdcusrvt` 2093 checks, 0 failures, on each of MSVC 6.0 `/Od`, `/O2` and Open Watcom 2; `rdcusrwt` 2272 and `rdcusrtn` 132 checks, 0 failures, each; altered copies 78 of 78 caught, among them the five new ones: `gone-read-not-woken` (no read notification at `Gone`), `gone-note-when-not-empty` (the notification only with bytes in the queue), `gone-read-succeeds` (`PortRead` succeeding with nothing read once gone), `gone-after-comm-error` (the comm error's success ahead of the failure) and `gone-read-drops-left` (`PortRead` failing while bytes are left). The new checks: a read callback with trigger 3 and two bytes received give no notification; the core's `Gone` calls it once; two reads give the two bytes and a third fails with `IE_HARDWARE` and nothing read; and with the queue empty and a comm error standing, `Gone` calls a read callback of trigger 1 once with interrupts on, and a read made from inside it fails with `IE_HARDWARE` and nothing read. The first run of `gone-read-succeeds`, written as a constant condition, did not build under `/W4 /WX` (C4127) and was rewritten; the first placement of the new checks ran the global event before the port left and so hid the altered copy `event-no-gate`; the checks were moved ahead of the pending write. Read in a guest (emulator readings, each single; record 0038, section 10.9): the class guest rig's serial session on Windows 98 SE and on ME, each with UHCI and the image built with the change (`rdcuser.sys` x86, SHA-256 `1e19ee36f2ad90dea628b2f93f52420fdf0674b55fc0058375a63ccc5a6ed69f`, built from commit `9059c412`): the read waiting at the removal ended (`SR GONE-READ ok=1 error=0 got=0`, 4249 ms and 4642 ms from its start), and every other check passed; the rig's `gone-read` check, which then asked for an error, failed on that line alone. On Windows 95 OSR2 with UHCI under `WINWDM.386` (single): `SR GONE-READ ok=1 error=0 got=0 ms=2911`, then `SR GONE-LINK COM3 present` and no `SR GONE-CLOSE`; the port 0xE9 log ended at the adapter devnode's `REMOVE_DEVICE 00000000`, nothing after the adapter was given back, the taskbar's clock standing still for half an hour. A hang in the close is suspected, its cause and its relation to this change not established; the later checks gave no result.

The close while the port leaves (record 0038, section 10.10; question 1251), run on the build host with the deferred close: `scripts/test-srnt.ps1`, `rdcusrvt` 2167 checks, `rdcusrwt` 2272 checks and `rdcusrtn` 132 checks, 0 failures each, on each of MSVC 6.0 `/Od`, `/O2` and Open Watcom 2; altered copies 80 of 80 caught. The old close-held check is replaced by success before `Left`, no sleep-hook call and no core close; `Left` then closes exactly once with `RDCUSR_RUN_NONE` and frees the port block and its queues. The checks also close before `Gone` with an event and time-out pending, hold the name against another open until cleanup, invoke all core callbacks after close with no notification or change to VCOMM's port data, and finish with allocations equal to frees. The fake stops at its first failed assertion so an altered copy does not keep using a failed session; the forbidden sleep hook also bounds an altered wait. The altered copies `vx-close-waits-again`, `left-skips-core` and `left-skips-free` are caught. The front-end suite's held close is on its NT side and stays unchanged. `scripts/build-srfe.ps1` built the images and passed their import checks, the x86 image against both Windows 98 floors; `rdcuser.sys` x86 is 71136 bytes, SHA-256 `d0d8a60140952550b4b72d758677526672a75ce9c9406197cf4af7970a9e6686`. The text and list checks passed. The diagnostic image's single emulator reading on 95 OSR2 with UHCI establishes the wait cycle described in section 10.10; the corrected image has not been read in a guest.

The upper-side corrections in record 0038 were read on the build host.
Before the changes, `rdcusrvt` stopped at the first new receive flow limit
check. After the changes, it passed 2190 checks on each of three builds.
The run checked both rate flags, RESETDEV, GETMAXCOM, modem shadow
detachment, both receive flow limits, and a pending write at unplug. At
Gone the transmit queue emptied, the error bit was set, and the write
callback ran while the existing buffered reads could still drain.

## Removal at the transmit queue lock

The build-host test injected Gone as PortWrite and PortTransmitChar
entered the queue lock. Before correction, each entry reported success
in its baseline run. With the correction, both returned IE_HARDWARE,
PortWrite reported zero bytes written, and the transmit queue remained
empty. `scripts/test-srnt.ps1 -NoMutants` passed 2,225 VCOMM checks on
each of MSVC 6.0 /Od, MSVC 6.0 /O2 and Open Watcom 2.

## Task 9.5 step 1

On the build host, the old parser rejected COM03 and the old VCOMM
side added ports at arrival before a per-devnode initialisation. Both
new assertions failed before the implementation changed. The chooser
input and entry format tests also failed to compile against the old
interfaces.

- `scripts/test-serial.ps1 -NoMutants` passed on MSVC 6.0, Open Watcom 2
  and WDK 7.1 amd64. The chooser suite passed 200732 checks per build.
  It covered a kept number below the minimum, a foreign claim, a modem's
  COM name, an LPT name, stale own values, successive arrivals and COM255.
  The additional MSVC 6.0 altered-copy run caught all four new chooser
  copies. The existing run-beside-run copy hung and was stopped
  manually. The script counted that termination as caught.
- `scripts/test-srnt.ps1 -NoMutants` and `scripts/test-srnt.ps1` passed on
  MSVC 6.0 /Od and /O2 and Open Watcom 2. Each build passed 2271 VCOMM,
  2854 WDM front-end and 134 NT pure-side checks. All 97 altered copies
  were caught. The fake VCOMM checked both argument orders, devnode zero,
  per-call reference data, stable name pointers, renaming and adds with
  interrupts enabled. The front-end fake checked the SERIALCOMM and Enum
  scans and the entry handed to the VMM side at Begin. The pure reader
  checked the record size, format, range and boot tag.
- `python -B scripts/arrival-serial/serial_arrival.py check`,
  `scripts/check-lists.ps1`, `scripts/check-text.ps1`,
  `scripts/check-provenance.ps1`, `python -B scripts/check-suites.py` and
  `python -B scripts/check-serinf.py` passed.
- `scripts/build-srfe.ps1` built x86 with the 98 DDK VxD headers and
  amd64. Both import lists passed, including both Windows 98 floors on
  x86. The x86 image was 84480 bytes, SHA-256
  `037a1c54bd75d7733facfe005bdd44fb232ed55181c65fa580e57355a8cc5489`.

V4 reads BootTag (DWORD) and DriverControl (BINARY) from
`HKEY_LOCAL_MACHINE\Software\Retro Driver Consortium\RdcUsbSerial` in
ring 3, and observes publication before stub registration. The revised
path awaits a guest reading. On Windows 98 SE the earlier HKEY_DYN_DATA
path could not read either value in ring 0 or ring 3 (status 1011).

The step 1 tests supplied the kept number and own registry values to
the pure chooser.

## Task 9.5 step 2a

The build-host WDM test first failed on all three compiler legs because
the VCOMM start had created no child before BusRelations. After the
change, the test kernel saw the children reported with references and
verified that the parent's lower stack handled no child request. It
checked the device and hardware IDs, the absence of a compatible ID,
the instance IDs, the capabilities, the friendly text and successful
power completion.

The fake Enum and SERIALCOMM registry held the assignments across
removal. The test kept a COM number below the current minimum on a
replug at the same location, distinguished two identical serial-less
adapters at separate locations and kept the serial-numbered adapter's
assignment at a different location. It also exercised a parent with
no location property and a split adapter with the same serial string
on two functions. The child key had PortName and FriendlyName before
its START request. The test model verified the instance-named mapping,
stale value cleanup and preservation of a foreign value.

The open session vetoed QUERY_REMOVE. The model exercised a normal
close before Leaving and a surprise removal with a session open. In
the latter case child removal completed, the map entry disappeared
and PortClose returned before Leaving. The core ran its one close
after Detach. The installation file owns the loader, driver, property
page, contention and DCB entries. The image supplies the dynamic names.

The unaltered upper-side suite passed 4,923 WDM front-end checks,
2,289 VCOMM checks and 134 NT pure-side checks on each of MSVC 6.0
/Od, MSVC 6.0 /O2 and Open Watcom. All 115 altered copies were caught,
including the ten PDO recipes. The unaltered serial core suite passed
on MSVC 6.0, Open Watcom and WDK amd64. The MSVC 6.0 altered serial
run caught 124 of 124 in the core and four of four in the upper side.
The serial arrival, roadmap lists, text, provenance, suite inventory
and INF checks passed.

The x86 and amd64 images linked. The checked-in x86 import list still
needs IoGetDeviceProperty, IoInvalidateDeviceRelations,
ObfReferenceObject and ZwSetValueKey. A scratch list with those entries
passed the checks against both Windows 98 export lists. The amd64
import check passed. The PDO and registry behavior has host evidence.
The 9x loader behavior, including the stability and controller scope
of the parent's location, remains to be read in a guest.

## The VCOMM port driver stub (task 9.5, step 2b)

The red run of `scripts/test-srnt.ps1 -NoMutants` could not build
`rdcusrvt` because the stub interface was absent. The green run passed
2,289 checks in that suite on MSVC 6.0 /Od, MSVC 6.0 /O2 and Open Watcom.
The stub vectors covered missing and malformed entries, short reads,
address bounds and a mismatched tag. The stub-only altered-copy run
caught 3 of 3 for the hand-over used in that build.
The full upper-side altered-copy run caught 108 of 113. Five fragments
from the parallel port and child changes were absent or repeated, and
the old close-wait altered executable had to be stopped. The serial
core's MSVC 6.0 run caught 124 of 124 and its upper-side leg caught 4 of 4.
The unaltered serial core passed on MSVC 6.0, Open Watcom and WDK amd64.

The Windows 98 DDK linker produced a 5,737-byte dynamic LE image
`rdcusrpd.vxd`, SHA-256
`97493ed891c4d862f8f1133d24d349935ee72be72ecb733fd84d5a51a11f8f55`.
The DDB is export ordinal 1, with no device ID or service table.
The build checked all inline dynalinks against the stub's list and both
Windows 98 lists. The VxD build passed. The same invocation's x86 SYS
import check reported four calls outside the SYS list
(`IoInvalidateDeviceRelations`, `IoGetDeviceProperty`, `ObfReferenceObject`
and `ZwSetValueKey`) from the child front end being developed alongside it.

The floor lists use the retail Windows 98 first edition and Second
Edition Setup CAB sets, starting at BASE4.CAB. For each edition, read the `VMM` module in
`VMM32.VXD` and the standalone `VCOMM.VXD`. Follow the DDB service table
pointer at offset 48 and its count at offset 52. Each listed slot is
within the table and has a fixup to code. The public DDK gives the names
for those VMM and VCOMM ordinals.

| Edition | VMM32.VXD SHA-256 | VCOMM.VXD SHA-256 |
| --- | --- | --- |
| First | c243a63ab3e4b4c2ac20a93a3f80715e1f0cdacc24b392d0707dfd39866f7eec | f0c3ee591bca189d2b5fc84d4ff65675adca215d47cdd5a692b201fa831fc484 |
| Second | c561abaf9510831a309bf587fc9973781277867f817ac4cc8a444450718486ad | 488dc5e0ec77daaa385036911f24ac70449392eeaffb273c12f5b2c33a7e0615 |

The INF check passed. Five altered INFs each failed the check for the
removed child model, destination, loader, driver or DCB entry.
Registration through VCOMM, the DIOC result,
unload refusal and registry hand-over behavior await a guest reading.

## Child enumeration and VCOMM together

The test kernel enumerated the PDOs with COM3 in SERIALCOMM and COM4
under Enum already claimed. It read the name written in each child's
hardware key and passed that name to DC_Initialize in both argument
orders. VCOMM received one stable pointer for repeated adds of the same
name. PortOpen reached the first adapter, the second adapter had its own
number, and the first adapter recovered its number and opened again on
the same USB port.

The altered copies failed on the corresponding checks when the Enum
scan counted the child's own claim as foreign, when DriverControl could
not bind by the published name, when a bound devnode could adopt another
slot's number, and when the entry validator accepted a tag with a subset
of the published tag's bits. The unaltered upper-side suite passed
134 NT, 2302 VCOMM and 5267 front-end checks per compiler leg.

The upper-side run caught all 126 altered copies. The serial-core run
caught all 125 core copies and its four upper-side copies. The x86
and amd64 images and the port-driver VxD built. The x86 imports and
VxD services passed the Windows 98 first edition and Second Edition
checks, and the amd64 imports matched their list.

## Child lifetime, COM identity and package contents

The regressions failed on the original code. A child REMOVE deleted a
PDO that BusRelations should still report. WAIT_WAKE succeeded. A
first callback for a devnode whose COM5 had been edited to COM6 added
the other child's port. An adopted edit left the old
FriendlyName and SERIALCOMM value. Serial-less parents with equal
location text collided, both across bus numbers and with identical
reported properties. The aggregate collector omitted the stub from
both the x86 image tree and its manifest.

The corrected host tests repeat removal and start of the same live
PDO, delete missing children after surprise removal or parent removal,
and refuse WAIT_WAKE. They distinguish two sockets with one raw bus id
(record 0038, section 11.10) and give
colliding children separate instance ids and SERIALCOMM values. They
refuse the edited first callback and unidentified devnodes, check the
two registry values after a later edit, and reserve the adopted number
against another allocation. The loader tests exercise the stub's
registry reads.

The unaltered upper-side suite passed 134 NT, 2325 VCOMM and 5934
front-end checks per compiler leg, and caught all 130 altered copies.
The serial suite caught all 125 core and 4 upper-side altered copies.
The x86 and amd64 SYS images and the VxD built, and the applicable
import and service checks passed.
The aggregate self-test passed 11 cases, including rejection of a
package missing the stub named by CopyFiles. A serial-only run of the
collector with the built files staged both INFs, the SYS and the VxD
with size and SHA-256 rows. The candidate 98 and ME and NT x86
packages passed their CopyFiles and hash checks. The published release
predates the port-driver stub. Guest behavior for these changes
remains unread.

## Child stop, restart and callback validation

The fake kernel reproduced a blocking core close after a reported child's
REMOVE, an open child's acceptance of QUERY_STOP, new opens after STOP,
a duplicate claim through an edited COM number, a suffixed child after
parent restart, and a stale mapping left behind with oversized data.
The stub model accepted a callback when its image was absent. The INF
check rejected the old INF header.

The host tests pass for a closed child's QUERY_REMOVE, an active
session's REMOVE and deferred close, child START, and final detach.
They also cover the QUERY_STOP veto, reopening after START, reclaim of
the same PDO and COM number before the child's final REMOVE, edits
conflicting with SERIALCOMM or a modem or unplugged adapter, and
name-only cleanup of stale mappings. The stub tests in that run covered absent callback pages and mismatched
image identification. Question 1469 supersedes the callback validation
used in that run. The upper-side suite passed 134 NT, 2339
VCOMM and 6344 front-end checks per compiler leg. All 141 altered copies
were caught, and the INF check caught an altered header.

In both retail VMM images listed above, service slot 61h in device 1's
table has a fixup to code. The Windows 98 DDK names that slot
_CopyPageTable. The x86 and amd64 serial images and the VxD built and
passed their import or service checks. The new checks were exercised
on the build host.

## Hand-over without a resident header (task 9.5, question 1469)

Supplied Windows 98 SE and ME emulator logs showed zero `DriverStart`,
`DriverSize` and `DriverSection`. No PE header was found below the callback.
The loader retains the sections, so their flags and the image size are
unavailable to the hand-over. The previous stub could not register the
callback, and opening COM3 returned error 2.

The host regression for a headerless image failed before the change on all
three compiler legs. The front-end fixture starts with all three fields zero,
checks the named device before publication, and feeds the resulting entry
through the stub. The pure tests check entry version, size and magic, address
bounds before page queries, absent probe and identity pages including spans
across a page boundary, identity magic and relocated callback, changed probe
bytes, an address reused by a different image, and a mismatched BootTag.

The corrected host run passed 134 NT, 2394 VCOMM and 7406 front-end checks
with zero failures on each of the three compiler legs. All 154 altered
copies were caught. The serial core host suite also passed. The serial
build produced the x86 and amd64 drivers and the VxD, passed the import
and service checks, and placed `RdcuVpDriverControl` in `.text` and
`VxIdentity` in `.rdata`. The corrected build has no guest reading.

## Port driver LE object flags (task 9.5)

The reported Windows 98 SE VXDLDR LoadDevice call returned error 11.
The stub's prior LE object flags were 2045h, 2043h and 2041h. The
serial build now uses the checked layout of record 0080. Its map lists
.text, .data and .rdata in three objects.

On the build host, test-vxd-link.ps1 reproduced acceptance of a stub
fixture with 2043h on its data object. With the serial check in place,
the same fixture was refused and the 2047h fixture passed. The serial
upper-side suite with -NoMutants passed 134 NT, 2394 VCOMM and 7406
front-end checks on each of three compiler legs.

The serial build passed the service and import checks. The VxD linked
with zero warnings. Reading its LE object table gave 2045h, 2047h and
2045h, in that order. Loading this build and opening a port remain
guest readings.

## HKLM hand-over (task 9.5, question 1469)

The new loader and front-end HKLM fixtures both failed on the previous
implementation in each of the three host compiler legs. The corrected
fixtures test the real publisher with a fake VMM registry. Begin clears
the prior callback and tag, writes both values before the first child,
and leaves no readable callback after either value write fails. The
fixture calls the unload routine and observes both values removed. The
stub refuses missing image pages, a reused address with different
identity or probe bytes, and a prior tag even when the two registry
values agree.

Each of the three upper-side compiler legs passed 134 NT, 2435 VCOMM
and 7462 front-end checks. All 156 altered copies were caught. The
serial core suite passed all three compiler legs.

The serial image build placed the callback in .text and the writable
identity in .data. Both Windows 98 service floors and the x86 and amd64
import checks passed. The updated rig built and its offline evidence
selftest passed. The HKLM path still awaits a guest reading.

## Guest readings on Windows 98 Second Edition and ME (task 9.5)

Read in QEMU with UHCI and the base images w98se-nonusb and winme-stock-base, from the build of 74a3212d (the driver files `rdcuser.sys` 4205d246..., `rdcuser9.inf` 9e462dfe..., `rdcusrpd.vxd` 3ee75f56..., SHA-256 prefixes). An emulated FTDI adapter and two serial-less CDC adapters were plugged and removed by the host. Both systems gave the same result.

- **Stock run, five boots (92 checks each):** the port driver stub loads, the Ports child starts with its friendly name and COM number, a 32-bit program opens it and echoes, the first and later opens, removal while open, replug identity (the same COM number returns, also for two serial-less adapters in the same socket), hold, remove and veto, and a 16-bit program: it opens the port, sets and reads the state, writes 22 bytes and reads them back, and closes it, with no fault.
- **High COM number run (14 checks), no-continuity run (17) and trace run (38 checks):** passed.
- **Collision run (15 checks):** a standard ISA COM3 is made by a registry import before the second boot (the system installs it from its own port INF); the adapter's port then takes another number, the echo works and the standard port keeps COM3.

The first Windows 98 hand-over entries could not be read through the dynamic data key (values written there read back as error 1011), so the entry is published under the driver's own key in the local machine hive. The first 16-bit open froze the system with an invalid opcode at a low address: VCOMM calls `PortSetModemStatusShadow` with the port and the shadow address, and the side had read a third argument. In a 16-bit open on Windows 98 SE and ME, the shadow address was 35 bytes after the event word address in COMM.DRV's shared arena (record 0038, section 11.9).

Host vectors cover the initial and later writes to a present shared page, fallback for NULL, a present page at the system boundary, a present page below the shared arena, and an absent shared page. They also check that the page query runs with interrupts enabled, that the client event mask is kept and that close detaches the old target.

The shared-page initialization check failed with the old guard on all three
upper-side compiler legs. With the fix, each leg passed 134 NT, 2517 VCOMM
and 7462 front-end checks. All 162 altered copies were caught, including the
copies that remove either bound, omit the page query, move it under the
interrupt lock or leave the shadow attached at close. The serial core suite
passed on MSVC 6.0, Open Watcom and WDK 7.1 amd64. The front-end and VCOMM probe
builds passed their import checks.

After the fix, from the build of 9a870f21 (`rdcuser.sys` SHA-256 prefix 809739c5), a 16-bit program on Windows 98 SE and ME opened a CDC adapter's port that mirrors DTR to DSR and RTS to DCD, took the event word from `SetCommEventMask` and read the modem status byte 35 bytes after it: with DTR set and cleared the byte was 176 and 146 on 98 SE and 186 and 146 on ME (bit 20h, DSR, followed), and with RTS set and cleared it was 146 and 24 on both (bit 80h, DCD, followed). Before the fix the byte stayed 0. The stock run (92 checks), the high COM number, no-continuity, trace and collision runs passed on both systems; one boot of the stock run on ME under software emulation (second phase) stopped with a page fault at 0187:BFF62170; it was seen once and not reproduced, and the same run repeated with hardware acceleration passed 92 of 92. Its log is kept with the job record of that run (`fdserial-me-stock-38`).

A write fault on the standard COM1 seen on an earlier base image (win98-clean) came from that image, not from this driver; the two bases above do not show it.

## Guest readings on Windows 95 (record 0038, section 11.8)

Read in QEMU with UHCI on Windows 95's first release (RTM) and OSR2, each
reading single, from the build of 5dcc2586 (SHA-256 prefixes: `rdcuser.sys`
44da3a51, `rdcusrpd.vxd` 5a1489a8, `rdcuser9.inf` ffa8f841), under the
`WINWDM.386` of rdc-winwdm 1.6 (a diagnostics build, 45e6de43). The rig wrote
the USB adapter's driver key by a registry file; the Ports child was
installed by Windows' own wizard from `rdcuser9.inf`. An installation through
rdc-usb-windows' Setup is not part of these readings.

- **FTDI adapter with a serial number, both systems the same:** COM3 opens
  after the wizard with no restart. 4,096 bytes return with none wrong at
  9600 and at 115200. A 16-bit program opens the port, writes 22 bytes, reads
  them back and closes it. With the adapter pulled while a read waits, the
  read ends and the close succeeds; plugged again, it is COM3 again. After a
  restart of Windows, COM3 opens and both echoes and the 16-bit program pass
  again.
- **CH341 adapter without a serial number, OSR2:** the child is
  `RDCUSER\PORT\FFCB20911044E8F200` and COM3 at the first plug, after a
  replug and after a restart. That id is the hash of tag 5 over the devnode's
  instance, `46115FF2&1` (recomputed). The 16-bit program's 22 bytes return.
  The 32-bit echo writes blocks of 64 bytes, a whole number of the chip's
  32-byte packets, and nothing returned; that receive defect is not one of
  Windows 95 and is not judged here.
- **Removal order.** In all three runs the child's `REMOVE_DEVICE` completes
  before the adapter's.
- **How they were judged.** From the logs above. The rig's own verdict is not
  a pass: it reads no ConfigMg status on Windows 95, and it checks the
  SERIALCOMM value in the snapshot taken as the shell starts. After the
  restart on RTM, and with the CH341, that snapshot came before the driver
  had written the value; the open a second later succeeded and the value was
  there.
- **The same `rdcusrpd.vxd` on Windows 98 and ME.** 98 first edition, the same
  three driver files, FTDI adapter (single reading): COM3 opens and returns
  4,096 bytes at 9600 and 115200 at the first plug, after a replug and after
  a restart, with the same child. 98 SE and ME: the stock run passed its 92
  checks on each, with an `rdcuser.sys` (c6c27777) built before the CDC
  receive change was merged.
- **What each part is needed for.** The stub stamped `040Ah` is refused by
  95's loader, and the one stamped `0400h` without `Prev` in the DDB did not
  run either: every open failed with error 2 and the stub's trace stayed
  silent. With `Prev` alone added, the port opened. Without the SERIALCOMM
  fallback (RTM) the child is named COM3 and every open fails with error 2.
  With the `WINWDM.386` of rdc-winwdm 1.5 the child is installed and gets no
  `PortName` on either system, up to the first restart; after one it was not
  read. One OSR2 start with 1.5 stopped with a fatal exception 0E in VMM
  before the adapter's devnode was made; its cause is not known, and none of
  the starts with 1.6 did that.

## Adapters without a serial number (record 0038, section 11.10)

The adapter is QEMU's CH340 model, 1A86:7523, with no serial string. The
second model with none is a CDC-ACM device, 2341:0043.

**The defect.** Before the change the same adapter in the same socket had
another Ports child and another COM number at each start of 98 SE (COM3,
COM4, COM5 over three starts). A traced build on ME logged each hashed
property with its status and length. A replug in one socket within one
start changed `DevicePropertyBusNumber` from 28h to 68h and nothing else.
The hashes recomputed from the traced values equal the child names on ME.
The five child names seen on 98 SE come out with bus numbers A8h, D8h,
48h, F8h and 98h and otherwise equal values.

**After the change**, on 98 SE and on ME alike:

| Step | Windows' own UHCI drivers | rdc-usb-windows 0.1.8.0, two xHCI controllers |
|---|---|---|
| First install, socket 1 | `INST_0`, COM3 | `1USB&RDCUXHCI_ROOT_HUB&0PCI&...DEV_03...`, COM3 |
| Same socket again | COM3 | COM3 |
| Socket 2 | `INST_0`, COM3 | another child, COM4 |
| A second identical adapter in socket 1 | `INST_1`, COM4 | COM3, the first adapter keeps COM4 |
| The CDC-ACM device on the second controller's hub | its own `INST_0`, COM5 | COM5 |
| Both adapters away, one back in socket 1 | COM3 | COM3 |
| The other behind the hub | COM4 | another child, COM6 |
| Two restarts with all three attached | COM3, COM4, COM5 | COM3, COM5, COM6 |
| A replug after each restart | the same | the same |

On XP SP3 with Windows' own UHCI drivers, chosen by hand through
`rdcuser2.inf`, the adapter had COM3 in socket 1 (`5&1C989C86&0&1`) and
COM4 in socket 2 (`5&1C989C86&0&2`), COM3 again back in socket 1, and
COM3 after each of two restarts there.

On Windows 2000 SP4 with Windows' own UHCI drivers, chosen by hand in the
same way, the adapter in socket 1 (`4&38F737A2&0&1`) had one child,
`2D5A88F5DB7EFC3E00`, and COM3 at the first plug, after a replug, after a
surprise removal, after disabling and enabling, after a restart with it
attached and after a replug following that. Its number in another socket
was not read.

On Windows 98 first edition with Windows' own UHCI drivers the adapter had
one child, `1A643175AF242EAE00`, and COM3 at the first plug, after a
replug, after a restart with it attached and after a replug following
that. The child's name equals the hash of
`1USB&ROOT_HUB&PCI&VEN_8086&DEV_7020&...&BUS_00&DEV_05&FUNC_00`: the first
edition's hub driver gives the port and Windows adds the path, so the
identity is the socket's there. In the same run the port sent and the
adapter answered, but whole packets did not reach the reader, on every
system alike (record 0013, section 21).

On XP, case `ser-inf` with a serial
number passed all its checks and kept COM3 in both sockets.

On 98 SE an adapter with a serial number (QEMU's FTDI model) kept its
child `829E0094E37592D400` and COM3 over an upgrade from an older build.

Not read in a guest: a MosChip adapter.

## One-packet receive slots and the shared identity (tasks 9.8 to 9.10)

Emulator readings, one run each, with the x86 `rdcuser.sys` built from the
sources of `ccebbdb6` (SHA-256
`5226f703ee4599fc40b82497839a1cff80d281bdc7841dc7451392efa194a9a5`; the
full build's image at that commit differs from it in the link time and the
checksum alone) and the unchanged `rdcusrpd.vxd`
(`2c12136d9f3ce7e1078610a3a3ad98d7b79068bf69dd92b21c501830de836d6c`). The
Windows 95 runs read both hashes in the guest, and the result file of each
other run holds them.

- **Windows 95, RTM and OSR2,** under rdc-winwdm 1.6, installed by
  rdc-usb-windows' Setup from a build of its 0.2.0.0 package with this image in
  place of the package's. A first installation with an FTDI adapter passed 47
  checks on RTM and 46 on OSR2. An upgrade from 0.1.9.0 with a CDC-ACM
  adapter installed passed 52 and 51. In each: one Ports child, COM3 at the
  first plug, after a replug and after a restart, 4,096 bytes returned at
  9600 and at 115200, and after the uninstall no adapter or
  Ports devnode, no COM entry, and none of the serial files and INF copies.
- **Windows 98 SE and ME,** Windows' own UHCI drivers: the stock run passed
  its 92 checks on each, 16-bit program and two CDC-ACM adapters without a
  serial number included.
- **Windows 98 SE, the CH340 model without a serial number:** 47 checks
  passed.

Not read: Windows 98 first edition with this image, a real adapter, and a
stream at high rates.

## MosChip sibling Ports children

The VCOMM host fake reports four UARTs on one nonzero USB interface.
The four children use channel suffixes 00 through 03 and hold distinct
COM reservations. A serial-less adapter returned to the same socket
and a serialized adapter moved to a different socket keep all four names
after the minimum for new assignments rises.
Surprise removal of an open child defers its close to parent detach
while its sibling remains open. Stopping one child blocks that
channel's opens while a live sibling stays open and another remains
available. An open child vetoes query-remove. With PDO creation
refused, the four channels stay unpublished and VCOMM receives no
registration calls.

The reservation vector keeps two four-channel adapters active at
once. With both registry scans unavailable, all eight COM names
come from the in-memory reservations. Each name opens its own UART,
and removing the second adapter leaves the first adapter's UARTs
open. The altered copy skips live reservations during number choice.

The VCOMM port test gives two sibling sessions separate modem status
shadow bytes. A status callback changes only its own byte. Closing and
stopping the first channel leaves the second channel's shadow active.

No guest has a MosChip device. The MosChip Windows children were read
on the host fakes only.
