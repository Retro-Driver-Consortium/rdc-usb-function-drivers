# The storage upper side to the I/O Supervisor, on the build host

What was run for design record 0034, step 2 (task 5.3; the side of task 5.4, record 0027, is the same code), on the build host: no guest, no machine, no emulator, no device. Host-only; not read yet in a guest. Sources: this branch at `34a7fe5`, at the working files' bytes (CRLF):

| File | SHA-256 |
|---|---|
| `src/basic/storage/rdcumsip.c` | `dfddd3b0c6fbf7a3a01264a0c844daa8964867d000ebd3169158b0b7feb4e262` |
| `src/basic/storage/rdcumsip.h` | `8f3c79f3f14578b97d2338e8c683ef60ef93fd5b0f99a210bed7d7d29049652e` |
| `src/basic/storage/rdcumsis.c` | `0d6213e55f6a4df5d1607f9ff9310a77aa96b1b50290d04e0cafc0e16867f599` |
| `src/basic/storage/rdcumsis.h` | `f61c6101c99e99379b74bc660e49b65e7da28b4422cffb0456065adc6586653c` |
| `src/basic/storage/rdcumsiv.c` | `ce6085a09ccb0e5255ac439f770f826bff955926ae89fceff65b732c022098ed` |
| `src/basic/storage/rdcumswd.c` | `72c5f82f3df628ae7c78834d2700241bb4576caabba3f07d64fe6083eae6fbbd` |
| `tests/host/rdcumsit.c` | `8e107f62d592a2cef06cd9aa7a83f8a384aec862604590783937f8c07dd80ec7` |
| `scripts/test-msis.ps1` | `f565e30db05cce1222a6502cf39f20510d547e24da19c368d3b2c5b9f5a5bb92` |
| `scripts/build-msfe.ps1` | `48873bddb4639c2634bbe6f8cafd0da7bab856cbd230a28b3fb8061c3ac09fec` |
| `scripts/imports/rdcumsc.imports` | `6fbac1fa3146cd4b352867cfb76b7c5999e771fa6d2cd49dfb87cc00b60ba1c4` |

The structures of the I/O Supervisor that `rdcumsiv.c` declares were written from the Windows 95 DDK's headers, read and not copied: `INC32\AEP.H` (`10383cf9b87ca8580d441f3f811b1976029ff7ccf679c8a71825d9ddf1d84fb9`), `INC32\ISP.H` (`7c0ebb64bdaf865ede888721741d9881e83e65576e1fea5053104be9310510cb`), `INC32\DRP.H` (`86420b6b1ec8a4c7a46f918ca5aeef5ab2e5ba4ccbf5fca26a6d5f9324e0b3cd`), `INC32\ILB.H` (`80c2ad01a343c33eab1881045f4248cabd85ab48e061cf7c73c1372f9f543b64`), `INC32\IOR.H` (`274c10f4c12787078478d7e7251051105a9066c4ebcfe3c8f0b539a7e0954ff7`), `BLOCK\INC\DCB.H` (`3166ba5601b27fa16469965d6375d08db6df82313d044d0e0f206d8318b3e436`), `BLOCK\INC\DCB.INC` (`87da6b8a62c7fc43a7d8f7c05c0c70a04e0096f33434f612aa43e785bb76a3fb`), `BLOCK\INC\DDB.H` (`8eb27df2052781c76c1872f9b32fbe57839e366f20942fc08ab174e6d2ec9a00`), `BLOCK\INC\IOP.H` (`bac6c09e91f2b5ad1d20e7480399a3de1164d5495f82101562a5c8997633999d`) and `BLOCK\INC\SRB.H` (`86cb2bced5dc4314fa8213898890a6d3d565585a09b760f9666348ed62aeab3b`), the ISO record 0034 names.

One run of each script, every leg built at the run, on the first build host (MSVC 6.0, Open Watcom 2, the Windows 2000 DDK, the Windows 98 DDK's import libraries, WDK 7.1), rdc-usb-core's `rdcutypes.h` from its dev clone at `16f81a9`, rdc-winwdm's dev clone at `a88f866`:

| Run | Result |
|---|---|
| `scripts/test-msis.ps1`, MSVC 6.0 x86, C `/W4 /WX /Za /Od` | 189 checks, 0 failures |
| the same, C `/Za /O2` | 189 checks, 0 failures |
| Open Watcom 2 `wcl386 -w3 -we -ox` | 189 checks, 0 failures |
| WDK 7.1 amd64 `/W4 /WX /O2` | 189 checks, 0 failures |
| altered copies of `rdcumsis.c` (38) and `rdcumsip.c` (25), each built with MSVC 6.0 `/W4 /WX /Za /Od` | 63 of 63 caught |
| `scripts/build-msfe.ps1`, x86 (MSVC 6.0, the Windows 2000 DDK), the side built in with `RDCUMS_WD_IOS` | `rdcumsc.sys` 44,960 bytes, SHA-256 `3140c11015239427cc18830c8f88f5c04d4eeb5f73026f1506458e47d20c2cd2`; the layout checks in the compile (`DCB_COMMON` 80 bytes, the DCB 299, the IOP's list entry a `LIST_ENTRY`); its 40 imports exactly the rows of `scripts/imports/rdcumsc.imports` (read from the map's import symbols), within both Windows 98 lists, each declared by the Windows 98 DDK's import libraries, and each supplied by `WINWDM.386` (`coverage.csv`'s stage-2 column, or `vxd_sched.c`'s export table for `ZwWaitForSingleObject`) |
| the same, amd64 (WDK 7.1), no side | `rdcumsc.sys` 46,080 bytes, SHA-256 `b0f274663cf6e4045e6e41215502c0e13771bbeed8f95cbee54e0e1804bc23ec`; its imports within `rdcumsc.amd64.imports` |

Beside them, since `rdcumswd.c` changed, the front end's own suite at the same commit: `scripts/test-mswd.ps1`, every leg 677 checks, 0 failures, 42 of 42 altered copies caught; built without `RDCUMS_WD_IOS`, so it reads the log side under VMM as before.

What the checks read, by group of `rdcumsit.c` (record 0034, section 3, gives each in full):

- **The pure part** (`TestPure`): the DCB fields for a disk and a CD, removable or not, protected or not, the geometry and its cylinders never 0, the largest transfer by the unit's and cut to whole blocks; the kinds by peripheral type; a size past 2 TB; byte and block counts; the scatter list's runs, a short list, a cut at the largest transfer, READ and WRITE (10) and (16) across block FFFFFFFFh; the answers by sense; the UNIT ATTENTION sense; the BIOS match by flags, INT 13h number and size; the list copy no further than a read brought, its units by the whole length.
- **The arrival** (`TestArrival`): a tape not served; the registration once, and refused; one DDB; the events (the side's own DCB configured, another's refused, another adapter's `AEP_UNINITIALIZE` leaving the side serving, its own and no unit served after it); the appy-time callback run, refused, and finding its unit gone; the DCB made, filled, inserted and announced, and the services failing (no DCB, the announcement, the insertion and the destruction); a BIOS drive of the unit's size; the poll for a removable disk and not for a fixed disk or a CD; no call made with the side's lock held.
- **The requests** (`TestIo`): each IOR function to its requests and back; each request in the side's block and not in the IOP's memory, a write's data copied into it, a read's copied out no further than it moved, the block freed with the answer; a transfer the layer below keeps answered no device with its block kept and nothing copied (question 706); no block to be had a memory error with nothing sent; a write to a protected unit, a short transfer, a refused submission completed once.
- **The medium** (`TestMedium`): the stamp at ingress, two requests queued for the earlier medium both answered CHANGED, the snapshot moved only after the callback and never back, a PEEK telling nothing, an empty drive given a medium, a medium of another block size served as none and logged once, at a change and at the arrival.
- **The SRB path** (`TestSrb`): one for one in the side's block, a check condition with its sense bounded and no data copied, a function other than EXECUTE SCSI, one the plan refuses, a scatter list through the bounce buffer and its read data copied back, a short read copied back no further than it read, a CHANGED as UNIT ATTENTION and published.
- **The removal** (`TestRemoval`): one request in the core and one on the ingress list; a request after the close answered at once; the queued one answered by the DPC with nothing sent to the core; a removal made between a counted request's read of the closed flag and its push, no destruction asked then, the request answered by the DPC; the destruction asked only once no IOP is left, and a failed one keeping the record closed, answering no device; the record freed only by the pass after its end.

The altered copies each change one rule, by name in `scripts/test-msis.ps1`: of `rdcumsis.c`, an IOP not counted, the stamp taken in the DPC, a publication in any order, a PEEK that tells, the size not written at a CHANGED, the closed flag not read at ingress or in the DPC, the submissions count not lowered, a destruction with an IOP left, a record freed before its end, a second DDB, any DCB configured, a second registration, the poll without its work flag or set for a CD, the BIOS drive ignored, a closed unit made at appy time, the announcement skipped, the protection ignored, a short transfer taken as whole, no UNIT ATTENTION, the bounce not copied back, a refusal answered as an invalid command, a request sent with no medium, a look with no medium, the block-size warning every time, the unit kept at its removal, a non-EXECUTE SCSI function planned, a unit of no kind served, any adapter's uninitialize taken, the kept block freed, a kept transfer read, a copy past what moved, an SRB's whole length copied back, a write not copied into the block, the IOP's memory given to the core, no block answered as no device, a medium of another block size at the arrival not logged; of `rdcumsip.c`, an optical type, the size's carry, any block size served, the removable bit, the protection in the DCB, `DCB_dmd_not_512`, the unit's largest transfer, a part block, a byte count or a pair of no whole block, no cut, the address not moved, a ten-byte command across the boundary, a short list ended, a pair not advanced, a kept status not read as no device, NOT READY as no medium, sense read when not valid, the attention code, the mapper's flags, the INT 13h number, any size, a list in 512-byte sectors not copied, cylinders 0, the copy's limit ignored.

Earlier runs: builds with gcc under WSL while writing (`-m32`, C89, `-pedantic -Wall -Wextra -Werror`), 172 checks, 0 failures, and the 53 altered copies caught, not kept as readings. The first run of `scripts/test-msis.ps1` above caught 51 of 53: two copies (`bios-ignored`, `bios-not-mapper`) did not build, MSVC 6.0's `/W4 /WX` refusing a constant condition; each was written again so that it builds, and the run above is the next. The first run of `scripts/build-msfe.ps1` with the side failed at the compile's layout check: `DCB_COMMON` had been held at 76 bytes, as the comment of WINUSB 1.4-pre's `winpdr.c` (line 90) says, while `DCB.INC` lays it out in 80 (the fields `winpdr.c` declares also come to 80; its comment alone is wrong, and nothing in it reads the size); the check now holds 80, and the run above is the next. Then, after the step's review (record 0034, step 2, "After the step's review"), the runs in the table were made again at `34a7fe5`; those at `2b36f3c` gave 172 checks on each leg, 53 of 53 caught, and an x86 image of 44,256 bytes with the same 40 imports. Each run's output is kept with the task, outside the repository; those of the two first runs were overwritten by the next and are not kept.

**Not read:** any system; the VxD part `rdcumsiv.c`'s calls (`int 20h`, the ILB's service routine, an IOP's callback, the naked entries), which no host test runs; the real unit core, URB adapter and WDM host under the side (each read by its own suite); the DPC, work and appy-time contexts of a running system; record 0034's V1 to V5 and record 0027's U1 to U8. Each is a job of the shared guest queue (Windows 95 retail and OSR2 under `WINWDM.386`, a Bulk-Only stick; record 0034, section 3), none read yet in a guest.

## The announcement by registration

What was run for record 0034, section 2.11 (task 5.4; questions 801 to 808), on the build host, at `7affd77`, rdc-usb-core's `rdcutypes.h` from its dev clone at `2226142` and rdc-winwdm's dev clone at `2347792`, the kits those of the runs above, found by the scripts in the worktree's `tools\` (`MSVC600`, `watcom`, `WinDDK71`) or given by their parameters:

| Run | Result |
|---|---|
| `scripts/test-msis.ps1`, MSVC 6.0 x86, C `/W4 /WX /Za /Od` | 320 checks, 0 failures |
| the same, C `/Za /O2` | 320 checks, 0 failures |
| Open Watcom 2 `wcl386 -w3 -we -ox` | 320 checks, 0 failures |
| WDK 7.1 amd64 `/W4 /WX /O2` | 320 checks, 0 failures |
| altered copies of `rdcumsis.c` and `rdcumsip.c`, each built with MSVC 6.0 `/W4 /WX /Za /Od` | 81 of 81 caught |
| `scripts/build-msfe.ps1` | x86 `rdcumsc.sys` 81,568 bytes, SHA-256 `51e93e2b8123b694daadd03fa8f2878e5bf516c4e4cc7ea21e98773e29a28368`; every import check passed (the 45 rows of `rdcumsc.imports`, both Windows 98 floors, `WINWDM.386`'s surface); amd64 built |
| `scripts/build-msfe.ps1 -Probe` | x86 `rdcumsc.sys` 84,224 bytes, SHA-256 `8d901430c1e4f0545dfc4bc0cefb814465df034b8dc3c1669825fc4aad4984b4`, the same checks passed |
| `python tests/guests/msprobe/run_msprobe.py selftest --windows <rdc-usb-windows>` | 269 checks, 0 failed |

The WDK 7.1 amd64 leg had not been run before (the script found that kit only through `RDCU_WDK71`; it now also looks in `tools\WinDDK71`): its first run failed to build, three trace lines of `rdcumsis.c` casting a pointer to `unsigned long` (C4305 at `/WX`); they now take a pointer's low 32 bits by its bytes (`IsWord`), and the run in the table is the next.

What the new checks read (`TestPure` and `TestArrival` of `rdcumsit.c`): the BIOS match with a block size of 0, a drive one cylinder short (the reading's 0FBC10h against 0FC000h), less than and exactly two cylinders short, no geometry and geometry out of range taken as 255 by 63, 1024 whole cylinders of a larger unit and of a smaller one, a drive larger than the unit, and products past 32 bits in every 16-bit piece; a fake I/O Supervisor's registration for each unit in five ways (the DCB made from the inquiry DCB and configured; the inquiry DCB configured and the DCB made after it; no configuration; no inquiry; an inquiry of unit 1 alone), each unit its own registration and DDB, a second `AEP_INITIALIZE` in a registration and one outside any refused, unit 1's inquiry answered with no unit, the calldown inserted once with the event's DDB and load group or, with no configuration, the registration's DDB, a held calldown not inserted again, another's DCB and a port-specific word that is no record left as they are and answered success, the answer to each event number 0 to 31, a BIOS drive answered with no more devices and its record freed with no DCB to end, its removal's trace made from values taken under the lock while the DPC runs at each release of the lock and freed blocks are filled with EEh, a unit that leaves inside its registration ended once no IOP is left, no DDB, an insertion failing, a refused registration ending the side's registrations, a unit served after an `AEP_UNINITIALIZE`; the configured DCB never taken for the unit's (the inquiry DCB configured and none found: never sized or ended), a DCB not found served and its record kept at the removal, a registration refused after its inquiry and no DCB found or configured each keeping the record for the session.

The altered copies added (by name in `scripts/test-msis.ps1`): `init-twice`, `init-outside`, `inquiry-any-unit`, `config-not-inserted`, `config-other-refused`, `rec-not-checked`, `found-not-taken`, `found-not-inserted`, `refusal-forgotten`, `registration-ddb-unkept`, `left-trace-after-free`, `refused-after-inquiry-freed`, `none-found-served`, `cfg-taken-as-dcb`, `nodcb-destroyed`, `notice-refused`, `timeout-claimed`, `bios-block-zero`, `bios-one-cylinder`, `bios-no-cap`, `bios-larger-taken`, `bios-geometry-unchecked`, `mul-cross-dropped`; `appy-closed-ignored` and `bios-any-size` written again for the new code; `second-ddb`, `config-any`, `register-again`, `announce-skipped` and `uninit-any-ddb` gone with the code they altered. Three reads of a record after its count is lowered (in `IsFinish`, the request routine and `RdcuMsIsAer`) were taken away, the last now under the lock; no check of the host test can see such a read, which leaves no value behind, so no altered copy stands for them. Earlier runs, at `71da7d4`: 303 checks on each leg, 77 of 77 caught, the x86 images 81,280 bytes and with `-Probe` 83,936 (`c1d12a20f99fd2e8684fd201eaaa6b891a9f7e4ce0b36396b1a9e9e71925657a`, the image of the readings at that commit in `docs/testing/storage-probe-98-me.md`); gcc under WSL (`-m32`, C89) while writing; the first run of the script at that commit caught 76 of 77, the copy `rec-not-checked` not building (C4127, a constant condition), written again so that it builds.

**Not read** on the build host: the VxD part's registration, inquiry, configuration and walk of IOS's DCBs (`rdcumsiv.c`), which no host test runs. The guest readings are in `docs/testing/storage-probe-98-me.md`, "Readings of the registration". After the runs in the table: an announcement step (`Env->Announce`, empty in the image as built) and its probe variants, the host test's check of it (an altered copy `not-announced`), each registration's own DDB in the fake (altered copy `registration-ddb-other`); at `0807456`, `scripts/test-msis.ps1` gave 333 checks, 0 failures on each of its four legs and 83 of 83 altered copies caught, and `scripts/build-msfe.ps1` an x86 image of 81,696 bytes (SHA-256 `6253959a67cd40e0ef3f4f237c6c5ffbcc259a86421f492e490fbc8a6b7b0546`) with every import check passed.

## The port driver file and the child devnode

What was run for record 0034, section 2.12 (task 5.4; questions 885 to 889), on the build host, the kits and clones of the runs above:

| Run | Result |
|---|---|
| `scripts/test-msis.ps1`, MSVC 6.0 x86, C `/W4 /WX /Za /Od` | 347 checks, 0 failures |
| the same, C `/Za /O2` | 347 checks, 0 failures |
| Open Watcom 2 `wcl386 -w3 -we -ox` | 347 checks, 0 failures |
| WDK 7.1 amd64 `/W4 /WX /O2` | 347 checks, 0 failures |
| altered copies of `rdcumsis.c`, `rdcumsip.c` and `rdcumsib.c`, each built with MSVC 6.0 `/W4 /WX /Za /Od` | 105 of 105 caught |
| `scripts/test-mswd.ps1` (the front end's suite, its fake kernel given the bus relations), MSVC 6.0 x86 `/Od` and `/O2`, Open Watcom 2 | 757 checks, 0 failures, each |
| the same, WDK 7.1 amd64 (the script now finds the kit in `tools\WinDDK71` as `test-msis.ps1` does; the NT side's cases are x86 alone) | 678 checks, 0 failures |
| its altered copies, the six of the bus relations among them | 59 of 59 caught |
| `scripts/build-msfe.ps1` | x86 `rdcumsc.sys` 83,296 bytes, SHA-256 `3875fb420bd56770ec6a128ecae2dc8108ca8fe1ee5375f7991bba2d6d050369`; x86 `rdcumsio.pdr` 5,455 bytes, SHA-256 `6882501d2ae989302316dbfff99dc509779ad691a1c94a45a2ac05bf97953cb6`, a VxD whose LE header names the module `RDCUMSIO`, its description and the one export `_RDCUMSIO_DDB`, and no import module; every import check of the image passed (the 47 rows of `rdcumsc.imports`, both Windows 98 floors, `WINWDM.386`'s surface); amd64 built |
| `python tests/guests/msprobe/run_msprobe.py selftest --windows <rdc-usb-windows>` | 293 checks, 0 failed |

What the new checks read (`TestBridge`, `TestArrival` and `TestRemoval` of `rdcumsit.c`, over a fake of the system's children: each `Child` the side asks a child the fake loads, sending its devnode's events as the port driver file passes them, each `Unchild` a child the fake ends, the DCB unconfigured and the child deleted, in either order): the bridge's answer and every check of it (its length, magic, version, a table missing, the table's magic, version, size and entry); the file's answers with no table for each event number 0 to 31 and past them; the child's ids (`RDCUMS\GenDisk`, `RDCUMS\GenCdRom` with its two zeros, the instance id of one and two digits, nothing for the compatible ids, an unknown kind or a number past 99), nothing written past the room given; a child asked at each arrival and nothing of the I/O Supervisor's before its devnode is loaded; the unit bound at its devnode's `AEP_INITIALIZE`, one DDB for that devnode, the same devnode asked again refused, a devnode that is no child's and a record that is none refused; the inquiry of the unit's DDB answered once, another's DDB and a served unit's DDB asked again answered no more devices; the DCB configured taken as the unit's, the inquiry DCB configured never taken (never sized, the record kept for the session when another DCB is unconfigured, freed when the inquiry DCB is); no configuration keeping the record; another's DCB unconfigured leaving the unit served; another's DDB uninitialized leaving the side's, the side's own no longer the unit's; the DCB unconfigured while the unit is there (nothing sized after, a configuration after it not taken); the record kept while its child stands, while its DCB stands, and while an IOP is in the core, in each order of those ends, and freed once every one has let it go; a unit that leaves before its devnode is loaded (its `AEP_INITIALIZE` refused) and one that leaves inside its devnode's events; a child refused; a DDB refused and the devnode taken when asked again; an insertion failing; a BIOS drive's unit, its record freed with its child, and, the child deleted first while the DPC runs at each release of the lock and freed blocks are filled with EEh, the removal's trace made from values taken under the lock; a unit that leaves inside its inquiry (between the side's first look at its record and its answer, the DPC run at each release of the lock): no address of its record given, the record kept for its child and freed with it; a served unit's DDB asked again answered with no walk of the BIOS drives. In `rdcumswt.c` (the front end, with a side that has children): the bus relations carrying the side's children after those a driver above gave (which are freed), no memory refusing the request before the side is asked, other relations passed down untouched, a rescan invalidating the bus device's relations, the removal telling the side its children are left.

The altered copies (by name in `scripts/test-msis.ps1`) added: `ddb-devnode-other`, `ddb-not-kept`, `ddb-fail-stuck`, `inquiry-unbound`, `inquiry-ddb-ignored`, `uninit-ignored`, `config-inquiry-taken`, `inqdcb-unkept`, `unconfig-ignored`, `unconfig-any-dcb`, `unconfig-inquiry-ignored`, `free-before-unconfig`, `free-with-child`, `free-with-iop`, `asked-freed`, `bound-kept`, `kept-asked-skipped`, `unchild-skipped`, `child-not-asked`, `child-flag-unset`, `child-gone-ignored`, `child-failed-kept`, and of `rdcumsib.c` `ib-length`, `ib-magic`, `ib-version`, `ib-side-magic`, `ib-side-size`, `ib-side-entry`, `ib-inquiry-failure`, `ib-boot-failure`, `ib-hardware-one-zero`, `ib-two-digits`, `ib-cd-as-disk`, `ib-room`, `ib-number-limit`, `inquiry-not-reserved` (after the review: the record's state taken before its address goes into the inquiry DCB); of `rdcumswd.c` in `scripts/test-mswd.ps1`: `relations-side-skipped`, `relations-above-dropped`, `relations-memory-after-side`, `relations-above-kept`, `gone-not-told`, `rescan-own-device`; gone with the code they altered: `destroy-with-iop`, `free-before-end`, `init-outside`, `found-not-taken`, `found-not-inserted`, `refusal-forgotten`, `registration-ddb-unkept`, `refused-after-inquiry-freed`, `none-found-served`, `cfg-taken-as-dcb`, `nodcb-destroyed`, `registration-ddb-other`, `not-announced`, `appy-closed-ignored`, and `init-twice` written again for the new code. While writing, gcc under WSL (`-m32`, C89) caught 102 of 105 at first: `left-trace-after-free` (the record now kept while its child stands, so the trace's read after the unit is let go left no mark; a test of a child deleted first was added), `inquiry-unbound` (a test of a served unit's DDB asked again was added) and `init-closed` (its condition, the record not closed, was already the state's: a record that leaves before its devnode is ended at once, so the condition was taken out of the code and the copy dropped); the first run of the script then built 103 of 104, `child-gone-ignored` leaving its parameter unused (C4100), written again so that it builds.

After the review of that section: a child devnode disabled and enabled again while its unit stands, the I/O Supervisor ending its DCB and freeing its DDB, then initializing the devnode again: the record ready for the next `AEP_INITIALIZE`, a new DDB for the devnode, the unit answered at the inquiry, its DCB configured and taken, requests served and the medium's change told once; a unit that left before its devnode was uninitialized keeps the end its record is freed by; and the recorded CD request, an `IOR_REQUEST_SENSE` with an SRB of CDB 03h, no data buffer and a transfer length of 0, given to the unit core as a request with `Data` NULL and `DataLength` 0 and completed back through the side. `scripts/test-msis.ps1`'s suite under WSL gcc (`-m32`, C89, `-Wno-missing-field-initializers` for the side table's zero-valued entries the other compilers do not warn of): 358 checks, 0 failures; the new altered copies `uninit-not-reinitialized`, `uninit-closed-reinitialized` and `srb-no-data-answered-not-sent` each caught, built with the suite and run.

**Not read** on the build host: the port driver file `rdcumsio.c` and the VxD part's children, named device and NTKERN calls (`rdcumsiv.c`, its lookup of a devnode among the children in passes of 32 included), which no host test runs; the child's devnode taken as gone at a stop or a removal and looked up again after it is no longer read. The guest readings are in `docs/testing/storage-probe-98-me.md`, "Readings of the port driver file".

## An IOP's time-out and the IOPs at a unit's leaving

What was run for record 0034, section 2.13 (task 5.4; questions 934 and 935), on the build host, after a merge of `dev` into the branch: no guest, no machine, no emulator, no device. Single readings.

| Run | Result |
|---|---|
| `scripts/test-msis.ps1`, MSVC 6.0 x86, C `/W4 /WX /Za /Od` and `/Za /O2`, Open Watcom 2, WDK 7.1 amd64 | 377 checks, 0 failures, each |
| altered copies of `rdcumsis.c`, `rdcumsip.c` and `rdcumsib.c`, each built with MSVC 6.0 `/W4 /WX /Za /Od` | 114 of 114 caught |

What the new checks read (`TestTimeout` of `rdcumsit.c`, and `TestRemoval` changed): an IOP given to the unit core on its record's list; `AEP_IOP_TIMEOUT` of another layer's IOP while one of the side's is in the core answered `AEP_FAILURE`, nothing answered; of the side's IOP answered `IORS_TIME_OUT` (`1Eh`) and the event `AEP_SUCCESS`; asked again, or of an IOP the side never had, failure; the core's later answer copying nothing into the IOP's buffer, answering nothing and freeing the block; the core's kept answer after a time-out keeping the block (counted as kept) and answering nothing; a read of several pieces answered between two pieces' answers, no piece given after it, the block freed at the core's answer; a time-out made inside a submission that the core then refuses, the IOP answered once, the block freed; two IOPs in the core when the unit leaves, both answered `IORS_NO_DEVICE` at `RdcuMsUnitLeft`, a time-out after that claiming nothing, the core's two later answers answering nothing again, the record and every block freed; the sweep run inside a closed record's IOP's callback (the DPC on another processor) leaving the record until its count is lowered. In `TestRemoval` the IOP in the core is now answered at the leaving, the record freed with the core's block still out, and the core's later answer freeing the block and answering nothing.

The altered copies added (by name in `scripts/test-msis.ps1`): `timeout-unclaimed`, `timeout-status`, `timeout-block-freed`, `given-not-listed`, `given-kept-listed`, `orphan-not-freed`, `refused-answered-twice`, `left-unanswered`, `left-block-freed`. Changed: `timeout-claimed` (question 805's copy, a time-out claimed for every IOP, no longer reachable once the time-out has its own case) now claims any IOP on a list, caught by the case of another layer's IOP; `free-with-iop`, which the changed removal case no longer caught (no IOP stays with a closed record there), caught by the sweep run inside the callback. The side's two new lines of text (`r->Closed != 0`, `(void)Env->Inc`) differ from older lines that two existing copies alter, so each copy still alters its one place.

Earlier, not kept as readings: gcc under WSL while writing (`-m32`, AddressSanitizer and UndefinedBehaviorSanitizer), the same 377 checks, and every altered copy by a loop of the scratch folder's.

**Not read** on the build host: the VxD part's reading of `AEP_i_t_o_iop` (`rdcumsiv.c`), and what the I/O Supervisor does with an IOP answered `IORS_TIME_OUT`; the guest readings with the stick's pull are in `docs/testing/storage-probe-98-me.md`.

## The poll without the kept attention

What was run for record 0034, section 2.6, "The poll" (the side asks the unit core's poll for `RDCUMS_POLL_WORK` alone), on the build host, rdc-usb-core's dev clone for its headers and fake seam, the kits in the worktree's `tools\`: no guest, no machine, no emulator, no device. Single readings.

| Run | Result |
|---|---|
| `scripts/test-msis.ps1`, MSVC 6.0 x86, C `/W4 /WX /Za /Od` and `/Za /O2`, Open Watcom 2, WDK 7.1 amd64 | 377 checks, 0 failures, each |
| altered copies of `rdcumsis.c`, `rdcumsip.c` and `rdcumsib.c`, each built with MSVC 6.0 `/W4 /WX /Za /Od` | 115 of 115 caught |
| `scripts/test-storage.ps1`, MSVC 6.0 and Open Watcom 2 | `rdcumste` 271 checks, the six other tests (`rdcumstr` 730, `rdcumstw` 265, `rdcumstl` 294, `rdcumsct` 5,761, `rdcumslu` 876, `rdcumsts` 163), 0 failures each |
| `scripts/build-msfe.ps1 -Probe` | x86 `rdcumsc.sys` 90,592 bytes, SHA-256 `2ae24a59db8f0297b797eb2d3d4115b4066e0ea4528c7b4ec2198844d5bb0323`; `rdcumsio.pdr` as before (`b7d10692...`); imports within their lists, both Windows 98 floors and `WINWDM.386`'s 49 |

What the checks read: `TestArrival` of `rdcumsit.c`, the flags the side asks for a removable disk (`RDCUMS_POLL_WORK` alone); `TestSenseRead` of `rdcumste.c`, on the unit core itself, a 06h/28h the poll takes, with and without `RDCUMS_POLL_ATTENTION`: the unit read again, the medium's generation moved at `RdcuMsUnitWork`, and the next read passing without the flag, or meeting the change first with it; that case was read on the unit core before the medium watch of record 0022, section 13, and is not in this tree (the watch keeps no attention, so there is no flag to read), where `TestWatch` of `rdcumsts.c` reads a polled change told once. The altered copy `poll-attention-kept` (the flag asked again) is new; `poll-no-work` is written again for the new line. Under gcc in WSL while writing, five altered copies (two of the side's flags, three of `SlotPoll`'s attention and rescan) were each caught by `rdcumsit` or `rdcumste`.

**Not read** on the build host: the side and the real unit core together (no host test joins them); the guest readings are in `docs/testing/storage-probe-98-me.md`, readings 18 to 21.

## A removable disk's flag for its changes

What was run for record 0034, section 2.14 (question 971; the DCB of a removable disk says `DCB_DEV_SYNC_MED_CHG_SUPPORT`), on the build host, with rdc-usb-core's dev clone for its headers and fake seam and the kits in the worktree's `tools\`. No guest, machine, emulator or device took part. Each is a single reading.

| Run | Result |
|---|---|
| `scripts/test-msis.ps1`, MSVC 6.0 x86, C `/W4 /WX /Za /Od` and `/Za /O2`, Open Watcom 2, WDK 7.1 amd64 | 378 checks, 0 failures, each |
| altered copies of `rdcumsis.c`, `rdcumsip.c` and `rdcumsib.c`, each built with MSVC 6.0 `/W4 /WX /Za /Od` | 118 of 118 caught |
| `scripts/test-storage.ps1`, MSVC 6.0 and Open Watcom 2 | `rdcumstr` 730, `rdcumstw` 265, `rdcumstl` 294, `rdcumsct` 5,761, `rdcumslu` 876, `rdcumsts` 163, `rdcumste` 271 checks, 0 failures each |
| `scripts/build-msfe.ps1 -Probe` | x86 `rdcumsc.sys` 90,592 bytes, SHA-256 `da3c464346a2a833708060c5fb9d02f9b2cb767113d2a81c02d789905d961e04`; `rdcumsio.pdr` as before (`b7d10692...`); imports within their lists and both Windows 98 floors; the `WINWDM.386` check was not run (no rdc-winwdm beside the worktree) |
| `tests/guests/msprobe/run_msprobe.py selftest` | 307 checks, 0 failed |

What the checks read: `TestPure` of `rdcumsit.c` checks that a removable disk's inquiry fields carry the flag, and that a fixed disk's fields and a CD's do not. The altered copies added (by name in `scripts/test-msis.ps1`) are `sync-change-not-said`, `sync-change-on-cd` and `sync-change-on-fixed`.

**Not read** on the build host: what the I/O Supervisor does with the flag. The guest readings are in `docs/testing/storage-probe-98-me.md`, readings 23 to 26.

## The side started in two phases

What was run for record 0034, section 2.15 (questions 1060 and 1061; the holding device left marked initializing by `RdcuMsIvSide` and opened by the side table's `Begin`, and the front end's dispatch refusing a device with no extension), on the build host, with rdc-usb-core at the pin of class batch 17 (`e83c301f`) for its headers and the kits in the worktree's `tools\`. No guest, machine, emulator or device took part. Each is a single reading.

| Run | Result |
|---|---|
| `scripts/test-mswd.ps1`, MSVC 6.0 x86, C `/W4 /WX /Za /Od` and `/Za /O2`, and Open Watcom 2, each with `RDCUMS_WD_IOS` | 1,108 checks, 0 failures, each |
| the same, WDK 7.1 amd64 (no `RDCUMS_WD_IOS`, as the amd64 image) | 1,018 checks, 0 failures |
| altered copies of `rdcumswd.c` and `rdcuclwm.c`, each built with MSVC 6.0 `/W4 /WX /Za /Od` with `RDCUMS_WD_IOS` | 73 of 73 caught |
| `rdcumsiv.c`'s two phases read from its source, and its altered copies | read; 3 of 3 caught |
| `scripts/test-msis.ps1`, MSVC 6.0 x86 `/Od` and `/O2`, Open Watcom 2, WDK 7.1 amd64 | 391 checks, 0 failures, each; altered copies 123 of 123 caught |
| `scripts/test-storage.ps1`, MSVC 6.0 and Open Watcom 2 | `rdcumstr` 730, `rdcumstw` 269, `rdcumstl` 294, `rdcumsct` 5,851, `rdcumslu` 922, `rdcumsts` 300, `rdcumste` 272 checks, 0 failures each |
| `scripts/build-msfe.ps1` | x86 `rdcumsc.sys` 87,648 bytes, `rdcumsio.pdr` 5,455 bytes, amd64 `rdcumsc.sys` 51,712 bytes; imports within their lists and both Windows 98 floors; `WINWDM.386` supplies the 49 imports of `rdcumsc.imports` |

What the checks read: `TestIosSide` of `rdcumswt.c`, over an I/O Supervisor side of the test's that starts in the same two phases. A request of the holding device (no extension) in the first phase, sent through the driver object's table of the load before (the NT side's), is refused for each of Plug and Play, power, system control and an open: `STATUS_INVALID_DEVICE_REQUEST`, completed once, no side asked, nothing passed down, and the next power request let go once for power. `Begin` is called once, after the side is published and `AddDevice` is set, while an open of the device is still refused. After `DriverEntry`, the device is open and an open of it is the side's. A device with no extension that the side does not take is refused after the side was asked. With no side offered under VMM, the log side is taken and no `Begin` is called. The altered copies added (by name in `scripts/test-mswd.ps1`) are `noext-pnp-read`, `noext-power-read`, `noext-power-unstarted`, `noext-sysctl-read`, `side-kept-at-entry` and `ios-opened-before-published`; `refused-passed` and `side-passdown-unasked` are written again for the guard's lines. Of `rdcumsiv.c`, read from its source: `iv-opened-in-first-phase`, `iv-begin-not-opening` and `iv-begin-unset`.

**Not read** on the build host: `rdcumsiv.c`'s phases running (its VxD part runs under VMM alone, read here only from its source), and the I/O Manager's refusal of an open of a device marked initializing, which the test's kernel models. Not read yet in a guest.

## The side under WINWDM.386

What was run for record 0034, section 2.16 (questions 1120 to 1123; the host told by the `DevLoader` of the image's own driver key, under `WINWDM.386` a child matched to its devnode by its driver key name and the side's table written in the front end's devnode's hardware key, and the port driver file's route chosen at each `AEP_INITIALIZE` by the loader of the devnode's parent), on the build host, with rdc-usb-core at `e83c301f` for its headers and the kits of the class batch 22 worktree's `tools\`. No guest, machine, emulator or device took part. Each is a single reading.

| Run | Result |
|---|---|
| `scripts/test-msis.ps1`, MSVC 6.0 x86 `/Od` and `/O2`, Open Watcom 2, WDK 7.1 amd64 | 410 checks, 0 failures, each; altered copies 137 of 137 caught |
| `scripts/test-mswd.ps1`, MSVC 6.0 x86 `/Od` and `/O2` and Open Watcom 2 with `RDCUMS_WD_IOS`, WDK 7.1 amd64 | 1,111 checks, 0 failures, each; amd64 1,019; altered copies of `rdcumswd.c` and `rdcuclwm.c` 75 of 75 caught |
| `rdcumsiv.c` read from its source (the two phases and section 2.16's rules), and its altered copies | read; 7 of 7 caught |
| `rdcumsio.c` read from its source (the route), and its altered copies | read; 5 of 5 caught |
| `scripts/test-uasfe.ps1`, MSVC 6.0 `/Od` and `/O2`, Open Watcom 2, WDK 7.1 amd64 | `rdcuaswt` 4,663 checks (amd64 4,418), `rdcuastf` 73, `rdcuastb` 81, 0 failures each; altered copies 197 of 197 caught |
| `scripts/test-msxp.ps1` | the names of both builds, 11 checks each, 0 failures; altered copies 45 of 45 caught |
| `scripts/build-msfe.ps1` | x86 `rdcumsc.sys` 93,056 bytes, `rdcumsio.pdr` 6,503 bytes, amd64 `rdcumsc.sys` 56,320 bytes; imports within their lists and both Windows 98 floors; `WINWDM.386` supplies the 51 imports of `rdcumsc.imports` |
| `scripts/build-uasfe.ps1` | x86 `rdcuas.sys` 105,856 bytes, `rdcuasio.pdr` 6,509 bytes, amd64 `rdcuas.sys` 97,280 bytes; imports within their lists and both Windows 98 floors |

What the checks read: `TestBridge95` of `rdcumsit.c`, the bridge's pure part: the host by a `DevLoader` value (`*NTKERN` and `*WDMKIT` in any case, with or without the zero; another loader, an empty value, none, a name cut short, longer or followed by more refused); the registry path in ASCII (a zero inside, a character past 7Fh, no room for the zero, an empty path refused; an odd byte count taken to its whole characters); the driver key names' match (any case, with or without zeros; another name, a longer or shorter one, an empty one and a character past 7Fh never the same); the table's extent (the system arena to its last byte; below it, a wrap past 4 GB or a length of 0 refused); the port driver file's route with no table kept and with each loader's kept, in both orders. `TestIosSide` of `rdcumswt.c` and the UAS suite's side test: the side given the registry path `DriverEntry` was given. The altered copies added: in `test-msis.ps1`, `ib-host-any-case-off`, `ib-host-tail-taken`, `ib-host-short-taken`, `ib-host-wdmkit-as-ntkern`, `ib-path-no-room-check`, `ib-path-high-taken`, `ib-key-length-ignored`, `ib-key-empty-same`, `ib-key-high-taken`, `ib-arena-low`, `ib-arena-wrap`, `ib-route-other-kept`, `ib-route-none-taken`, `ib-route-value-as-ntkern`; in `test-mswd.ps1`, `ios-path-not-given`, and read from the sources, `iv-host-unread`, `iv-host-unkept`, `iv-unpublished`, `iv-ntkern-asked-under-winwdm`, `io-route-refuse-passed`, `io-route-unasked`, `io-kept-unset`, `io-extent-unchecked`, `io-length-unchecked`.

**Not read** on the build host: the VMM and CONFIGMG calls of `rdcumsiv.c` and `rdcumsio.c` running (read only from their source); what `WINWDM.386` answers for the child's driver key name; whether the device installer binds the child on Windows 95 by `rdcumsio.inf`, and whether the I/O Supervisor loads the port driver file for it there. Those are V8. The Windows 95 OSR2 guest readings for task 5.3-R follow.

## Readings on Windows 95 OSR2 under WINWDM.386

Two earlier single xHCI emulator readings with WINWDM at `979c50d`
showed the `*WDMKIT` route, the GenDisk devnode bound by the rig's
child INF, matching driver key names, and the port driver file
taking the side's table. Both reached D:, passed the known-file read
and the guest and host write compares, and logged DCB unconfiguration
on pull. The batch did not finish measuring letter withdrawal or return.

### Hosted IOS attachment during the xHCI split

The single `split211-reg-95-osr2-msc-stick` emulator reading started
the storage function and selected the IOS side. Bulk-Only INQUIRY and
READ CAPACITY succeeded. WINWDM discovered the GenDisk PDO in
BusRelations and CONFIGMG accepted an ordinary reenumeration request submitted
outside its own processing (`run-debugcon.log:142-144`). CONFIGMG never
delivered the corresponding `CONFIG_ENUMERATE` callback, so WINWDM
did not create the disk devnode
and IOS had no child to attach. At WINWDM `979c50d`,
`src/kernel/vxd_pnp.c:1058` submits the request and lines 1899-1917
create the devnode in that callback. The pre-move stick control did log
devnode creation but also timed out without PDR registration or a
drive letter. These readings establish the failed attachment on both
sides of the controller move. The pre-move trace does not establish
the same missing callback.

The single `split211-reg-95-osr2-fault` emulator control created
GenDisk before storage driver registration returned
(`run-debugcon.log:446,465,826`) and reached IOS and the initial
file compare. The stick reruns still missed the child with the DOS box
minimized, both with and without the default IDE CD-ROM. Those
controls ruled out the stale foreground launch and the empty CD-ROM
as causes of the missing callback. Waiting for driver registration
to return could withhold the child CONFIGMG was waiting for.
Synchronous reenumeration at appy time did not restore reliable
delivery. The nested START trace (`w95-trace4`,
`run-debugcon.log:157-189,269-281,306-307`) showed START waiting
inside driver registration and timing out before the image finished
loading.

The fix is rdc-winwdm record 0059, hosted child publication. WINWDM
registers the enumerator before the driver so CONFIGMG can pull
BusRelations during `CONFIG_ENUMERATE` and publish the returned PDOs
in its own processing. WINWDM defers START during nested driver
registration so the registrations can return. A worker fallback
discovers children if the pull does not finish publication, and uses
ordinary reenumeration at appy time when a child still needs a devnode.

### Hosted Windows 95 OSR2 stick pull and return

Each row is a single QEMU xHCI emulator reading of `msc-stick` under
`WINWDM.386`, with the default IDE CD-ROM present. The rig uses
`RDCUMSPC.INF` to bind the GenDisk child to the staged
`rdcumsio.pdr`. The CD-ROM was present for boot; the case did not exercise optical I/O.

| Reading | What was read |
|---|---|
| `fdstor-95-osr2-msc-fix7` | WINWDM `b56ffd70`. GenDisk, `*WDMKIT` value and table route, `IOS_Register`, DCB configuration, D:, directory listing, known-file read and 65,536-byte write with equal guest and host compares. Pull reached `AEP_UNCONFIG_DCB` with zero later requests on that DCB. |
| `fdstor-95-osr2-msc-fix7-r2` | WINWDM `b56ffd70`. Independently read GenDisk, `IOS_Register`, DCB configuration, D:, directory listing, known-file read, equal compares of the 65,536-byte write, and DCB unconfiguration with zero later requests on pull. |
| `fdstor-95-osr2-msc-fix9` | WINWDM `a82d542b`. D: mounted, the known-file read and the guest write compare passed, and the host read back 262,144 equal bytes. Pull reached DCB unconfiguration. |
| `fdstor-95-osr2-msc-fix12` | WINWDM `b56ffd70` with rig `41cca549`. The hosted IOS route, table, registration, initialization and DCB configuration passed. D: mounted and passed the directory listing, known-file read and 256 KiB write, with 262,144 equal bytes on host readback. DCB unconfiguration and no later requests passed. `ST GONE`, successful replug, a fresh USB function start, and `ST DRIVE2 D ok` passed. The run exited 0. |
| `fdstor-95-osr2-msc-fix13` | Merged shipping WINWDM `9bbfb334` with the fix12 native-probe rig (`41cca549`). The hosted IOS table route, registration, initialization and DCB configuration passed. D: mounted and passed the directory listing, known-file read and 256 KiB write, with 262,144 equal bytes on host readback. DCB unconfiguration passed with zero later requests. Letter withdrawal, replug, a fresh USB function start, and `ST DRIVE2 D ok` passed. The run exited 0. |

In fix7, fix7-r2 and fix9 the old batch used file visibility to check
whether the drive letter was gone. The batch did not reach the replug
trigger, and those runs exited 2. In fix12 the native probe waited for
the old letter's bit to clear in `GetLogicalDrives`, then looked for
the matching volume after the host replugged the stick.

Task 5.5-R remains open. The `msc-r55-release` xHCI leg uses the
shipping `rdcumsc.sys`, `rdcumsio.pdr` and `rdcumsio.inf` in their
Windows 95 installation locations. While the drive is mounted it
exports the GenDisk Enum and Storage Class keys. It requires the Enum
instance WINWDM just created to name the Storage class key whose
`InfPath` is `rdcumsio.inf`, whose `InfSection` is `Child` and whose
IOS port driver is `rdcumsio.pdr`. WINWDM derives the PDO's driver key
property from the Enum `Driver` value, which the storage side matches
before accepting the IOS devnode. The mounted volume must pass the
known-file read and a 262,144-byte write and host readback compare.

The single Windows 95 OSR2 xHCI emulator reading
`fdstor-95-osr2-r55-release` passed with the shipping storage images.
The GenDisk instance's Enum `Driver` value and the Storage class key
bound by `rdcumsio.inf` section `Child` were both `Storage\0000`.
D: mounted, the known-file read and write readback passed, and the
host compared all 262,144 bytes equal. The run exited 0.

The `msc-r55-order` xHCI probe leg reads the pull sequence. It uses the
IOS probe images and child INF, the native letter check and a shipping
WINWDM image that logs the native `CM_Remove_SubTree` result. The
evaluator links the stick's GenDisk devnode to its IOS DDB and DCB and
reports the debug console line numbers of DCB unconfiguration, successful
`REMOVE_DEVICE` and successful `CM_Remove_SubTree` for that child. All
three must occur between the host's pull and replug. WINWDM must finish
the child's WDM removal before CONFIGMG returns. Record 0034's V8
asks where IOS unconfiguration falls in that sequence. Section 2.12
allows the DCB and child ends to arrive in either order.

The single Windows 95 OSR2 xHCI emulator reading
`fdstor-95-osr2-r55-order` observed successful `REMOVE_DEVICE`
at debug console line 4329, DCB unconfiguration at line 4386 and
successful `CM_Remove_SubTree` at line 4401 for the same disk
between pull and replug. The known-file read and the 262,144-byte
host compare passed. The native helper reported `ST GONE ok` and
`ST DRIVE2 D ok` and the USB function restarted. The run reached
`ST END` and its pull-order check passed. The evaluator failed the
native-probe check because the batch echoed `ST B3 native` with
a trailing space before the COM1 redirection. The evaluator now
accepts that trailing space, with a host fixture for the serial line.

The host fixtures cover each placement of the IOS event. They reject
a missing event, a mismatched DCB, child ID or devnode, a failed or
ambiguous CONFIGMG result, a native return before WDM child removal,
and events outside the pull window. An OSR2 xHCI rerun of
`msc-r55-order` with the corrected native-probe check is owed.

### Hosted EHCI copy with approximate WDM

In the single Windows 95 OSR2 EHCI emulator reading
`rel1r-1.6m-osr2-approx-storage-r4`, with WINWDM's approximate WDM
mode, D: mounted and the directory listing and known-file read passed.
The batch reached `ST COPY begin` and timed out before `COPY /B`
returned. The host extracted 65,536 bytes, the source file's length
in that run. This reading used the earlier 64 KiB write fixture.
The extraction report did not establish byte equality, the size of
IOS's requests, or the last request still outstanding.

The run's storage image lacked the request and completion probe. The IOS
DCB advertises at most 64 KiB per transfer and 16 scatter elements,
and Bulk-Only commands have a separate 64 KiB cap. The passing
xHCI comparisons establish long-write coverage for that configuration.

The single Windows 95 OSR2 emulator reading
`fdstor-95-osr2-msc-ehci-trace2` used QEMU EHCI,
`WdmApproximate=1` in `SYSTEM.INI`, the trace build of rdc-winwdm
dev commit `9bbfb334` with record 0059's hosted child publication,
and the FD probe images. In the copy-only case, D: mounted, the
directory listing and known-file read passed, and the guest reported
`ST COPY ok` and `ST READBACK ok`. The host read 262,144 bytes from
the stick image and compared them equal. The run exited 0. The stick
stayed attached for this case.

The 64 KiB COPY stall was observed only with the older WINWDM input
in the earlier release reading. It did not recur with the merged
publication fix.

## Build-host checks of the merged rig and storage side

The rig self-test with the fix12 package passed 6,359 checks, with
zero failures and five media checks skipped for missing NT and StoreJet
package files. It checks that a standard hosted stick package needs
`RST95.EXE` and that the copy-only control can omit it. The storage
evaluator passed 1,710 assertions with zero failures and caught 96 of 96
altered copies. A standard hosted stick run must show the native probe
marker as well as the host replug and a fresh USB function start.

The IOS side suite passed 517 checks on each of three x86 legs with
boot accounting, and 477 each on the other x86 leg and amd64. It
caught 153 of 153 altered copies. The 128 KiB write checks verify
each command's LBA and payload and a single IOS completion for both
the flat and scatter requests. The scatter request crosses the 64 KiB
boundary and gathers the first entry's tail with the next entry.

The WDM storage suite passed 9,939 checks on each of its three x86
legs with boot accounting, 4,186 on its other x86 leg and 1,248 on
amd64. It caught 107 of 107 altered copies. The source checks caught
eight of eight for the IOS VMM bridge and six of six for the port
driver file.

The Bulk-Only proof (`rdcumsbw` in `scripts/test-urbad.ps1`) passed 711
checks on each of four legs, with zero failures. It caught 13 of 13
altered copies, including `legacy-command-cap-ignored`. Its 192-block
write splits into WRITE(10) commands of 128 and 64 blocks.
The native probe host test (`tests/guests/winwdm/test_st95.c`) passed
13 scenarios with zero failures.

## Late insertion at registration depth one

The single Windows 95 OSR2 emulator reading fdstor-95-osr2-depth1-trace
inserted the stick after the xHCI root hub started and registered. The
storage function was the only active driver registration. WINWDM timed
out in CONFIG_START, then loaded rdcumsc.sys and started the function
after registration had returned. The trace did not reach IOS_Register
or a drive letter (run-debugcon.log lines 283-316 and 418-455).

WINWDM record 0059 describes the fix. The late-insertion rig checks that
CONFIG_START queues startup and succeeds, registration returns before
the first image load, and normal reenumeration creates the disk devnode
under the storage function. The rig also checks IOS attachment and the
guest and host data compares. Its host self-test passed 6,428 checks,
including 34 for late insertion, with no failures. The late-insertion
trace and the ordinary shipping stick reading are owed.

## IOS surprise removal during a copy

Record 0084's host reading used fake IOS, a fake clock and a fake
IFSMgr query. The pending notice answered given, waiting and
ingress IOPs once with 17h, including a retry still in its pause.
Late transport completion returned the private blocks alone.
Re-entrant IOP timeout AEPs claimed a given IOP and a waiter without
re-arming. Requests arriving during the hold and one crossing the
ingress gate returned 17h. Another unit kept its queued request and
served it normally. The present-device retry matrix still passed,
including the immediate 17h on NO_DEVICE and KEPT.

The no-letter and all-free cases returned without a pause. A busy
letter became free after 62 fake one-second waits. The free letter
was queried once. The event routine answered a timer event and an
IOP calldown during the wait, logged the 60 s note once, traced the
changed query results and counted both direct drain and re-entrant
answers. The boot disk was exempt. Pending, unconfigure,
uninitialize, child removal and unit departure freed the record
and blocks once.

| Script | Host reading |
|---|---|
| test-msis.ps1 | 1,255 checks on the non-boot MSVC 6.0 x86 and WDK 7.1 amd64 legs, 1,306 on each of the three boot x86 legs. 208 of 208 altered copies caught. |
| test-mswd.ps1 | 4,188 checks on the non-boot x86 leg, 9,977 on each boot x86 leg, 1,248 on amd64. 112 WDM, eight bridge and six PDR altered copies caught. |
| test-msfe.ps1 | 68 checks on each of five SRB legs and all 30 altered copies caught. Its WDM and source checks returned the same counts as test-mswd.ps1. |
| test-msnt.ps1 | 212,814 checks each on the two ordinary MSVC 6.0 legs and Open Watcom, 281 on the read-only probe leg. 235 of 235 altered copies caught. The NT link export check passed 34 checks and caught nine altered copies. |
| test-msxp.ps1 | 269 storage route, 93 UAS route, 11 storage names, 11 UAS names and 136 read-only route checks on each of two compiler legs. 50 of 50 altered copies caught. |
| test-uasfe.ps1 | 406 WDM layout, 112 SRB and 81 transport snapshot checks per leg. The WDM front-end suite passed 12,216 checks on each of three x86 legs and 11,754 on amd64. 290 of 290 altered copies caught. |
| test-uas.ps1 | IU, WDM layout, decisions and engine passed 142, 406, 186 and 3,595 checks, respectively, on each of two compiler legs. Each caught 36 decision and 133 engine altered copies. The nested mapper run caught all 65 altered copies. |

The ordinary storage and separate E9 images built for x86 and
amd64, as did the UAS images sharing this IOS side. Both Windows
98 import floors and the amd64 import lists passed. Both storage
builds also passed the WINWDM.386 import check. The PDR link for
each build had zero warnings and three locked LE objects. Each x86
SYS contains the IFSMgr query call at service 0040004Fh.

After integration with record 0079, the fake IOS tests ran the
watchdog before the pending mark and between the mark and the
drain. The first claim kept its timeout answer. The second
answered 17h without fencing. A transport timeout arriving in
the same gap answered 17h without recovery. A drain that won
closed the unlaunched request's dispatch gate, answered both
the given IOP and registered follower, and left late transport
handback private. A stale watchdog and a new timeout AEP could
not reclaim the drained IOPs. Four altered copies failed the
corresponding race checks.

This is a host and build reading. Task 5.9-R holds the Windows 98 SE
and ME guest comparison, including the thread and Plug and Play
effects of the IOS wait and the replug reading.

## The surprise removal reading on Windows 98 Second Edition (task 5.9-R, part)

One 0.1.1.0 control and one candidate leg, each the plain pull-during-copy
reading on Windows 98 Second Edition over QEMU xHCI: six cycles asked for, a 96 MiB
copy to the stick, the stick removed (QMP device_del) after the first 64 KiB
reached its backing image, a replug and a hashed copy of 4 MiB. A cycle whose
copy ended before the removal was acknowledged is a rig stop, not a result.
Both legs started from the same 98 SE base (w98se-nonusb.qcow2, SHA-256
4fe54dfbb5df04cf8f3968e4a68a8279a503840b9df7f5c424ef1513d6e1c3c9) and the
same helper (E0HELP.EXE 6997cc438f4a3b484c64a92d85576e2eb092344ba2adfc0d8d6da7a53bce873f).

| Leg | Package SHA-256 | rdcumsc.sys | rdcumsio.pdr | Result |
|---|---|---|---|---|
| Control 0.1.1.0 | 0eb34916d63ac771760bbc887beb4ae937c661ec022339acaea21bd6ec4b2d6d | 848310c18240de27f0fd9050d270fa3a30cc5a877aeab33ea271b18b701cd5ad | 05a3441b1ab9ba097deb7324e63c7136c76f8bb9baa8a5291829b2b8ddc3cf7e | Five counted cuts, no exception, no stall, heartbeat alive; Disk Write Error prompts keyed in every cut; stick readback matched |
| Candidate | f9cd8aaf3e4ee029e066fa478f0378a2730939650bd4bce867101518f0d0d9ff | 8691c8eb10d4ef14d1a908c4beb9f943f27762b65fe55b200892b4143c85ba9c | 9971c2e9531090ed81f052633d8c6677b2fcc01d0b333dac36029d5b122a7dc4 | Five counted cuts, no exception, no stall, heartbeat alive; stick readback matched |

The first cycle of each leg ended without a cut (the copy returned success
around the removal); it is not counted as a result and the rig retried it
within the leg, the five cycles after it being the counted cuts. The installed drivers
read back from the guest disk matched the package in both legs. The
candidate is the branch built at its head before the last tests-only commit;
the driver sources did not change after.

What it shows and what it does not. The candidate went through five
mid-copy removals with no exception and no hang. The control did the same in
this leg: it showed the Windows write-error prompts but no exception, though
an earlier control leg of the same rig froze on a garbled screen after the
cut, so the control's fault is not reproduced every time and this pair does
not prove the old fault is gone. The later whole-leg reruns of this pair ended at the rig's
setup step (the Run box) before any pull and give no reading.

Not read yet, and left to the release candidate by the maintainers' decision:
the hold readings (Explorer and another drive during the hold, a second USB
arrival delayed then delivered, shutdown with the copy program open, release
on close) and every Windows ME reading. The open-ended hold stays provisional
until the hold readings show that it blocks nothing beyond Plug and Play.
