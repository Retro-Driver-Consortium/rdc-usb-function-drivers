# The UAS units on Windows 98 and ME, on the build host

What was run for design record 0047 (task 4.6: the storage unit core over the UAS engine, and the I/O Supervisor side's second build in the UAS image), on the build host: no guest, no machine, no emulator, no device. For the later single-disk guest readings on Windows 98 SE and ME, see [the UAS front-end test record](uas-front-end.md#guest-readings-task-47-r). Sources: this branch at `eb0d16c`, at the working files' bytes (CRLF):

| File | SHA-256 |
|---|---|
| `src/basic/storage/rdcumsun.h` | `84ec45b75db169b49eede18427099c793b1304a85f5266a698cbf1dc2b3a267d` |
| `src/basic/storage/rdcumsco.c` | `28175ca8152121540bbe1228ebd1dbf2f27bfd9558b915a6d2f81de2abe11ca2` |
| `src/basic/storage/rdcumsib.h` | `75104dd124770481455564cd5a90bbc690d4824e6d2d8f11c91496d72e8fed08` |
| `src/basic/uas/rdcuasmu.c` | `257112bb520cad14e04b2a5209d83fd6e506ba429a455ff0e777603e7e22eed5` |
| `src/basic/uas/rdcuasmu.h` | `fa965d817b0368e470cb2641b6e6ed8d2d3be0d0080e74b9f425a07578861e4e` |
| `src/basic/uas/rdcuasfv.c` | `fdecd3a66653e55ccd461dd530a456f905c89b9a47c5828d8117522909f4198d` |
| `src/basic/uas/rdcuasfd.c` | `bd5872ff3a4f83573e3299a260926b267a24e9efe06987b3af8f94e0c88fd1df` |
| `src/basic/uas/rdcuasfe.h` | `4ad98e42a9d591e0ab9d241c28f9e0ed45bc5b36d56358bffcc1364df5a192b8` |
| `src/basic/uas/rdcuasio.def` | `0e729af55da3a2df53fea250174dccc0645456ac15e972bf0adad4bfc98b8380` |
| `src/basic/uas/rdcuasio.inf` | `6e10c6f338f46a2e41924223a73f0fea26b0f0e7ce793d555911c2ede4895bbf` |
| `src/adapt/rdcuclwh.c` | `7975233ccad7aa2a34ad6d699edc5b5a0e4852602d09614bfea058b29a50f56f` |
| `src/adapt/rdcuclwh.h` | `e5a00d9f96d10863e6c7d34fb81b05e5d5255fdcfd1214bdb5758055ccc6c866` |
| `tests/host/rdcumsxt.c` | `21526227a0b81dd24522b65e5ce9e5d143d1fabce50cfb8ce29ffced77e626d3` |
| `tests/host/rdcuasmt.c` | `45573f6bad16146cadab53f6540d3092942c1a77ea89258baa252efaae54ad72` |
| `tests/host/rdcumsin.c` | `47ae3bd0184aa6637d87281a7a3eab594d0c2fb34aef155a69e12e7785110b78` |
| `tests/host/rdcuclwx.c` | `4dbc73f247ba5d0d7be1a5d6300ab68027e47df3f5084a6ab690735953f9adb1` |
| `tests/host/rdcuaswt.c` | `ae408553eabe6b98d9a90efa8ad519ae233c3cd14c39eabb662e778455278541` |
| `scripts/test-msxp.ps1` | `082cc7f35753e7ca4ddec70b7bbe0602a5d95083da6a31e0cfba526a1e421eba` |
| `scripts/build-uasfe.ps1` | `e6045aa0132031d4498893c836e5c15efc413d682f5c65274a6296acf930d265` |
| `scripts/imports/rdcuas.imports` | `ed4657d4dca53eda80f897101249215d583fa719562675cd8281b6abf3d5fc8c` |

## The runs

One run of each script below at `eb0d16c` (the altered copies of `test-uasfe.ps1` and `test-urbad.ps1` at their final text, whose earlier runs at `5659ad2` are in the next section), every leg built at the run, with MSVC 6.0, Open Watcom 2, the Windows 2000 DDK, the Windows 98 DDK's import libraries and WDK 7.1, and rdc-usb-core's `src/include` at `1fa15d3`; single runs:

| Run | Result |
|---|---|
| `scripts/test-msxp.ps1`, MSVC 6.0 `/W3 /WX` | `rdcumsxt` 113 checks, `rdcuasmt` 93 checks, `rdcumsin` 11 checks without `RDCUMS_IB_UAS` and 11 with it; 0 failures each |
| the same, Open Watcom 2 `wcl386 -w3 -we` | the same counts, 0 failures |
| its altered copies of `rdcumsco.c`'s new lines and of `rdcuasmu.c`, each built into its test with MSVC 6.0 | 45 of 45 caught, 0 timed out |
| `scripts/test-uasfe.ps1`, MSVC 6.0 (its C and `/O2` legs), Open Watcom 2 | `rdcuastf` 73 checks, `rdcuaswt` 3592 checks, 0 failures each |
| the same, WDK 7.1 amd64 | `rdcuastf` 73, `rdcuaswt` 3377 checks, 0 failures |
| its altered copies | 163 of 163 caught, 0 timed out |
| `scripts/test-urbad.ps1`, MSVC 6.0 C and `/O2` (`rdcuclwt` also as C++), Open Watcom 2, WDK 7.1 amd64 | `rdcuclwt` 573, `rdcuclwx` 346, `rdcumsbw` 489, `rdcumdwt` 405 checks on each, 0 failures |
| its altered copies | 78 of 78, the kernel part's 85 of 85, the Bulk-Only proof's 12 of 12, the MIDI glue's 13 of 13 caught |
| `scripts/test-msis.ps1`, MSVC 6.0 (C, `/O2`), Open Watcom 2, WDK 7.1 amd64 | `rdcumsit` 391 checks, 0 failures each; altered copies 123 of 123 caught |
| `scripts/test-mswd.ps1`, the same compilers | `rdcumswt` 1097 checks (amd64 1018), 0 failures each; altered copies 67 of 67 caught |
| `scripts/test-storage.ps1`, MSVC 6.0 and Open Watcom 2 | `rdcumstr` 730, `rdcumstw` 269, `rdcumstl` 294, `rdcumsct` 5851, `rdcumslu` 922, `rdcumsts` 300, `rdcumste` 272 checks, 0 failures each; `rdcumste` one build warning on each compiler (MSVC 6.0: C4101, an unused local at `tests/host/rdcumste.c` 1424, a file this branch does not change) |
| `scripts/arrival/storage_arrival.py check` | 0 failures: the ranges check and every compared file |
| `scripts/build-uasfe.ps1`, x86 (MSVC 6.0, the Windows 2000 DDK) | `rdcuas.sys` 95,776 bytes, SHA-256 `a18a655bd6f5736783ee57b076e380bf882f755402c825d1126ca5a631d71948`; `rdcuasio.pdr` 5,465 bytes, SHA-256 `0c6cec6c427e4eaaebdc308e532916c66bde4f028ccbda71ae4559ee1ed8e821`, a VxD with an LE header, no module imported, its names `RDCUASIO` and `_RDCUMSIO_DDB`; imports within `scripts/imports/rdcuas.imports` and both Windows 98 lists (exit 0) |
| the same, amd64 (WDK 7.1) | `rdcuas.sys` 87,040 bytes, SHA-256 `d9935a0bccd073484645bd6f0da3f8dc54c5d697a3d9c2ed4bcfcb0c20f5150b`, without the side or the unit core; within `rdcuas.amd64.imports` |
| `scripts/build-msfe.ps1` (the storage image, unchanged names) | x86 `rdcumsc.sys` 87,968 bytes and `rdcumsio.pdr` 5,455 bytes, amd64 `rdcumsc.sys` 52,224 bytes; imports within their lists and both Windows 98 lists (exit 0) |

The x86 UAS image's list took three rows at this step, the imports of the storage unit core and the side built into it: `hal.dll!KeStallExecutionProcessor`, `ntoskrnl.exe!ExfInterlockedInsertTailList` and `ntoskrnl.exe!ExfInterlockedRemoveHeadList`; the first build at this step failed its import check on exactly those three, and each is in `win98-first.exports` and `win98-second.exports`.

## Fixes made on the way

- At `5659ad2`, `test-urbad.ps1`'s altered copy `wh-bare-reset` and `test-uasfe.ps1`'s `fd-fv-relations-none` and `fd-fv-request-none` did not build with MSVC 6.0 (C4127, a constant condition, and C4700, at `/WX`), so they were not counted as caught; each was given a condition read at run time. `fd-port-holder-power`'s fragment was found twice in `rdcuasfd.c` once the dispatch's guard for a device with no extension was written, and was made unique. At `eb0d16c` all four are caught.
- The C4761 refusal of `tests/host/rdcumsxt.c` by MSVC 6.0 at an earlier run is fixed (`e8dbc6e`); the run above builds it.

## Read again with the side's two-phase start (record 0034, section 2.15)

At `6cbf155`, after the merge of the side's two-phase start: `rdcuasfv.c` SHA-256 `d352781430254d5f79463e8219974abcd1b5ff1d329b2e3afd80be01532f0611`, `tests/host/rdcuaswt.c` `73da59cf93ba9409aac72191b84aa449c8536686cbd67c9b94b34cc59bb3f7c8`, `scripts/test-uasfe.ps1` `464ef08a9b716459e891dff517ee19b60a14bdf02a9aabd2c8f8a2b8d4261f50`; single runs:

| Run | Result |
|---|---|
| `scripts/test-uasfe.ps1`, MSVC 6.0 (its C and `/O2` legs), Open Watcom 2 | `rdcuastf` 73 checks, `rdcuaswt` 3594 checks, 0 failures each |
| the same, WDK 7.1 amd64 | `rdcuastf` 73, `rdcuaswt` 3377 checks, 0 failures |
| its altered copies, `fv-no-begin` and `fv-begin-failed-kept` among them | 165 of 165 caught, 0 timed out |
| `scripts/test-mswd.ps1`, MSVC 6.0 (C, `/O2`), Open Watcom 2, WDK 7.1 amd64 | `rdcumswt` 1108 checks (amd64 1018), 0 failures each; altered copies 73 of 73, of `rdcumsiv.c` 3 of 3 caught |
| `scripts/test-msis.ps1`, the same compilers | `rdcumsit` 391 checks, 0 failures each; altered copies 123 of 123 caught |
| `scripts/build-uasfe.ps1` | x86 `rdcuas.sys` 95,840 bytes, SHA-256 `14b315e0ee9c9b76997287c1b051fe44e8fc4193dc2fe3d1726bf54beea3a1d6`, `rdcuasio.pdr` the same bytes as above; amd64 `rdcuas.sys` 87,040 bytes, SHA-256 `254df3a97b79ebfdfd77fd8c24f4c1ba9e3e9fc187d33ff5d53986b0cdcafecc`; within their import lists and both Windows 98 lists (exit 0) |
| `scripts/build-msfe.ps1` | x86 `rdcumsc.sys` 88,032 bytes, `rdcumsio.pdr` 5,455 bytes, amd64 `rdcumsc.sys` 52,224 bytes; within their lists (exit 0) |

## Guest readings and remaining cases

- Single QEMU xHCI emulator readings on Windows 98 SE and ME each started one UAS LUN through the I/O Supervisor (`RDCUUAS\IOSDISK`, problem code 0) and passed a 1 MiB copy and compare on E:. The largest I/O was 4 KiB. See [the task 4.7-R guest readings](uas-front-end.md#guest-readings-task-47-r). Task 4.6-R tracks the remaining cases.
- The [Windows ME mixed-storage readings](uas-front-end.md#windows-me-mixed-storage-task-46-r) over QEMU xHCI recorded three mixed I/O passes with two UAS units and a separate Bulk-Only disk, with both IOS port drivers loaded and a drive letter for each disk. Four runs had short Bulk-Only host readbacks with the original BOT binary or its diagnostic build. Still owed over QEMU xHCI on Windows 98 SE: two logical units on one UAS device, each with a drive letter and a file write and readback, and a Bulk-Only disk served by `rdcumsc.sys` alongside one UAS disk, with both port drivers loaded and each disk using its own letter. On Windows 98 SE and ME, delivery of each IOS DCB event to both port drivers remains unverified (record 0047, sections 7 and 8).
- Still owed over QEMU xHCI on Windows 98 First Edition: manually install the RDC xHCI driver and the UAS INFs, then verify one UAS disk through `rdcuasio.pdr` with a drive letter and a file write and readback.
- Staging `rdcuasio.pdr` and `rdcuasio.inf` beside `rdcuas.sys` is rdc-usb-windows's installer's, not made here.
