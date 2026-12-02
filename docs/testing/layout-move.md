# The layout split, before and after the move

Readings of roadmap task 0.11 (design record 0011, section 2.1): the build of this repository run once before the move and once after it, to show that the move changed nothing but paths.

## What was run

- **Before:** this repository at `82adab7`, in a clone.
- **After:** branch `wt/layout` at `3b98d46`, the commit of the move: `src/storage`, `src/cdrom`, `src/uas` and `src/hid` in `src/basic`, `src/inf` in `src/class`, and every path that names them.
- **rdc-usb-core:** commit `ff006f817e1d980ae860318822c56687e2487492`, the commit `scripts/core.commit` names, in a clone, with its mirrors of WINUSB 1.4 and WINUSB in `external/` for the arrival checks.
- **xHCI98:** commit `044021d0178de83f8c6b0818bc3aa1ecc10cc2f5`, in a clone, for the UAS arrival check.
- **The build:** `scripts/build.ps1 -CoreDir <the core clone> -Xhci98Dir <the xHCI98 clone>`, its 14 steps, every host test built again (`RDCU_REBUILD=1`); MSVC 6.0 (`cl` 12.00.8804) and Open Watcom 2 as `docs/build-and-test.md` records them.

## What was read

Both runs: `BUILD OK: 14 steps`, with the same lines of results, compared by `diff` over every line that reports checks, failures, cases, mutants and arrival results (68 lines each, no difference):

| Step | Result, before and after |
|---|---|
| Self-tests of the checks | check-text 10 cases, check-imports 10, check-core 8, test-testcache 49; 0 failures |
| Text check | 0 failures (159 files after the move) |
| rdc-usb-core commit, import check | Passed |
| Storage | rdcumstr 166 checks, rdcumstw 331, rdcumstl 294; 0 failures with each compiler |
| HID | rdcuhdts 83, rdcuhdtw 60, rdcuhdtg 237, rdcuhdta 133; 0 failures in each of its four builds |
| UAS | 142 checks, 0 failures with each compiler |
| Contract | rdcuclth 912, rdcucltl 123; 0 failures with each compiler |
| Adapter | rdcuclta 1953, rdcuclts 172, rdcuclte 39, 0 failures; mutants 119 of 119 caught with MSVC 6.0 and 119 of 119 with Open Watcom 2 |
| CD and DVD | rdcucdtm 657 checks, 0 failures with each compiler |
| Arrival, storage | 4 files, 36 ranges, 42 edits; 0 failures |
| Arrival, HID | 4 files, 17 ranges, 104 edits, and the touchpad map, 1 file, 2 ranges, 60 edits; 0 failures |
| Arrival, UAS | 4 files, 60 ranges, 4 edits; the candidate; 0 failures |
| Arrival, CD and DVD | 1 file, 19 ranges, 56 edits; 0 failures |

Single readings on the build host; the host tests are deterministic, with no timing and no device.

## Not run

The bare-metal harnesses (`tests/harness-hid/run_hid.py`, `tests/storage/run_storage.py`), whose own units and include folder the move changed, were not run on QEMU; both were compiled by Python, nothing more. rdc-usb-dos's and rdc-usb-windows's builds against the moved checkout are theirs to record when each takes the move (record 0011, section 4).

## UAS moved to the class set

The maintainers' later decision, relayed with the two-archive release decision: UAS is in the class tier, offered and not installed by default; a drive uses Windows' own Bulk-Only driver unless the user picks UAS. Roadmap question 1331 records the later change to the installer default. Under roadmap task 0.11 and record 0011, section 2.1, `src/basic/uas` moves to `src/class/uas`, with paths alone changed in the active builds, tests, arrival maps, provenance destinations and current layout descriptions. Earlier readings keep their paths.

### Runs

The before reading is the unchanged tree at `3b79845f`; the after reading is the same tree with this move and its path edits and records. Single readings on the build host, with every host test rebuilt. The UAS arrival reads xHCI98 3.6.0.0 at `044021d0178de83f8c6b0818bc3aa1ecc10cc2f5`. The suites use MSVC 6.0 and Open Watcom 2; the front-end suites also use WDK 7.1 for amd64. The image builds use MSVC 6.0 with the Windows 2000 and Windows 98 DDKs for x86 and WDK 7.1 for amd64. Each suite that accepts it uses `-AlterJobs 1`; `test-msxp.ps1` has no such parameter and runs serially. `RDCU_REBUILD=1` forces the host-test builds. Logs are under the ignored `out/move/`, as `before-<run>.log` and `after-<run>.log`.

| Run | Before | After |
|---|---|---|
| `python scripts/arrival-uas/uas_arrival.py check` | 12 candidate files, 69,687 code tokens, 12,635 lines; 4 source files, 88 ranges, 123 edits; 192 engine functions (97 core, 70 front end, 5 left out, 20 replaced); 0 differences or failures | Same counts and verdicts; passed |
| `scripts/test-uas.ps1` | Each compiler: 142 IU, 406 ids, 183 decisions, 2,291 engine checks; 0 failures or build warnings; 121/121 engine and 29/29 decision alterations caught | Same counts and verdicts; passed |
| `scripts/test-uasfe.ps1` | MSVC debug and optimized, Watcom: 406 ids, 73 field-map, 7,323 front-end, 81 bus-record checks each; amd64: 406, 73, 6,970, 81; 0 failures; 221/221 alterations caught, 0 timed out | Same counts and verdicts; passed |
| `scripts/test-msxp.ps1` | Each compiler: 113 unit-transport, 93 UAS-transport, 11 storage-name and 11 UAS-name checks; 0 failures; 45/45 alterations caught, 0 timed out | Same counts and verdicts; passed |
| `scripts/test-mswd.ps1` | MSVC debug and optimized, Watcom: 3,954 checks each; amd64: 1,248; 0 failures; 91/91 front-end, 7/7 VxD and 5/5 port-driver alterations caught | Same counts and verdicts; passed |
| `scripts/build-uasfe.ps1` | x86 and amd64 `rdcuas.sys`, x86 `rdcuasio.pdr`; image and import checks passed, including both Windows 98 floors | Same counts and verdicts; passed |
| `scripts/build-msfe.ps1` | x86 and amd64 `rdcumsc.sys`, x86 `rdcumsio.pdr`; image and import checks passed, both Windows 98 floors; WINWDM.386 supplies all 51 imports | Same counts and verdicts; passed |
| `python scripts/check-uasinf.py` | 53 checks, no failures | Same counts and verdicts; passed |
| `python scripts/check-infcat.py` | 24 files, 5 naming a 64-bit catalog, no failures | Same counts and verdicts; passed |

All nine commands exited 0 before and after. The result summaries match, with the moved paths normalised for comparison. The source ranges, edits, engine placements, unaltered check counts and alteration totals are unchanged.

### Image comparison

All six image sizes match. The four PE images are byte-for-byte equal after zeroing only the COFF timestamp and optional-header checksum; both port driver files are byte-for-byte equal without normalisation. Raw SHA-256 values:

| Image | Bytes before / after | SHA-256 before | SHA-256 after |
|---|---|---|---|
| `storage/amd64-rdcumsc.sys` | 74240 / 74240 | `adfe6be5cb68e008ecbd36dd15b5295b31238d113f97139de2f930d3954ffa18` | `7917c84d31fb0a71b411d8d8c589cc06e13b9c0bc77eb6c0417c3dc023d51d93` |
| `storage/x86-rdcumsc.sys` | 133568 / 133568 | `da045b40848ca576b63c92418e9948f63ee53bea95741c1236d0daa63f506113` | `cd73cc6f15c08693d06f3eb6fe415257429a14ea4635f157aa220737dd4d6812` |
| `storage/x86-rdcumsio.pdr` | 6503 / 6503 | `3657f894ad85fcef1b8499d6bf7b09ce5fac0d72a20ad3b2f4fff3f4a8d2a19c` | `3657f894ad85fcef1b8499d6bf7b09ce5fac0d72a20ad3b2f4fff3f4a8d2a19c` |
| `uas/amd64-rdcuas.sys` | 100864 / 100864 | `f3b5dc78e0614daecb9e02ad3d26f9af134a27232c75b3b6e5c59063af3e6f48` | `d3affba2c6523b5899f4d3a71d84de464c1fdb29b5cb4b95356c279612ac673f` |
| `uas/x86-rdcuas.sys` | 108128 / 108128 | `b2fcb011a8afbab1d6cddbb17c0551ea184fb804d04c4cafeeaddbbdc6c38a38` | `b8713e8399f1804bea5cea7186a5d8dc1675e19cdf201fd39fc649b909cdcda4` |
| `uas/x86-rdcuasio.pdr` | 6509 / 6509 | `110418a01dabadc77c091fe76e843d9472dc50cb8d6e8cd736bfeea924a3cc00` | `110418a01dabadc77c091fe76e843d9472dc50cb8d6e8cd736bfeea924a3cc00` |

### Scope and checks

All 23 UAS files move together. The 22 files other than the README keep their original bytes; only the README's folder heading changes within the moved folder. The active test includes and the range map's inserted includes move together; the source pins stay unchanged. No driver logic or installation-file content changes.

The repository checks passed: `scripts/check-text.ps1` (1,173 files, all ASCII with CRLF), `scripts/check-lists.ps1` (70 ticked tasks, every summary agrees and each task number appears once), `python scripts/check-settings.py` (exit 0) and `python scripts/check-suites.py` (44 scripts, all build steps, 0 reasoned exclusions).

### Not run for this move

No guest, emulator, bare-metal harness, real controller or device reading is made for this path-only change. No unrelated arrival or host suite, full `scripts/build.ps1`, or check self-test is run; the nine runs above are the move's targeted before and after readings. The existing UAS engine suite catches deliberate loops with its own timeout; these are altered-copy verdicts, not timeouts of the unaltered tests. rdc-usb-windows's `scripts/build-class.ps1` still names `src/basic/uas`; that repository takes `src/class/uas` when it moves its pin, in its own commit. Its build and rdc-usb-dos's build are not run here.

## UAS returned to the basic set

The build host read the move from 777a81fe to the source layout in record
0011, section 2.1. Git blob IDs matched for all 26 moved files other than
the README. The C and header diffs outside the moved folder changed only
the paths in test includes and comments.

The UAS and URB adapter suites (test-uas.ps1, test-uasfe.ps1 and
test-urbad.ps1) passed. The storage suites test-msxp.ps1, test-msnt.ps1,
test-mswd.ps1, test-msbi.ps1, test-msbm.ps1, test-msbr.ps1, test-msbs.ps1,
test-msbv.ps1, test-msfe.ps1, test-msis.ps1 and test-msnl.ps1 passed, as
did test-rtsx.ps1, test-cardrd.ps1 and test-scsicmd.ps1. The host builds
used MSVC 6.0, Open Watcom 2 and WDK 7.1 for the legs each suite supports.
There were zero compiler warnings. The retired test-storage.ps1 was
removed with the interim seam (record 0016, section 20).

The UAS arrival check found zero failures. The UAS INF and INF catalog
self-tests caught all 23 and 7 altered copies, respectively. The text
and lists checks passed. The whole-build self-test passed all nine
cases, including the manifest row and set checks for the UAS files.
These were build-host readings. No guest or UAS image build was run.
