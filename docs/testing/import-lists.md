# The import lists against Windows 98 first edition and Second Edition

Roadmap task 0.10: the imports of every class driver checked against Windows 98 first edition as well as Second Edition, by the lists of task 0.4. This record says which images exist, which lists hold them and what each list's head says it lacks. Build-host readings only; no guest; single readings.

## What was read

- **This repository:** the commit this record is added to; the lists in `scripts/imports` (`rdcuuac1.imports`, `rdcupad.imports`, `rdcupad.amd64.imports`, `win98-first.exports`, `win98-second.exports`) and the probe's list `tests/vcomm-probe/rdcuser.imports`.
- **The images:** `rdcuuac1.sys` and `rdcupad.sys` (x86 and amd64) as `uac1-test-driver.md` and `game-pad-driver.md` record them; the VCOMM probe `rdcuser.sys`, built here by `scripts/build-vcomm-probe.ps1` with MSVC 6.0 and the Windows 98 Second Edition DDK (22,016 bytes, the build the script reported: 27 imports, each in `rdcuser.imports`; the build's output and the check's output were not kept).
- **The check:** `scripts/check-imports.ps1` on the probe image with its list copied beside the two export lists, each row cut to its `module!function` (the check reads a whole line as the name, and the probe's list carries a note after each row).

## Readings

| Image | Imports | Held to its list | Held to the first edition's list | Held to the Second Edition's list |
|---|---|---|---|---|
| `rdcuuac1.sys` | 51 | Every row of its list, and each of the list's rows in both export lists (`uac1-test-driver.md`; the rows read again here by comparing the files: 0 missing) | 0 missing | 0 missing |
| `rdcupad.sys` x86 | 27 | The same (`game-pad-driver.md`; the rows compared again here: 0 missing) | 0 missing | 0 missing |
| `rdcupad.sys` amd64 | 22 rows in its list (`game-pad-driver.md` says 23 imports for the image; the difference is not reconciled here) | Its own list; the two Windows 98 lists are not read for it | Not read | Not read |
| `rdcuser.sys`, the VCOMM probe | 27 | `check-imports.ps1` on the built image: "1 binaries within their lists and both Windows 98 floors", 0 failures | 0 missing | 0 missing |

The export lists hold 843 distinct rows (first edition) and 888 (Second Edition); 19 and 20 of them, added after this reading, are `stream.sys`'s (below).

The probe is test code that is never shipped. The import step of `scripts/build-vcomm-probe.ps1` holds the image to `rdcuser.imports` alone, comparing without regard to the case of a function's name; it does not read the two export lists. The probe's list is held to them here, by this reading and not by a step of the build: the step is not made, and the list's format (a note after each row) is not the format `check-imports.ps1` reads.

## What each list's head says is missing

- `win98-first.exports` and `win98-second.exports` hold the kernel's modules (`ntoskrnl.exe`, `hal.dll`, `ntpnp.sys`, `pci.dll`, `ndis.sys`, `scsiport.sys`, `usbd.sys`, `tcpip.sys`) from rdc-usb-windows's gap analysis, `portcls.sys`, `hidclass.sys` and `stream.sys` from the export tables of each edition's own file. Both heads say the other class frameworks (`hidparse.sys`, `ks.sys` and the rest) are not in the lists yet: a driver that imports one needs its names added (roadmap question 253). No image above imports one of them.
- The per-binary lists are made from the images that exist. The WDM front ends of the storage, UAS, HID and serial cores are not built, so no list for them exists.

## The images built again for task 0.10

Each of the seven images below was built again here by its script (MSVC 6.0 linking the Windows 2000 DDK libraries for x86, WDK 7.1 for amd64; the Windows 98 DDK libraries serve the scripts' name checks where they make them), each script ending in `scripts/check-imports.ps1` on its output folder, and each exit 0. Build-host readings, single. The import counts are those of each image's own import table, read from the file; the rows are those of its list in `scripts/imports`.

| Image | Imports (x86) | Rows in its list | Check on x86 | amd64 image |
|---|---|---|---|---|
| `rdcumsc.sys`, storage front end (`build-msfe.ps1`) | 45 | 45 | "1 binaries within their lists and both Windows 98 floors" | 34 imports, 34 rows; "1 amd64 binaries within their lists" |
| `hidclass.sys`, HID class stand-in (`build-hidclass.ps1`) | 39 | 41 | the same line | none built |
| `rdcuhdu.sys`, HID minidriver (`build-hidmini.ps1`) | 33 | 33 | the same line | none built |
| `rdcuser.sys`, serial front end (`build-srfe.ps1`) | 49 | 49 | the same line | 34 imports, 34 rows; within its list |
| `rdcuuac1.sys`, test set (`build-test.ps1`) | 51 | 51 | the same line | none built |
| `rdcupad.sys`, game pads (`build-pads.ps1`) | 27 | 27 | the same line | 22 imports, 22 rows; within its list |
| `rdcuclwk.sys`, URB adapter check image, never packaged (`build-urbad.ps1`) | 30 | 30 | the same line | 28 imports, 28 rows; within its list |

- The amd64 `rdcupad.sys` has 22 imports. The difference noted above (23 in `game-pad-driver.md`) is settled by this reading: the image's table holds 22, equal to the 22 rows of its list.
- `hidclass.sys` has two rows in its list that the image does not import; a list may hold more than its image uses, and the check fails only an import outside the list.
- `rdcuhdu.sys` and `rdcupad.sys` each import one function from `hidclass.sys`, which both Windows 98 lists carry (the stand-in's own export is read by `build-hidmini.ps1` against the stand-in). `rdcuuac1.sys` imports eight functions from `portcls.sys`, which both lists carry.
- No gap was found, so no list was changed and no code was changed.

### What is not held, named

- **The UAS front end:** no WDM image exists (the UAS core is read on the host only), so no list and no check exist for it.
- **`rdcutnet.sys`** (the NDIS test miniport, 23 imports, 15 of them from `ndis.sys`): its build script does not call `check-imports.ps1`, by its own header, since the image is not for Windows 98; its list and `usbndis5.measure` are read by its build. It is a test image, not a class driver, and is named here so the gap is not hidden.
- **The probe's `rdcuser.sys`** (the VCOMM probe of `serial-vcomm-probe.md`) is not built again here; its reading above stands. The serial front end's `rdcuser.sys` is the image of `scripts/imports/rdcuser.imports` now.
- **The WINWDM.386 import check of `build-msfe.ps1`** (the storage front end's x86 image against rdc-winwdm's surface) was not run: the script found no rdc-winwdm checkout beside this worktree and said so.
- **Frameworks beyond the lists:** the heads of the two Windows 98 lists still say `hidparse.sys`, `ks.sys`, `stream.sys` and the rest are not in them; no image above imports one.
- **Drivers that have not arrived or are not written:** the audio core's and MIDI's front ends, video, printers and the other usb-wdm-free kinds (`uac2`, `usbprn`, `uvc98`) have no image; each is held when it is built or arrives.

## What task 0.10 still needs

Its text asks for every class driver. The seven images above are held to both Windows 98 lists (x86) or their own lists (amd64). The task stays open: the UAS front end has no image, and the drivers that arrive from usb-wdm-free, and the front ends of the other kinds, are held when they are built or arrive. A step that holds the probe's list to the two export lists in the build, and the framework lists of `ks.sys` and the others for the first driver that imports them, are the changes it will need; neither is made here. The reading at the class batch's head, below, does not close the task: the batch-head storage images are still to be built.

Since then (record 0044, section 9, step 6): `stream.sys`'s export table was read from the install media and its names added to both lists. Windows 98 first edition's `stream.sys` 4.10.0.1998 (34,480 bytes, SHA-256 `649459e405a6f5ff76198fa4d1934ea31468f26be52d85b99288e07b1a9c4f3a`) in `WIN98/DRIVER20.CAB` of `win98fe-retail.iso` (SHA-256 `d8cc13d94cc749bb2ea55df9e612c4fa989cc132b9873293f498760c8ddbc69b`) has 19 named exports, and Second Edition's 4.10.0.2222 (39,776 bytes, SHA-256 `0e882aefb3eb6b4987fe5846bd458e9943fd5d093c2ca556108e9f0d37b65983`) in `WIN98/DRIVER20.CAB` of `win98se-4.10.2222.iso` (SHA-256 `c048c31e414e3fe4fec1cdbba42c62452f7df5e9f3afd62464823de4def7f584`) has 20, `DllUnload` besides the first edition's 19; the Second Edition's agree name for name with rdc-usb-windows's `docs/gap-analysis/framework-exports.csv`. The lists' heads carry the same facts.

## Read at the class batch's head

The class batch's last stage adds `rdcuprn.sys`, `rdcuprmn.dll` and `rdcuvdu.sys` (record 0040, sections 10 and 11; record 0044, section 16) and changes `rdcuas.sys` (record 0037) and the storage front end's image `rdcumsc.sys`, whose list the pulled-stick answer changed (record 0034, section 2). The UAS images are those left unread when the seven above were read (question 747). All of them are read here, the storage images at the last build of their tree rather than at the batch's head.

The UAS, printer, port monitor and webcam images are the batch's own build outputs, built by their scripts at the batch's last stage; no driver source they are built from changed after them (the batch's later commits are records, tests and build-script changes, and the printer list's two added rows, both of which its image imports). The storage images are not the batch's: they are the last build of the side's tree before its last commits, and no storage image was built at the batch's head. The images are the ones `scripts/build-uasfe.ps1`, `scripts/build-prn.ps1`, `scripts/build-prnmon.ps1`, `scripts/build-video.ps1` and `scripts/build-msfe.ps1` make. The build scripts and `scripts/check-imports.ps1` were not run for this reading; the import tables were read from the images with the check's rules (the module compared without regard to case, the function exactly, ordinals as `module!#n`), and every import held to the binary's list and, for an x86 kernel image, to both Windows 98 export lists. A user-mode DLL's imports are held to its own list alone, as the check's `-NoFloors` does for the test miniport.

| Image | Imports | Rows in its list | Held to |
|---|---|---|---|
| `rdcuas.sys`, x86 | 42 | 42 | Its list and both Windows 98 lists |
| `rdcuas.sys`, amd64 | 37 | 37 | Its amd64 list |
| `rdcuprn.sys`, x86 | 49 | 50 | Its list and both Windows 98 lists |
| `rdcuprmn.dll`, x86 | 27 | 30 | Its list alone (a user-mode DLL) |
| `rdcuvdu.sys`, x86 | 38 | 39 | Its list and both Windows 98 lists |
| `rdcumsc.sys`, x86 (last build of its tree) | 49 | 49 | Its list and both Windows 98 lists |
| `rdcumsc.sys`, amd64 (last build of its tree) | 36 | 36 | Its amd64 list |

- The images' bytes and SHA-256: `rdcuas.sys` x86 55,072 bytes, `905b8348281e0c8d12de81a080ed8737970964f9b7025a97793020957cff1293`; amd64 75,776, `613c60639f66d509f642f41ea90248d1c6dffb53dcd0a1042b3400944bbb4f60`; `rdcuprn.sys` 38,624, `476973199f5c59e5f3f98603dbc426a06ee7e57bbfd357db6a3894e845dcc363`; `rdcuprmn.dll` 20,480, `fb8a794e5ecc2d5a03dd4588ccb2d6e0b8d42492733fe7fde2652953b63d79f4`; `rdcuvdu.sys` 45,376, `ba150c68b50b25d40de6f5fc901ce0d10c3c97504be54fd0e002f5aa173da139`; `rdcumsc.sys` x86 90,592, `da3c464346a2a833708060c5fb9d02f9b2cb767113d2a81c02d789905d961e04`; amd64 50,688, `1a1cacc62b4fa2d5a540548568aae72afff6ef776035cfbe43c71d41c1e762dc`.
- Of the images read, none imports a name outside its list, and no x86 kernel image imports a name outside either Windows 98 list. No gap was found, so no list was changed and no code was changed.
- `rdcuprn.sys` imports both rows added to its list at the batch's last stage, `IoIsWdmVersionAvailable` and `KeDelayExecutionThread`; the row `KefAcquireSpinLockAtDpcLevel` its list also holds is not imported by the image. `rdcuprmn.dll` holds three rows its image does not import, `GetLastError`, `GetWindowsDirectoryA` and `SetFilePointer`. A list may hold more than its image uses.
- The storage images' reading is of the last build of the side's tree before the side's last commits. The batch's own storage images were not built here, so their tables are read at that build and not at the batch's head; the sources changed since the list's last change (the unit core, the I/O Supervisor side and its VxD part) call no name the image did not import, by their diffs, but a source diff cannot establish what compilation and linking emit, and no build confirms the head images' tables. The earlier reading of 45 and 34 imports above is what the image imported before its list gained the rows of the pulled-stick answer; the list now holds 49 and 36.

## Read at the follow-up's head

The storage front end's images, the one reading the class batch's head left unbuilt, were built again at the follow-up's head, commit `ed1c5abc147c73e72f9e185e301622a284af09a5`, by `scripts/build-msfe.ps1`, which ends in `scripts/check-imports.ps1` on its output. The x86 image holds 49 imports, the 49 rows of `scripts/imports/rdcumsc.imports`, and is held to both Windows 98 lists; the amd64 image holds 36 imports, the 36 rows of `rdcumsc.amd64.imports`. Both images pass within their lists ("1 binaries within their lists and both Windows 98 floors"; "1 amd64 binaries within their lists"). The images: `rdcumsc.sys` x86 91,584 bytes, SHA-256 `1238b7ccc2c542743b0204f922eb8123363b569716f631adcf217f5e0beb8796`; amd64 56,320 bytes, SHA-256 `960c68f4e5a4361a91e455be3f62f35bbbcaed3162a995a3694b91c41999ed95`. No gap was found, so no list was changed.

Task 0.10 closes. Every image that exists is held to its list and, on x86, to both Windows 98 lists; the storage front end's images, the last owed reading, are now built and held above. The gaps named above and in "What is not held, named" remain outside the task: `rdcutnet.sys` is a test miniport not for Windows 98, and the VCOMM probe is test code. The kinds not yet written are held when built.
