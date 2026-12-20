# Build and test

Toolchains, how to build, the checks a change must pass, and how tests are run (roadmap tasks 0.4 and 2.3).

The host tests of the storage, HID and UAS cores are built with MSVC 6.0 and Open Watcom 2 and run on the build host. See [Building](#building) for the checks and driver image scripts.

## The rule

Each part keeps its source project's toolchain (decided for every RDC repository; `AGENTS.md`, "Coding style"): MSVC 6.0 with the Windows 2000 DDK and with the NT 4.0 DDK, WDK 7.1 for amd64, Open Watcom 2 for rdc-usb-dos's bodies. Whether every core must build on all of them is roadmap question 17. The host tests build with the two compilers named below.

No toolchain is tracked. Kits go in `tools/` or wherever the environment variables below point, both git-ignored; this document and rdc-usb-windows's `docs/media-and-kits.md` record where each is fetched (maintainers: "One list here, pointers elsewhere" for the kits; the list is rdc-usb-windows's).

## Toolchains and where each is fetched

The records are those of rdc-usb-windows's `docs/build-and-test.md` and `tools/README.md`; the host build uses MSVC 6.0, Open Watcom 2 and Python 3, the rest are for the front ends once they exist.

| File | Version | SHA-256 | Source | Goes to |
|---|---|---|---|---|
| `MSVC600.zip` (47,050,976 bytes) | Visual C++ 6.0, `cl` 12.00.8804 (its banner) | `a4c46a05039cc8f512043728c8132a830a04ffd68d6f038df100413ae6c21061` | https://github.com/itsmattkc/MSVC600 | A kit folder; `RDCU_MSVC6` names it, else `tools/MSVC600` or `tools/msvc6` |
| `WIN2KDDK.EXE` (68,905,688 bytes) | Windows 2000 DDK, 5.00.2195 | `e81728f182a278fc749abe32a366ae6726f15ca5f2c9e43912672707a4df2213` | The repository https://github.com/KunYi/WDK_DDKArchive, from its releases page | `tools/ntddk` |
| `GRMWDK_EN_7600_1.ISO` (649,877,504 bytes) | WDK 7.1.0, 7600.16385 | `5edc723b50ea28a070cad361dd0927df402b7a861a036bbcf11d27ebba77657d` | https://www.microsoft.com/en-us/download/details.aspx?id=11800 | `tools/WinDDK71` |
| `win98se_ddk.exe` (26,377,712 bytes) | Windows 98 Second Edition DDK | `08318354cbac0b17d2e976a70b901ceb336947e76e4af8c869efdc6327a6a5dc` | https://archive.org/download/win98se_ddk.exe/win98se_ddk.exe | `tools/win98ddk-extracted` |
| `ddk/winnt40-ddk-4.00.1381.iso` (164,300,800 bytes) | Windows NT 4.0 DDK, 4.00.1381 (volume `WINNT40_DDK`) | `1a4cf124c834c0138da13e19b98838abe50f59079219d6c55f9371cdd2d7ee17` | The maintainers' own media; no Microsoft download established | `tools/nt4ddk` |
| Open Watcom 2 | The installed snapshot (maintainers: "The installed snapshot"): the build made from commit `384387dcd4e58e7ad0f447fc2d89678274f1e810` of https://github.com/open-watcom/open-watcom-v2 | The SHA-256 of its compilers, linker and assembler, below | The repository's releases page | Its install folder; `WATCOM` names it, else `tools/watcom` |
| Python 3 | 3.14.4 (`python --version`) | Not recorded | https://www.python.org/downloads/ | On `PATH`; the Microsoft Store's `python.exe` alias does not count |

Open Watcom 2's snapshot is identified by these files, hashed as installed (paths relative to the install folder; the snapshot has `binnt64` only):

| File | What it is | Size (bytes) | SHA-256 |
|---|---|---|---|
| `binnt64/wcc386.exe` | Open Watcom C x86 32-bit Optimizing Compiler, Version 2.0 beta (64-bit) | 118,272 | `593d8963a93e544fa60b45b4f2138e5cdb17fc0039c2024cfee0fc0f5894c9d9` |
| `binnt64/wcc.exe` | Open Watcom C x86 16-bit Optimizing Compiler, Version 2.0 beta (64-bit) | 118,272 | `35936e76d3320649e316c1978aace0537e353aa55a3b1d22d5628f3de60fd595` |
| `binnt64/wlink.exe` | Open Watcom Linker Version 2.0 beta (64-bit) | 203,776 | `6a369145ad66069691dd01a7fae45e44223d030fbf8597cbc7d22dde9f7bf50d` |
| `binnt64/wasm.exe` | Open Watcom x86 Assembler Version 2.0 beta (64-bit) | 401,408 | `19f9d643c21fcd0e8702f4c1dc06622c835fe2c335695fb5f3760b8bf3596c63` |

The snapshot's own release files, each SHA-256 the one the releases page publishes:

| File | Size (bytes) | SHA-256 | What it is |
|---|---|---|---|
| `open-watcom-2_0-c-win-x64.exe` | 128,145,854 | `d4e496c593ef2acbc54d1eaeb31b31d9c62f86e39a09e61ada411ef34feaa01a` | The Windows x64 installer |
| `open-watcom-2_0-c-win-x86.exe` | 127,958,462 | `d9d9a8478c5aa1136dc6949e3fde205d7e41c083f8d98abea9df01c3f21ea851` | The Windows x86 installer |
| `ow-snapshot.tar.xz` | 150,225,124 | `89e90b7544cf3ea4a38124ec4c104a5027f31101405d7115c3f833daa465bb48` | The snapshot as an archive |

Third-party sources are identified by repository, commit and file hashes. Own-lineage arrivals use a named snapshot, per-file SHA-256 and Git blob IDs (maintainers: "Snapshot + hashes everywhere"; "Only our own lineage").

## Setting up a build host

1. Fetch the files above and check each SHA-256 (`certutil -hashfile <file> SHA256`).
2. `MSVC600.zip` unpacks in place; no setup program is run. `cl.exe` runs from `VC98/BIN` once `Common/MSDev98/Bin` (which holds `MSPDB60.DLL`) is on `PATH`; the host tests' scripts set that themselves.
3. Install Open Watcom 2 and check its four files against the table.
4. Name the kits, by environment variable or by folder; the variable wins when it is set, and each script looks in `tools\` otherwise (`scripts/check-kits.ps1` checks that every script reading `RDCU_MSVC6`, `WATCOM` or `RDCU_WDK71` does):
   - `RDCU_MSVC6`, else `tools\MSVC600` or `tools\msvc6`: the MSVC 6.0 kit's folder (the one holding `VC98` and `Common`).
   - `WATCOM`, else `tools\watcom`: Open Watcom 2's install folder.
   - `RDCU_W2KDDK`, else `tools\ntddk`: the Windows 2000 DDK, for the WDM builds and for the contract's three headers compiled after its `ntddk.h` (task 1.2).
   - `RDCU_NT4DDK`, else `tools\nt4ddk`: the NT 4.0 DDK's `ddk` folder, for the contract's three headers compiled after its `ntddk.h` (task 1.2).
   - `RDCU_WDK71`, else `tools\WinDDK71`: WDK 7.1, for the amd64 builds and for the contract's three headers compiled after its `ntddk.h` (task 1.2).
5. Put Windows PowerShell 5.1 (as Windows carries it), git and Python 3 on `PATH`.
6. For the usb-wdm-free arrival checks and the `uac1` host test use a clone of usb-wdm-free with commit `8f8ad83c33aa0f3f916b4b37bfa3caf1bdbee30b` (`RDCU_WDMFREE`, else `..\usb-wdm-free`). The checkout is only read. The arrival checks also need this repository's Git history through the parent of `d59d40c9`.
7. Clone to a path without a space.

## Embedding: how rdc-usb-dos and rdc-usb-windows embed this repository

The same way, in the other direction (roadmap task 0.5; rdc-usb-dos's D26): a sibling checkout of this repository for now, a git submodule once it is pushed, and each build records the commit of this repository it expects in a file of its own and stops when the checkout is neither that commit nor has the folders it builds from as that commit's. As read in their repositories, not run from here:

- **rdc-usb-dos:** `src/dos/class.commit`; its `scripts/build.ps1` (`-Target src`) reads the checkout's `HEAD` and compares `src/basic/storage`, `src/basic/hid` and `src/basic/cdrom` with the recorded commit's. Since record 0051 rdc-usb-dos builds the adapter over rdc-usb-core from its own `src/adapt`, so its pin no longer lists this repository's `src/adapt`.
- **rdc-usb-windows, the NT image:** `src/nt/class.commit`; `scripts/build-nt.ps1` does the same for `src/basic/storage` and `src/basic/hid`.
- **rdc-usb-windows, the packages:** `src/wdm/class.commit`, a pin of its own beside the NT image's that may name another commit; `scripts/make-packages.ps1` finds the checkout through `-ClassDir`, else `RDCU_FUNCTION_DIR` (`RDCU_CLASS_DIR`, its earlier name, still read for one release with a notice), else `..\rdc-usb-function-drivers`, and holds the files it takes (the INF-only packages of `src/class/inf`) to the recorded commit.

The commits those files name are commits of this repository's history: each was an ancestor of `dev` when this was written (read with `git merge-base --is-ancestor`, single). A move of a pin is a commit there, after their suites have run against the later commit here; nothing here changes when they move it.

## Whole-build prerequisites

`scripts/build.ps1` checks these once, as its first step, before the text
check or any suite. It names every missing file or source object together
with the argument or variable that selects it, then exits 1. `-ListSuites`
and `-SelfTest` require no installed kits. Requirements follow the scripts
that use them; `-NoImages` still runs the contract's header legs.

| Used by | Required setup |
|---|---|
| Checks and arrivals | Python 3 and git on PATH |
| Host suites | MSVC 6.0: `RDCU_MSVC6`, else `tools\MSVC600` or `tools\msvc6`; `VC98\BIN` holds CL.EXE, LINK.EXE, DUMPBIN.EXE, C1.DLL, C1XX.DLL and C2.DLL, `Common\MSDev98\Bin` holds MSPDB60.DLL; the compiler's stdio.h and libc.lib, libcmt.lib and msvcrt.lib are present |
| Host suites | Open Watcom 2: `WATCOM`, else `tools\watcom`; wcl386.exe, wcc386.exe and wlink.exe in binnt64, else binnt |
| Contract header legs | Windows 2000 DDK: `RDCU_W2KDDK`, else `tools\ntddk`, with `inc\ddk\ntddk.h`; NT 4.0 DDK: `RDCU_NT4DDK`, else `tools\nt4ddk`, with `inc\ntddk.h` |
| Contract header legs | WDK 7.1: `RDCU_WDK71`, else `tools\WinDDK71`, with the x86-hosted amd64 cl.exe and link.exe, x86 cl.exe and inc/ddk/ntddk.h, inc/api/windef.h and inc/crt/stddef.h |
| Own-lineage arrival evidence | The HID and CD/DVD checkout manifests, the historical evidence table and local Git objects |
| usb-wdm-free arrivals and uac1 suite | `-WdmFreeDir`, else `RDCU_WDMFREE`, else `..\usb-wdm-free`; the commit and file objects named by the arrival plans, plus working files `src\audio\uac1\testdata\brio100.bin`, `logi0a64.bin` and `play2.bin` |
| Images only | MSVC 6.0's RC.EXE, kernel32.lib and user32.lib; the Windows 2000 DDK's wdm.h, usbdi.h, hidclass.h and i386 wdm.lib, ntoskrnl.lib and hidclass.lib |
| Images only | Extracted Windows 98 DDK: `RDCU_DDK98`, else `tools\win98ddk-extracted`; `all\LIBS_DDK` holds LIB_I386_FREE_WDM.LIB, LIB_I386_FREE_HAL.LIB, LIB_I386_FREE_NTOSKRNL.LIB and LIB_I386_FREE_HIDCLASS.LIB; `incs` holds INC_WIN98_BASEDEF.H, INC_WIN98_VMM.H and INC_WIN98_VCOMM.H |
| Images only | The Windows 2000 DDK's `bin\rc.exe` compiles the x86 version resources. The storage and UAS port driver builds use Python 3 (`RDCU_PYTHON` or `python` on `PATH`) to write the LE version resource into the final PDR. See [the byte comparison](testing/vxd-version.md). |
| Images only | WDK 7.1's x86 rc.exe, wdm.h, usbbusif.h, usbdi.h and wnet/amd64 ntoskrnl.lib, hal.lib and hidclass.lib |
| Storage image import check | `-WinWdmDir`, else `RDCU_WINWDM`, else `..\rdc-winwdm`, with `docs\testing\wdm-10-surface\coverage.csv` and `src\kernel\vxd_sched.c`; omitted with `-NoImages` |
| HID rig programs, when their build script is present and images are enabled | NASM: `RDCU_NASM`, else `tools\nasm`, holding nasm.exe |

For a standalone usb-wdm-free arrival check, pass `--source-repo <clone>`
or set `RDCU_WDMFREE` when the clone is outside the default sibling path.

The usb-wdm-free arrival plans supply their own commit and file requirements.
The arrival checks read the removed candidates and their manifests from the
local Git tree immediately before `d59d40c9`. Existing checks still compare
the arrived code against the retained plans and range maps. The camera,
serial and printer rigs extract the simulator files they need to
`out/arrival/` at run time.
Setup checks the pinned usb-wdm-free objects, the local candidate snapshot
tree and its `boardids.txt` blob. The serial INF check uses that board list
from Git history. Run `python scripts/arrival/snapshot.py` to verify
own-lineage arrival evidence.

## Compiler temporary files and faults

One fault was read in rc-dryrun run 5, class build, step 12 (contract host
suite), altered copy `st-set-dup`, MSVC 6.0, after "Generating Code...":
`fatal error C1900: Il mismatch between 'P1' version '0' and 'P2' version '19970710'`.
The same copy built and was caught in runs 3, 7 and 8 at the same commit;
the other sixty-odd copies of that step built in run 5. This is a reading
of one fault, single: shared temporary files under load, rather than a
source defect. C1900 reports disagreement between the compiler's passes
on their intermediate file; version 0 is consistent with an empty or
overwritten file. Two whole builds used one user's TMP while altered
copies also ran on up to four workers. A private TMP removed the missing
intermediate files observed with parallel copies sharing TMP.

Each whole build now starts with a fresh, empty folder of its own at
`out\build-tmp\<unique-name>`, and gives it to TMP and TEMP for all steps,
restoring the caller's values on exit. Standalone suites start with the
caller's TMP and TEMP. In both modes, a parallel altered copy gives each
MSVC compiler child its own TMP and TEMP under the suite's output folder
(see "Altered copies on several workers"). A failed host compile whose log
contains fatal error C1900 or C1001 is compiled once more with the same
flags and inputs. The message names its log and fault and says "built once
more"; a second failure takes the existing failure path. Ordinary source errors are not repeated. The
shared diagnostic helper lives in `scripts/altpar.ps1`; its planted-log
and bounded-retry cases live in `scripts/test-testcache.ps1`.

## Building

One entry point, `scripts/build.ps1`:

```
powershell -NoProfile -ExecutionPolicy Bypass -File scripts\build.ps1 [-WdmFreeDir <usb-wdm-free clone>] [-WinWdmDir <rdc-winwdm>] [-NoImages] [-AlterJobs N] [-Jobs N]
```

It runs these steps in order (`-Jobs 1`; with the default `-Jobs`, those that do not depend on one another run at the same time, see "Steps on several processes" below) and stops at the first that fails, with exit 1 (exit 0 when all pass):

0. The setup check above.
1. The self-tests of the checks (below).
2. The text check, `scripts/check-text.ps1`.
3. The import check (`scripts/check-imports.ps1`), the lists check (`scripts/check-lists.ps1`) including its build-input pin check (`scripts/check-provenance.ps1`), and the kit fallback check (`scripts/check-kits.ps1`). The suites check (`scripts/check-suites.py`) runs with its `--self-test` and verifies that every PowerShell host suite in scripts/ and tests/host/ and every Python host test in tests/host/ is a build step or has a reason recorded in the check (below, "The checks").
4. The host suites: `scripts/test-hid.ps1` (the HID core's report parser and report half, its USB half for a minidriver and the HID class stand-in's own part), `scripts/test-uas.ps1` (the UAS core's pure part, and the engine's decisions with the deliberately broken copies of them it must catch), `scripts/test-contract.ps1` (the contract's draft lower edge on the fake lower edge, the self-test of the fake host of its services and entries, and the test of both fakes as a host with no thread, with the deliberately broken copies they must catch; then each of the contract's three headers compiled after the kit's `ntddk.h` on MSVC 6.0 with the Windows 2000 DDK and with the NT 4.0 DDK and on WDK 7.1 for amd64, and with no kit header on MSVC 6.0 and Open Watcom 2, with a copy carrying a planted clash that must fail on every leg, task 1.2), `scripts/test-cdrom.ps1`, `scripts/test-midi.ps1` (the MIDI 1.0 core, with the deliberately broken copies of it it must catch), `scripts/test-video.ps1` (the video core's pure parts, with the deliberately broken copies of them it must catch), `scripts/test-videofl.ps1` (the webcam front end's request policy, built alone with no kit header, with `uvc98`'s own cases and the deliberately broken copies it must catch), `scripts/test-videosm.ps1` (the webcam's WDM file over the test's own small stream class and kernel, with the deliberately broken copies it must catch, this repository's `rdcutypes.h`; and, where the Windows 2000 DDK (`RDCU_W2KDDK`, else `tools\ntddk`) and the Windows 98 DDK (`RDCU_DDK98`, else `tools\win98ddk-extracted`) are, the file compiled against the 2000 DDK's headers and its external symbols read, a line saying when it was not), `scripts/test-serial.ps1` (the serial core's pure part, its hook and the bridges' modules, with the deliberately broken copies of them it must catch; `-Compiler wdk64` (WDK 7.1's amd64 compiler, `RDCU_WDK71`, else `tools\WinDDK71`) is in its compilers by default; that leg is not a step of the build), each built with MSVC 6.0 and Open Watcom 2 (the HID suite also with plain char both ways); and `scripts/test-uac1.ps1`, the test set's `uac1`, with MSVC 6.0 alone, as at its source, its captures read from a usb-wdm-free clone; `scripts/test-pads.ps1`, the game pad driver, with MSVC 6.0 and Open Watcom 2, its INF check, and its simulator's test where WDK 7.1 is (`RDCU_WDK71`, else `tools\WinDDK71`; a line says when it was not run). `scripts/test-plat.ps1` tests the platform answer, `src/common/rdcuplat.c` (record 0021), with MSVC 6.0 and, where `RDCU_WDK71` or `tools\WinDDK71` holds WDK 7.1, for amd64 too. `scripts/test-cardrd.ps1` tests the card readers' first step, the block command check `src/common/rdcuscbk.c` and the medium change watch `src/basic/storage/rdcumscw.c` (record 0022, section 9), with MSVC 6.0, Open Watcom 2 and, where `RDCU_WDK71` or `tools\WinDDK71` holds WDK 7.1, for amd64, with the deliberately broken copies it must catch. `scripts/test-rtsx.ps1` tests the Realtek USB card readers, `src/manufacturer/storage/rtsxusb`, their cards target units of the storage unit core, on a fake reader (record 0022, section 14), the same way, at the driver images' warning level, with this repository's `rdcutypes.h`. `scripts/test-msfe.ps1` tests the storage front ends' SRB part, `src/basic/storage/rdcumsfs.c` (record 0029, section 4), the same way. `scripts/test-hcwdm.ps1` tests the HID class stand-in's WDM file, its part with no system header, `src/basic/standin/hidclass/rdcuhcwm.c` (record 0023, section 10), with MSVC 6.0, Open Watcom 2 and, where `RDCU_WDK71` or `tools\WinDDK71` holds WDK 7.1, for amd64 too, with the deliberately broken copies it must catch, and compiles its layout check against the WDK 7.1's kernel headers. `scripts/test-ntport.ps1` tests the NT keyboard and pointer port part of the HID class stand-in, `src/basic/standin/hidclass` (record 0032), with MSVC 6.0, Open Watcom 2 and, where `RDCU_WDK71` or `tools\WinDDK71` holds WDK 7.1, for amd64 too, and compiles its layout check against the WDK 7.1's kernel headers. `scripts/test-95port.ps1` tests the HID class stand-in's keyboard and pointer upper side on Windows 95, its part with no system header `src/basic/standin/hidclass/rdcuhc9p.c` over `rdcuhcnk.c` (record 0035, section 3, step 1), with MSVC 6.0, Open Watcom 2 and, where `RDCU_WDK71` or `tools\WinDDK71` holds WDK 7.1, for amd64, with the deliberately broken copies it must catch. `scripts/test-urbad.ps1` tests the URB adapter's pure part, `src/adapt/rdcuclau.c` (record 0031), with MSVC 6.0, Open Watcom 2 and, where `RDCU_WDK71` or `tools\WinDDK71` holds WDK 7.1, for amd64, with the deliberately broken copies it must catch. `scripts/test-mswd.ps1` tests the storage WDM front end, `src/basic/storage/rdcumswd.c`, over the test's own small kernel `tests/host/mswdm`, and the interface a class table matches, `src/adapt/rdcuclwm.c` (record 0029, section 9.6), the same way, with this repository's `rdcutypes.h`; `scripts/test-msnt.ps1` tests the storage upper side on NT 3.1 to 4.0, `src/basic/storage/rdcumsnp.c` with the slot layer built for it, over the test's own small kernel `tests/host/msntk` (record 0029, section 11.10), with MSVC 6.0 and Open Watcom 2 and no amd64 leg, this repository's `rdcutypes.h`, and then runs `scripts/test-msnl.ps1`, the native link export resolver `src/basic/storage/rdcumsnl.c` over synthetic PE32 images with MSVC 6.0 (record 0029, section 11.3), with the deliberately broken copies it must catch. `scripts/test-hidmini.ps1` tests this project's HID minidriver (record 0036, section 2.6): its WDM file `src/basic/hid/rdcuhdmw.c` over the test's own small kernel `tests/host/hmwdm`, and the HID core's USB half for a minidriver, with MSVC 6.0, Open Watcom 2 and, where `RDCU_WDK71` or `tools\WinDDK71` holds WDK 7.1, for amd64, with the deliberately broken copies of both it must catch, each program's run bounded. `scripts/test-msis.ps1` tests the storage upper side to the I/O Supervisor, `src/basic/storage/rdcumsis.c` and its pure part `rdcumsip.c` (record 0034, section 3), over a fake I/O Supervisor and unit core, with MSVC 6.0, Open Watcom 2 and, where `RDCU_WDK71` or `tools\WinDDK71` holds WDK 7.1, for amd64, with the deliberately broken copies of both it must catch. `scripts/test-srnt.ps1` tests the serial front end and its upper side on NT 3.1 to 4.0 (record 0038, section 7): the side's part with no system header `src/class/serial/rdcusrnp.c`, and the front end `rdcusrwd.c` with the NT side `rdcusrnt.c` over the test's own small kernel `tests/host/srntk`, with MSVC 6.0 and Open Watcom 2 and no amd64 leg, with the deliberately broken copies it must catch. `scripts/test-uasfe.ps1` tests the UAS WDM front end (record 0037, section 11): the field map `src/basic/uas/rdcuasfm.c` and the function device and a unit's device over the test's own small kernel `tests/host/uaswdm`, with the deliberately broken copies it must catch, each run bounded. `scripts/test-scsicmd.ps1` tests the SCSI command helpers, `src/common/rdcuscmd.c` (record 0025; task 2.2), with MSVC 6.0, Open Watcom 2 and, where `RDCU_WDK71` or `tools\WinDDK71` holds WDK 7.1, for amd64, with the deliberately broken copies it must catch. `scripts/test-audio.ps1` tests the audio vectors and the merged audio core (record 0017). `scripts/test-printer.ps1` tests the printer core: its pure part, `src/class/printer/rdcuprco.c` (record 0040, section 7), and its engine, `rdcupren.c`, on the fake lower edge bound to the fake host, with its altered copies (record 0040, section 9), and the Windows 98 front end, `rdcuprwd.c`, over the test's own small kernel `tests/host/prnwdm`, with its races on real threads and its altered copies (record 0040, section 10), with MSVC 6.0 and Open Watcom 2, a build warning counted a failure. `scripts/test-prnmon.ps1` tests the printer port monitor's part with no system header, `src/class/printer/rdcuprmp.c` (record 0040, section 11), with the same two compilers and the altered copies of it each built, run and caught, and the monitor's header and the front end's checked to give one interface. `scripts/test-tnet.ps1` tests the CDC-ECM miniport's part with no system header, `src/class/net/rdcutnet/rdcutnep.c` (record 0039, section 7.1), with MSVC 6.0, Open Watcom 2 and, where `RDCU_WDK71` or `tools\WinDDK71` holds WDK 7.1, for amd64, with the deliberately broken copies it must catch. `scripts/test-videofe.ps1` tests the webcam's formats and the YUY2 to RGB24 conversion (`src/class/video/rdcuvdfm.c`, record 0044) and `scripts/test-videopc.ps1` its controls map (`src/class/video/rdcuvdpc.c`, record 0044, section 6), each with the deliberately broken copies it must catch, with MSVC 6.0 and Open Watcom 2. `scripts/test-viewer.ps1` tests the viewer's JPEG marker handling, Huffman table insertion, snapshot outcomes, JPEG rendering and BMP saves with MSVC 6.0, including an altered copy with insertion disabled that must fail (record 0075).
   The Python host suite `tests/host/test_vxd_version.py` exercises the port
   driver version converter. `tests/host/test-vxd-link.ps1` exercises the
   zero-warning, map layout and LE object checks. The worker join suite
   (`python -B tests/host/test-join-platform.py`) compiles the four join
   choices with the platform probe and checks the affected image entries
   and source lists. It uses GCC on PATH (or `--cc` or `CC`) or the usual
   MSVC 6.0 kit (`RDCU_MSVC6`, then `tools/MSVC600` or `tools/msvc6`).
   All three run with or without `-NoImages`.
5. The settings check, `scripts/check-settings.py`, with its `--self-test` and `scripts/test-check-settings.py` (synthetic trees and altered copies); then the keyboard logging check, `scripts/check-keylog.py`, and its `--self-test`; then the still image INF's check, `scripts/check-ptpinf.py --self-test`, which holds `src/class/inf/rdcuptpm.inf` to the sections and values record 0045 reads from ME's `sti.inf`, and checks 38 altered copies of the INF, each of which must fail ([testing/ptp-inf.md](testing/ptp-inf.md)), then the UAS INF's check, `scripts/check-uasinf.py --self-test`, then the RNDIS INF's check, `scripts/check-rndisinf.py --self-test`, then the catalogs the INFs name, `scripts/check-infcat.py --self-test`. Then the arrival checks: `scripts/arrival/snapshot.py`, `scripts/arrival-uas/uas_arrival.py check`, `scripts/arrival-serial/serial_arrival.py check`, `scripts/arrival-midi/midi_arrival.py check`, `scripts/arrival-video/video_arrival.py check`, `scripts/arrival-uvc98/uvc98_arrival.py check`, `scripts/arrival-uvc98/uvc98_flow.py check`, `scripts/arrival-audio/audio_arrival.py check`, `scripts/arrival-test-uac1/uac1_arrival.py check`, `scripts/arrival-pads/pads_arrival.py check`, `scripts/arrival-prn/prn_arrival.py check` and `scripts/arrival-rtsx/rtsx_arrival.py check`, which verify the snapshot evidence and check the arrivals against the retained plans and range maps. They use this repository's own arrival tools (`scripts/arrival` and `scripts/arrival-usbnt`; record 0051).

   The candidate and historical arrival checks require local Git objects
   for the snapshot pinned in `scripts/arrival/candidate_history.py`
   (`39f5a0cf1a979ec1a4601d70a5a31a2d3022bd1e`) and its full
   ancestry, including trees and blobs. The checks use the pinned commit
   regardless of the local ref name. The historical arrivals committed
   after the snapshot are read from the history of `HEAD` and of one
   named ref, `refs/arrival/fd-history`, which points at a commit of the
   pre-squash history that reaches every arrival commit. A clone of the
   squashed release does not have the ref; fetch it from a repository
   that keeps it with `git fetch <repository>
   refs/arrival/fd-history:refs/arrival/fd-history`. The check fails,
   naming the ref and this command, when it is missing. The ref is kept
   with the release and pushed with it by a maintainer: `git push
   <remote> refs/arrival/fd-history`.

6. The driver images, on unless `-NoImages` is given: `scripts/build-hidclass.ps1` (`hidclass.sys`), `scripts/build-hidmini.ps1` (`rdcuhdu.sys`), `scripts/build-srfe.ps1` (`rdcuser.sys`), `scripts/build-msfe.ps1` (`rdcumsc.sys`, which reads rdc-winwdm from `-WinWdmDir`), `scripts/build-pads.ps1` (`rdcupad.sys`), `scripts/build-uasfe.ps1` (`rdcuas.sys`, with `src/basic/uas/rdcuas.inf` placed beside it) and `scripts/build-viewer.ps1` (`rdcucam.exe`), each into `out\images-work\<name>`, and `tests/guests/winwdm/build-rdcusrss.cmd` (`rdcusrss.exe`) where that file is in the tree, and `tests/guests/winwdm/build-rdcuhit.cmd` (`rdcuhit.exe`, `rdcuh16.com`, with MSVC 6.0 and NASM from `RDCU_NASM` or `tools\nasm`) where that file is in the tree, with a `SOURCE.txt` naming the build files. The images, the rig programs (`rdcusrss.exe`, `rdcuhit.exe`, `rdcuh16.com`) and the INF files built with them are collected into `out\images\<arch>` (`x86`, `amd64`) with `out\images\manifest.txt`, one line for each file: architecture, name, size in bytes, SHA-256 and set (header `# arch name bytes sha256 set`). The set is `basic`, `class`, `manufacturer` or `test`, from an explicit image-name table; an image without a row fails collection naming it. Storage, HID and the HID stand-in are basic; UAS, serial, audio, MIDI, video, printers and class INF-only packages are class; game pads and manufacturer INFs are manufacturer; rig programs and drivers of src/test are test. Under the maintainers' two-zip decision, the first zip has the Windows host drivers, basic drivers installed by default and manufacturer drivers by the user's choice; UAS is offered in the class tier. This column records the set and does not build release zips. The builders find their kits through the `tools\` fallback, so no environment variable is needed.

The camera viewer builds with `scripts/build-viewer.ps1` using MSVC 6.0.
Before a viewer guest run, the rig's `host-preflight` checks the Brio
usb-host buffer settings against those used by the native video rig.
The build's viewer self-test checks the inherited Brio QMP arguments
without a Windows checkout. The native rig's `selftest --windows <checkout>`
also checks the actual device-add call and attach log.
The image steps of `scripts/build.ps1` collect `rdcucam.exe` in the class
set. To build it beside `rdcuvdu.sys`, run `scripts/build-video.ps1`
separately with MSVC 6.0 and the Windows 2000 and Windows 98 DDKs.

One probe is built apart, not a step of `scripts/build.ps1`: `scripts/build-vcomm-probe.ps1` builds the VCOMM probe of `rdcuser.sys` and its test program (`tests/vcomm-probe`, record 0013, section 7.1) with MSVC 6.0 and the Windows 98 Second Edition DDK (`RDCU_DDK98`, else `tools\win98ddk-extracted`), and holds the image's imports to `tests/vcomm-probe/rdcuser.imports`; its readings on guests are `docs/testing/serial-vcomm-probe.md`'s.

The test set's drivers are built apart too: `scripts/build-test.ps1` builds `rdcuuac1.sys` (`src/test/audio`, record 0015, section 5.5) with MSVC 6.0 and the Windows 2000 DDK (`RDCU_W2KDDK`, else `tools\ntddk`) into `out\test\uac1`, with its INF, and runs the import check on it. The
script compiles `uacwdm.cpp` in a work folder under the build output that holds junctions named `checkout`, `ddk` and `msvc`, with paths relative to it, and removes the folder after the compile. No drive letter is mapped (a mapping lasts for the logon session, and a build that was stopped left one behind); a work folder a stopped build left is removed by the next run (`scripts/linkwork.ps1`). MSVC 6.0 emits the adjustor thunks of that file in an order that depends on the absolute path of its working folder, so two builds' objects may list the same thunks in another order; the thunks are the same and the image's size is the same.

So is the game pad driver: `scripts/build-pads.ps1` builds `rdcupad.sys` (`src/manufacturer/gamepad/rdcupad`, record 0018, section 5) for x86 with MSVC 6.0 and the Windows 2000 DDK, and for amd64 with WDK 7.1 (`RDCU_WDK71`, else `tools\WinDDK71`), into `out\manufacturer\gamepad`, with its INFs; it reads the Windows 98 Second Edition DDK's import libraries (`RDCU_DDK98`) and runs the import check on both images. `-Tools` builds the guest tools of `tests/pads`.

So are the URB adapter's kernel part and the WDM host (`src/adapt/rdcuclaw.c` and `rdcuclwh.c`, record 0031, section 12): `scripts/build-urbad.ps1` compiles them, with the pure part, for x86 with MSVC 6.0 and the Windows 2000 DDK (`RDCU_W2KDDK`) and for amd64 with WDK 7.1 (`RDCU_WDK71`, else `tools\WinDDK71`), and links each into `rdcuclwk.sys`, an image for the import check alone, never packaged, into `out\adapt-wdm`; it reads the Windows 98 DDK's import libraries (`RDCU_DDK98`), runs the import check on both images, and compiles altered copies of the numbers the kernel part checks against the kits, each of which must fail. It reads this repository's `rdcutypes.h`.

So is the storage front end's image (record 0029, section 9.5): `scripts/build-msfe.ps1` compiles the front end `src/basic/storage/rdcumswd.c` with the unit core, `src/common`'s `rdcuclut.c`, `rdcuclsx.c`, `rdcuscmd.c` (record 0025, section 7) and `rdcuplat.c` and the URB adapter and WDM host of `src/adapt`, and in the x86 image the NT side `rdcumsnp.c` with `rdcumsns.c` and `rdcumsfs.c` (record 0029, section 11) and the I/O Supervisor side `rdcumsis.c`, `rdcumsip.c` and `rdcumsiv.c` with `rdcumscw.c` (record 0034), the x86 image compiled with `RDCUMS_WD_IOS`, with the same kits and flags as `scripts/build-urbad.ps1`, links each into `rdcumsc.sys` (x86 and amd64) in `out\msfe-wdm`, not packaged, checks the PE headers, reads the Windows 98 DDK's import libraries, runs the import check on both images and holds the x86 imports to `scripts/imports/winwdm-surface.exports`, the names both of rdc-winwdm's loaders give, and, where an rdc-winwdm checkout is found (`-WinWdm`, else `RDCU_WINWDM`, else `..\rdc-winwdm`), to what its `WINWDM.386` supplies (a line says when that check was not run). Beside the x86 image it builds the side's port driver file `rdcumsio.pdr` (`rdcumsio.c` and `rdcumsib.c`, record 0034, section 2.12) with MSVC 6.0's compiler and `LINK /VXD`, and checks from its LE header that it imports no module and exports its DDB alone.

For the storage and UAS PDRs and the RDCUMSBV probe, LINK 6.00.8447 uses
the VxD module name for the initial output. The build rejects linker
warnings and checks the map and LE table for code, writable data, and
constants in three preloaded, nondiscardable objects. The PDR links move
to .le before the version resource is appended. See
[record 0080](design/0080-vxd-links-without-ignored-warnings.md) and the
[host readings](testing/vxd-link-equivalence.md).

So is this project's HID minidriver (record 0036, section 2.6): `scripts/build-hidmini.ps1` compiles its WDM file `src/basic/hid/rdcuhdmw.c` with the HID core's three files, `src/common`'s `rdcuclut.c` and the URB adapter and WDM host of `src/adapt`, for x86 with MSVC 6.0 and the Windows 2000 DDK, links `rdcuhdu.sys` in `out\hidmini-wdm`, not packaged, checks the PE headers, holds each kernel and HAL import to the Windows 98 DDK's import libraries and to `scripts/imports/winwdm-surface.exports` with `ZwWaitForSingleObject` named beyond it, its one `hidclass.sys` import to the stand-in's export, and runs the import check on it.

So is the serial front end's image (record 0038, section 7): `scripts/build-srfe.ps1` compiles the front end `src/class/serial/rdcusrwd.c` with the serial core, the bridges' modules of `src/manufacturer/serial` and their list `rdcusrml.c`, `src/common`'s `rdcuclut.c`, `rdcuclsx.c` and `rdcuplat.c` and the URB adapter and WDM host of `src/adapt`, and in the x86 image the NT side `rdcusrnt.c` with `rdcusrnp.c`, with the same kits and flags as `scripts/build-msfe.ps1`, links each into `rdcuser.sys` (x86 and amd64) in `out\srfe-wdm`, not packaged, checks the PE headers, reads the Windows 98 DDK's import libraries, holds each x86 import to `scripts/imports/winwdm-surface.exports`, and runs the import check on both images.

So is the MIDI front end's image (record 0020, section 7.6): `scripts/build-midi.ps1` compiles the PortCls file `src/class/midi/rdcumdwd.cpp` (C++, `/GR-`) with its glue `rdcumdwg.c`, the MIDI engine and pure part and the URB adapter and WDM host of `src/adapt`, with the same kits and flags as `scripts/build-msfe.ps1` and the version resource `rdcumidi.rc`, links each into `rdcumidi.sys` (x86 and amd64) in `out\midi-wdm` with `rdcumidi.inf` beside it, not packaged, checks the PE headers, reads the Windows 98 DDK's import libraries (its PORTCLS library among them), and runs the import check on both images; MIDI is for Windows 98 Second Edition and later, so the image is not held to rdc-winwdm's surface. Its glue's host test is a leg of `scripts/test-urbad.ps1` (`tests/host/rdcumdwt.c`).

So is the HID class stand-in: `scripts/build-hidclass.ps1` builds `hidclass.sys` (`src/basic/standin/hidclass`, record 0023, section 10) for x86 with MSVC 6.0 and the Windows 2000 DDK, with this repository's `rdcutypes.h`, into `out\basic\standin`; it checks that the image exports `HidRegisterMinidriver` alone, that each import is declared by the Windows 98 Second Edition DDK's import libraries (`RDCU_DDK98`) and is one both of rdc-winwdm's loaders give (`scripts/imports/winwdm-surface.exports`), and runs the import check on it.

So is the printer port monitor (record 0040, section 11.3): `scripts/build-prnmon.ps1` builds `rdcuprmn.dll` (`src/class/printer`: `rdcuprmn.c`, its part with no system header `rdcuprmp.c` and the pure part `rdcuprco.c`) with MSVC 6.0, the compiler's own `windows.h` and `winspool.h` and the Windows 98 DDK's `WINSPLP.H` (`-Ddk98`, else `RDCU_DDK98`, else `tools\win98ddk-extracted`, `tools\win98ddk` or `tools\win98ddk-extracted-urb32`), linked `/DLL /NODEFAULTLIB /ENTRY:DllEntryPoint` from `src/class/printer/rdcuprmn.def` with no C run-time, into `out\prnmon`; it checks the PE headers, that the exports are exactly `InitializeMonitorEx` and `InstallMonitor`, and the imports against `scripts/imports/rdcuprmn.imports` with `check-imports.ps1 -Dll -NoFloors`; `-Trace` builds its log flavour.

The release version comes from the four components in src/include/rdcuver.h.
Run python scripts/release_version.py --sync-infs after changing them to
regenerate the numeric versions in the INF templates. The templates keep
@DRIVERVER_DATE@ for staging. Builds stamp the date and version through
scripts/driverver.ps1. Set RDCU_DRIVERVER_DATE (MM/dd/yyyy) to supply the
cut date across all repositories. Without an override this repository
uses the local build date. The normal build checks the source resource,
INF and driver stamps and verifies that staged DriverVer values carry the
expected date and version. With images enabled, the build runs
`scripts/check-image-version.py` on the storage and UAS build outputs
under `out/images-work`, including `rdcumsio.pdr` and `rdcuasio.pdr`,
before collecting the images. The image manifest lists `rdcuas.sys`,
`rdcuas.inf`, `rdcuasio.pdr` and `rdcuasio.inf` in the basic set.
The release image version check also requires
`FILESUBTYPE` `VFT2_DRV_SOUND` (`0x9`) in `rdcuaud.sys`, `rdcumidi.sys` and
the `rdcuuac1.sys` test driver.

`scripts/build.ps1 -SelfTest` also checks missing-file diagnostics and manifest sets and rejection of unknown images. It shows that it stops: a step that fails ends the run and no later step runs, and a non-ASCII byte planted in a scratch tree stops a build at its text check before its next step.

### Review mode

Use `scripts/build.ps1 -Review` for quick checks during review. Use
`-ShowPlan` with it to see the compiler family and the altered-copy
mode of each host suite. Review mode is never the gate.

Review mode alternates between MSVC 6 and Open Watcom for host suites
with a compiler list. It starts with MSVC 6 and records the last choice
in `out/review-rotation.txt`. Use `-ReviewCompiler msvc` or
`-ReviewCompiler ow` to choose a family without updating that file.
The plan also advances the rotation unless you force a family.
Entries for other compiler families in a suite's list, such as WDK x64,
are kept. Suites with a fixed toolchain and driver image builds still
use their configured toolchains.

All unaltered host tests run. A suite that supports `-NoMutants` gets the
switch when none of its named paths, its own script or the shared code
and test machinery changed. Checks, arrival checks and self-tests run
as usual.

The changed paths come from the diff against the merge-base of HEAD
with `0.2.0.0` (or `main` if that branch is absent), the diff against
HEAD and the untracked files Git does not ignore. Use `-ReviewBase <rev>`
to compare directly against another revision, or `-ReviewFiles <paths>`
to supply the changed paths without querying Git.

Run the gate with `scripts/build.ps1` and leave `RDCU_REVIEW` unset.
The gate refuses to start when that variable is set.

## The checks

Each check also runs on its own and has a `-SelfTest` that plants faults.

- **Text** (`check-text.ps1`; task 0.4): every tracked file, and every file not yet added that `.gitignore` does not exclude, is ASCII with CRLF, with no control byte other than TAB, CR and LF (`AGENTS.md`, "Commits and tracked text"). Documents count as source (maintainers: "Docs count as source"). Each fault is named with its offset, line and column. The script is written for this repository; it copies no other repository's.
- **Imports** (`check-imports.ps1`; tasks 0.4 and 0.10): a scaffold for the WDM binaries. Each `*.sys` under `out\bin` is read as a PE image (PE32 and PE32+) and may import only what `scripts\imports\<binary>.imports` lists (one `module!function` per line), and every import must be one that `win98-first.exports` and `win98-second.exports` there both list: the exports of Windows 98 first edition and of Second Edition (the rule of `AGENTS.md`; maintainers: "INFs come; check 98 first edition too"). With no binary under `out\bin` the check passes, as there is nothing to check. With a binary and no list, or no export lists, it fails: the lists are task 0.10's work, the kernel's modules and `portcls.sys` made so far (`scripts\imports\README.md`), made from the Windows 98 DDK libraries and the systems' files, and a binary is not passed for lack of them. A VxD is an LE image with no import table and is not read here. `-Dll` reads the `*.dll` images of `-BinDir` instead, and with `-NoFloors` holds each to its own list alone: a user-mode image's modules are no kernel's, so the two Windows 98 export lists do not apply, and its list is the check, as `usbndis5.measure` is for the test miniport's (roadmap question 725); `scripts/build-prnmon.ps1` reads the printer port monitor's this way. `-ExactExe <file>` checks one user-mode executable and requires every listed import and no additional imports, without applying the kernel export lists. `scripts/build-viewer.ps1` uses it for `rdcucam.exe`.
- **Lists** (`check-lists.ps1`) checks task numbering and status summaries against both roadmap files and runs the provenance check. The default check and `-Lint` require `-Root` to be in a Git work tree. The build runs the separate lists lint step with `-Lint -Strict` so stale question status fails the build.
- **Build-input pin provenance** (`check-provenance.ps1`) requires the standalone sentences "Keep all build-input pins." in `AGENTS.md` and "Build inputs retain their pins." in `docs/legal-provenance.md`. Add details in a separate sentence. The pin scan reads working copies of tracked files only. It rejects the retired MSI pin anywhere and a 40-hex commit ID within 120 characters of the MSI repository name in the same paragraph. The build runs `-SelfTest` with the other check self-tests.
- **Suites** (`check-suites.py`; task 2.3): each PowerShell host test in scripts/ or tests/host/ and each Python host test in tests/host/ is a step of `scripts/build.ps1`, entered using `Script-Step` or `Python-Step`, or is named in the check's `NOT_A_BUILD_STEP` with its reason. The steps are not read from the script's text but from PowerShell: `scripts/build.ps1 -ListSuites` builds the table of steps exactly as a build does, goes through the steps as a build does but starts no program: `Invoke-Native`, the one place the build starts one, prints `suite: <script>` instead for a script of scripts/ or tests/host/ it would start as `-NoProfile -ExecutionPolicy Bypass -File <path>` with this PowerShell, or as `python -B <path>` for a Python test in tests/host/ (with and without `-NoImages`; a suite counts when both list it), so what counts is what the build would execute; a call written in a comment or a string, kept in a variable or an unused array, in a block nothing invokes, in a table that is replaced or filtered, a step skipped or its block replaced before it is run, or a closure replaced in a pipeline is not a step. A script that either listing names and that is not there fails the check, and a reason for a script that either build runs is stale. Names are compared as the file system compares them. The check needs PowerShell on `PATH`; its `--self-test` runs on altered copies of `build.ps1` and needs it too. The check fails when a test script is neither a step nor named, when a reason is empty or stale (it names a step, or a script no longer there), and when a step names a script that is not there. Its `--self-test` plants each of those faults in a synthetic tree of its own, and a clean tree that must pass. It runs after the kit fallback check, so a built unit's suite cannot stop running unseen.
- **Still image INF** (`check-ptpinf.py`; record 0045, sections 3, 4 and 7): `src/class/inf/rdcuptpm.inf` is ASCII with CRLF, has the one model for `USB\Class_06&SubClass_01&Prot_01` with the shape of ME's `kdk2x0.inf` (`Include=sti.inf`, `Needs=STI.PTPUSBSection`, its values and events from ME's sections), names no file and no registry value of its own, and has no `.Services` section. The sections and values it is held to are the read of ME's `sti.inf` recorded in record 0045, SHA-256 `e3b413f0796a11c482ab26e1e8ca514e9b4ecd93f5b3e8151acfa3795d260f64`; no file of Windows is read. `--self-test` applies 38 altered copies, each of which must fail.

- **UAS INFs** (`check-uasinf.py`; records 0052 and 0085). The check reads `src/basic/uas/rdcuas.inf` and the lab-only `src/basic/uas/lab/rdcuasmp.inf` as ASCII with CRLF. Each shipped models section holds one own-IOS class match. The lab INF holds one Windows Map class match in [UasModels] and none in [UasModels.NTamd64]. The check verifies the common install section references, hardware settings, string keys, DriverVer date token and amd64 catalog directive, then checks that the shared sections agree. `--self-test` applies altered copies of both INFs and requires each to fail.
- **RNDIS INF** (`check-rndisinf.py`; record 0100): `src/class/inf/rdcurnds.inf` is ASCII with CRLF, its six decorated model sections list the RNDIS class ids with their protocol (02/02/FF, E0/01/03, EF/01/01 and EF/04/01, the last not on Windows 7) and nothing else, and its install and service sections hold their `Include`, `Needs` and other directives exactly once, Windows 7's three media directives at their values. Each of 21 devices, a device descriptor and its configurations in index order, is named five ways: by Windows' own hub and `usbccgp.sys` (default enumeration), by rdc-usb-windows's `rdcuxhci.sys` and `rdcuehci.sys` as they are, and by both as record 0100, section 4 would have them. The ids each way are compared with ids written down as literal strings before any line is matched. RNDIS devices must be bound each way that is read, but the gap the record names; CDC-ACM and CDC-ECM devices, the 0525:A4A2 device with ECM first among them, none. Section names are read without case and same-named sections merged, and a section the INF does not hold fails. `--self-test` applies 29 altered copies of the INF and 17 of the devices, the models' switches and the id formatter, each of which must fail for its own reason; `--write-fixtures DIR` writes the devices as JSON ([testing/rndis-inf.md](testing/rndis-inf.md)).
- **The INFs' catalogs** (`check-infcat.py`): every INF of `src/` that installs a `.sys` on 64-bit Windows (`rdcuas.inf`, `rdcuaud.inf`, `rdcumidi.inf`, `rdcupadx.inf`, `rdcumidm.inf`; the lab-only `src/basic/uas/lab/rdcuasmp.inf` carries the same directive for `rdcuas.cat`) names its 64-bit catalog with `CatalogFile.NTamd64` alone, as rdc-usb-windows's `make-packages.ps1` and `sign-test.ps1` require, and no INF names a catalog for x86 or, installing no `.sys`, any catalog (that repository's question 44). `--self-test` applies 7 altered copies, each of which must fail.

### Reuse of test programs

While a change is iterated on, a host test is not built again when its inputs are unchanged. The reuse is for iteration only: a result that is recorded comes from a run that builds every test, each script's `-Rebuild` or `RDCU_REBUILD=1` in the environment, and `scripts/build.ps1`, the final check, sets `RDCU_REBUILD=1` for all its steps. A newly built program is a new file, which the build host may hold for minutes before it runs, and MSVC 6.0 and Open Watcom stamp the build time into every image, so a rebuild of an unchanged test costs that wait again.

So each of `scripts/test-hid.ps1`, `test-uas.ps1`, `test-contract.ps1`, `test-cdrom.ps1` and `test-serial.ps1` writes, beside each test image, a stamp: a SHA-256 over the bytes of the test's sources and of every file they include, whatever its name, followed through each file it includes in turn; a quoted include is looked for beside its includer, beside each file that encloses the includer (as MSVC looks), in the compiler's working folder, in the include folders and in the folders of every `*_INCLUDE` and of `INCLUDE`, an include in angle brackets in the working folder and those folders, and every file found in any of them is stamped, so the one the compiler takes is among them in either compiler's order (a quoted include found nowhere adds every file of the folders it was looked for in, the system folders aside); the bytes of every file in the compiler's folder and the toolchain's other folders on its `PATH` (its passes, linker, DLLs and configuration files), for Open Watcom also `binw` and everything under `lib386`; the bytes of every file in the folders of `LIB`; the compiler's path and working folder, the variables that steer the compiler and linker (`INCLUDE`, every `*_INCLUDE`, `LIB`, `LIBPATH`, `CL`, `_CL_`, `LINK`, `WATCOM`, `WCL`, `WCL386`, `WCC`, `WCC386`, `WLINK`, `FORCE`) and the command line. Every file is read again for every stamp; nothing is remembered between stamps. The mutants of `test-uas.ps1` are sources of their own and are reused only when their text is the same.

A test gets no stamp, and is built every time, when what it reads cannot be known from that scan: an include of a macro (`#include NAME`); a preprocessor line the scanner does not read with confidence as an include (a comment between `#` and `include` or before the name, a trigraph or digraph for `#`, `#import`, `#include_next`, `#pragma include_alias`; line splices are joined first, as the preprocessor joins them); a response file (`@file`) or a forced include (`/FI`, `-fi=`) in the command line or in a variable that steers the compiler; a `FORCE` variable.

When the image and a stamp that matches are there, the test is not compiled or linked and the image is run, the output saying `reused (inputs unchanged)`; otherwise the test is built as before. The stamp holds the inputs' SHA-256, the image's and the build log's, and a reuse checks all three, so an image or log another build wrote since is not taken for this one. It is written only after a build that made the image, the compiler's exit code 0 and the image written after the build began, so an older image that a failed build could not replace is a failed build and is never stamped; it is written under a temporary name and renamed into place. An image whose stamp does not match is removed before the build. A lock beside the image (`<image>.lock`, opened alone and deleted by the system when its holder ends; one nobody holds is taken over) is held from the reuse check until the test program has finished, so two runners never build or stamp one image at once, and the image a runner checked or built is the image it runs, never one another runner put in its place. `scripts/testcache.ps1` holds the functions; `scripts/test-testcache.ps1` holds their cases, on a stand-in toolchain (each kind of change above, the force switch, `RDCU_REBUILD=1`, each case that gives no stamp, toolchain bytes replaced with their length and time kept, an image or log not the stamp's, the stamp after a failed build, and the lock), which clear `RDCU_REBUILD` and the variables that steer the compiler themselves, and which the build runs as its own step, after the import check.

The reuse's limits, which a recorded run's rebuild does not have: includes are read by a scan of the text, not by preprocessing, so a file named by a construct the scanner does not model, beyond those that give no stamp, is not stamped (an include in a branch never taken is stamped all the same: a rebuild too many, never too few); a file the compiler or linker reads only through its own configuration, outside the folders hashed (a `wlink.lnk` that names another folder, a file named inside a configuration file), is not stamped; a comment before the `#` (`/* c */ #include X`) hides the directive from the scan; a relative include folder is resolved against the folder of the process that stamps, even when the compiler runs in another; a toolchain or header changed while a test is being built may leave a stamp of the bytes read before the change; and every stamp reads the whole of the toolchain's and the libraries' folders, under a second each for MSVC 6.0 and Open Watcom.

### Object reuse

Each build uses a private folder under the build tree's
`out\obj-cache`. Its steps inherit `RDCU_OBJ_CACHE`, and the build removes
its folder on exit. Startup removes only abandoned run folders older
than one day. A suite uses the folder named by `RDCU_OBJ_CACHE`
only while the build holds its `active.lock` lease open exclusively.
If a set path has no active lease, the suite prints a note and runs the
ordinary compiler command. With reuse, altered copies can share unchanged
objects across copies and test programs. Each invocation still links its
own image.

For supported Open Watcom invocations, the object key covers the exact
absolute translation unit path, the contents of that file and its
scanned dependencies, the ordered compile options, and the resolved
compiler path and toolchain contents. It also covers the INCLUDE,
*_INCLUDE, LIB, LIBPATH, and WATCOM settings. The kit snapshot includes
the SHA-256 of every DLL in the compiler folder, other files beside the
compiler, and the Watcom and library folders it tracks. Each split
compile uses the resolved driver in an empty private folder under the
cache, with PATH restricted to the compiler folder. The stamp scans
dependencies with that same working folder.

The original whole-program invocation is used for unknown options,
response files, forced include options, a non-directory object output,
ambiguous includes, or nonempty WCC386, WCC, WCL386, WCL, WLINK, FORCE,
CL, _CL_, or LINK. The scan requires literal relative include names
and follows candidates in the relevant source, working, and include
folders. An unresolved include or an angle include absent from the
include folders also disables reuse. A source or scanned header with
`__TIME__`, `__DATE__` or `__TIMESTAMP__` requires a fresh compile.
So does a file with token pasting and `TIME`, `DATE` or `TIMESTAMP`
in its text or joined directly from adjacent fragments. The scan works
on source text. It cannot see tokens assembled indirectly through macro
expansion or inputs consulted only through tool configuration outside
the stamped folders.

A per-key lock covers compilation and publication. The worker recomputes
the key before taking a hit and retries the unit with the new key if the
inputs changed. A wait that reaches one minute allows compilation
without publishing. Scanned files are held open for reading while the
compile runs. A successful compile is stamped again before publishing.
The compiler log is published first and the object last. A hit requires
both files and replays the saved compiler output, with compiler stdout
lines followed by compiler stderr lines.
The fresh link keeps the original input order.

### Altered copies on several workers

Each test image in the driver host suites has a per-run deadline. Set `-TimeoutSec` to change the
suite's unaltered deadline. The default is 300 seconds where the suite had no
deadline of its own. An altered copy normally gets the greater of 60 seconds
and ten times the corresponding unaltered run. The serial suite uses the
elapsed time of its baseline builds and runs. Suites that already set a
specific deadline can still use it. Set `-MutantTimeoutSec` to override the
altered deadlines during an investigation. Each use prints
"investigation bound, not the gate".

The runner puts each program in its own Windows job. Its deadline covers
the job, and termination stops the remaining processes in it. A program
whose job still has descendants ten seconds after it exits fails the run,
even if its own exit code was zero. The wait ends as soon as the job is
empty or the deadline is reached. Timeout
reports give the output paths for that invocation and the image's build
log. An unaltered timeout fails the suite. An altered timeout counts as
caught only when the recipe has `Hang = $true` and names that image in
`HangIn`. The audio core's altered tests use the standard altered-copy
deadline. The unaltered missing-peer probe keeps its 10-second deadline.

Host-test compilers, linkers and resource tools have a 900-second
deadline, configurable with `RDCU_TOOL_TIMEOUT_SEC`. Nested suites have
a separate 7200-second deadline, configurable with
`RDCU_NESTED_TIMEOUT_SEC`. A timeout fails the build and retains the
output log. Using these jobs
inside the build scheduler's job requires Windows 8 or later. The build
scheduler itself requires Windows 10.

Most of a whole build's time goes to the host suites' altered copies, each written, built and run on its own. They are independent of one another: each is built and run in a folder of its own under the suite's output folder, with its own objects, image, build log, and test cache stamp and lock. So each suite runs its copies on several workers at once (`scripts/altpar.ps1`): `-AlterJobs N` on every `test-*.ps1` that has altered copies, and on `scripts/build.ps1`, which hands it to each suite that takes it; when it is not given, half the processors, at least 1 and at most 4; `-AlterJobs 1` runs the copies one after another in the script itself, as before.

Each worker is a runspace of the suite's own PowerShell process, given the script's functions and variables. The environment is the process's: the compilers' variables are set before the copies and left as they are while the copies run, so only the copies of one compiler run together, and the compilers still come one after the other. Each copy runs in a working folder of its own (`altpar\cwd-<n>` beside the copies), so what a compiler or a test program writes in its working folder is its own: Open Watcom's `wcl386` writes its linker directives to `__wcl__.lnk` there. Before starting each MSVC 6.0 compiler child, the worker creates a `tmp` folder inside the copy's working folder (typically `altpar\cwd-<n>\tmp` under the suite's output folder) and sets both `TEMP` and `TMP` in that child's environment. Its linker inherits the same folder. The worker removes the folder after the child finishes, including after a failed compile. The copy's build log and outputs stay in their own folders. No host suite asks for a program database. The printer port monitor's copies (`test-prnmon.ps1`), which were built side by side in one folder, are each built in a folder of their own, whatever the number of workers.

What a copy writes is held until every copy before it has been written, and its verdict (caught, not caught, its build failed, its fragment not found) is handed back in the copies' order; each suite makes its counts and its exit code from those verdicts as before. The output is line for line that of a run one copy after another, but for what a copy prints that depends on the time (a time bound measured from the unaltered run, as in `test-serial.ps1`) and for the test cache's reuse lines while iterating; so the logs and the build's rule (every copy caught) are unchanged. At most N copies run at once, the next started as one ends. A copy that throws stops the suite as it did: no copy is started after it is seen, the lines of the copies before it and its own are written, the programs the copies started (the suite's child processes since the copies began, with their own children, found by up to three sweeps, each stopped only while it is the process found, by its start time, and waited for) are stopped, then the copies' pipelines, and the error ends the script with exit 1. A program still running after that, or a pipeline that has not stopped within 30 s, is named in a warning and left to the end of the suite's process. The limits: a program whose parent had already ended is not found, and a found parent that has ended cannot be told from another process that took its number and ended too. A Ctrl+C is meant to stop the run the same way (not tried). Each suite makes its `-Out` folder a full path, since a worker runs in a working folder of its own.

The suites that bound a test program's run (`test-serial.ps1`, `test-uas.ps1`'s engine copies, `test-hidmini.ps1`) start it with `Start-AltParProgram` (`scripts/altpar.ps1`) instead of `Start-Process`: `Start-Process` opens the process again by its number after starting it, and a program that has ended by then gives no exit code, which these suites took for a failure, so for a caught copy. On 4 workers on a loaded build host this was seen once, a copy of `test-serial.ps1` caught by an empty exit code where the run one after another had caught it by a failed check; `Start-AltParProgram` holds the handle its start gives, and copies the program's output, as bytes, into the same two files while it runs; an output still held open 30 s after the program ended (by a program it started) is an error of the run.

The limits: a copy whose run is bounded (`test-uas.ps1`'s engine copies, `test-serial.ps1`, `test-uasfe.ps1`, `test-printer.ps1` and the others with a time limit) keeps its bound, but with several workers its run shares the processors with the others, so a bound close to a copy's own time is closer; a test program started through `ProcessStartInfo` (`test-printer.ps1`, `test-uasfe.ps1`) runs in the process's working folder, not the copy's; and with more than one worker the test cache's stamp holds the copy's own working folder, so a copy built on several workers is built again by a run one after another, and the other way round (iteration only: the build builds everything). The few copies that are not compiled programs (`test-pads.ps1`'s altered INFs, `test-contract.ps1`'s planted header clash, `test-plat.ps1`'s altered uses, the layout checks of `test-hcwdm.ps1` and `test-ntport.ps1`) run one after another as before. The serial and parallel runs compared are in [testing/altered-copies-parallel.md](testing/altered-copies-parallel.md).

### Steps on several processes

Host suites take most of the build time. The steps that do not depend on one another run at the same time. With `-Jobs N`, `scripts/build.ps1` starts at most N steps at once, each in its own process (`scripts/stepsched.ps1`). The default is 6. With `-Jobs 1`, the build runs each step in plan order. The suites' own altered-copy workers (`-AlterJobs`, above) are separate. With N steps and M workers each, up to N times M compiler processes run. The audit and the comparison of single-process and parallel builds are in [design/0099-parallel-build-steps.md](design/0099-parallel-build-steps.md).

The suites in `scripts/suitelegs.ps1` run as one step per compiler leg.
This lets the legs of a long suite overlap. When they start together, the
longest leg determines the suite's contribution to the critical path.
The parallel scheduler
starts the long suites' legs before the other ready steps. Compilers within
a suite may now start and finish in a different order. The plan and replayed
log still list the legs in the suite's default order, and the gate runs every
default leg. A leg can include several build variants for its compiler.
When adding a compiler to one of these suites, also add it to the table in
default order. `scripts/test-review.ps1` fails if the table, plan or gate
invocations diverge from the suite's default.

Each step is one of two kinds:

- Serial (S): it starts when every step before it has ended, and every step after it starts when it has ended. These are the setup check (it removes the image work folder), the scheduler self-test, the two image version checks, the collection of the images and the DriverVer check of the staged INFs (each reads what the image builds wrote), and every step whose exact name is not on the parallel list in `scripts/stepsched.ps1`: a step added to the build, whatever it is called, runs as before until it has been audited and its name listed. A serial step runs in the build's own process, where a build one step after another runs it, so what it writes and any error it throws are the build's own.
- Parallel (P): it starts when the last serial step before it has ended, whatever the other parallel steps do: the self-tests and checks, the host suites and the arrival checks, the driver image builds and the rig programs. The record names what each writes: a folder of its own (`out\<name>-test`, `out\images-work\<name>`), the temporary folder the build gives it, or a temporary folder with a name of its own; the camera viewer rig's self-test also keeps the simulator file it materializes in `out\arrival`, which no other step uses; the rest only read the source tree and the Git history. A host suite that starts another suite gives it a subfolder of its own. For example, each storage SRB leg passes its compiler selection to the nested WDM suite, and the serial suite's MSVC leg runs the nested upper-side check.

`build.ps1 -ShowPlan` prints the kind, prerequisites, start weight and name of every step and runs nothing.

Each parallel step runs as `build.ps1 -RunStep <number> -StepLog <file>`. The scheduler creates the worker suspended with its job object in the Windows job-list attribute, then resumes it. The scheduler creates and assigns the suspended worker separately only on hosts older than Windows 10 (as reported by `RtlGetVersion`) or when attribute sizing, initialization or update returns `ERROR_NOT_SUPPORTED`. On Windows 10 or later, other attribute errors, including `ERROR_INVALID_PARAMETER`, and any error from extended process creation stop the build before a worker starts. Killing the scheduler between those calls can leave a suspended worker on that fallback path. The worker uses a separate console code page, so setting UTF-8 leaves the caller's console alone. If assignment or resume fails, it terminates the suspended worker and waits for it to exit. If termination cannot be confirmed, the build reports both errors. The worker starts in the caller's PowerShell working folder with its own `TMP` and `TEMP` and with `GIT_OPTIONAL_LOCKS=0`. After applying defaults, the build makes `WdmFreeDir`, `WinWdmDir` and `TextRoot` absolute once, before exporting the environment or constructing the step table. Setup, serial steps and workers use the same paths. The caller's relative paths use its PowerShell location. Root-relative paths use the current drive, and drive-relative paths, including bare drive names, use that drive's remembered location. Worker arguments go directly to the process with C runtime quoting. The rig steps pass the script, compiler, output and NASM paths in temporary `RDCU_RIG_SCRIPT`, `RDCU_RIG_VC`, `RDCU_RIG_OUT` and `RDCU_RIG_NASM` environment variables so `cmd.exe` preserves percent signs in the values. The batch files still accept positional arguments when run by hand.

The worker renders PowerShell records, including the `WARNING:` prefix, into the same UTF-8 capture as its stdout and stderr, without a BOM. The worker's console uses code page 65001 and sets `PYTHONIOENCODING=utf-8` and `PYTHONUTF8=1` for Python children. PowerShell decodes piped native output as UTF-8 in a worker. Other tools can emit text in an ANSI or OEM code page. For example, OEM bytes copied by `cmd.exe type` display as their original characters in a serial build using that OEM page, but invalid UTF-8 bytes display as replacement characters in a worker. The comparison used saved ASCII logs. The corresponding steps had the same pass or fail results, with the diagnostic differences listed in the testing note. UTF-8 mode also makes UTF-8 the default encoding of files and text pipes a Python child opens without naming one; the build's Python names its encodings or reads ASCII, so its steps read the same in both modes. Replay treats LF and CR LF as line endings, preserves bare CR and blank lines, and adds a host line break to a final unterminated line. Serial steps use the build host's native stream handling. The scheduler prints each step's header and its full output once, in step order, after it and all earlier steps have ended. Among ready steps, the largest start weight goes first. The first failed step in step order ends the run. A parallel step's uncaught error is saved beside the capture in `.err` and rethrown after the step's output as its text and position, with exit 1. Uncaught errors from serial steps go directly to the build host.

A step ends when its worker and descendants have exited. The scheduler terminates descendants still running ten seconds after the worker exits. On every way out, including Ctrl+C, it checks job termination and accounting and closes the process and job handles. If a job cannot be terminated or shown empty, the build exits 1 and reports where it kept the scheduler files, even when all steps passed. Killing the build process closes the jobs and ends the processes assigned to them. `-StepTimes <file>` writes the seconds and exit code of each finished step in parallel runs. Open Watcom runs in the image's own folder because it writes its linker directives in the working folder.

Two scripts named for import checks differ: the standalone `scripts/check-imports.ps1` step scans `out\bin`, which a build does not fill (it passes while nothing is there), and each image builder runs the same script on the images it builds, inside its own step.

`scripts/test-stepsched.ps1` runs as a serial barrier so its fixtures can use the full worker allowance. The build passes its own `-Jobs` as `-Workers`. The standalone default is 2. The suite uses Open Watcom for the CD/DVD relative output case. Standalone host suites that use Watcom resolve `-Out` against the caller's PowerShell filesystem location before constructing paths. The suite measures the combined peak and skips overlap cases that require two workers when only one is allowed. It checks the real build plan, ordered replay, path handling, failure and interruption cleanup, and the audio builder's junctions.

The audio builder (`scripts/build-test.ps1`) runs separately. A later run can remove a work folder when a complete, readable `owner.txt` identifies a process that has exited. The sweep skips junction and symlink roots. Cleanup unlinks only the known junctions and deletes only `owner.txt` and `uacwdm.obj`. It reports unexpected entries and keeps the folder. A failed creation rolls back the folder and entries it created.


## How tests are run

The codegen part of `scripts/test-audio.ps1` compiles the audio modules it lists directly with MSVC 6.0 at `/O1`, `/O2` and `/Ox`, using `/W4 /WX`.

Host test builds reject compiler warnings. See [host suites with warnings as errors](testing/host-warnings.md) for the compiler flags and the log checks.

The host suites build each test as a console program with each compiler's own C library (a host test is not driver code), against the fakes of this repository's `tests/host`, and run it; the build fails when a build or a run does. The reading is "built and run on the build host", nothing more. Test records of runs are kept in `docs/testing/`, and a reading on an emulator is called that.
