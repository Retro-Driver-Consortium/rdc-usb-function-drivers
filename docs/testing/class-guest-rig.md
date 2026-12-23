# The class guest rig over rdc-winwdm

Readings of `tests/guests/winwdm` (roadmap questions 737 to 742): the rig that runs this repository's drivers hosted by rdc-winwdm in QEMU guests, `rdcuhdu.sys` with the HID class stand-in's `hidclass.sys` (design records 0023 and 0036) and `rdcuser.sys`'s NT side (design record 0038), under `WDMHOST.SYS` on Windows NT 3.51 and 4.0 and under `WINWDM.386` on Windows 95. What each case does and checks is the rig's `README.md`.

## The rig on the build host

`run_clswdm.py selftest`, host only, no guest, against an rdc-usb-windows checkout at `d3b417e3` (`tests/guests/nt/ntvm.py`, `floppy.py`, `tests/guests/winwdm-usbd/run_wwusbd.py`), with the package of the readings below and the MS-DOS 7.1 boot floppy of rdc-usb-windows's `winwdm-usbd` readings (SHA-256 `a003128d5d926cd06263a0459ceb6eb6b63bd2d33b9249a740f26651b6df75b9`): 132 checks, 0 failed. The seven cases' checks each pass over logs made up for their expected outcome, and each fails with any one of the made-up debug console and COM1 lines taken away and with a contrary line (an unresolved or missing import) added; the FTDI case fails with four modem-control requests that all raise both lines and with one line request that failed; each NT case's `RUN.CMD` ends with `DONE.TXT` and is ASCII; each NT case's QEMU arguments hold `qemu-xhci` at 00:05.0, with the device on it except in the keyboard cases, where it is plugged later; the Windows 95 registry file names the keyboard's instance; the NT HID and serial floppies and the Windows 95 boot and data floppies were made and read back: `RUN.CMD` as written and every file of the package on them, the boot floppy's `AUTOEXEC.BAT` the rig's and its `JO.SYS` gone. A `WINWDM.386` without stage 2's line, "WINWDM: stage 2 started", is refused as a file missing (exit 4), and one with it is taken (two made-up images); with rdc-winwdm's tracked `bin/WIN3/WINWDM.386` (`ac712e49369798c71ec03f79ed58eaef917e78755bdfe66ad693d001ed19e722`) as the package's, the selftest skipped the Windows 95 media for that reason.

The package: `WDMHOST.SYS` (`00fab3bb8e6fd790f326d1e933990271ed8843393647320bc26fcc34ccca9c64`), `HOSTCTL.EXE` (`f39e67cc6d067bb7f3e7931e35906b2ebb087c9be4dfd46bb12c578836e8b7ac`) rdc-winwdm's tracked images at its `e46c351`; `WINWDM.386` (`d59c877ed58dd9f60368d711077223710e557a3a29c267124c7c46121ebbc039`) built from rdc-winwdm's source at `e46c351` by `make build/WINWDM.386` (GCC's i686 MinGW cross compiler, NASM and JWlink), exit 0; `rdcuxhci.sys` (`6a803fe549869831d17f04e8ffebecf04b31cb22e4ab23b237f7a72613b7d904`) and `rdcuxhci.inf` (`dac845069d784a28ff5d5bcac33c88c2178c8fcecd1abf585fefbd35c4eeeb82`), rdc-usb-windows's qemu flavour built at `f93baeab` (its batch 9, merged into its dev at `d3b417e3`); `hidclass.sys` (`64f3dd15cb6b3f359df073933e10ddf6a9d7e2bbb49da5e2a64681e0975460d9`, 49,888 bytes) and `rdcuhdu.sys` (`56df5a18976bc2cbbe32ee2636276b5bc814eab575c132994ef0642ae615c2f2`, 46,944 bytes) by `scripts/build-hidclass.ps1` and `scripts/build-hidmini.ps1` at `70c9d81` (`wt/clsnext24`); the x86 `rdcuser.sys` (`74b4e7e8ae12b0a528b45771c55d5ee7313fa2b5a9e1ed18bf5fd748b70f5423`, 52,704 bytes) by `scripts/build-srfe.ps1` at `2e9d211` (`wt/serialnt`); each with rdc-usb-core at `ff006f8`, its `scripts/core.commit`, every build exit 0; `rdcusrss.exe` (`494d0cc8be40433296580939d8d17ccad7a080ebf053fe1d2f4a80aa7c84fcaa`, 6,656 bytes) by `build-rdcusrss.cmd` at `3c4095f`, its imports 17 names of `kernel32.dll` and 3 of `advapi32.dll`, its console subsystem version 3.10.

`rdcusrss.c` compiled with GCC's i686 MinGW cross compiler on the build host with `-Wall -Wextra`, no warning: a check of the source only; the program the rig runs is MSVC 6.0's (`build-rdcusrss.cmd`).

## Guest readings

Windows 95 OSR2, case `hid-kbd`, with the tracked `bin/WIN3/WINWDM.386` above as the package's (before the check that refuses it), once: exit 2. The set-up start ended with its end line and listed the four files on the disk; the run start reached the desktop, and in 900 s the debug console had only the kit's two start-up lines ("DriverEntry and control device ready", "filter stack, deferred completion and cancellation PASS"): no "WINWDM: stage 2 started", no devnode taken. That image is the imported tree's, of the first stage only (rdc-winwdm `docs/roadmap.md`, task 0.4); the string is not in it. So nothing of this repository's drivers was read; the reading is to be taken again with the image built from source.

Windows 95 OSR2, case `hid-kbd`, again with `WINWDM.386` built from source (`d59c877ed58dd9f60368d711077223710e557a3a29c267124c7c46121ebbc039`), rig at `cd8f13a`, once: exit 2 (the run start's 900 s ended without the device's outcome). Read in the debug console: "WINWDM: stage 2 started"; the controller's devnode taken, `rdcuxhci.sys` loaded (77 imports, 0 missing), `START_DEVICE 00000000`; the root hub `USB\RDCUXHCI_ROOT_HUB\0` `START_DEVICE 00000000`; the keyboard enumerated (0627:0001) and its devnode made as `USB\VID_0627&PID_0001\68284-0000:00:05.0-1`, the instance the registry file names; then "WINWDM PnP: loading C:\WINDOWS\SYSTEM32\DRIVERS\rdcuhdu.sys" and no line after it. The last screen: "A fatal exception 0E has occurred at 0028:C0019BD2 in VXD IFSMGR(01) + 00002DAA". The last step logged was the loading of the minidriver, after "WINWDM: the file worker made"; no mapping result and no `DriverEntry` of `rdcuhdu.sys` or `hidclass.sys` was logged. Which operation of the load the exception came in, and its cause, were not established. Not looked into here (rdc-winwdm's file services). The rig counts this as not finished (2), not as a stop (3): a Windows 95 fatal exception screen leaves QEMU running, and the rig reads only QEMU's end.

Windows NT 4.0, case `ser-ftdi`, rig at `cd8f13a`, the package above, once (235 s): exit 1, 19 of 21 checks passed. Passed: the controller and `rdcuser.sys` started under `WDMHOST.SYS`, "rdcusrnt: COM3 is a serial port", `\Device\RdcuSerial0` = `COM3` in `SERIALCOMM`, 4,096 bytes echoed at 9600 and at 115200 with equal sums, the timed read ending with no bytes after 2,000 ms, DTR and RTS on the device, the pending read ended at the removal (printed error 2: the program of `3c4095f` read the error after writing to the console, so the number may not be the read's; `rdcusrss.c` now takes each error before any output, not yet rebuilt or read), the close then succeeding, and after the device was plugged again `COM3` opened again (after 13 failed tries a second apart), named again, and the start line written a second time. Failed:

- "the FTDI module's rates on the device": QEMU's trace has 9600 and 115384 for 115200, the rate of the divisor the driver sent; the check wanted 115200 written. A check of the rig, not of the driver: it now takes a rate within 3 % of the one asked (selftest four checks), and over this reading's trace it passes.
- "the COM3 link gone after the removal": with the handle still open after the removal, `SR GONE-LINK COM3 present \Device\RdcuSerial0`, while the `SERIALCOMM` value was gone (`SR GONE-SERIALCOMM values=1`, `Serial0=COM1` only). Design record 0038 has the link and the value taken away at `Left`, while a program may still hold a handle on the old device. Not looked into here (the serial lane's); `rdcusrnt.c`'s `NtUnpublish` deletes the link and the value one after the other, so that the value went and the link stayed is not explained by the code read.

Windows NT 4.0, case `hid-kbd`, rig at `5ab3948`, once: exit 2, no `DONE.TXT` in 900 s. The four screens of the log-on steps and the last one all show "Begin Logon"; the debug console is empty. The keys went to QEMU's USB keyboard, on the bus from the boot, not to the PS/2 keyboard NT reads (inferred from the serial case, which has no USB keyboard and logged on with the same steps). Nothing of the drivers was read. The rig now plugs the keyboard once the command is typed (`README.md`); to be read again.

Windows NT 4.0, case `hid-kbd`, rig at `b0a09d2` (the keyboard plugged once the command was typed), once (239 s): exit 1, 5 of 7 checks passed. The log-on and the command ran; `hidclass.sys` mapped as `rdcuhdu.sys`'s dependency, `rdcuhdu.sys` mapped, `DriverEntry -> 0`, the keyboard `USB\VID_0627&PID_0001` (QEMU USB Keyboard) given to `rdcuhdu`, `AddDevice -> 0`, "hid 0627:0001 interface 0: passed up whole, a report descriptor of 63 bytes", and at the unplug "host: node 2 USB\VID_0627&PID_0001 is gone". The two checks that failed have their lines in the debug console, but not at a line's start: one console line reads "hid 0627:0001: reports of a keyboardhidclass 0627:0001: 1 collection(s) served, any other's reports droppedhost: node 2 rdcuhdu start device -> 0", and another "hidclass: NT 4.00hidclass: kbdclass ConnectMultiplePorts is not 1: ...host: rdcuhdu DriverEntry -> 0". The format strings in `rdcuhcsp.c` and `rdcuhcwd.c` end with a line end, so the line ends were lost between the stand-in's and the minidriver's log calls and the console; `rdcuser.sys`'s lines through the same call kept theirs. Not looked into here (the HID lane's). The checks stay anchored at a line's start.

The other HID cases, rig at `b0a09d2`, each once: NT 4.0 `hid-mouse` and `hid-tablet`, NT 3.51 `hid-kbd` and `hid-mouse`: exit 1 each, the same 5 of 7 checks passed and the same two failed, with the two lines in each debug console after "reports of a ..." on one console line, as above. NT 4.0 `hid-replug`: exit 1, 6 of 11 passed: as `hid-kbd` for the first start, the glued line twice (nodes 2 and 3), so both starts were made and the minidriver's start line came twice; "hidclass 0627:0001: not connected, no more reads" is not in the debug console at all after the unplug. That line is never logged on this host and controller: the host takes the surprise removal as a stop, and the stand-in's transport is closed before its read is cancelled; the debug console logs `host: node N surprise removal -> 0` and `host: node N remove -> 0` instead, and the minidriver starts again on the plug. The `hid-replug` check asks for those two lines, in that order, and the three start lines again after them; the selftest holds a log that passes, one with no removal, one with only one of the two removal lines and one with the removal but no start after it, each of the last three failing.

The other serial cases, rig at `b0a09d2`, each once: NT 3.51 `ser-ftdi`: exit 1, 20 of 21 passed, the rates check passing over QEMU's divisor rate, the COM3 link present after the removal as on NT 4.0. NT 4.0 `ser-pl2303` (`chipemu.py`'s PL2303HX over usbredir): exit 0, 15 of 15 passed, the module's line coding at 9600 and 115200, the control lines after the first rate, DTR raised and dropped.

Every other case: not read yet in a guest.

## Dual-mode StoreJet and hosted hub topology

A short note on the rig alone (rdc-usb-windows readings 5.3-R and 18.4-R,
its design records 0053 and 0067, and this repository's record 0056 for the
NT boot provider). On the build host, with no guest, `test_fdrigs.py`
passed. The fixtures construct all three StoreJet batch policies, including
the forced second boot. They check the topology disks, signatures,
controller and device arguments, Windows 95 run and NT and Windows 95
verdicts. Each of the five Windows 95 UAS checks fails with its own
contrary fixture. A simulated QMP disconnect or FAT parse error gives
exit 2 and leaves a result. The source check derives the hub IDs
from the driver headers and model descriptors. The class rig selftest
reported 0 failed, including four NT launch argument checks for topology.
`test_stochecks.py` reported 0 failed and caught all 39 altered copies.

On rig `4e05437a`, Windows NT 4.0 and Windows 95 OSR2 under rdc-winwdm
each passed one EHCI emulator reading (queue jobs `rel1w-18.4-nt40-ehci`
and `rel1w-18.4-95osr2-ehci`). Both logs report exit 0 and eight passed
checks. The external hub was at 480 Mb/s on port 1, the Bulk-Only disk
at 480 Mb/s on port 1.1, and guest I/O and host byte readback passed.
Windows 95 reports node start and parentage and the controller's map
status. Its per-node driver identities were unread.

The planned NT 4.0 xHCI topology run covers Bulk-Only disks. Its UAS
subcase reuses the separate root-attached SuperSpeed StoreJet result
`mscuas-r1.mscuas.mscuas-nt40-xhci-rq2`, which passed UAS binding,
alternate 1, nonzero streams and guest read and write byte comparisons.
The [UAS testing record](https://github.com/Retro-Driver-Consortium/rdc-usb-function-drivers/blob/32a046615912e09bf966b93a60302db3986f45c9/docs/testing/storage-uas-path.md)
also records a passing single-disk IOS UAS reading on Windows 95 OSR2.
The xHCI topology and three StoreJet policy legs remain to be read.

## The storage cases

A short note (the rig's change alone): the storage cases of `README.md`, "The storage cases" (`stowdm.py`, `stochecks.py`, the `nt` and `w95` cases `msc-*`, `RDCUMST.INF`).

Rig at `889073a`, on the build host, no guest: `test_stochecks.py`, the made-up readings of every storage check (`wdm` on 98 SE, ME, 2000 and XP for `msc` and `msc2`; `uas` on XP over xHCI and EHCI and on 98 SE over EHCI, one and two LUNs; `nt` on NT 4.0 and 3.51 for the three cases; `w95` on 95 retail and OSR2 with and without the probe's lines) each passing, each line the checks read taken away failing a check, the guest's lines turned to failures failing a check, and the contrary readings of the test failing their check: 0 failed; then 15 altered copies of `stochecks.py`, each weakening one check, 15 caught. `run_clswdm.py selftest` with an rdc-usb-windows checkout at `04ccd4f4`, a package of the HID and serial readings' files above with `rdcumsc.sys` added, and the boot floppy above: 722 checks, 0 failed, the earlier cases' checks unchanged in number and outcome, and the NT and Windows 95 storage floppies made and read back.

`scripts/build-msfe.ps1 -LogE9` on the build host (MSVC 6.0, the Windows 2000 and 98 DDKs and WDK 7.1 as `tools\` links), rdc-winwdm at its dev: the x86 `rdcumsc.sys` 80,192 bytes (`bf3d735d0c1cb83377bd6edc4eedcb5997f8c6154c4be0df79ca36c78ce56bac`), within its import lists, both Windows 98 floors and `WINWDM.386`'s 45 imports. Not staged.

Guest readings, emulator readings, each once, a smoke of the rig on one guest, Windows XP (xHCI98's installed XP base), QEMU's `usb-ehci`, rdc-usb-windows's guest files at `04ccd4f4` (staged again at `eeb24ec6` for the second `msc` reading, the same files):

- `wdm --case msc`, rig at `ca54495` with that image: exit 1. The reading ran to its end (setup, install, the stick plugged, written and compared on `D:`, pulled, plugged again, written and compared), but no line of the image was on port 0xE9: Windows had given the stick its own driver and a letter, with the test INF in place. The rig now sets `usbstor.inf` aside on the overlay first (`f814693`).
- `wdm --case msc`, rig at `f814693`, the same image: exit 0. "usbstor.inf set aside"; the stick's Found New Hardware wizard walked (3 pages); the image bound: `rdcumswd: platform facts ..., upper side nt`, the start line for 46f4:0001 (1 LUN), the NT side's slot line, the device started in the tree; after the pull the slot's `device removed`, the device gone from the tree; after the plug the start line again and the device started again; `SET_CONFIGURATION` (QEMU trace) twice for two starts; GET MAX LUN answered 0 and 1 LUN logged. No drive was found in 60 s either time, as the check expects under NT 5 (not read). G1, G3, G4, G6, G8 and G9 not read, with their reasons; S5 not read.
- `wdm --case uas`, rig at `ca54495`, `rdcuas.sys` built from `wt/rigfix2` at `c61cd37` by its `build-uasfe.ps1` (x86 45,568 bytes, `6ac98b7406804f76336d90fefbfb89c2890fc16ca65fa4b64c0e2321ae022cf9`, no 0xE9 copy), QEMU's `usb-uas` with one LUN: exit 1. The device's wizard walked (2 pages); QEMU's trace has 10 UAS commands on LUN 0, 8 read phases, no write phase, one CHECK CONDITION with 7 commands after it, no stream ids; no drive in 300 s, so the write was never asked. The rig ran to its end; what kept the units from a letter is the UAS lane's to read (the image wrote no log here).

### The UAS case on XP: its install, the firmware's commands and the disk signatures

A short note (light process, the rig's change alone: `stowdm.py`, `stochecks.py`, `test_stochecks.py`, `build-uasfe.ps1 -LogE9`; roadmap questions 861 to 863).

The `uas` reading above, read again from its files: every one of its 10 UAS commands carried the tag `0xadde`, which no tag of the engine's is (1 to 32), and all came before the system's first reset of the device; QEMU's trace has no `SET_CONFIGURATION` after that reset, and the tree after the wait shows the device with problem 1 (status `01806400`), not started, under its own name, with no unit device. So `rdcuas.sys` never ran: the commands, the CHECK CONDITION among them, were the firmware's, and the checks had read them as the image's. The rig had put `RDCUAS.INF`, which copies the image from the folder it is installed from, in the INF folder by hand; the walk stopped after the wizard's second page (that a request for the disk stopped the install is inferred: no screen of it was kept). Over the same files, `stochecks.py` now gives `commands` and `each-lun` fail with the 10 firmware commands named, U2 not read, and the new `device-started` and `units-started` fail.

On the build host, no guest: `test_stochecks.py`, 0 failed, 20 altered copies of 20 caught (the 15 above and five new: the firmware's commands counted, the boots' traces joined, the firmware's tag not read, the device's start not read, the unit count not read); the firmware's part is set aside from each boot's trace, and a second boot's firmware CHECK CONDITION leaves U2 not read; `run_clswdm.py selftest` with the rdc-usb-windows guest files at `04ccd4f4`: 0 failed. `set_disk_signature` run once on a stick made by `make_fat_image` with QEMU's `qemu-img`: signature `BE1AFDFA` before, `52444301` after, the rest of the MBR the same, `TESTDATA.BIN` read back whole.

`scripts/build-uasfe.ps1 -LogE9` on the build host (MSVC 6.0, the Windows 2000 and 98 DDKs and WDK 7.1 given by parameter), the sources of `60e0461`, rdc-usb-core at `7ebfbb6` for its headers: the x86 `rdcuas.sys` 50,560 bytes (`4b5fa532857b83c11130b83f3ca095538fa5942ee3432f30e1b594aa446866d1`), within its import lists and both Windows 98 floors. Not staged.

Guest reading, an emulator reading, once: `wdm --case uas` on XP over `usb-ehci`, the rig with questions 861 and 862's changes (before question 863's), that image, the same `RDCUAS.INF` (`4d2a421d529fe9fb5ee286f722fb9622f990be68a9bc5fc070f1b4465e1dad33`): exit 1. `install-sys` and `install-inf` passed, `DevicePath` read back as `%SystemRoot%\inf;C:\E0\UASPKG`; the wizard walked to its last page (3 pages), which names "USB Attached SCSI Storage (RDC)"; the image's log on port 0xE9: `rdcuasfd: platform facts 00080202, unit devices made` and `rdcuasfd: UAS engine bound, 1 units, largest command 65536, streamless`; the device started (status `0180600A`, problem 0) and its unit's device `RDCUUAS\DISK&VEN_QEMU&PROD_QEMU_HARDDISK&REV_2.5+` started under the name "QEMU QEMU HARDDISK UAS Device"; after the firmware's 10 commands, 277 of the engine's (tags 1 and 2), 209 read phases and 3 write phases, 2 CHECK CONDITIONs (status 2, residue 192), no stream ids; a third generic volume, signature `F75CB29D`, beside the medium's `BE1AFDFA`. No drive with `TESTDATA.BIN` was found in 300 s, so `drive-write` and `drive-read` failed. Question 863's signatures are not yet read in a guest; that the shared signature kept the letter away is inferred.

Two more guest readings, emulator readings, each once, on this machine, the same image and INF, XP over `usb-ehci` (two earlier attempts stopped at once on a QMP port another reading held, and read nothing). The raw result files of these readings and of the next (the traces, the device trees, diskpart's and the debug console's output) were not kept: the details below were read from them before they were lost. The guest queue keeps each run's log, with the rig's summary lines and checks alone (uasdx-xp-ehci-uas-r5, -r6 and -r7):

- The rig with question 863's signatures: exit 1. Its volume `SIGNATURE52444300OFFSET7E00` was in the tree; one write phase was observed; the engine bound, the device and its unit's device started, 267 engine commands with read phases; still no drive with `TESTDATA.BIN` in 300 s. Giving the stick a distinct signature did not restore a drive letter in this reading.

- The rig with question 864's probe as well: exit 1. No drive in 300 s; diskpart lists Disk 0 (8189 MB) and Disk 1 (504 MB, the medium) alone, and volumes C (NTFS) and E (the medium, FAT); the UAS unit's disk is not among them, though its unit's device and its volume are in the tree. `select disk 2` was refused ("The disk you specified is not valid"), so no letter was given and `content` failed with fc exit 2 (no file): the unit's data was not compared. The unit's device answers `IOCTL_SCSI_GET_ADDRESS` with port 0, path 0, target 0 (`rdcuaspd.c`, `PdControl`, as xHCI98's `uas_pdo.c` 816-823), which on this guest is also the system disk's address on its IDE port; that this hides the disk from the disk management view and keeps its letter away is inferred, not read.

- With `rdcuas.sys` from `d3c97a5` (record 0037, section 13; the x86 `-LogE9` image `37ac6321056405b5fce2a7a4f82b22a21a34e488444fd1844f647e864782e230`) and the rig with question 864's probe: exit 1. The image's log: `rdcuasfd: SCSI port number 2` before the engine bound (the units' answers to the address request are not logged; that they gave port 2 follows from the code, not read); the device and its unit's device started; 264 commands after the firmware's, 199 read phases, one write phase. Still no drive with `TESTDATA.BIN` in 300 s; diskpart again lists Disk 0 and Disk 1 alone, and `content` failed with "diskpart gave disk 2 no letter". So the shared SCSI address was not what kept the disk from diskpart's list and from a letter, or not alone; what does is not read.
- The same image, the rig with the probe's registry facts (`reg-units`, `reg-disk-enum`, `reg-mounted`, `mountvol`), this machine: exit 1, no drive with `TESTDATA.BIN` in 300 s, diskpart again Disk 0 and Disk 1 alone. The unit's key under `Enum\RDCUUAS` holds `Service` `disk`, `Class` `DiskDrive`, the disk class's GUID, `DeviceDesc` "Disk drive" and the hardware ids ending `USBSTOR\GenDisk` and `GenDisk`; `Services\Disk\Enum` lists it as its third device, beside the two IDE disks: disk.sys holds the unit. `MountedDevices` gives `\DosDevices\D:` the bytes `00434452007E000000000000`, the stick's signature `52444300` and its partition's offset `7E00`, and mountvol lists D: beside C:, E: (the medium) and A:. So the unit's volume has a letter, D:, and the guest's look for `TESTDATA.BIN` on D: to N: did not find the file there: what Windows reads of the volume is not what the stick holds, or its file system is not mounted (not read; the next probe lists each letter's `vol`, `dir` and `chkdsk`). The disk's absence from diskpart's list stands apart, not explained.
- The same image, the rig with each letter read (`letters`): exit 1. D:, the stick's volume, answers `vol` and `dir /a` with "Incorrect function" twice; `chkdsk D:` with no repair reads it as FAT (serial FABE-1AFD), 1,048,576 bytes in 1 file, 528,171,008 bytes in all, and finds no problem. CHKDSK reports no file-system problems; file contents were not compared. A failure during file-system mounting is inferred from the differing command results; the failing operation and originating status were not read (record 0037, section 14 logs the unit's refusals). F: to N: have no volume. Results kept in the lane's scratch.
- With `rdcuas.sys` built with the refusals logged (record 0037, section 14; x86 `-LogE9` `2acf47517ac7ab3770c7123af28ce5d2bb513d2f6b523020be2978de90a2334e`), on the second machine: exit 1, still no drive with `TESTDATA.BIN`. The image's log: `rdcuaspd: unit 0 refused command (opcode, flags, length) 00000028 40200340 00001000` 62 times and `refused SRB function 00000002` twice (SMART, as expected). READ (10) requests of 4096 bytes were refused at the SRB part's plan; their association with mounting and the proposed missing-buffer explanation are inferred (record 0037, section 14). Results kept in the lane's scratch.
- With `rdcuas.sys` from `f048ca2`, an SRB with an MDL carrying data whatever its `DataBuffer` (record 0037, section 14; x86 `-LogE9` `13fdf1427d5567cbee67c08ccffa5468f9573524dfa08a78cf8e2675e3084c98`), this machine: exit 0. The drive was found as D: after 45 s; `RAND1.BIN` written and compared, `TESTDATA.BIN` compared: `drive-write` and `drive-read` pass, the device and its unit started, 178 commands after the firmware's 10, 144 read and 31 write phases. The image's log has no refused command: the refusals are SMART (`SRB function 00000002`, twice) and one device control `0066001b`, which the mount did not need. A single reading; that the earlier refusals were of a `DataBuffer` of 0 stays inferred, the fix having ended them. Results kept in the lane's scratch.


## NT serial coverage

The NT serial cases accept `nt31`, `nt35`, `nt351` and `nt40`.
The CP2102 and PL2303 cases check both rates, modem control, removal with a
read pending and reopening COM3 after a fresh bridge connection. The
CDC ACM case uses the package INF's class/subclass binding and checks the
Win32 session and the same removal and reopen sequence.

The two-adapter case checks the sessions on COM3 and COM4 and records
the serial-port map after each plug or pull. In keeping mode, it checks
that the first adapter gets COM3 back, a third identity cannot claim COM3
while the first is absent, and both original adapters keep their numbers
when attached in reverse order. A lowest-free run is planned to check
the assignments against the lowest available COM number at each arrival. The single FTDI and two-adapter cases also check the Win16
probe on COM3, including the echo, line control, error status and close
recorded on the floppy.

The new checks have host fixtures with passing and contrary logs.
The guest sequences, including WOW startup on NT 3.1, await a guest reading.

The planned `ser-wow-ms` control runs the same Win16 probe on COM2
through Microsoft's inbox `serial.sys` on NT 3.1, 3.5, 3.51 and 4.0.
QEMU's second UART is connected to the rig's echo server. The Win32
session on COM2 determines the verdict, and the result records both
programs' echo output to show whether Win16 `ReadComm` received the
returned bytes. Host fixtures use synthetic logs with both Win16
outcomes and passing and failing Win32 sessions. The control awaits
guest readings.

The NT `ser-wow-ms` and `ser-ftdi` cases plan a second Win32 probe on
COM2 and COM3 respectively. After writing 64 bytes and allowing 300 ms
for the echo, the overlapped read records its immediate return, error,
byte count and pending state. A pending read also records its completed
byte count. The probe compares the received bytes with the write.
Two further immediate reads record the empty-queue behavior.
The default verdict reports these lines as observations. The optional
`--ovl-expect sync` requires immediate success and a matching 64-byte
payload. Host fixtures cover synchronous, pending, missing, short and
mismatched results.

## Windows 98 SE and ME CDC-ACM coverage

The planned native `ser-acm` leg extends the VCOMM serial checks to a
CDC-ACM device with a 64-byte bulk IN endpoint. It uses the COM name
assigned to the child devnode and checks the usual echo, modem control,
timeout, removal and reopen sequence. One write each of 64 and 128 bytes
must echo in full within 500 ms. The sustained runs check 64 KiB in
64-byte blocks at 115200 and 512 KiB at the maximum CDC line-coding
value. Both runs record byte counts, matching sums, elapsed time and
measured bytes per second. The baud setting is reported separately
from the measured throughput. The fixtures include a late burst, a
short burst, a mismatched sum and an incorrect throughput report.
Guest readings are pending.
