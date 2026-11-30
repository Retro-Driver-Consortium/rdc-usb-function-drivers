# The glues on the contract, and the class binding: host test

Moved to rdc-usb-dos with the adapter (record 0051); kept here as the record of these readings.

What was run for record 0008, section 19: the class binding `src/adapt/rdcuclcb.c`, the HID glue's contract form `src/basic/hid/rdcuhdsg.c`, the storage glue's `src/basic/storage/rdcumssg.c`, the slot layer `rdcumssl.c` through `rdcumssn.h` and its services `rdcumssv.c`, built with `RDCU_ON_CONTRACT`, over the seam host's twin (`src/adapt/rdcuclch.c`) and the adapter's contract form (`rdcuclad.c`), on rdc-usb-core's real `src/common` contract build and its fake host of the contract. Host-only: nothing of it runs in a guest yet, and no host links it (rdc-usb-core's record 0056, steps 10 and 11, are rdc-usb-dos's and its own).

## What it ran against

- This repository at the commit that adds this record, branch `wt/glue` (`wt/ctadapt` at `3e77b03` with the step at `3cec6ac` and the test's fixes at `97e1b0c` and `2427b77`).
- rdc-usb-core at `b8eb202`, branch `wt/step7b`: contract 0.14. Its `src/common/rdcufront.c`, `rdcudev.c`, `rdcuctl.c`, `rdcukept.c`, `usbxfer.c`, `usbenum.c`, `usbhub.c`, `usbclass.c`, `usbutil.c`, `dmapool.c`, `usbsched.c` and `tests/host/fakehost.c`, read in place, as `scripts/test-ctadapt.ps1` links them.

## The checks of the build

- **No header of the seam.** Each of `rdcuclcb.c`, `rdcuclch.c`, `rdcuclad.c`, `rdcuhdsg.c`, `rdcumssg.c`, `rdcumssv.c`, `rdcumssl.c`, `rdcumsns.c`, `rdcuhdco.c` and `rdcumsco.c` compiled alone with GCC 15.2.0 (Ubuntu, WSL), `-m32 -std=c89 -pedantic -Wall -Wextra -Werror -DRDCU_ON_CONTRACT`, the class `src/include`, `src/common`, `src/adapt`, `src/basic/hid` and `src/basic/storage` and rdc-usb-core's `src/include` as include folders, with no error; the headers each reads, by `gcc -MM`, include none of `usbnt.h`, `usbos.h` and `usbhsvc.h` (rdc-usb-core's `src/include` holds both kinds, so the list is read, not the include path).
- **The seam build unchanged.** `rdcuclch.c`, `rdcuclsh.c`, `rdcuclac.c`, `rdcuhdsg.c`, `rdcumssg.c`, `rdcumssl.c`, `rdcumsns.c`, `rdcuhdco.c` and `rdcumsco.c` built without `RDCU_ON_CONTRACT` (GCC 32-bit, `-E -P`, runs of blanks squeezed and blank lines dropped) give the same text at this branch as at `3e77b03`, and each compiles with `-Werror`.
- **The range map.** `scripts/arrival/storage_arrival.py check` against rdc-usb-core's checkout: `source part: 4 files, 108 ranges, 281 edits; 0 failures`, `compared: src/basic/storage/rdcumssc.h, 0 differences`, `storage arrival: 0 failures` (279 edits before the step's four, two of them changed edits).

## The test

`tests/host/rdcuclgd.c` with `tests/host/rdcuclgm.c`. `rdcuclgm.c` holds up to five controllers of its own model core through rdc-usb-core's `UsbCtlNew` and `UsbCtlStart`, as `tests/host/rdcuclcd.c` does, each with a device on root port 1 whose configuration holds interface 7 at alternate 0 a vendor's and at alternate 1 a HID, HID interfaces 0 to 4, mass storage interfaces 5 and 6, and an interface of class FEh, or a vendor's interface alone; it is the one unit of the test that includes the seam's header, for the shared layer's model. `rdcuclgd.c` includes no header of the seam: its probe cores have the class tables' names `RdcuHidClass` and `RdcuMsClass` and the calls the glues and the slot layer make of them (the HID probe's kind, buttons and flags set by interface, a touchpad read as a pointer when `RdcuHidPadAllowed` says so; the storage probe's one unit, which arrives in its attach and leaves in its detach), the host's `OsKbdInput`, `OsMouseInput`, `OsScsiMediaChange` and the slot layer's four hooks, and two rows of its own that count what they are offered and take nothing: one for class FEh, and one for class 03h registered after the HID glue's, which is offered what the HID glue refuses. The rows are registered with `RdcuClCbRegister`; each device is presented by `RdcuClCbPresent` as a host's `RdcuSvcDevPresent` would; the fake host's device hook gives the reset upcalls to the adapter and the absence to `RdcuClCbAbsent` and `RdcuClCbAbsentDone`. The fake's context and lock checks are on in every case.

The cases (13): the presentation and the absence (an alternate other than 0 not offered; HID interfaces 0 to 3 bound and the fifth refused before the core; one storage instance, the second interface refused; the class FEh interface offered to its row; `HidFunction` with the seam's bit values and `MscBound`; the counts, buttons and wheel; the lock state and typematic setting given at the attach; the global calls reaching each instance, a setting out of bounds given as asked and not stored; Work through the binding's service once; a timer asked of a HID and of the storage instance run by the binding's tick, once; the storage arrival's line logged after the core's attach; at the absence, every instance detached inside it, no global call made inside a detach reaching the instance detached, the slot's leaving told once, the table empty); the limits across five controllers (sixteen instances, the fifth device refused before its core; the typematic setting stored given to later attaches; the global call reaching all sixteen; a host's `HidDetach` freeing four places that the fifth device's next presentation takes; six touchpads, the seventh read as a pointer; the counts); an attach the core refuses (its place not kept); the repeat (the later keyboard repeats; a keyboard that left leaves none repeating; the events given to the host); a cycle asked from a HID instance's Work (every instance detached, the asker's detach owed and made after its Work, its ticket not done at the absence and done after; the device found again and bound); a cycle asked from the storage instance's Work (the slot's leaving told by the service after the detach owed); a cycle asked from the first Attach of a presentation (the walk ended, nothing more offered, not even that interface to the next row of its class, the table holding nothing of the device; found again and bound); the device reset through `HidResetDevice` and `MscResetDevice` (every function's reset entries; `RDCUCL_E_PARAM` with no instance of the kind); a device no row takes (logged); the slot layer (`RdcUsbStorageMaxDisks` read through the twin, else its default; the internal request 4 queued under the host's lock with its wake, run by the binding's service, each slot with its device's number from the host's hook and the unit's inquiry; a device's absence telling its slot's leaving); the slot layer's services (`UsbMemSet`, `UsbMemCpy`, `UsbMemCmp`, `PUTBE16`, `PUTBE32`, the reads, a line of `UsbLog` in the log and one above the level dropped, the clock, the seam's values); the wheel's setting through the twin; the rows' registration (a row registered again, none, one without Attach, the most). Nine of the cases count the fake's live memory and DMA blocks back to 0 at their end.

## Readings

The results below are single readings for each stated compiler and configuration, each altered copy included.

GCC 15.2.0 (Ubuntu, WSL), 32-bit (`-m32 -std=c89 -pedantic -Wall -Wextra -DRDCU_ON_CONTRACT`), no warning:

```
rdcuclgd: all 171 checks passed
```

The same with `-fsanitize=address,undefined`: all 171 checks passed, no sanitizer report, the leak report on. `tests/host/rdcuclcd.c` with the twin's new `RdcuClChSetting` (GCC, the same flags): `rdcuclcd: all 317 checks passed`.

The altered copies, 31 (12 of `rdcuhdsg.c`, 7 of `rdcumssg.c`, 9 of `rdcuclcb.c`, 1 of `rdcuclch.c`, 2 of `rdcumssv.c`), each built in place of its file with the same GCC flags and run: every one caught, 27 by failed checks and 4 by a fault (`hd-global`, `hd-row-noleave`, `cb-leaving-none`, `cb-subclass`). A copy that drops `RdcuMsSlLog`'s level check was tried and left out: `RdcuClUtLog` drops the line at the same level, so it changes nothing that can be seen.

MSVC 6.0 and Open Watcom 2, by `scripts/test-ctglue.ps1 -Rebuild` on the second build host, with its kits, against rdc-usb-core at `b8eb202`, at `2427b77` (the sources as this record's commit has them):

```
msvc6 rdcuclgd: exit 0, 0 build warnings      (all 171 checks passed)
msvc6 mutants: 31 of 31 caught
ow rdcuclgd: exit 0, 0 build warnings         (all 171 checks passed)
ow mutants: 31 of 31 caught
```

Under MSVC 6.0, `hd-row-noleave`, `cb-leaving-none` and `cb-subclass` were caught by a fault (exit C0000005h); under Open Watcom 2, those three and `hd-global` ended with exit -1, which the script reports as its bound; the whole run of both compilers took under two minutes by its log's start and end lines, so they ended of themselves (an exit of -1 is read by the script as a run it ended). Every other copy by failed checks. An earlier run at `3cec6ac` found `cb-gone` not caught under either (inferred, not traced: the walk going on after the absence read a freed configuration whose bytes no row took), and Open Watcom's warning W201 on a constant condition in the test; the test's second row of class 03h and the values read from variables are the fixes, at `97e1b0c`.

`scripts/test-ctadapt.ps1 -Rebuild` there at `3cec6ac`, over the twin with `RdcuClChSetting`:

```
msvc6 rdcuclcd: exit 0, 0 build warnings      (all 317 checks passed)
msvc6 mutants: 41 of 41 caught
ow rdcuclcd: exit 0, 0 build warnings         (all 317 checks passed)
ow mutants: 41 of 41 caught
```
