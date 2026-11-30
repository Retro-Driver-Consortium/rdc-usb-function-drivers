# The storage WDM front end's image, on the build host

What was run for design record 0029, section 9 (task 5.1, step 3; record 0031's step 3 for task 1.4), on the build host: no guest, no machine, no emulator, no device. Host-only; not read yet in a guest. Sources: this branch at `e04188c`, at the working files' bytes (CRLF):

| File | SHA-256 |
|---|---|
| `src/basic/storage/rdcumswd.c` | `2a17b7c794e8c74f4f537c263aec5c9f077ca0c1c8fd4f10a4e4517ea03878fb` |
| `src/basic/storage/rdcumswd.h` | `a33c94541fa73057f092c3ec36542ea568ca965a8324f24e975e997dd505d5e5` |
| `src/adapt/rdcuclwm.c` | `90f1932dc525c5911c02ee1e527433b86406fd9a72579246e3c9328c969fd857` |
| `src/adapt/rdcuclwm.h` | `9bf4ff90a75abbf0788aee17c6001aff8bebe3d730931e9c6017b8af07e1f2b9` |
| `src/adapt/rdcuclwh.c` | `9e196cba3698cafa34089763ba1071c7b0453541c25fe52bc942a0b4ad8a4150` |
| `tests/host/rdcumswt.c` | `61b0141750711750a6b0b1b8354c5bc41f2794414754f24c6e782c7a7949b0f9` |
| `tests/host/mswdm/wdm.h` | `21c22edd16a751038927b5e8a48ba6e035005eb7fac52c8faabee5c21c9a6acc` |
| `scripts/test-mswd.ps1` | `24bc36530bd31e025df4a49e3519ccac6ae4988ab22bf500007c8cb0e46dc636` |
| `scripts/build-msfe.ps1` | `e1e4d99993ad37074289b09e4c7a5ccba2b07274856eccb1d77d1bcd044ac9c2` |

One run of each script, every leg built at the run, on a second build host with the same kits (MSVC 6.0, Open Watcom 2, the Windows 2000 DDK, the Windows 98 DDK's import libraries, WDK 7.1), rdc-usb-core's `rdcutypes.h` from its dev clone there:

| Run | Result |
|---|---|
| `scripts/test-mswd.ps1`, MSVC 6.0 x86, C `/W4 /WX /Za /Od` | 677 checks, 0 failures |
| the same, C `/Za /O2` | 677 checks, 0 failures |
| Open Watcom 2 `wcl386 -w3 -we -ox` | 677 checks, 0 failures |
| WDK 7.1 amd64 `/W4 /WX /O2` | 677 checks, 0 failures |
| altered copies of `rdcumswd.c` (31) and `rdcuclwm.c` (11), each built with MSVC 6.0 `/Za /Od` | 42 of 42 caught |
| `scripts/build-msfe.ps1`, x86 (MSVC 6.0, the Windows 2000 DDK) | `rdcumsc.sys` 33,696 bytes, SHA-256 `abc379fdbee812a26a88c506555251d19b1a6f1108daec26ccfa41451f44182f`; headers machine 14C, subsystem 4.00, native; its 38 imports within `scripts/imports/rdcumsc.imports` and both Windows 98 lists, each declared by the Windows 98 DDK's import libraries |
| the same, amd64 (WDK 7.1) | `rdcumsc.sys` 46,080 bytes, SHA-256 `1bd9025e2ff884d5c8db0c767a8f475f36567bd5ae31fb5d5f90ab8a0304bf28`; headers machine 8664, subsystem 5.02, native; its 34 imports within `rdcumsc.amd64.imports` |

Beside them, since `rdcuclwh.c` now calls `rdcuclwm.c`, the URB adapter's own runs at the same commit: `scripts/test-urbad.ps1`, every leg 561 checks (pure part) and 236 checks (kernel part and WDM host), 0 failures, 74 of 74 and 46 of 46 altered copies caught; `scripts/build-urbad.ps1`, both `rdcuclwk.sys` built, 8 of 8 altered numbers failing at their check, the import check passed; and `scripts/test-msfe.ps1`, every leg 68 checks, 0 failures, 30 of 30 caught.

What the checks read, by group of `rdcumswt.c`:

- **The match** (`rdcuclwm.c`): a lone Bulk-Only interface; the mass storage interface of a composite (HID 0, storage 2); an interface outside the set not taken, the set of one; alternate 1 alone not matching; the class, subclass, protocol, vendor and product each compared, and another vendor, product and class refused; a later row; a table with no rows taking the first of the set, rows counted and none given refused; an interface descriptor past the length, a descriptor of length 0 and one of 6 bytes, interface 255 in the mask's last word; no configuration, no table, no information.
- **`DriverEntry`:** the platform helper given the registry path, or none; the log side under VMM and under NT; a dispatch for every major function, PnP, power and system control their own; its log line.
- **`AddDevice`:** `IoCreateDevice`'s failure returned; no stack to attach to, the device deleted; the device attached on the bus's device, its initializing flag cleared, `DO_POWER_PAGABLE` set above a device that has it and not above one that has not, a mass storage device with no name; a removal of a device never started detaching and deleting alone.
- **The start:** the request down first, then the host made for the storage core's table and started on the device below with every interface and `RDCUCL_WH_IF_MATCH`; the start completed once; a `REG_DWORD` and a `REG_BINARY` of 4 bytes read as stored, a value of another type, a `REG_DWORD` and a `REG_BINARY` of 2 bytes, and every one with no driver key, read as its `Default`, each asked once and the key closed; a bus that answers later (its request held and completed inside the front end's wait, as from another processor), with success and with failure, the core bound only after the answer; a start the bus fails, a host that cannot be made (`STATUS_INSUFFICIENT_RESOURCES`), a core that refuses (`STATUS_UNSUCCESSFUL`) after showing its units and one gone (`STATUS_NO_SUCH_DEVICE`), each leaving no host.
- **The notices:** two units passed to the side and named in the log; a medium's change passed; notices of another host, of no host while the device has one and while it has none, and of a unit not passed up, dropped; at most 16 units, the one past them logged; a unit leaving from the middle, the others kept.
- **The stop, the surprise removal and the removal:** each detaching the core (its units told they leave) and freeing the host before the request goes down with success set; the device started again after a stop; the removal then detaching from the stack and deleting; the removal after a surprise removal with no host to stop; a stop with no host passed down alone.
- **The rest:** the queries and cancels of a stop or removal down with success set, the core left bound; another request down untouched; power by `PoStartNextPowerIrp` and `PoCallDriver`; system control down; an open and an internal control refused `STATUS_INVALID_DEVICE_REQUEST` with nothing sent down; no wait that would block, no spin lock left held, no memory or device left.

The altered copies each change one rule: of `rdcumswd.c`, the bind before the request goes down, a bind after the bus failed, a later answer's status not read, interface 0 in place of the match, the host known only after its start, a failed host kept, the two status maps, the stop, the surprise removal and the removal not detaching, the stack kept at the removal, the removal's own hold kept, a query's status not set, power without `PoStartNextPowerIrp` or by `IoCallDriver`, the power flag set above any device, a setting of any type or length, a `REG_BINARY` refused, the `Default` lost, the key left open, the values not freed, the units uncapped, a leaving unit not taken out, a change passed for any unit, a notice of no host passed, a request of the upper sides passed down, system control refused, the initializing flag kept, a device that could not be attached kept; of `rdcuclwm.c`, the alternate, the set, the class, subclass, protocol, vendor and product, a table with no rows, the descriptor's length bound, a short interface descriptor read, and no configuration.

Earlier runs: builds with gcc under WSL while writing (`-m32`, C89, `-Wall -Wextra -Werror`, once with AddressSanitizer and UndefinedBehaviorSanitizer, 552 checks, 0 failures), not kept as readings; then one on the second build host at `a8a9fb1`: the four legs at 552 checks, 0 failures, and 37 of 40 altered copies caught, two not built (`bind-after-bus-failed`, a constant condition, and `sysctl-refused`, a function left unused, each refused by `/W4 /WX`) and one not caught (`pending-status`: a start the bus answered later with success read the same either way); the two were written so that they build, and a start the bus fails after answering later was added, which catches the third; then at `cc8749a`, after `dev` was merged in, the four legs at 558 checks, 0 failures, 40 of 40 caught. The test's driver below then completed the request before answering `STATUS_PENDING`, so the front end's wait found its event already set; after an independent review it holds the request and completes it inside the wait, and the power flag and the `REG_BINARY` settings were added with their checks and two altered copies; at `987238b` the four legs at 638 checks, 0 failures, 42 of 42 caught; the test was found to leave the stop held by its driver below uncompleted when the next request reused it, so the stop is now completed and read before the next request and no request is sent while one is held; the run above is the next. The images' SHA-256 differ from run to run with the same sources (inferred: the linker's time stamp; not read); their sizes do not. A WDM build on the first build host at `a8a9fb1` made images of the same sizes. Logs of the four runs are kept with the task, outside the repository.

## A request's hold until it completes (question 757)

What was run for record 0029, section 9.7, on the build host: no guest, no machine, no emulator, no device. Host-only; not visible in a guest as such (a request held below across a removal is not something a guest reading can arrange), and the image is not read yet in a guest. Sources: `wt/wdrel` at `3e49e2c`, at the working files' bytes (CRLF); the other files of the table above unchanged:

| File | SHA-256 |
|---|---|
| `src/basic/storage/rdcumswd.c` | `e50480461df8da0d3307e9fd94fce53b86a54fce43905c9fb70a2bb68b55993b` |
| `tests/host/rdcumswt.c` | `aec8f7044d3838564d9ed07e976c865a7e613385ed868077c7cfd00b3310c499` |
| `tests/host/mswdm/wdm.h` | `814f86b530a9bb3de5707adf54878c59d6cfb9e7ea22fa729b9ee158f5557d00` |
| `scripts/test-mswd.ps1` | `bbf0d343650406e9c301e6fef7e8745fc701cd15806402f72213c1172a5ccb11` |
| `scripts/build-msfe.ps1` | `e1e4d99993ad37074289b09e4c7a5ccba2b07274856eccb1d77d1bcd044ac9c2` |

One run of each script, every leg built at the run, on the first build host with the kits above (the second was busy), rdc-usb-core's `rdcutypes.h` from its dev checkout:

| Run | Result |
|---|---|
| `scripts/test-mswd.ps1`, MSVC 6.0 x86, C `/W4 /WX /Za /Od` | 1017 checks, 0 failures |
| the same, C `/Za /O2` | 1017 checks, 0 failures |
| Open Watcom 2 `wcl386 -w3 -we -ox` | 1017 checks, 0 failures |
| WDK 7.1 amd64 `/W4 /WX /O2` | 1017 checks, 0 failures |
| altered copies of `rdcumswd.c` (39) and `rdcuclwm.c` (11), each built with MSVC 6.0 `/Za /Od` | 50 of 50 caught |
| `scripts/build-msfe.ps1`, x86 | `rdcumsc.sys` 33,792 bytes, SHA-256 `fed60cbe5453283d59f8391cb07868b3934e07e1126ef64b9636e7bf4397eff6`; the import check passed against its list and both Windows 98 lists |
| the same, amd64 | `rdcumsc.sys` 46,592 bytes, SHA-256 `b2b524c7d5e5febc31bec4d63cf32388943a8407f5ba6588a45ea938a700096a`; the import check passed against its list |

The checks are counted where they run, in the test's kernel as well as in its tests, so the 340 added are mostly the kernel's own checks run again by the new requests. What the added checks read:

- **The test's kernel:** a pending mark on each stack location (`SL_PENDING_RETURNED`, set by `IoMarkIrpPending`), read into `PendingReturned` as completion goes up and carried to the location above where no routine is set, as the kernel does; the test's driver below marks a request it holds; `IoCopyCurrentIrpStackLocationToNext` clears the next location's mark.
- **A request held below across a removal,** for a power request, a system control request, another Plug and Play request (`IRP_MN_QUERY_CAPABILITIES`), a query (`IRP_MN_QUERY_REMOVE_DEVICE`) and a surprise removal, each on a started device after four requests completed at once (each of those completed once, the last not marked pending): the dispatch answers `STATUS_PENDING`; the removal that follows completes the held request inside its wait, before the device is deleted; the held request's pending mark is carried up to the front end's location.
- **A removal answered later below:** the removal answers `STATUS_PENDING` and the device is deleted without waiting for the removal itself; its later completion runs no completion routine of the front end's, and its mark is carried up.
- **A stop answered later** (the start and stop group above): its mark carried up once the driver below completes it.

The eight altered copies added: the pending mark not carried; the hold never released; released twice; released at the dispatch's return with the stack location skipped (the front end as first made); the Plug and Play, power and system control paths each releasing early; and a completion routine set on the removal. Four earlier altered copies have their fragments brought to the new text (the removal not detaching, the stack kept, one of the removal's two releases dropped, power by `IoCallDriver`).

Against the front end as first made (`rdcumswd.c` of `dev` at `50ddbfe`, SHA-256 `2a17b7c794e8c74f4f537c263aec5c9f077ca0c1c8fd4f10a4e4517ea03878fb`, the value of the table above), the test at `3e49e2c` fails 10 checks: for each of the five held requests, the removal not waiting for it and its mark not carried. That run was a build with gcc under WSL (`-m32`, C89, `-Wall -Wextra -Werror`, AddressSanitizer and UndefinedBehaviorSanitizer), single; its output is kept with the task, outside the repository.

Earlier runs: gcc under WSL while writing (as above, with and without the sanitizers, and `-O2 -pedantic`), 0 failures, and the 50 altered copies built the same way, 50 caught; not kept as readings. On the second build host at `15dc128` the four legs at 1016 checks, 0 failures, and 48 of 50 altered copies caught, two not built (`forward-pending-unmarked` and `forward-not-released`, each leaving a parameter unused, refused by `/W4 /WX`); they mark the parameter used since; at `c24f723` the four legs at 1016 checks, 0 failures, 50 of 50 caught, both images built with the import check passed. The removal then went down with the completion routine too and its own completion was waited for; after an independent review it goes down with none (record 0029, section 9.7), and the run above is the next. Logs of the runs are kept with the task, outside the repository.

**Not read for this:** a request completed on another processor while the removal waits (the test's kernel completes a held request inside the wait, on its one thread); a driver below that completes a request only at its own removal; an unload in the gap after the routine's release (record 0029, section 9.7).

**Not read:** any system; the real WDM host, URB adapter and unit core under the image (each read by its own suite, above and `docs/testing/storage-*.md`); the executor's threads; a request completed on another processor while the front end runs (the test runs one thread and completes held requests synchronously), and so the removal's wait for requests in flight with any still running; the stacks' answers to the start, a stop and a removal; a running system's registry; Windows 98's composite device given to the image. Each is a job of the shared guest queue (98 first edition and 98 SE without NUSB, a Bulk-Only stick; record 0029, section 9.6), none read yet in a guest.

## The installation file (task 5.1)

What was run for `src/basic/storage/rdcumsc.inf`, the installation file of the image above, on the build host: no guest, no machine, no emulator, no device, and the file is not installed anywhere. Sources: this branch at `71e4e4f`, at the working files' bytes (CRLF):

| File | SHA-256 |
|---|---|
| `src/basic/storage/rdcumsc.inf` | `a8de6f127637b62784648871958e359ab9beef59260863eea5fc15a3eca4f93c` |
| `docs/using/storage.md` | `0d30de42f7d028693ef233407bf17b1ed026ff507065a947b91ef825629eebd3` |

The hashes are those of the two files after the storage driver's user page was merged into `docs/using/storage.md` and the comment in the installation file that names the page was changed to say so; the check below was run on the file as it stood before that one comment line changed.

The file binds eight mass storage ids to `rdcumsc.sys`: the Bulk-Only ones, subclasses 02h, 04h, 05h and 06h at protocol 50h, and the CBI ones, subclass 06h at protocols 00h and 01h and UFI subclass 04h at 00h and 01h. It loads the image through `*NTKERN` and `NTMPDriver` with no upper filter, and writes the unit core's one setting, `RdcUsbStorageMaxTransferKB`, at its default and never over a value already there. It has no NT and no 64-bit section: Windows 95 and NT 3.1 to 4.0 are installed by rdc-winwdm's installer, with no INF of this repository, and the image is installed on x86 alone (`scripts/build-msfe.ps1`). The setting is documented in `docs/using/storage.md`.

**The check.** One run of a one-off Python check (the lane's own, not tracked, as the INF-only packages' check is recorded in `docs/testing/inf-packages.md`): 179 checks, 0 failures, and 23 of 23 altered copies caught. It reads the file, `src/basic/storage/rdcumsco.c` and the image's import lists:

- the text: ASCII with CRLF and no control byte other than TAB, CR and LF;
- every section an `AddReg`, `CopyFiles`, `Services`, `Include` or `Needs` line names exists, and every model's install section exists;
- the ids against the unit core: the class `MSC_CLASS_MSC` 08h, the protocols `MSC_PROTO_CBI_INT` 00h, `MSC_PROTO_CBI` 01h and `MSC_PROTO_BOT` 50h, the subclasses `CdbPad12` names (02h, 04h and 05h) and 06h, the one left to SCSI, the class table's class-only row `RdcuMsMatch`, and the attach's refusal of every other protocol; the eight ids are exactly the ones above, each once, and every id's class, subclass and protocol are one of those the core serves; every subclass the core pads the command block for, and 06h, has an id at protocol 50h, so a Bulk-Only binding the core serves that the file leaves out fails the check;
- the install path: `rdcumsc.sys` in `[SourceDisksFiles]`, copied to `10,system32\drivers`, `DevLoader` `*ntkern`, `NTMPDriver` `rdcumsc.sys` and `RdcUsbStorageMaxTransferKB` `0x00000003,00,00,00,00`; no `upperfilters`, `Include`, `Needs` or `Services`;
- every `%string%` used is defined and every one is used, the provider is `Retro Driver Consortium` and each display name ends ` (RDC)`;
- the image and its lists: `scripts/build-msfe.ps1` builds `rdcumsc`, and `scripts/imports/rdcumsc.imports` and `rdcumsc.amd64.imports` are the image's two lists in `scripts/imports/`.

The 23 altered copies each change one rule: an id's class, protocol and subclass; an added UAS id; an id dropped, the Bulk-Only UFI id dropped and an id repeated; `DevLoader`; an upper filter; a `Services` section; the setting's bytes; a missing `AddReg` section; `NTMPDriver`; a string missing and an unused string; an NT-decorated `[Manufacturer]`; the NT signature; a `.HW` section; the class GUID; a byte of 0x80 or above; an LF with no CR; and another source file. Every one was caught.

**The text and lists checks.** `scripts/check-text.ps1` and `scripts/check-lists.ps1` were not run: a nested PowerShell run is refused in this lane. Their Python equivalents (the lane's own, 9 text cases first) passed: 967 files ASCII with CRLF and no other control byte, and 16 ticked tasks with every summary sentence agreeing. `scripts/check-ptpinf.py --self-test` passed (110 checks, 38 of 38 altered copies caught) and `scripts/check-serinf.py` passed (the serial installation files unchanged).

**What was not run.** `scripts/build-msfe.ps1` and `scripts/build.ps1` were not run, no compiler suite being run in this lane; no image was built, so `scripts/check-imports.ps1` did not read the image's lists; and the file is not installed by rdc-usb-windows's installer (task 11.3) and no guest read it. Task 5.1 stays unticked for its readings.

**What the readings say.** The file's text, ids, section references and setting agree with the unit core's class table, protocols and subclasses, and with the image's import lists. They do not say that an installation works on any system.

The reader binding of record 0022, section 15, question 1230 was read by `scripts/test-mswd.ps1`: MSVC 6.0 C `/Od` and `/O2` and Open Watcom 2 each 1,456 checks, WDK 7.1 amd64 1,248, all 0 failures; 81 of 81 front end and matcher altered copies caught, and the side and port driver source checks read with 7 of 7 and 5 of 5 altered copies caught. `scripts/build-msfe.ps1` built all three images with every check passed and both import lists unchanged. No available leg was skipped; the probe shares the source list but was not separately built. The ordered fallback, cleanup, Class(Base) and reader notices read here are described in [card-readers.md](card-readers.md#step-7-the-storage-front-end-binding); no guest was run.
