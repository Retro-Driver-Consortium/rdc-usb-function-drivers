# 0051 - Independent of rdc-usb-core: the core adapter and the glues to rdc-usb-dos

**Status: Agreed under the maintainers' decision on design records used by shipped code (roadmap, "Decided"). The Decided section records the maintainers' decision on repository independence and moving the adapter and glues. The record was written with its code; the decisions it carries out are the maintainers' own ("Decided"). Five questions, roadmap 1180 to 1184, put for decision under the maintainers' standing instruction by their recommended option. Host-only; not visible in a guest.**

**Roadmap:** task 0.18 (new); task 0.5 moved to "Superseded"; question 49 reversed for the core adapter.

Record 0073 retired the WINUSB mirror comparisons described below.

## Decided

What binds this record, decided before it by the maintainers:

- (maintainers: "Make rdc-usb-function-drivers independent of rdc-usb-core, now, for release 1.") **This repository is independent of rdc-usb-core, now, for release 1** (the maintainers' decision): it includes, builds and checks out nothing of rdc-usb-core. This reverses roadmap question 49, which put the adapter over rdc-usb-core here in `src/adapt` (record 0008, section 9), for that adapter only; the adapter over URBs (record 0031) stays here.
- **The adapter over rdc-usb-core goes to rdc-usb-dos** (the maintainers' decision): its contract form `rdcuclad.c`, the twin `rdcuclch.c`, the class binding `rdcuclcb.c`, their headers and their host tests. rdc-usb-dos combines everything, rdc-usb-core and this repository's cores, for the stacks that have no Windows USB stack below them; it pins both rdc-usb-core and this repository's contract, and this repository pins nothing. It does not go to rdc-usb-core.
- **What this repository is** (the maintainers' decision): each driver here has a core, which includes no operating system's header, calls no operating system and asks everything of its host through the class-driver contract, and a Windows portion, the WDM front end on the adapter over URBs. This repository ships compiled driver releases at WDM 1.0. Its cores can be used by other repositories, such as rdc-usb-dos, where a monolithic stack is needed; such a repository combines them with rdc-usb-core itself, the adapter over rdc-usb-core living there, and this repository knows nothing of it.

## 1. What tied this repository to rdc-usb-core

Read at this repository's `dev` before this change, rdc-usb-core's `dev` and rdc-usb-dos's `dev`:

- **Headers.** Every core and front end that includes the contract's lower edge `src/include/rdcuclle.h`, and `src/basic/cdrom/rdcucdif.h`, `src/basic/uas/rdcuasiu.h`, `src/class/video/rdcuvdio.h` and `src/test/net/rdcutnet/rdcutnep.h`, included rdc-usb-core's `src/include/rdcutypes.h`, its fixed-width types. A scan of the dependencies of every `.c` under `src` and `tests` found 112 translation units that reached rdc-usb-core through that header alone and 11 that reached more (below).
- **The adapter over rdc-usb-core and the glues.** `src/adapt/rdcuclad.c`, `rdcuclch.c`, `rdcuclcb.c` with `rdcuclac.h`, `rdcuclch.h`, `rdcuclcb.h`, over rdc-usb-core's `rdcuhost.h`; the storage glue `src/basic/storage/rdcumssg.c` and the HID glue `src/basic/hid/rdcuhdsg.c` and `rdcuhdsg.h`, which bind the cores to a host of rdc-usb-core through them (records 0008, sections 18 and 19, and 0016); and their host tests `tests/host/rdcuclcd.c`, `rdcuclgd.c`, `rdcuclgm.c` and `rdcuclgm.h`, run by `scripts/test-ctadapt.ps1` and `test-ctglue.ps1` over rdc-usb-core's `src/common` and its fake host `tests/host/fakehost.c`.
- **The storage slot layer's header.** `rdcumssc.h` includes `rdcumssn.h`, which included `rdcuclcb.h` for its last block, the storage glue's declarations; through `rdcuclch.h` and `rdcuclac.h` that brought `rdcuhost.h` into the slot layer `rdcumssl.c`, its services `rdcumssv.c` and the NT side `rdcumsns.c` and `rdcumsnp.c`, which the storage and UAS front ends build, though none of them uses a name of it.
- **The HID interface's tail.** `rdcuhdin.h` included `rdcuhdsg.h` unless `RDCUHID_CONTRACT_ONLY` was defined; every file here that includes it defines it, so only rdc-usb-dos used the tail.
- **The scripts.** Every `scripts/build-*.ps1` and `test-*.ps1` took `-CoreDir` (else `RDCU_CORE`, else `..\rdc-usb-core`) for that include folder; `scripts/core.commit` named the commit and `scripts/check-core.ps1` checked it, a step of `scripts/build.ps1` (task 0.5; `docs/build-and-test.md`, "Embedding"). The arrival checks of storage, HID, UAS, CD and DVD and serial loaded rdc-usb-core's `scripts/arrival-usbnt/ranges.py`, ran its `scripts/arrival/strip_compare.py` and `apply_renames.py`, and took the WINUSB 1.4 and WINUSB mirrors from its `external/`.

Who builds the adapter over rdc-usb-core: rdc-usb-dos alone, into `RDCUCORE.BIN` and its host tests, from this repository's checkout at the commit its `src/dos/class.commit` names. rdc-usb-windows and rdc-winwdm build no file of it; the WDM front ends here run on the adapter over URBs and need rdc-usb-core neither at build nor at run time.

## 2. What changes

1. **The types** (question 1180): `src/include/rdcutypes.h` is this repository's own, a copy of rdc-usb-core's with the same name, include guard and definitions, so that no includer changes. A host that builds both includes whichever its include path finds first, and the guard drops the second; rdc-usb-dos checks that the two are equal (its record 0040).
2. **The slot layer's header and the HID interface** (question 1182): `rdcumssn.h` keeps the slot layer's names and loses the storage glue's declarations and its include of `rdcuclcb.h`, including the contract's headers it needs instead; `rdcuhdin.h` loses its tail. The objects of the shipped images are the same before and after (section 4).
3. **Removed to rdc-usb-dos** (the maintainers' decision; question 1182 for the glues): the adapter over rdc-usb-core, the class binding, the two glues, their host tests and the two scripts that ran them (section 1). The storage glue's declarations go with it as a header of rdc-usb-dos's own. The optional Own body moved to rdc-usb-windows (its record 0085 and section 6 below), so this repository includes and builds nothing of rdc-usb-core.
4. **The scripts:** no script reads `RDCU_CORE` or uses a checkout of rdc-usb-core; the image builders keep an unused `-CoreDir` parameter for callers that still pass it; `scripts/core.commit` and `scripts/check-core.ps1` are removed with their build step; `scripts/test-msnt.ps1` stays here (question 1183).
5. **The arrival checks** (question 1181): the three tools of rdc-usb-core they ran are carried here as this repository's copies, and the mirrors are this repository's own `external/`, as rdc-usb-core keeps them.
6. **The documents:** `README.md` and `AGENTS.md` say what this repository is in the words of the maintainers' statement above; records 0008 and 0016 say where their code went; task 0.5 is superseded (question 1184) and question 49 says it is reversed.

## 3. Questions

Questions 1180 to 1184, worded in `docs/roadmap.md`, each put for decision under the maintainers' standing instruction by its recommended option: 1180 the types (section 2, item 1), 1181 the arrival checks (item 5), 1182 the glues (items 2 and 3), 1183 `scripts/test-msnt.ps1` (item 4), 1184 task 0.5 (item 6). Questions 1185 to 1189 are not used.

## 4. Tests

Host-only; not visible in a guest: no code a guest runs changes but by its include path. `docs/testing/independent-of-core.md` records the checks, the host suites on both compilers, the arrival checks, the whole build run from a checkout with no rdc-usb-core beside it, and the comparison of the driver images built before and after.

The results in [the test record](../testing/independent-of-core.md) are 38 passing host suites, 5 passing arrival checks, 12 images equal (10 `.sys` files after zeroing only the PE header `TimeDateStamp` and `CheckSum` and the export or resource directory `TimeDateStamp`, two `.pdr` files byte-for-byte identical), and 76 of 76 whole-build steps passed on the isolated checkout with NASM. The first run passed 73 steps before missing NASM stopped step 74.

## 5. What rdc-usb-dos takes

Its record 0040: the adapter over rdc-usb-core, the class binding, the two glues with the storage glue's declarations in a header of its own, their host tests and the scripts that run them, and the check that this repository's `rdcutypes.h` agrees with rdc-usb-core's. Its `src/dos/class.commit` names a commit of this repository at or after this change, and no longer lists `src/adapt` among the folders it builds from.

rdc-usb-windows's `scripts/build-class.ps1` passes `-CoreDir` to the image builders here; they accept the parameter and read nothing of it until that caller drops it.

## 6. The optional Own body moved to rdc-usb-windows

RDCUMSBV.VXD's optional Own body, its VMM host and pure decisions, its standalone builder and its host suite moved to rdc-usb-windows (the maintainers' decision, its record 0085). rdc-usb-windows builds Own from its pinned rdc-usb-core and rdc-usb-function-drivers checkouts and carries the adapter, class binding and storage glue from rdc-usb-dos.

This repository keeps the probe build and its host suites. It includes and builds nothing of rdc-usb-core.
