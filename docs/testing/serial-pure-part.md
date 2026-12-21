# The serial core's pure part, its hook and the bridges' modules, on the build host

Open Watcom commands recorded without -we are from earlier runs. Current host-test scripts use `-we`.

Readings of design record 0013, section 15: usb-wdm-free's `usbcom` arrived as the candidate `candidate/usb-wdm-free/usbcom`, its pure part and modules in `src/class/serial` and `src/manufacturer/serial`, built and run on the build host with three compilers; and the arrival's checks. No device, no guest and no driver: every reading is the build host's and single; the tests are deterministic.

## What was run

- **This repository:** branch `wt/usbcom`, the commit that adds this record.
- **The source:** usb-wdm-free, commit `8f8ad83c33aa0f3f916b4b37bfa3caf1bdbee30b`, read with git in a clone.
- **rdc-usb-core:** for the arrival check only, `scripts/arrival-usbnt/ranges.py` and `scripts/arrival/strip_compare.py`; the tests read nothing of it.
- **Compilers:** MSVC 6.0 (`-W3`; the core and modules alone `-W4`), Open Watcom 2 (`wcl386 -w3 -bt=nt`; alone `wcc386 -wx`), x86; WDK 7.1's amd64 compiler (`-W3`; alone `-W4`), the Windows Server 2003 library, amd64.
- **The tests:** `scripts/test-serial.ps1 -Compiler msvc6,ow,wdk64 -Rebuild`: `rdcusrtv` (usb-wdm-free's `acmhost.c` less the vectors of `AcFormat`), `rdcusrth` (the hook with modules of the test's own, a queue at pointer width, refused settings) and `rdcusrtn` (the same file with no module built in) and `rdcusrto` (with the FTDI module alone: its framing given no room for a state, section 15.4, S9).

The current serial suite uses `-w3 -we` for the combined build and
`-wx -we` for standalone source checks. See [the strict host readings](host-warnings.md).

## The host tests

| Test | MSVC 6.0 | Open Watcom 2 | WDK 7.1 amd64 |
|---|---|---|---|
| `rdcusrtv` | 200,324 checks, 0 failures | 200,324, 0 | 200,324, 0 |
| `rdcusrth` | 88 checks, 0 failures | 88, 0 | 89, 0 |
| `rdcusrtn` | 32 checks, 0 failures | 32, 0 | 33, 0 |
| `rdcusrto` | 35 checks, 0 failures | 35, 0 | 36, 0 |
| The six files alone, the compiler's most warnings | 0 warnings | 0 | 0 |
| Broken copies caught | 26 of 26 | 26 of 26 | 26 of 26 |

The amd64 builds have one check more, that the queue's memory lies above 4 GB.

`acmhost.c` as it stands at the source, linked with `acmcore.c`, `chipcore.c` and `ftdibaud.c` as they stand, MSVC 6.0: 200,337 checks, 0 failures. The 13 more are `TestFormat`'s, left out with `AcFormat`; so every other vector that passed before the modules were split passes after. 200,000 of the checks are the fuzz of the walk (`TestFuzz`), at a no-access page.

`acmcore.c` as it stands, WDK 7.1 amd64, `-W4`: C4306 (a 32-bit number cast to a pointer) at lines 499, 550, 572, 598 and 619, the queues, and at 703 and 707, `AcFormat`. `rdcusrac.c`: none.

One broken copy was not caught at the first run: a refused setting that leaves another applied, which the arrived vectors do not read. `rdcusrth.c` has since the vectors that catch it.

## The simulators' own tests

In the candidate's folder, Python 3: `acmtest.py` 28 tests run, 2 of them skipped (they load the driver's core as a library that usb-wdm-free's `simhost.ps1` builds), no failure; `chiptest.py` 10 tests, no failure.

## The arrival

`python scripts/arrival-serial/serial_arrival.py check`:

- the candidate: 19 files, 11,458 lines, 22 lines rewritten as listed, 0 differences; 13 C files' tokens, 0 differences;
- `serial-ranges.json`: 6 source files, 62 ranges, 74 edits, 0 failures; the ten destinations each 0 differences;
- `serial-test-ranges.json`: 1 source file, 3 ranges, 5 edits, 0 failures; `tests/host/rdcusrtv.c` 0 differences.

`self-test`: rdc-usb-core's `ranges.py` and this script's, 0 failures. The other arrival checks (storage, HID, UAS, CD and DVD, uac1): 0 failures.

## The whole build

`scripts/build.ps1`, on the merge of dev at `9e8d872`, with rdc-usb-core at the pinned commit of `scripts/core.commit` in a clone with the source mirrors: all 18 steps passed. The current rdc-usb-core checkout is past the pin, so `check-core.ps1` refuses it, as it does on dev.

## Not read

A real bridge or board, or any device; a simulator with a driver; a guest; the NT 4.0 and Windows 2000 DDKs' kernel headers (the files include none); the engine, the front end and the upper sides, which are not written; whether the facts of the bridges' requests are right for a part, which no document of the makers was read for here.

## Additional serial bridge revisions

The revision vectors failed before the bridge changes on both x86
compiler legs and on amd64. They exercised the additional id matches,
the FT8U100AX line and baud requests, the HP and HA baud divisor, and
the PL2303 G revisions and both outcomes of the legacy register probe.
The separate FTDI interface-count vector failed on x86 for channels A
and B before the fallback was added.

After the changes, all five serial host executables passed on both
x86 compiler legs and on amd64 with no build warnings. The pure vector
suite reported 200698 checks on each leg. The FTDI-only hook checks
also passed, exercising the new SIO id with just that module linked.

The full host run caught all 98 altered copies on each compiler leg.
On each leg the altered copy that lets a serial run start beside
another was caught by its run timeout.
