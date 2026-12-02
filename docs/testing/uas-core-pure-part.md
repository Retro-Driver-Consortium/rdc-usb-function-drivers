# The UAS core's pure part, on the build host

Open Watcom commands recorded without -we are from earlier runs. Current host-test scripts use `-we`.

Readings of design record 0006: the information-unit part of xHCI98 3.6.0.0's UAS driver, arrived in `src/uas`, built and run on the build host with its host vectors, with two compilers; and the arrival's checks.

## What was run

- **This repository:** branch `wt/uas`, the commit that adds this record: `src/uas/uas_iu.c`, `uas_iu.h`, `uastypes.h`; `tests/host/test_uas_iu.c` and `test_harness.h`.
- **The source:** xHCI98 3.6.0.0, commit `044021d0178de83f8c6b0818bc3aa1ecc10cc2f5`, read with git in a clone.
- **rdc-usb-core:** for the arrival check only, its tools at commit `7b095e2` from the sibling checkout (`scripts/arrival/apply_renames.py`, `strip_compare.py`, `scripts/arrival-usbnt/ranges.py`); the host test reads nothing of it.
- **The host test:** `tests/host/test_uas_iu.c` linked with `src/uas/uas_iu.c`, by `scripts/test-uas.ps1`, as console programs with each compiler's C library: the vectors of xHCI98's `test/test_uas.c` for the tag allocator, the COMMAND and TASK MANAGEMENT IUs, the parse of received IUs, the SAM LUN field, the configuration walk (a high-speed and a SuperSpeed configuration with a Bulk-Only setting 0 and a UAS setting 1, constructed, and their faults), REPORT LUNS, the status fold and the CDB direction, unchanged.
- **Compilers:** MSVC 6.0 (`cl` 12.00.8804, `-W3`); Open Watcom 2.0 beta (`wcl386 -w3 -bt=nt`, the 64-bit host build). Both x86.

## The host test

| Compiler | Checks | Failures | Build warnings |
|---|---|---|---|
| MSVC 6.0 | 142 | 0 | 0 |
| Open Watcom 2 | 142 | 0 | 0 |

Single readings on the build host; the test is deterministic, with no timing and no device.

## The arrival

`python scripts/arrival-uas/uas_arrival.py check`:

- the candidate `candidate/xhci98/uas`: rdc-usb-core's `strip_compare.py`, 12 files, 69,687 code tokens, 0 differences; the exact comparison, 12 files, 12,635 lines, 10 comment lines rewritten as listed in `scripts/arrival-uas/comment-rewrites.json`, 0 differences;
- the range map: 4 source files, 60 ranges, 2 edits, 0 failures; `src/uas/uas_iu.c`, `src/uas/uas_iu.h`, `tests/host/test_uas_iu.c`, `tests/host/test_harness.h` each 0 differences.

`python scripts/arrival-uas/uas_arrival.py self-test`: rdc-usb-core's `strip_compare.py` (51 checks), `apply_renames.py` (33 checks) and `ranges.py` self-tests, 0 failures; `uas_arrival.py`'s own, 0 failures.

The storage and HID arrival checks (`scripts/arrival/storage_arrival.py check`, `scripts/arrival-hid/hidranges.py check`) read 0 failures on the same tree.

## Read again after the rename

The files renamed with the `rdcu` prefix (roadmap question 36; record 0006, section 5): `src/uas/rdcuasiu.c`, `rdcuasiu.h`, `rdcuasty.h` (since deleted, replaced by rdc-usb-core's `rdcutypes.h`); `tests/host/rdcuasti.c` and `rdcuasth.h`; the range map with four edits (the includes of the renamed headers). Branch `wt/uas2`, the commit that renames them; the compilers and rdc-usb-core's tools as above.

| Compiler | Checks | Failures | Build warnings |
|---|---|---|---|
| MSVC 6.0 | 142 | 0 | 0 |
| Open Watcom 2 | 142 | 0 | 0 |

`uas_arrival.py check`: the candidate as above, 0 differences; the range map, 4 source files, 60 ranges, 4 edits, 0 failures; `src/uas/rdcuasiu.c`, `src/uas/rdcuasiu.h`, `tests/host/rdcuasti.c`, `tests/host/rdcuasth.h` each 0 differences. `self-test`: 0 failures. The storage and HID arrival checks read 0 failures on the same tree. Single readings.

## The engine's decisions

Design record 0012, section 11 (section 14, step 2; roadmap questions 127, 128 and 160 to 164): the functions of classes E, S-E and D of xHCI98's `uas_iu.c` and `uas_iu.h`, with `UasStreamsContract`, arrived in `src/basic/uas/rdcuasdc.c` and `rdcuasdc.h` and their vectors in `tests/host/rdcuastd.c`, by the range map. Branch `wt/uasdec`, the commit that adds this section; xHCI98 3.6.0.0 at commit `044021d0178de83f8c6b0818bc3aa1ecc10cc2f5`, read with git in a clone; rdc-usb-core at the commit `scripts/core.commit` names, `ff006f817e1d980ae860318822c56687e2487492`, a clone checked out at that commit, its `rdcutypes.h` and its arrival tools read in place. The compilers as above. Single readings on the build host; the tests are deterministic, with no timing and no device.

- **The host tests,** by `scripts/test-uas.ps1`, every test built again:

  | Compiler | `rdcuasti` checks | `rdcuastd` checks | Failures | Build warnings |
  |---|---|---|---|---|
  | MSVC 6.0 | 142 | 173 | 0 | 0 |
  | Open Watcom 2 | 142 | 173 | 0 | 0 |

- **Mutants:** 29 copies of `rdcuasdc.c`, each with one decision broken (the ASC of fixed sense read from the wrong byte; a medium change, and becoming ready, not told apart; a partial vital product data list taken; a removable medium matched on one read; the capacity, or the serial, not compared; ATA PASS-THROUGH (12) not answered; a refusal read whatever its ASCQ, or not in descriptor sense; the answer's ASC; the replayed sense cut short; the faster reset taken for a command started before the abort, or after a command ended GOOD; the final timeout's age, the give-up's limit, data delivered with no byte, the count let wrap, cleared in both directions, or not asked for data-out; the cancel wait; a cancel during a recovery asking for another; a quarantined tag not forcing the reset; the proof's wait not bounded; a fifth UNIT ATTENTION read past; a second allocation failure tried again; disagreeing acknowledgments taken for a contract device; a dead device's queue held at the barrier; the recovery's own phase held), each built with `rdcuastd` in its place: 29 of 29 caught with MSVC 6.0 and with Open Watcom 2, each by 1 to 5 failing checks.
- `uas_arrival.py check`: the candidate as above, 0 differences; the range map, 4 source files, 84 ranges, 15 edits, 0 failures; `src/basic/uas/rdcuasiu.c`, `rdcuasiu.h`, `rdcuasdc.c`, `rdcuasdc.h`, `tests/host/rdcuasti.c`, `rdcuastd.c`, `rdcuasth.h` each 0 differences. `self-test`: 0 failures.
- Read again after merging dev's layout move (task 0.11), the files in `src/basic/uas`: `scripts/build.ps1`, its 14 steps passed with rdc-usb-core at `ff006f8` (the text check, the rdc-usb-core commit, every host suite with MSVC 6.0 and Open Watcom 2 with the adapter's 119 of 119 mutants and these 29 of 29, every arrival check); `rdcuasti` 142 checks and `rdcuastd` 173, 0 failures, 0 warnings, as above.

## Not read

The rest of the driver, which has not arrived in `src/`; a UAS device on any controller, emulated or real. Those readings come with the engine (roadmap task 4.2, record 0012, section 14, steps 4 and 5).
