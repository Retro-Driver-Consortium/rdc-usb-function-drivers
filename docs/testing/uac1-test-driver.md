# The test set's uac1, on the build host

Readings of design record 0015, section 5: usb-wdm-free's `uac1`, arrived in `src/test/audio`, its arrival's checks, its host test and its build. The driver has not been loaded on any system here; record 0015, section 6, lists the readings on Windows 98 SE in QEMU that are still to be made.

## What was run

- **This repository:** branch `wt/uac1`, the commit that adds this record.
- **The source:** usb-wdm-free, commit `8f8ad83c33aa0f3f916b4b37bfa3caf1bdbee30b`, read with git in a clone; the three captured descriptor files of its `src/audio/uac1/testdata` from the same clone, each held to its blob's SHA-256.
- **Compilers and kit:** MSVC 6.0 (`cl` 12.00.8804) and, for the driver, the Windows 2000 DDK 5.00.2195 (`libfre/i386/wdm.lib` SHA-256 `deaa3f2a63bfa4cb7f4ba641fc8529dd7758263709611abc67db904fb59f2fb0`, `portcls.lib` `f722bd0786bdf0b8b673f1bb722a2e0b124697d7466e58e7ca4a2a90b62c651c`).

## The arrival

`python scripts/arrival-test-uac1/uac1_arrival.py check`: the candidate, 35 files, 12,815 lines, 17 lines rewritten as listed, 0 differences; the range map, 35 files, 35 ranges, 2 renames, 53 edits, 0 failures; 33 destinations, each 0 differences. `self-test`: 0 failures.

## The host test

`scripts/test-uac1.ps1`, MSVC 6.0, `/W4 /WX`: `/Od` and `/O2`, each 565,533 checks, exit 0, no warning. With `-BuiltIn` (no capture read): 565,457 checks both ways, exit 0. With a clone that holds no capture, and with one capture altered by a byte: refused, exit 1, before anything is built.

Altered copies, `/Od`: 9 of 9 caught, each by a named check. Three others, tried first, were not caught and are recorded in `docs/issues/test-uac1-known-issues.md`, 9; they are not among the nine.

Single readings on the build host; the test is deterministic, with no timing and no device.

## The driver's build

`scripts/build-test.ps1`, the free build of usb-wdm-free's `wdmx86` profile, x86: every file compiled with `/W3 /WX`, linked. `rdcuuac1.sys`, 68,672 bytes, SHA-256 `992f3a803f304065f02ccd1e6e4fa6c51c1c5b18c0baf1875c815b01226e7cfa` (the linker stamps the time of the link into the image, so another build has another hash); `rdcuuac1.inf`, SHA-256 `57bbb6bd92ccbc9263e1666031e4cdebec416f3fad0fc71b9579e9e489d27687`. The nine counted strings of `uacwdm.cpp` whose lengths the rename changes: each its string's length. PE header: x86, native, subsystem 4.00.

## The imports

51 imports: 39 of `ntoskrnl.exe`, 4 of `hal.dll`, 8 of `portcls.sys`. `scripts/check-imports.ps1`: each in `scripts/imports/rdcuuac1.imports`, and each in the lists of Windows 98 first edition and of Second Edition beside it. **No gap against the first edition is found by name.** The first edition's `portcls.sys` (4.10.0.1998) exports 39 names where Second Edition's exports 48; the nine it lacks (its event-table and event-generation calls, `DllUnload` and `KsoGetIrpTargetFromFileObject`) are none of those `rdcuuac1.sys` imports. What each name does on the first edition is not read, and the driver stays for Second Edition only (roadmap question 231).

## The whole build

`scripts/build.ps1`, its 16 steps in two parts: steps 1 to 11 (the self-tests, the text check, the rdc-usb-core commit, the import check and every host suite, each test built again) passed on rdc-usb-core at the recorded commit `ff006f817e1d980ae860318822c56687e2487492`, in a clone of it; that clone held no copy of WINUSB 1.4, so step 12, the storage arrival check, could not run there and the build stopped. Steps 12 to 16, the five arrival checks, were then run one by one with the same commands on a checkout of rdc-usb-core at `d62efb23cabba5b1c1fa3c3878a4f0303c569f94`, which holds it: 0 failures each. Step 4, the import check, found no binary under `out\bin`; `rdcuuac1.sys` is checked by `build-test.ps1`.
