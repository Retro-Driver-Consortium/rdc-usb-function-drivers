# The interim seam's end here (record 0016, section 20)

The surviving contract adapter, class binding, glues and their host suites moved to rdc-usb-dos (record 0051); this historical reading record remains here.

What was run for rdc-usb-core's record 0056, step 11, in this repository: the removal of the adapter over the interim seam (`src/adapt/rdcuclac.c`), the seam host (`rdcuclsh.c`, `rdcuclsh.h`), the bus frame query over the seam (`rdcuclsf.c`), the glues' seam forms (`src/basic/hid/rdcuhdsg.c` and `.h`, `src/basic/storage/rdcumssg.c`), the slot layer's include of `usbnt.h` and the seam's storage entries (`rdcumssc.h`, with its range map), the NT side's seam services (`rdcumsns.c`), the switch's guards of the contract forms (`rdcuclad.c`, `rdcuclch.c`, `rdcuclcb.c` and `.h`, `rdcumssv.c`, `rdcumssn.h`), the suites over the seam's fakes with `scripts/test-adapt.ps1` and `scripts/test-storage.ps1`, and the harnesses `tests/storage`, `tests/harness-hid` and `tests/cdrom`; the parser's suite `tests/host/rdcuhdtr.c` carried onto services of its own. The list is record 0016, section 20.

Built from branch `wt/step11`, cut from `wt/batch21` `3af9b505`. Each compiler suite was run twice: on rdc-usb-core at the pin `e83c301f` (`scripts/core.commit`, unchanged; a checkout at that commit given as `-CoreDir`), and on rdc-usb-core's branch `wt/step11` at `785d2d94`, where the seam is gone (no `usbos.h`, no `usbdisc.c`, no `tests/host/fakeseam.c`, no `RDCU_ON_CONTRACT` branch), given as `-CoreDir` the same way. The kits are MSVC 6.0 and Open Watcom 2 through the worktree's `tools\` folder; every program was built again (`-Rebuild`, or a script that always builds).

Host-only: no guest was run. The change removes code no image of this repository builds but `rdcumsns.c`'s, whose seam form `rdcumsc.sys`'s x86 image took; that image is not built here (`scripts/build-msfe.ps1` not run), and the NT side is read by its host test alone.

## Results

The same on both cores, for each compiler the suite builds with:

| Suite | Programs and checks | Altered copies |
|---|---|---|
| `scripts/test-hid.ps1` (MSVC 6.0 and Open Watcom 2, plain `char` both ways) | `rdcuhdtr` 358 checks, `rdcuhdth` 69, `rdcuhdtm` 276, `rdcuhcst` 156, each 0 failures, 0 build warnings, on each of the four ways | none in this suite |
| `scripts/test-ctadapt.ps1` (MSVC 6.0, Open Watcom 2) | `rdcuclcd` all 414 checks passed, 0 build warnings | 66 of 66 caught, each compiler |
| `scripts/test-ctglue.ps1` (MSVC 6.0, Open Watcom 2) | `rdcuclgd` all 171 checks passed, 0 build warnings | 31 of 31 caught, each compiler |
| `scripts/test-contract.ps1` (MSVC 6.0, Open Watcom 2) | `rdcuclth` 990 checks, `rdcuclnt` 1674, `rdcucltl` 372, `rdcuclct` 1497, each 0 failures, 0 build warnings; the headers 15 of 15 compiled, 5 of 5 planted clashes caught | 216 of 216 caught, each compiler |
| `scripts/test-aues.ps1` (MSVC 6.0, Open Watcom 2) | `rdcuautp` 238 checks, 0 failures, 0 build warnings | 37 of 37 caught, each compiler |
| `scripts/test-msnt.ps1` (MSVC 6.0 with `/Od` and `/O2`, Open Watcom 2) | `rdcumsnt` 2714 checks, 0 failures, on each of the three | 54 of 54 caught |

`rdcuhdtr`'s 358, `rdcuclcd`'s 414, `rdcuclgd`'s 171 and `rdcumsnt`'s 2714 are the counts their earlier records read (`hid-report-parser.md`, `adapter-over-contract.md`, `glues-over-contract.md`, `storage-nt-side.md`): no case was lost from a suite that stays. `test-msnt.ps1`'s NT side now takes the contract form of the slot layer's services (`rdcumssv.c`), whose bodies are those its seam form had.

The checks: `scripts/arrival/storage_arrival.py check` (rdc-usb-core's tools at the pin): 4 files, 114 ranges, 319 edits, 0 failures, `rdcumsco.c`, `rdcumssl.c` and `rdcumssc.h` 0 differences, the candidate 0 differences; `scripts/arrival-hid/hidranges.py check`: `hid-ranges.json` 197 edits and `ptp-ranges.json` 57, 0 failures, 0 differences; `scripts/check-suites.py`: 40 scripts, each a step of the build; its `--self-test`: 37 cases, no failures; `scripts/check-text.ps1`: 1046 files, all ASCII with CRLF; `scripts/check-lists.ps1`: 17 ticked tasks, every summary sentence agrees; `scripts/check-core.ps1` on the pin: the recorded commit.

## Not run, and what is no longer read

- The whole build, the WDM images (`rdcumsc.sys` among them) and the other host suites: not run (the batch's build runs them).
- `scripts/check-core.ps1` against rdc-usb-core's step 11 refuses it, as it must while the pin stands: "rdc-usb-core is at 785d2d94..., whose files under src/include, src/common, tests/host differ from those of the recorded commit e83c301f..."; the pin is the batch's to move.
- The suites removed with the seam are not carried onto the contract's fakes: the storage transports' rules on the seam's device models, the logical units, the split and the core through its glue (`rdcumstr`, `rdcumstw`, `rdcumstl`, `rdcumsct`, `rdcumslu`, `rdcumsts`, `rdcumste`); the HID core's signed values, touchpads, absolute pointers, WINUSB 1.4-pre's changes and instances (`rdcuhdts`, `rdcuhdtw`, `rdcuhdtg`, `rdcuhdta`, `rdcuhdtq`, `rdcuhdtd`, `rdcuhdti`, `rdcuhdtl`); the adapter over the seam (`rdcuclta`, `rdcuclts`, `rdcuclte`, `rdcuclhs`); and the harnesses on QEMU. What they read has no host test now but where `rdcumsxt`, `rdcurtst`, `rdcumsbw`, `rdcuclgd`, `rdcumsnt`, `rdcuhdtr`, `rdcuhdth`, `rdcuhdtm` and `rdcuhcst` read it.
