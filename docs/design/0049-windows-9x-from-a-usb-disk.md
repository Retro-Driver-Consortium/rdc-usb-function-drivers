# 0049 - Windows 95, 98, 98 SE and ME started from a USB disk: the boot disk's INT 13h after the take-over, its 32-bit path, the shutdown

**Status: Agreed under the maintainers' decision on design records used by shipped code (roadmap, "Decided"). The maintainers moved the USB-boot work to release 2 (roadmap questions 1344 to 1346). The probe is here and the optional Own body moved to rdc-usb-windows (its record 0085).** Eighteen questions, roadmap 1128 to 1145, each decided under the maintainers' standing instruction by its recommended option, an independent review agreeing; the maintainers answered four points since (section 12): task 5.6 was originally assigned to release 1, the names of section 9 are accepted, rdc-usb-core's change to the xHCI take-over is to be made with the build, and question 1137 is weighed with WINUSB 1.4-pre's way as a suggestion, not copied. Section 14 records the 98 SE and ME interfaces in questions 1336 to 1340 and 1349. Its unknowns (section 8) are read in guests before its code is relied on. U1, read first, found Windows started from a USB disk on SeaBIOS not starting before any take-over of ours (the firmware's INT 13h under Windows inferred as the cause), and section 13 moves the VxD's ownership of the boot controller to its `Device_Init` (questions 1140 to 1145).

**Roadmap:** task 5.6 (`docs/roadmap-release-2.md`), which this record answers as a design; record 0027, section 2.6, and record 0034, sections 2.8 and 2.11 (questions 563, 673 and 804), whose rule for a disk the BIOS presents it replaces for the matched disk (section 4); rdc-usb-windows's parts (section 9), which need a record of their own there before their code; rdc-usb-dos's task 11.6 ("Windows 95 started from a USB disk"), which is that repository's own driver and is not changed here.

Release 2 includes the Windows 95 and Windows 98 first edition USB-boot paths and the Windows 98 Second Edition and ME handoff, with their readings (roadmap questions 1344 to 1346).

**What it was written from:** this repository at `6dd749aa` (`dev`): `src/basic/storage/rdcumsip.c`, `rdcumsis.c`, `rdcumsiv.c`, `docs/using/storage.md`, records 0027 and 0034; rdc-usb-windows at `caf04fac` (`dev`, its controller images pinning rdc-usb-core at `84efca24`): `src/wdm/rdcu_hcd_ctl.c`, `rdcu_s5hb.c`, `src/wdm/ehci/rdcu_ehci_pnp.c`, `rdcu_ehci_pure.c`, `docs/using/controller-coexistence.md`, issue 0028; rdc-usb-core at `6964b4cc` (`dev`): the four controller cores' take-over and hand-back; rdc-winwdm at `deaebba` (`dev`): `src/kernel/vxd_pnp.c`; rdc-usb-dos at `b48a98f3` (`dev`): `src/dos/rdcui13.inc`, `src/boot`, its records 0002, 0010, 0013, 0015 and 0017; and WINUSB as the measure of parity: WINUSB 1.2 (https://github.com/ages2001/WINUSB, commit `931b07fed072d1234be0c9c70c0760d43a746722`), its `MANUAL.md`, `src/vxd/platvxd.c`, `src/vxd/pnpblk.c`, `src/pdr/winpdr.c` and `src/core`. And WINUSB 1.4-pre, the snapshot named `WINUSB-20261116` by its folder, which has no git commit (its `README.md` heads it "WINUSB 1.3"; rdc-platform-drivers was imported from it, its `docs/legal-provenance.md`), read by each file's SHA-256: `MANUAL.md` `160ebdbdc31164d6e03d97edea578f8af89fb26e13470aac9e269dc1ebb5b1f2`, `src/vxd/platvxd.c` `2d9052ef12a68a94c98796d25f279fde1811e6fd330f6833069d3a433e936f4e`, `src/vxd/pnpblk.c` `17d50d6ae69b739329e91ad5bbed2f340ef351715f35e51c1ee4e1b12f8f8c79`, `src/pdr/winpdr.c` `78d4b2d384b188cc40a2170afa253e5a8b8d8859cffa8a478867f2085145eb8d`, `src/core/corent.c` `077eae1d4fe2bc21629d78d428080ff7bd89fc5d84bc78494a5215ff3c40b63d`. WINUSB 1.4-pre is the measure of parity (section 2.1, "WINUSB 1.4-pre against 1.2"); its way is weighed as a suggestion at each question, not copied (maintainers, section 12).

## 1. What this record is

A Windows 95, 98, 98 SE or ME installed on a USB disk starts as far as the firmware can take it: the BIOS presents the disk as INT 13h drive 80h, IO.SYS and the real-mode part of the start read through it, and the I/O Supervisor's real mode mapper keeps C: on INT 13h once Windows runs. WINUSB carries such a system through: its VxD finds the disk among the BIOS's drives, serves the disk's INT 13h itself once it has taken the controller, and its port driver lets the I/O Supervisor move C: to the 32-bit path. This record designs the same for this project's drivers, to parity with WINUSB: what serves the boot disk's INT 13h after the take-over (sections 3 and 5), how the disk reaches the 32-bit path with its letter (section 4), the shutdown and MS-DOS mode (section 6), what is covered (section 7), what is read (sections 8 and 10), and where each part lives (section 9).

## 2. What was read

### 2.1 WINUSB's way

- **WINUSB 1.4-pre against 1.2.** Every point of this section was read again in WINUSB 1.4-pre, and its boot path is WINUSB 1.2's: `pnpblk.c` is the same file but for line endings; `winpdr.c` differs only in the revision string ("1.3" for "1.2", lines 415 and 453); `platvxd.c`'s differences are outside the scan, the hook, the match and the shutdown (an ISA DMA buffer, firmware files of USB audio devices, the PS/2 keyboard's lock lights, the interrupt handler's kick at 362), and `corent.c`'s are a BIOS disk's number accepted in the raw block request of the DOS and Windows 3.x drivers (747-761), the generic USB requests and audio. Its `MANUAL.md` (1.4-pre) says the same of booting from USB (359-364) and of the shutdown (366-371), and adds the rule on which controllers it takes: "`WINUSB.VXD` loaded at boot starts only the USB controllers whose installed driver (Device Manager) is WINUSB; controllers that have Windows' own UHCI / OHCI / EHCI driver are left to it (both drivers on one controller freeze the machine)" (394-397), the user choosing WINUSB's driver for each controller in Device Manager (305-312), several controllers run in one core, "UHCI / OHCI next to EHCI" (345). The line numbers of this bullet are WINUSB 1.4-pre's; those of the bullets below are WINUSB 1.2's.
- **The documentation.** "a USB disk the BIOS offers through INT 13h (boot disk 80h included) is found by WINUSB (size and the BPBs of the DOS drives); once the controller runs, WINUSB does its INT 13h transfers, the I/O Supervisor finds the disk at WINUSB.PDR and moves C: to the 32-bit path (Windows 95 and ME, tried with QEMU xHCI / UHCI). The boot disk is not removed at shutdown" (`MANUAL.md` 349-354). At shutdown and MS-DOS mode the controllers are handed back to the BIOS, and "A Windows booted from a USB stick cannot reach its disk through the BIOS on the "It's now safe..." screen and in "Restart in MS-DOS mode" ("Restart" is fine)" (355-360; again 959-960).
- **When.** `WINUSB.VXD` is loaded from `SYSTEM.INI` (init order 15000000h, before the I/O Supervisor; `MANUAL.md` 329-330). At `Device_Init` (`platvxd.c` 1874-1890), statically loaded only, `core_start` first scans the BIOS's drives "while the BIOS still runs its controllers" (`bios_scan`, 692-765: for each drive 80h and up, INT 13h 08h, 41h and 48h, then INT 2Fh 0803h for IO.SYS's list of DOS drives with each drive's BPB), hooks INT 13h (`i13_pnp_hook`, 784-790), then starts the controllers whose driver is WINUSB and waits up to 3 s for the disks to be enumerated (`corent.c` 398-405, 493-524). Everything runs inside `Device_Init`: no V86 code runs between the BIOS losing the controller and the hook being able to serve.
- **The hook.** V86 alone, `Hook_V86_Int_Chain` (`vxdent.asm` 291-299, 414-420), no protected-mode hook. Served: 02h, 03h, 04h by the BIOS's own geometry, 42h, 43h, 44h (a flat 64-bit buffer refused), the reset and status calls answered done; 08h, 15h, 41h, 48h and the rest go on to the BIOS, which still answers from its tables (`vxd_int13`, 810-868; comment 626-635). The transfer is made in the hook, at ring 0, by the core's polled wait (`i13_rw` 799-808; `usb.c` 403-420).
- **Which drive is which disk** (`i13_map`, 640-688): a disk matches a BIOS drive when every DOS drive's BPB the drive carries is found on it and its EDD size equals the disk's; exactly one disk must match, else the drive is left to the BIOS; a drive with no DOS drive is matched by size alone, and only where no other BIOS drive has that size.
- **The 32-bit path** (`winpdr.c` 378-460): for a disk that is a BIOS drive the port driver's inquiry sets `DCB_DEV_INT13_DRIVE` in the device and BDD flags, `DCB_bdd_int13` and the unit number to the drive's number: "the I/O Supervisor takes its real-mode drive letters over (the VxD serves its INT 13h transfers until then)". The I/O Supervisor checks a real-mode drive with INT 25h before it hands it over, which works through the hook (`platvxd.c` 631-633). Once Windows runs (`SYSSTATE_VXDINITCOMPLETED` and later) a BIOS drive the real mode mapper holds is refused, "ours at the next start of Windows" (`winpdr.c` 391-397).
- **The shutdown** (`platvxd.c` 1894-1911): statically loaded, nothing stops at `System_Exit`, because the I/O Supervisor writes the caches back after it and real-mode drives still go through the hook; the controllers stop at `Sys_Critical_Exit` (`core_shutdown`). The boot disk's devnode is not removed: through a hook of `_CONFIGMG_Register_Device_Driver`, the I/O Supervisor's configuration handler of a BIOS USB disk of unit 80h is wrapped so that, once shutdown has begun, its stop and removal are answered success and not passed on, and its removable flag is cleared (`pnpblk.c` 80-112, 227-245). The hand-back restores what each controller's BIOS had: xHCI and EHCI by ownership with the SMI on ownership change kept, UHCI and OHCI by their saved registers (`xhci.c` 903-926, 1032-1061; `ehci.c` 481-589; `ohci.c` 459-584; `uhci.c` 430-528); the BIOS's own devices are not rebuilt, so its path to the disk is gone.

### 2.2 This project's stack today

The claim of the task is borne out by the code; the loss itself is inferred and read first (U1).

- **The storage side leaves a BIOS drive alone.** At a disk's `AEP_DEVICE_INQUIRY` the side walks the I/O Supervisor's DCBs (`IvBiosDisk`, `rdcumsiv.c` 910-946) for a physical DCB of the real mode mapper of an INT 13h drive whose size is the unit's, or short of it by less than two cylinders, or 1024 whole cylinders (`RdcuMsIpBiosMatch`, `rdcumsip.c` 324-370); one found, it makes no DCB and logs "a BIOS drive of its size stands; left to the real mode mapper until the next start" (`IsInquiry`, `rdcumsis.c` 748-800). The unit stays bound to the image and its device driven by this project's stack. `docs/using/storage.md` says so (line 57); records 0027, section 2.6, and 0034, sections 2.8 and 2.11 (questions 563, 673, 804), are the rule. None of them weighs that the controller driver has by then taken the controller from the BIOS.
- **The controller drivers take the BIOS's path away.** On 95 under `WINWDM.386`, xHCI is `rdcuxhci.sys` and UHCI, OHCI and EHCI are `rdcuehci.sys`; on 98 SE and ME `rdcuxhci.sys` serves xHCI and `rdcuehci.sys`'s INF names EHCI alone, the companions keeping Windows' `uhcd.sys` and `openhci.sys`, and in release 1 the EHCI box is not offered there either (`docs/using/controller-coexistence.md` 28-31); 98 first edition is not installed in release 1 (line 30). Each takes the controller through rdc-usb-core: UHCI writes `8F00h` to LEGSUP (`hcuhci.c` 304-325), OHCI asks for ownership and clears `InterruptRouting` (`hcohci.c` 446-513), EHCI and xHCI set OS Owned and clear every SMI enable but, in EHCI, the SMI on OS ownership change (`hcehci.c` 656-723; `xhci_init.c` 616-721), then reset the controller. The BIOS's schedule and its device addresses are gone with it.
- **Nothing serves INT 13h after that.** No source of this repository, rdc-usb-windows or rdc-usb-core hooks INT 13h or any V86 interrupt.
- **When our drivers start.** On 95, `WINWDM.386` defers every start until its files are ready, at `Init_Complete` (`vxd_pnp.c` 807-810, 2004-2011), so the real mode mapper already has C: and our images are read through it. On 98 and ME the images are loaded by NTKERN through the same path; when, relative to `SYSSTATE_VXDINITCOMPLETED`, is not read (U2).
- **So** a 9x started from a USB stick behind a controller of ours loses C: when the controller driver starts, and every image read after that, `rdcumsc.sys` among them, fails to load (inferred; U1). The hand-backs that exist (`HandBack`, `rdcu_ehci_pnp.c` 783-801; `hcdHandBack`, `rdcu_hcd_ctl.c` 4922-4935 and 5658-5684 under `RdcuS5HandBackWhy`, `rdcu_s5hb.c` 15-49; the cores' `...BiosReturn`) run at the S5 request, a failed start or a removal, never while Windows runs, and do not restore the firmware's schedule. rdc-usb-windows issue 0028 records WINUSB's stated limit; nothing records ours.
- **rdc-usb-dos.** `RDCUDOS.SYS` serves INT 13h for the BIOS disks it matched after its take-over (`rdcui13.inc`; its record 0002, section 4.5), polled, and refuses a Windows start from a USB disk it serves (its question 104; record 0010, section 4.6, question 152: nothing can serve the disk between INT 2Fh 1605h and a VxD's `Device_Init`); `RDCUBOOT.BIN` (its record 0017) serves a disk the BIOS cannot boot as drive 80h and loses it under Windows. The INT 13h function set of `rdcui13.inc` (08h, 15h, 41h, 48h answered from the drive's own geometry as well as the transfers) is a reference for section 5; its code is real-mode assembly and is not carried.

### 2.3 The one fact that shapes the design

WINUSB has one component: the VxD that owns the controller also serves INT 13h and the disk, from `Device_Init` on, with nothing to load in between. This project has three images on the path, the controller driver (rdc-usb-windows), the storage image (`rdcumsc.sys`) and its port driver file (`rdcumsio.pdr`), and the storage image is read from the boot disk **after** the controller driver has taken the controller. Whatever serves INT 13h after the take-over must therefore already be in memory before it, and must reach the disk without the storage image.

## 3. Who serves the boot disk's INT 13h (question 1128)

**Steps 1 and 2 below are replaced by section 13** (U1's reading): the VxD owns the controllers from its `Device_Init` and serves the matched drive from then; steps 3 and 4 stand.

**(a) Recommended: a static VxD of this repository, `RDCUMSBV.VXD` (name approved in roadmap question 1333), loaded from `SYSTEM.INI` before the I/O Supervisor, holding the hook and serving the disk through a link the controller driver gives it, until the storage image takes the disk.** In order:

1. **At `Device_Init`,** while the BIOS still runs its controllers: WINUSB's scan (section 2.1) of every BIOS hard disk, each drive's geometry (08h), EDD sector count (41h, 48h), its sector 0 and IO.SYS's DOS drives on it with their BPBs (INT 2Fh 0803h), kept for the session; then the V86 hook of INT 13h, which passes every call to the BIOS while no take-over has begun. A drive is a **candidate** when the scan finds nothing that rules it out (U5: what SeaBIOS and other firmware give in 48h's interface path).
2. **At a take-over.** Before any controller driver of ours resets a controller on a VMM system, it tells the VxD which controller (its PCI address; an `int 20h` service, after the platform check `rdcuplat.h` gives; section 9); from then the hook holds the calls to the drives that are candidates for that controller (section 5) until each is matched, or until every controller taken that it is a candidate for has finished its first enumeration without it, when the drive goes back to the BIOS.
3. **The link.** Once the controller runs, the controller driver gives the VxD **every** device its own enumeration addresses, as it reports it, with no regard to its kind: the core's device handle and the entries of rdc-usb-core's host contract the class adapter needs (`src/adapt/rdcuclad.c`, record 0008, section 18, the adapter rdc-usb-dos's bodies already use), and then a notice that the controller's first enumeration is done. The VxD reads each device's descriptors through the adapter and chooses the mass storage interfaces itself (Bulk-Only, subclass 06h, protocol 50h; CBI and UAS are not boot disks here), binds the unit core over the adapter, reads the unit's sector 0 and partitions' boot sectors, matches (question 1131), and serves the matched drive's INT 13h itself, each transfer waited for in the hook by a blocking wait on its completion (question 1130).
4. **The storage image's turn.** Before `rdcumsc.sys` touches the device (before its bind's configuration selection, `RdcuClAwBind`, which closes every pipe of the device through `RdcuDevSelectConfig`), its VMM side asks the VxD for the unit, naming the device by the core's device handle the bus driver gives it for its PDO (an internal request of the link, section 9); the VxD finishes the call in progress, holds the next, closes its pipes and its unit core and answers. The image then binds; bound, it registers an entry with the VxD, which passes the drive's held and later calls to it, served over the image's own unit core (section 4); its bind failing, it gives the unit back, and the VxD selects the configuration again through the link, reopens its pipes and serves on. From the VxD's answer to the image's entry or the unit's return, the unit has one owner.

**(b)** WINUSB's shape whole: a boot VxD that owns the boot disk's controller for the session with its own copies of the controller and storage cores, polled, and no controller driver of ours started on it. Every other device on that controller (on an xHCI machine, every USB device) is then served by nothing but the VxD, and two builds of the controller cores live in one system. **(c)** The storage image alone hooks INT 13h once it binds the unit: it is read from the boot disk after the take-over, so it never loads. **(d)** rdc-usb-dos's own Windows 95 VxD (its record 0038) for 95 alone: it is kept apart from this project's drivers and is not installed with them (rdc-usb-windows `AGENTS.md`, "Purpose"), and it does not serve 98 or ME.

**Why (a):** it is the only one of the four in which nothing needed is read from the disk between the take-over and the first served call (the VxD is loaded by the real-mode loader with `SYSTEM.INI`, the controller driver is the one taking the controller, and the adapter and the unit core are linked into the VxD), each controller keeps one owner, and the device-kind logic stays in this repository, built from the same storage core and adapter as everywhere else. It costs a new VxD, a small interface across two repositories (section 9) and an installation line in `SYSTEM.INI`.

**New assembly.** The VxD's entry, the hook's thunk (the client register structure to C, the "served or passed on" answer in the carry, as `vxdent.asm` 291-299 does) and its `int 20h` service calls and the work entry's stack switch (section 13.4) are the assembly this record allows (`AGENTS.md`, "Coding style"), written as `__declspec(naked)` functions or a small `.asm` file of the VxD's own, nothing else.

## 4. The 32-bit path and the letter (questions 1132 and 1133)

**Question 1132.** **(a) Recommended:** for a unit the VxD has matched to a BIOS drive (question 1131), the storage side makes its DCB as WINUSB's port driver does: `DCB_DEV_INT13_DRIVE` in the device and BDD flags, `DCB_bdd_int13` and `DCB_unit_number` the drive's number, `DCB_dmd_physical` and `DCB_dmd_prot_mode`, not removable; the side's other fields as record 0034, section 2.5. This **replaces** record 0034, sections 2.8 and 2.11, and record 0027, section 2.6, **for a matched unit only**. A unit the VxD did not match keeps those sections' guard as it stands (question 804's walk and size rule: a real mode mapper INT 13h drive of its size found, no DCB, logged), and a unit of a drive the VxD found ambiguous (more than one unit for one drive) gets no DCB either, logged: a clone of a BIOS disk can share its size, sector 0 and BPBs, and a second DCB over a disk whose real-mode volumes are mounted would expose them twice. The I/O Supervisor checks the drive through INT 25h, which reaches the hook, and takes its letters. If it takes them only at the start of Windows (WINUSB refuses a BIOS drive once `SYSSTATE_VXDINITCOMPLETED` is reached, `winpdr.c` 391-397) and our side arrives later (U2), the DCB is not made, the drive stays in compatibility mode, and the hook serves it for the session through the image's entry: the system runs, slower, and System Properties names the drive in MS-DOS compatibility mode; the 32-bit path then needs (c). **(b)** Compatibility mode always, the hook serving C: for the session, no DCB for the boot disk. **(c)** An early port: the VxD registers with the I/O Supervisor at its own start, as a port driver, a DCB for the matched drive whose requests it serves through the link and, later, the image's entry, so the hand-over of the letters falls at the start of Windows as WINUSB's does. **Why (a):** it is WINUSB's mechanism and keeps the one I/O Supervisor side of record 0034 for every disk; (b) gives up the 32-bit path where it may work; (c) is a second I/O Supervisor side, needed only if U2 says so, and is then a step of its own with its record section.

**Question 1133, C:.** **(a) Recommended:** nothing is written: the I/O Supervisor ties the DCB to the real mode mapper's volumes by `DCB_bdd_int13`, so C: stays C: (WINUSB's reading, section 2.1), and in compatibility mode the letter is the real mode mapper's own; the reading R3 checks it. **(b)** The letter chosen by the side through the I/O Supervisor's drive letter services. (b) is only for a drive the I/O Supervisor would not tie, which no reading shows.

## 5. The hook's rules (questions 1129, 1130 and 1131)

**Question 1129, the hook.** **(a) Recommended:** V86 alone, `Hook_V86_Int_Chain` at `Device_Init`; the real mode mapper, IO.SYS's own code and every DOS program reach INT 13h in V86 mode; served for a matched drive: 02h, 03h, 04h by the BIOS's geometry kept from the scan, 42h, 43h, 44h (a 64-bit flat buffer refused, 01h), 00h, 01h, 0Dh, 10h, 11h, 0Ch, 47h answered done; 08h, 15h, 41h and 48h answered from the scan's own answers, not passed to a BIOS that no longer runs the controller (the BIOS's tables likely still answer, as WINUSB relies on, but nothing proves it of every firmware); errors as WINUSB's (04h out of range, 09h across 64 KiB, 10h read, CCh write) with the status in 40:74h; a call while one is served answered AAh, as `rdcui13.inc` does. **(b)** The hook installed by the controller driver at its start: no scan at `Device_Init` then, and INT 2Fh and INT 13h by nested execution from a WDM thread, not read. **(c)** A protected-mode hook as well: no caller of INT 13h in protected mode is known on these systems.

**Question 1130, the window.** Between a controller's take-over and the drive's match (the controller's reset, its enumeration, the link and the match: of the order of a second or two), or across the hand-over of section 3, step 4: **(a) Recommended:** a call to a drive that is a candidate for the controller being taken is held: the hook blocks the calling thread on a semaphore of its own (`Wait_Semaphore`, interrupts enabled, no lock of the VxD's held), signalled by the link's calls, which run in the controller driver's own threads and DPCs; the controller's reset, its enumeration (the core's work entry, `RdcuCtlWork`, run by the controller driver's own thread) and the transfers' completions go on meanwhile. The drive matched, the call is served. A drive goes back to the BIOS (logged), the held calls with it, only when no take-over of a controller it is a candidate for is in progress, that is, when every such controller whose take-over has begun has finished its first enumeration without a match, or when 30 s have passed since the last of those take-overs began; a controller whose take-over begins later holds it again. So a drive on a controller still being taken is never given to a firmware that has lost it, and a drive not on USB is failed by nothing but the time out. **Candidates for a controller:** the BIOS hard disks the scan does not rule out: a drive whose 48h interface path names a non-USB interface or another controller's PCI address is ruled out (U5); one with no such path is a candidate for every controller taken. The transfers after the match are waited for the same way. **This rests on U3:** the hook must be entered in a context that may block while the controller driver's threads, DPCs and interrupts run (no critical section held that they need). The core's inline wait is no substitute: it runs deferred entries but never the work entry that enumerates (`rdcuhost.h` 939). U3 is read before the VxD's code; if it says the context cannot block, this question goes back to the maintainers with the reading. **(b)** Answered at once with AAh, as `RDCUDOS.SYS` does: the real mode mapper and the swap file see an error where a wait would have served. **(c)** The take-over put off until the VxD says the disk can be served: nothing serves the disk before the take-over but the BIOS, so the wait would be for ever.

**Question 1131, which drive is which unit.** **(a) Recommended:** WINUSB's match and more: a unit is a BIOS drive when its sector count is the drive's EDD count (or, with no EDD answer, within the cylinder rule of question 804), its sector 0 is the drive's sector 0 read at the scan, and every DOS drive's BPB on that BIOS drive is found on the unit; the mapping one to one: a drive is matched only when exactly one unit fits it and that unit fits no other candidate drive, else every drive the unit fits and every unit that fits the drive are left as they are (no INT 13h service, no DCB, logged); WINUSB's `i13_map` likewise refuses a disk already mapped. The match is made once every controller whose take-over has begun has finished its first enumeration (or at question 1130's time out), so that every unit then present is weighed; a unit published later that fits a drive already served is left without a DCB and logged, the drive's mapping kept. A drive with no DOS drive is matched by sector 0 and size together. An IDE disk and a USB clone of it, with no 48h path to tell them apart, are so both left as they are: the boot disk is then lost as it is today, logged, rather than the IDE disk's writes sent to the stick. **(b)** Record 0034's size rule as it stands: it takes any disk of that size, and it is made at the inquiry, after the loss. **(c)** EDD 3.0's interface path (bus, device and function of the controller, port): firmware fills it unevenly (U5). **Why (a):** an identity from the disk's own bytes, read from both sides, which an unrelated disk of the same size does not share; this also ends record 0034's "unrelated disk of the same size left unserved" limit (`docs/using/storage.md` 57) for every BIOS disk.

## 6. The shutdown, "It's now safe" and MS-DOS mode (questions 1134 and 1136)

**Question 1134, the boot disk at the end.** **(a) Recommended:** (1) the boot disk's DCB and devnode are not ended at shutdown: the side answers its stop and removal success once shutdown has begun and does not pass them on, and the devnode is not offered for safe removal (WINUSB's `bios_disk_config`, section 2.1, done in the image's own registration of the child devnode, record 0034, section 2.12); a surprise removal of the boot disk is logged and every later call answered 80h; (2) the controller that carries the boot disk keeps running until `Sys_Critical_Exit`, after the I/O Supervisor's last write-back, and is handed back there. Skipping the hand-back call alone is not enough: today the shutdown stops the controller before it (`rdcuxhci.sys` settles its suspend, `hcdSuspendSettled`, before its decision; `rdcuehci.sys`'s `ShutStop` calls `HcStop` and disconnects the interrupt before `HandBack`), and on 95 `WINWDM.386` ends hosted interrupt delivery and scheduling at its `System_Exit` (`WkStage2Exit`, rdc-winwdm `vxd_plat.c` 665). So, at the shutdown's first notice to the boot controller (its S5 request, U6), the **reverse hand-over**: the controller driver neither settles, stops nor disconnects that controller; it asks the core to move that controller's delivery to polling, `RdcuCtlDelivery(ctl, RDCU_IRQ_NONE)` (`rdcuhost.h` 1460), on its own work sequence, where every other change of delivery is made, and tells the VxD through the link once it has returned success (`RdcuSvcDeliveryPolled` is the core's notice of a change it made itself, not a request, `rdcuhost.h` 919-927); the move failing, the controller is shut down as now, logged, and the reading R8 shows what is lost; the storage image gives the unit back to the VxD (section 3, step 4, in reverse) and its request routine for the boot disk's DCB passes each request to the VxD, which serves it and the hook's calls over the link, waiting by the poll path (no thread, no DPC, no interrupt needed); at its `Sys_Critical_Exit` the VxD calls the controller driver's stop-and-hand-back entry, registered with the link, which runs polled. Which of the host's services the poll path may still call after `WkStage2Exit` on 95 and after NTKERN's `System_Exit` on 98 and ME is U7, and a dependency on rdc-winwdm if one it needs is gone; the other controllers are shut down as now. **(b)** As now: stopped and handed back at S5, which may lose the last writes of the session. **(c)** Never handed back on a USB-started system: the BIOS's USB keyboard is then gone in MS-DOS mode as well.

**What is lost (WINUSB's limit, kept).** The firmware's state for the disk is not rebuilt by a hand-back, so on "It's now safe to turn off your computer" and in "Restart in MS-DOS mode" the disk cannot be reached through the BIOS; "Restart" (a new POST) is unaffected, and a USB keyboard comes back in DOS only where the firmware takes the controller again on the ownership change. For xHCI that needs the SMI on OS ownership change kept at the take-over, which rdc-usb-core's question 1285 decided not to keep; parity with WINUSB here is a change there, asked of rdc-usb-core (section 9).

**Question 1136, MS-DOS mode.** **(a) Recommended:** the limit accepted and documented in `docs/using/storage.md` and the installer's text (wording approved in roadmap question 1333), as WINUSB does, and the reading R6 records it; **(b)** in MS-DOS mode, serve the disk with rdc-usb-dos's `RDCUDOS.SYS`: a plain "Restart in MS-DOS mode" loads no `CONFIG.SYS` and needs `COMMAND.COM` from the disk first, and one with its own configuration starts the machine again through POST, where the BIOS serves the disk anyway; **(c)** "Restart in MS-DOS mode" refused on a USB-started system: a change to Windows' own shutdown dialog, which nothing here does.

## 7. What is covered (questions 1135 and 1137)

**Question 1137, controllers and systems.** What is covered without question: xHCI by `rdcuxhci.sys` on 95 (under `WINWDM.386`), 98 SE and ME; UHCI, OHCI and EHCI by `rdcuehci.sys` on 95 (not 95 with the OSR 2.1 USB supplement, whose drivers are kept); 98 first edition when the package is installed there. The question is a boot disk behind a UHCI or OHCI controller on 98 SE or ME (a USB 1.1 machine, or a stick routed to an EHCI's companion), where Windows' own `uhcd.sys` or `openhci.sys` takes the controller with no INT 13h service, so the disk is lost whatever this project does unless the controller is ours. The options (WINUSB 1.4-pre's way is (b); the maintainers asked that it be taken as a suggestion and weighed independently): **(a)** the coexistence rule as it stands (rdc-usb-windows record 0061, section 2): such a disk not covered, the installer saying so on a USB-started system; **(b)** WINUSB 1.4-pre's way: this project's driver on a UHCI or OHCI controller only where the user chooses it for that controller, the boot path covering the controllers that are ours; **(c)** the installer, on a system it finds started from a USB disk, offering this project's driver ticked for the controller the boot disk is behind; **(d)** every UHCI and OHCI controller of 98 SE and ME taken. **The independent assessment** of these four options: (a) the smallest and safest, keeping Windows' and NUSB's drivers where they serve, but it leaves USB 1.1 boot disks out and narrows the parity claim; (b) the best balance: an explicit choice needs no automatic finding of the boot controller, leaves unrelated controllers alone and reuses the cores already in `rdcuehci.sys`, at the cost of an INF binding UHCI and OHCI on 98 SE and ME, safe installation and validation, and every other device of a chosen controller moving to this project's stack; (c) unjustified now: before the change the installer cannot tell which controller a BIOS drive is behind (EDD's path is U5, a disk's bytes match only after the take-over, and an EHCI's routing can move the stick); (d) the broadest and the most disruptive, against the opt-in rule. **(b) Recommended,** with the conditions the assessment named: the choice is made for **one controller instance**, never for a type (a type-wide box would replace unrelated controllers); an EHCI and its companions are one **routing group**, chosen together or not at all, since a change of the EHCI's `CONFIGFLAG` moves every port between them (EHCI specification, section 4.2), and NUSB's EHCI rules stay a limit until revised; ownership is **positively identified** before any reset (WINUSB's `plat_pnp_ours` counts a missing or unreadable driver as its own; ours does not); the change is staged for the next start with what restores Windows' driver kept; and every component of the boot path is in memory before the take-over (section 3). It is rdc-usb-windows's to make (its record, section 9) and changes its coexistence page for 98 SE and ME.

**Question 1135, the enumeration and the storage image's turn.** Both controller drivers enumerate in their own image: `rdcuxhci.sys` with its hub FDO (`rdcu_hcd_enum.c`, `rdcu_hcd_hubfdo.c`), `rdcuehci.sys` with a root hub PDO whose id only its own INF binds, "never the system's hub driver" (`rdcu_ehci_pnp.c` 1298-1300), and the hubs the core serves as its own FDOs (`rdcu_ehci_tree.c`, its head). No hub driver of another image touches a port. **(a) Recommended:** the link publishes each device under the same core handle the controller driver reports as its PDO, on both drivers and behind a hub the core serves as well as at a root port, and the storage image takes the unit from the VxD as section 3, step 4; whether anything between the publication and the image's bind resets the port (a reset by the controller driver itself, a power change of the hub) is U4, and a reset is a device gone and back to the VxD, whose held calls wait for the device's return under question 1130's bound; **(b)** the VxD keeps the boot disk for the session, the storage image never binding it, C: in compatibility mode; **(c)** a boot disk behind an external hub not served. **Why (a):** the one owner is handed on at a defined point, and C: can reach the 32-bit path; (b) gives that up; (c) serves less than WINUSB.

## 8. What is not known, read in a guest

- **U1, the loss** (read: section 13.1). A 9x started from a USB stick behind our controller driver, without this record's parts: whether C: is lost at the controller driver's start and what follows (a stop, a failed load of `rdcumsc.sys`, a desktop with C: unreadable). Read first, on 95 OSR2 under `WINWDM.386` (xHCI, UHCI), 98 SE and ME (xHCI). Nothing of this record is built if it is not lost.
- **U2, the time of the side's DCB.** When our side's DCB for a disk present from power-on is made, relative to `SYSSTATE_VXDINITCOMPLETED`, on 95 under `WINWDM.386` and 98 and ME under NTKERN; and whether the I/O Supervisor takes the real mode mapper's letters for a DCB made after it. Decides between question 1132's (a) and its fallback, and whether (c) is wanted.
- **U3, the hook's context.** The context the real mode mapper's INT 13h reaches the hook in (nested V86 execution in the system VM, the critical section held or not), and whether a call held there may block (`Wait_Semaphore` with the interrupts enabled) while the controller driver's interrupt, DPC and thread work run on each system.
- **U4, the window's reads and resets.** Which images, paged sections and swap file pages are read from the boot disk between the take-over and the match, and in which threads (none may be a thread the enumeration needs); whether anything resets the boot disk's port between its publication on the link and the storage image's bind.
- **U5, the firmware's answers.** What SeaBIOS (and, later, a real machine's firmware) answers to 08h, 41h and 48h for a USB disk, its 48h interface path, and whether its tables still answer after the take-over.
- **U6, the order at the end.** On each system, the order of the controller driver's S5 request, `System_Exit`, the I/O Supervisor's last write-back and `Sys_Critical_Exit`.
- **U7, the poll path at the end.** Which host services the controller driver's poll path calls (its locks, its stall, its clock), and whether each still works after `WkStage2Exit` on 95 and NTKERN's `System_Exit` on 98 and ME; what is missing is asked of rdc-winwdm or replaced in the controller driver's shutdown path.

## 9. Where each part lives, the names, the size (question 1138)

**(a) Recommended:**

- **This repository** (the device kind): `RDCUMSBV.VXD`, in `src/basic/storage` (the scan, the hook, the hold, the match, the unit core over the adapter, the hand-over, the `Sys_Critical_Exit` call), built by the toolchain that builds `rdcumsio.pdr`; the side's changes in `rdcumsis.c`, `rdcumsiv.c` and `rdcumsip.c` and the front end's start in `rdcumswd.c` (the unit asked of the VxD before the bind, the matched unit's DCB, the entry registered with the VxD, the reverse hand-over and the shutdown answers; the size guard kept for units not matched); the INF and `SYSTEM.INI` line written by rdc-usb-windows's installer; host tests over a fake BIOS, a fake link and a fake I/O Supervisor, with altered copies; `docs/using/storage.md`.
- **rdc-usb-windows** (the controller drivers, no device kind): the link (the take-over's notice before the reset; every device it addresses, with its core handle and the host contract's entries, and the first enumeration's end, with no regard to any device's kind; the internal request giving a PDO's core handle; the shutdown's reverse hand-over with polled delivery and the stop-and-hand-back entry for `Sys_Critical_Exit`) in `rdcuxhci.sys` and `rdcuehci.sys`; the installer: on a 9x started from a USB disk (its boot-disk reading, `rdcu_inst_eng.c`, which answers -1 on 9x today), `RDCUMSBV.VXD` copied and its `device=` line written in `SYSTEM.INI`, and the texts of question 1136. Its own record, before its code.
- **rdc-usb-core:** the xHCI take-over keeping the SMI on OS ownership change, so that the firmware takes the controller back at the hand-back (its question 1285; maintainers: "Yes, when built"), by a record there in the build's order; nothing else is expected. **rdc-usb-dos:** nothing.
- **Names** (accepted by the maintainers, section 12; checked against rdc-usb-windows's `docs/names-to-avoid.md`, no collision): `RDCUMSBV.VXD`, its device name `RDCUMSBV`, the link `RDCU_MSBV_LINK`; no registry value is read, and if one is added it is `RdcUsbStorage...`, written by the installation and documented.
- **Size** (an estimate): the VxD about 1,500 to 2,000 lines of C and 100 to 200 of assembly; the side's changes 400 to 600; the host tests 1,500; rdc-usb-windows's link and hand-back 600 to 900, its installer 200; the guest rig's case 500. Four to six steps, each its own reviewed change, in the order of section 10.

**(b)** The VxD in rdc-usb-windows, as a boot host beside the controller drivers: it would hold device-kind logic there (`AGENTS.md`, "The rules that define this repository"). **(c)** The storage logic of the window linked into the controller images: the same objection, in two images.

## 10. How it is checked (question 1139)

**(a) Recommended,** in this order:

1. **U1 first,** with the rig below and nothing built.
2. **Host tests** of the VxD's pure parts (the scan's records, the candidates for a controller, the match and its ambiguous answer, the hold's rules and its return to the BIOS, the INT 13h function decode and its CHS and packet forms, the hand-over's and the reverse hand-over's states, a failed bind's return, the one-to-one mapping with clones and staggered controllers, the move to polled delivery and its failure) and of the side's changes, with altered copies each caught, as `scripts/test-msis.ps1` does.
3. **Guest readings** (each an emulator reading, each single until repeated), QEMU with SeaBIOS, the guest's disk image given as `usb-storage` with `bootindex=0` and no IDE disk (as rdc-usb-dos's `tests/dos-host/readrun.py` 273 does), on `qemu-xhci`, `usb-ehci`, `piix3-usb-uhci` and `pci-ohci`: **R1** the start to the desktop with C: present; **R2** a file written on C:, the guest shut down, the file and its bytes read on the host; **R3** C: is still C:, and whether the drive is in MS-DOS compatibility mode (System Properties, Performance) or on the 32-bit path (U2); **R4** "Restart" starts the system again; **R5** "It's now safe" reached with the write of R2 kept; **R6** "Restart in MS-DOS mode" recorded (the limit of question 1136); **R7** a second USB disk plugged in and pulled while the system runs from the first; **R8** a late write: a file written and closed as the last act before "Shut Down", read and compared on the host; **R9** two controllers with a USB disk on each and an IDE disk the BIOS also presents, the start from one USB disk, the other drives served as before; **R10** a read forced into the window by a test-build delay of the link's publication (a value of rdc-usb-windows's test build, `RdcUsbQemu...`), served after the hold; **R11** two controllers whose publications are staggered by the same delay, the boot disk on the later one, its drive held until it is matched; **R12** an IDE disk and a USB clone of it, both left as they are, and nothing written to the wrong disk. Systems: Windows 95 OSR2 under `WINWDM.386` on all four controllers, Windows 98 SE and ME on `qemu-xhci`, and on `piix3-usb-uhci`, `pci-ohci` and an EHCI with its companions (`ich9-usb-ehci1`) where the user chose this project's driver for that controller or group (question 1137); 95's original release and 98 first edition when an image exists and the package is installed there (`tests/guests/rig98/README.md` 60 says there is none for 98 first edition).
4. Readings for Windows 95, Windows 98 first edition, Windows 98 Second Edition and ME are tracked under release 2 task 5.6-R and in [the later-release list](../testing/later-release.md#storage).

**(b)** The guest readings alone: the match and the hold have cases (two disks of one size, a clone, no DOS drive, a call during the window, a failed bind) no guest shows.

## 11. Questions

Roadmap questions in `docs/roadmap.md`: 1128 (section 3), 1129 to 1131 (section 5), 1132 and 1133 (section 4), 1134 and 1136 (section 6), 1135 and 1137 (section 7), 1138 (section 9), 1139 (section 10), 1140 to 1145 (section 13), 1146 (section 13.4) and 1336 to 1340 and 1349 (section 14).

## 12. The maintainers' answers

- **The release** (question 1139): (maintainers: "Release 1"). This was the original release assignment. Task 5.6 is now in `docs/roadmap-release-2.md`, Phase 5 (questions 1344 to 1346).
- **The companion on 98 SE and ME** (question 1137): first (maintainers: "How winusb 1.4 does it which we have"), then (maintainers: "Not follow exactly what winusb 1.4 does, use it as a suggestion and assess with [an independent review] if it is the best way."; the words in brackets stand for the reviewing tool the answer names, which this repository does not name). Done in section 7: WINUSB 1.4-pre's way is option (b), weighed with the others by an independent assessment, and recommended with its conditions. The other points this record took from WINUSB 1.2 were read again in WINUSB 1.4-pre (section 2.1) and are weighed the same way, as suggestions.
- **rdc-usb-core's xHCI take-over** (question 1138, its question 1285): (maintainers: "Yes, when built").
- **The names** (question 1138): `RDCUMSBV.VXD`, `RDCUMSBV` and `RDCU_MSBV_LINK` accepted (maintainers).
- **The clock while the VxD serves INT 13h** (question 1146): the PIT with VMM's system time (maintainers: "use the PIT plus VMM system time, so 9x-era CPUs are covered"). Section 13.4.

## 13. The firmware's INT 13h under Windows, and the early owner (questions 1140 to 1145)

### 13.1 What was read (U1)

Emulator readings, each single, QEMU with SeaBIOS 1.17.0, Windows 95 OSR2, the installed disk given only as `usb-storage` on `qemu-xhci` with `bootindex=0` (the class rig's cases `usbboot-base` and `usbboot-xhci` of `tests/guests/winwdm/run_clswdm.py`, made by commit `abce3f6c`, and its option `--msbv` with the probe build of `RDCUMSBV.VXD` of `src/basic/storage/rdcumsbv.c`, made by commits `5fddb2aa` and `f965c70c`; run as `run_clswdm.py w95 --system 95osr2 --case usbboot-base|usbboot-xhci [--msbv RDCUMSBV.VXD]` over the installed Windows 95 OSR2 disk, the same rig's `msc-stick` case with `--msbv` for the IDE control; the code comes to this branch with the steps of section 10):

- **SeaBIOS starts the system from the USB disk** (its log: the USB disk found, LCHS 1015/16/63, "Booting from 0000:7c00"), and the screen shows "Starting Windows 95...". No desktop is reached in either case; the screen is black from about 140 s.
- **With `WINWDM.386` and our drivers installed** (`usbboot-xhci`), `WINWDM.386` logs its stage 2 and its `Init_Complete`, then "rdcuxhci.sys not found under SYSTEM32\DRIVERS or SYSTEM", though the set-up start had copied the file there, the controller "not started (no image)", then "shutdown begun". Our controller driver never ran.
- **With the probe of `RDCUMSBV.VXD` alone** (`usbboot-base` with `--msbv`, nothing else of ours): the scan at `Device_Init` gave drive 80h's geometry, its EDD count and IO.SYS's drive C: on it; 267 INT 13h calls to drive 80h reached the hook under Windows and were passed to the BIOS (109 reads, 158 writes), and `System_Exit` followed at once after `SYSSTATE_VXDINITCOMPLETED`: Windows ended where its desktop should have started. With `WINWDM.386`, our drivers and the probe together (`usbboot-xhci` with `--msbv`), the same: 268 calls passed to the BIOS, "rdcuxhci.sys not found", `System_Exit` after `SYSSTATE_VXDINITCOMPLETED`.

**The control:** the same probe on the same base, the disk on IDE (the rig's `msc-stick` case with `--msbv`), reached the desktop and served a stick on `qemu-xhci` (its B1 and B2 checks passed; its pull checks, B3, failed as they did before the probe). So on this firmware Windows started from the USB disk does not start, **before any take-over of ours**, and with our probe alone it fails where the IDE start goes on: section 3's premise, that the BIOS serves the disk until our controller driver takes the controller, does not hold here. **That the firmware's INT 13h transfers under Windows are what fails is inferred, not read:** the probe records each call entering the hook, not the BIOS's answer or the bytes moved (its next build logs both, section 10). The inference rests on the readings above and on WINUSB's comment that the BIOS code of USB controllers "may not work from V86 mode" (`platvxd.c` 626-635), for which WINUSB serves the disk from its own `Device_Init`. The reading is single, on one firmware and one controller; a real machine's firmware may behave otherwise, and the design below does not depend on which.

The same probe run gave a first, single reading for U3: a call held 200 ms in the hook after `Init_Complete`, in the system VM's thread, returned when the VxD's time-out signalled it, with 15 timer events run meanwhile. That build's hold depends on VMM events running to end it, and it records no BIOS answer; the reading is repeated with a build that first tests whether events run in the context before any hold and logs each BIOS answer (section 10).

### 13.2 Who owns the boot disk's controller before the WDM controller driver (question 1140)

The alternatives, WINUSB's way (a) among them, the maintainers' rule being that WINUSB's way is a suggestion weighed with the others (section 12):

- **(a)** `RDCUMSBV.VXD` owns the controllers of section 13.3 from its `Device_Init`, before the I/O Supervisor, with its own polled build of rdc-usb-core's controller cores and this repository's storage core over the class adapter (as rdc-usb-dos builds both), and serves the matched drive's INT 13h from then; at the WDM controller driver's take-over notice it hands that controller over (section 13.5); the WDM driver resets and enumerates it, the hook holding the drive's calls in that window (question 1130), then serves over the link (section 3, step 3) until the storage image takes the unit (section 3, step 4).
- **(b)** WINUSB whole: the VxD keeps the boot controller for the session, no WDM controller driver of ours on it; its other devices unserved, or the VxD grown into a second whole stack.
- **(c)** The WDM controller driver adopts the VxD's running core instance and its devices with no reset, the core's host changed under it.
- **(d)** Our controller driver loaded before the real mode mapper first reads C: under Windows: neither NTKERN nor `WINWDM.386` loads one that early.
- **(e)** No start from a USB disk on firmware whose INT 13h fails under Windows.

**The independent assessment** of these five: (a) the best fit: the early polled owner removes the dependence on the firmware before the I/O Supervisor reads C:, and the WDM stack then serves every device; two builds of the same cores are acceptable with strictly sequential ownership of the hardware; it costs resident size, a VMM host of the core and two transitions of the controller. (b) the simplest ownership and no forward window, but every other device on the boot controller (on an xHCI machine, every USB device) is lost or served by a second stack. (c) the greatest risk: DMA blocks, callbacks, locks, timers, queued work and device handles keep their first host's lifetime; it needs a new core contract. (d) unavailable through the loaders there are. (e) a valid restriction that gives up the capability on the firmware read.

**Recommended: (a),** with the conditions the assessment named, which sections 13.3 to 13.6 write. This **replaces** section 3, steps 1 and 2: the VxD no longer passes calls to the BIOS while no take-over has begun; it serves the matched drive from `Device_Init`. Section 3's steps 3 and 4, and sections 4 to 7, stand.

### 13.3 Which controllers the VxD takes, and the scan (questions 1141 and 1142)

**Question 1141.** **(a) Recommended:** at `Device_Init` the VxD takes the USB controllers whose devnode's installed driver is one of ours (`rdcuxhci.sys`, `rdcuehci.sys`; an EHCI with its companions as one group, question 1137), each positively identified from its devnode's driver key read through the registry services VMM offers at that time; a controller whose driver cannot be read is not taken (WINUSB's `plat_pnp_ours` counts it as its own; ours does not). The VxD is installed only on a system the installer found started from a USB disk, or where the user chose it (section 9). Every controller taken is enumerated and its units matched inside `Device_Init`, with a bound (10 s, as WINUSB waits up to 3 s for its disks, `corent.c` 398-405, and a controller behind a slow hub may need more), before the I/O Supervisor reads C:. A controller with no matched unit is kept by the VxD too (its BIOS state is gone with the take-over) until its WDM driver's notice, serving nothing. **(b)** Every USB controller of the machine: takes Windows' own drivers' controllers, against the coexistence rule. **(c)** Only the controller the boot disk is behind: not known before enumeration.

**Question 1142, the scan without the firmware's transfers.** **(a) Recommended:** the scan at `Device_Init` asks the BIOS only what its tables answer (08h, 41h, 48h) and reads IO.SYS's list of DOS drives with their BPBs from memory (INT 2Fh 0803h), as WINUSB does (`bios_scan`, `platvxd.c` 692-765); it reads no sector through the BIOS. The match of question 1131 is made with those: the unit's sector count is the drive's EDD count (or, with none, question 804's cylinder rule), and every DOS drive's BPB on that BIOS drive is found on the unit (its boot sectors read through the VxD's own unit core); the sector 0 criterion is dropped; the one-to-one rule and its ambiguous answer stand. **A BIOS drive with no DOS drive on it is never matched** (its BPB condition would hold of any disk, leaving size alone): it stays the BIOS's, logged; the drive a 9x starts from always carries its C:. This replaces question 1131's matching of such a drive by sector 0 and size, and the host tests take a non-DOS BIOS drive beside a USB disk of its size. **(b)** The sector 0 read through the BIOS kept: it is a data transfer through the firmware code this section no longer trusts (the probe's read at `Device_Init` returned, but nothing proves its bytes right on every firmware). **(c)** No BIOS question at all, the match by IO.SYS's BPBs alone: loses the drive's size, which separates clones of one volume on disks of different sizes.

### 13.4 The VMM host of the core (question 1143)

**(a) Recommended:** the VxD carries a host of rdc-usb-core's host contract of its own for VMM at `Device_Init` and after: memory from `_PageAllocate` (contiguous, fixed, below 4 GB), PCI configuration through the configuration mechanism's ports, the stall and the clock from the PIT read through the compiler's port intrinsics, locks as interrupt-masking sections (a single owner, polled, no thread), delivery `RDCU_IRQ_NONE` from the start (no interrupt handler is hooked), the work entry run by the VxD's own wait loop. rdc-usb-dos's 32-bit host of the same contract (its `RDCUCORE.BIN`, run with no DOS by its loader, its record 0017) is read first and taken where it fits, an arrival recorded as the repositories record one between them. The host is the operating system's side of the contract, not controller logic, and serves only this repository's VxD, as the adapters of `src/adapt` serve only its cores (`AGENTS.md`, "The rules that define this repository"). **(b)** The host as a library of rdc-usb-windows linked into the VxD: a host of no WDM driver there, and a build across two repositories for one image. **(c)** The VxD in rdc-usb-windows: puts the storage logic there (question 1138). Everything the window of question 1130 needs stays as section 3 and U4 have it: rdc-usb-windows's controller driver is in memory when it sends the notice, and the storage image is read later through the VxD over the link.

**The work entry's stack (the host's way of the contract's wait on a host with no thread, rdc-usb-core record 0007).** Each controller the VxD starts has a stack of its own (16 KB from the VMM heap, allocated before the controller is created; a controller without one is not started), on which the host runs `RdcuCtlWork`. A wait inside the work entry, with no lock held, polls the controller's deferred entry for at most 2 ms of the call and then parks: a stack switch back to the work loop, which reports `RDCU_WORK_PARKED` with the wait's end, serves the other controllers, and switches back at the wait's end, on a wake, on the wait's event or on the cancel word. Waits outside the work entry (start, create, the class binding's service) are served inline. One presentation to the class binding runs at a time, since the binding and the slot layer keep one presentation's state; a second controller's presentation waits, parking, for the first to end. The switch is new assembly of this record, in the allowance of section 3 ("New assembly"): one `__declspec(naked)` function that pushes EBP, EBX, ESI and EDI on the stack it leaves, stores ESP, loads the other stack's and pops the same, carrying EFLAGS through unchanged (a switch is made only with no interrupt-masking section held, so the interrupt flag is the resuming caller's own, the sections saving the flag they found); a fresh stack's frame returns into the C function that calls the work entry and never returns. It has no host test (the VMM paths are read in a guest); a guest reading of the stacks' depth is owed.

**The clock (question 1146).** The contract's clock (`RdcuSvcClockMs`) must hold between two calls into the VxD, when nothing of the VxD runs, as well as inside one. (a) **Taken (maintainers):** the PIT, sampled continuously inside every span the host polls, and VMM's system time (`Get_System_Time`) for the gap between two spans: at each entry after a gap the count advances by the system time's advance over it, never by less than the PIT's own sampled advance, so it never goes back; the declared resolution is the system time's step measured at `Device_Init`, at least 1 ms, and above 16 ms the VxD takes no controller. Read in an emulator (95 OSR2, single reading): the system time steps by 1 ms though VMM's timer runs at 13.7 ms, agrees with the PIT over a 10 s span and a 67 ms spin, and advances across the hook's gaps; on 98 SE and ME (emulator, single readings) the VxD measured a 1 ms step at `Device_Init` as well. A gap masked by other code counts short, so a wait ends late, never early. (b) The time stamp counter alone, admitted only where it is invariant: exact, but most processors Windows 9x runs on lack an invariant one. (c) The PIT alone: it loses whole periods across a gap.

### 13.5 The hand-over at the take-over notice (question 1144)

**(a) Recommended,** a bounded state machine: (1) the WDM controller driver, before any write to its controller, sends the notice naming the controller; (2) the VxD finishes the INT 13h call in progress, holds the next (question 1130), stops its unit cores, aborts and drains every transfer, stops the controller and reads it halted (xHCI `HCHalted`, EHCI `HCHalted`, OHCI's functional state not operational, UHCI `HCHalted`), closes and frees its schedules and DMA blocks, and releases its core instance; (3) it never calls `RdcuCtlBiosReturn` between two owners of ours: the controller stays OS-owned, its SMIs as the VxD's take-over left them; (4) it passes through the link what the firmware had when the VxD took it (the saved registers of UHCI and OHCI, the EHCI and xHCI ownership and SMI enables, EHCI's `CONFIGFLAG` routing and the companions' state, the PCI command register), so that the WDM driver's core can hand the controller back to the firmware at shutdown as if it had taken it from the firmware itself: rdc-usb-core's start is given that record instead of reading the hardware, a change of its contract asked of rdc-usb-core by its record (section 9); (5) it answers the notice; only then does the WDM driver reset the controller. **The refusal point is before step (2)'s first destructive act:** the VxD refuses the notice, keeping everything as it is and serving on, only when the INT 13h call in progress does not finish within 5 s or its core reports a fault; that is the one refusal, and the WDM driver then fails that controller's start, logged, the VxD serving it for the session (section 13.2's (b) for one controller, section 13.6's VxD route at its end). Once it has begun step (2) it never refuses: a transfer that does not drain within its bound is abandoned, and a halt the VxD cannot read within 1 s is logged and left to the WDM driver's core, whose start stops a running controller before its reset as it does a firmware's; the VxD answers the notice "handed over, halt not proven" and serves nothing of that controller after it. **The controller's memory outlives every doubt:** the VxD frees its schedules and DMA blocks only after reading the controller halted; with the halt not proven they are kept, allocated and never reused, for the session (logged with their size), so that a controller still running reads and writes only memory that is the VxD's own until the WDM driver's core stops and resets it, and stays so whether that start succeeds or fails. The host tests of the state machine check that no block is freed on that path. A held call then waits for the link (question 1130) or ends with 80h at its bound. **(b)** The controller handed back to the firmware between the owners (`RdcuCtlBiosReturn`) and taken again by the WDM driver: the firmware's state is gone, so the hand-back gives nothing, and the SMI a firmware raises on the ownership change may stop the machine (WINUSB's note on SeaBIOS, `MANUAL.md` 924-926). **(c)** The WDM driver takes the controller without the VxD's answer: two owners at once.

### 13.6 The shutdown (question 1145)

**(a) Recommended:** for a controller the WDM driver took, section 6's route as it stands: the WDM controller driver keeps the boot controller running, polled, to `Sys_Critical_Exit`, the VxD serving the last writes over the link, and the controller driver's stop-and-hand-back entry run there; the VxD's own core is not started again. U7 decides whether that route's host services survive; if not, the route is changed there, not here. **For a controller the VxD kept** (a refused notice, or no WDM controller driver of ours on it): the VxD's own core, polled, serves the last writes to its `Sys_Critical_Exit` (the storage side's requests for the boot disk's DCB reach it through the entry of section 3, step 4, in reverse; the hook's calls directly), then stops the controller and hands it back to the firmware with the firmware's record it saved at its take-over (`RdcuCtlBiosReturn` of its own core instance, the only hand-back to the firmware of this record's path). **(b)** At the shutdown's first notice the controller handed back to the VxD's own core: a second reset and matching window at the end of the session, for the last writes. **(c)** The boot controller handed back at S5 as other controllers are: loses the last writes.

### 13.7 What changes elsewhere

- **Question 1130 under section 13:** a drive the VxD matched at `Device_Init` is never given back to the BIOS, whose state for its controller the take-over ended: a held call to it waits for the link and ends with 80h at its bound, logged. A drive the VxD did not match passes to the BIOS as before; if it was behind a controller of ours the firmware can no longer serve it, as it could not without the VxD, and the log names it. The host tests of the hold take both cases.
- **U1** is read (section 13.1). **U8,** new: whether the WDM controller drivers start a controller already OS-owned and halted by the VxD, with the firmware's record given through the link, on 95 under `WINWDM.386` and on 98 SE and ME under NTKERN. **U9,** new: whether the BIOS's table answers (08h, 41h, 48h) and IO.SYS's list are right at `Device_Init` on each firmware read.
- **Readings** (section 10): R1 to R12 stand on the new design; added, **R13**, the start from the USB disk to the desktop with the VxD alone and no WDM controller driver for the boot controller (the VxD serving for the session, section 13.5's fallback), and **R14**, a notice refused (a test-build value), the controller kept by the VxD; both carried through "Shut Down", the late write of R8 read and compared on the host. A hand-over whose halt is not proven is covered by the host tests of the state machine.
- **Repositories** (section 9): this repository adds the VMM host and the polled build of the cores in the VxD; rdc-usb-windows's link adds the notice's answer and the firmware's record passed on; rdc-usb-core adds the start given a firmware record (with the xHCI SMI change already asked, question 1138).
- **Size** (section 9), an estimate until measured: the VxD grows by its host (about 800 to 1,200 lines) and carries the controller and storage cores (their size as rdc-usb-dos's `RDCUCORE.BIN` carries them, measured at the build); its locked memory is measured at the build and recorded.

### 13.8 Controller memory planning

The controller-memory allocation uses pure decisions in rdcumsbq.c for
its page count, alignment mask, exclusive physical-page limit and the
returned block's physical range. Size is nonzero and at most 40000000h;
alignment is zero or a power of two at most 40000000h. A nonzero boundary
is a power of two and at least the size.

Alignment starts at the greater of the requested alignment and one page.
Without a boundary the exclusive page limit is 100000h. A boundary of at
least 4 MB keeps the block below its first window only if alignment is
less than the boundary and size is at most half the boundary; the page
limit is the smaller of boundary / 4096 and 100000h. Otherwise alignment
is raised to the smallest power of two at least the size, with exclusive
limit 100000h. The page count rounds size upward; the mask is alignment
in pages minus one. A returned block must have a nonzero physical
address, page and requested alignment, a last byte below 4 GB without
wrapping, and both end bytes within one boundary window when specified.

The allocation record list, zeroing and contiguous allocation flags,
logging and release on refusal stay as they are. The host tests cover
both planning paths at their thresholds, the exclusive limits, argument
refusals and physical-range edges. Each altered copy must fail a check.
The image build checks the connection to the allocator; no guest reading
is claimed by these checks.

### 13.9 The retained scan answers and DOS BPBs

For questions 1129, 1131 and 1142, the shared scan record retains 08h,
15h and 41h's returned AH, BX, CX, DX and carry, and 48h's AH, carry
and raw buffer, capped at 66 bytes including its size word. Unasked
answers start failed. Successful geometry and EDD counts are decoded
separately. Copies into the serving and matching records own their data.
The resident count and indexed accessors publish const scan records for
the ownership body; an index outside the count returns zero.

The ownership scan compiles out both sector-zero transfers; the probe
keeps them. The ownership build checks the preprocessed scan for those
transfers. IO.SYS's DDT walk reads the standard BPB at offset 06h, with
all twelve standard fields decoded by byte offset. The local source and
documents do not confirm DOS 7.1's extended DDT BPB layout: FAT32 fields
remain absent and the matching input treats such a volume as unknown.
No on-disk layout is assumed for that extension.

Only FFFFh:FFFFh ends the DDT list. The walk accepts at most 26 tables,
rejects repeated linear addresses including segment aliases, and checks
the complete memory range and its present pages before copying a table.
A failed read, invalid table, cycle or truncated walk clears completeness
for every BIOS drive. Each drive retains up to eight DOS BPBs; further
DOS drives clear that drive's completeness without overwriting its BPBs.
A walk not yet made leaves completeness clear.

Host checks cover raw and failed answers, buffer bounds, every standard
BPB offset, absent FAT32 fields, all retained BPBs, both output copies,
the eight-drive and 26-table limits, exact termination, alias cycles and
unreadable memory. Altered copies must fail those checks. Both images
must build. These checks claim no guest reading of the scan.

### 13.10 The rig with no WDM host for R13

With --no-winwdm, the Windows 95 usbboot-xhci set-up start omits the
Services\VxD\WDMKIT key and StaticVxD registration, and every DevLoader
value naming *WDMKIT. The controller devnode and Class\USB driver keys,
including NTMPDriver=rdcuxhci.sys, remain for question 1141. The root hub
and storage identification keys and the STRUN.BAT Run entry remain.
No WINWDM.386, rdcuxhci.sys, rdcumsc.sys, rdcumsio.pdr or RDCUMSPC.INF
is put on the data floppy or copied to the installed disk. The VxD and
edited SYSTEM.INI are installed as before, with WINWDM.386 device lines
removed from [386Enh]. The storage data and desktop marker remain.
The base is an installed system without an existing WDM host or driver
installation; this option does not remove one from the base.

Host checks build SETUP.REG, AUTOEXEC.BAT and both floppies in this mode,
check the absent loaders and files and retained identification and
marker, and compare normal registry and batch output against fixed
SHA-256 values of the previous output. Normal installation is unchanged.
These checks claim no guest reading of R13.

## 14. The interfaces given to rdc-usb-windows for the 98 SE and ME boot route

### 14.1 Installed route (question 1336)

The converter's IDE preflight checks the selected route without loading a
VxD, calling a driver, editing the registry or switching a controller. Use
the exact selected x86 RDCUMSC.SYS in SYSTEM32\DRIVERS, RDCUMSIO.PDR in
SYSTEM\IOSUBSYS, and the effective installed copies of rdcumsc.inf and
rdcumsio.inf, all under the Windows directory. Minimum boot ABI versions
are descriptor 1, bridge 1 and handoff 1; an INF DriverVer is not a boot
capability. Both systems use the same FD bits. On 98 SE a coherent NUSB
install may own storage; on ME the in-box USB storage may own it. Require
the selected route's actual bindings and the Windows coexistence rules;
leave unrelated bindings in place. The generic 08h/06h/50h binding is
the version 1 route, one unique 512-byte-sector boot disk and uncompressed system volume.

The USB mass-storage Enum instance has an actual CONFIGMG parent chain
to the selected controller (through the USB hub path). It is the parent
of the matched RDCUMS\GenDisk child PDO (its instance ID is unpadded decimal
digits for LUN 0 through 15 before the enumerator's parent qualification;
resolve the full Enum name and parent through CONFIGMG). The child's
physical IOS DCB is the DCB assigned to that devnode and the storage
calldown; the system volume's logical DCB must refer to that same physical
DCB and the partition and letter matched by the VxD. A same-size disk,
mere calldown installation or an arbitrary RDCUMS child proves nothing.

Each instance's Enum Driver is a REG_SZ relative to
HKLM\System\CurrentControlSet\Services\Class. In that software key,
require REG_SZ InfPath resolving to the applied copy of rdcumsc.inf
(actual setup-assigned filename, including in INF\OTHER) and InfSection
RdcuMsc on the USB instance, DevLoader *NTKERN and NTMPDriver rdcumsc.sys
from RdcuMsc.AddReg. For its child require the applied rdcumsio.inf and
InfSection Child, DevLoader *IOS, PortDriver RDCUMSIO.PDR and an empty
PreloadDrivers, all REG_SZ from Child.AddReg. Require absent upper/lower
filters on this route, no extra loader or IOS override. File and registry
names and these value comparisons are case-insensitive. The existing
optional RdcUsbStorageMaxTransferKB in RdcuMsc.AddReg is a four-byte
little-endian REG_BINARY on 9x, default 0 (automatic); the front end also
accepts a DWORD of that width as documented in docs/using/storage.md.
It is neither required nor boot evidence. RdcUsbStorageSide is only the
WINWDM.386 live-address exchange and is unused on 98 SE and ME.
No new storage setting. The
ordinary PDR and the boot bridge use the same file; the VxD's matched
unit and committed ownership distinguish their paths at runtime.

Windows owns Services\VxD\RDCUMSBV, StaticVxD REG_SZ RDCUMSBV.VXD
and Start REG_BINARY 00, and journaled migration of the sole canonical
SYSTEM.INI [386Enh] device= line. RDCUMSBV must run its static Device_Init
and install its hook before IOS or the controller's first write. Use
init order 15000000h, before IOS at 17000000h (Windows 98 DDK VMM.H). The
matched device must be published before storage selects its configuration.
IOS inquiry/configuration must run while the real mode mapper can still
reassign the letter; refuse late or ambiguous adoption. The PDR needs
no extra preload setting. Windows builds BOOT\W9X\RDCUMSBV.VXD from its
Own body (record 0085, build-msbv-own.ps1); its class.commit pins the
full FD revision named by the manifest and containing src/include/rdcumsbl.h.
It pins its controller core separately, contract 0.25 minimum, with the
same core ABI used across the published table. The FD probe stays core-free.

### 14.2 Ring 0 link (question 1337)

Use Get_DDB by eight-character name RDCUMSBV (00010146h; EAX zero,
EDI points at the name, ECX result). The VxD keeps UNDEFINED_DEVICE_ID.
DDB ReferenceData at offset 44 points to a resident immutable
RDCU_MSBV_LINK. All words are 32-bit little endian and all pointers are
32-bit flat x86 cdecl. Check the DDB, the readable resident range, the
Version/Size header, the whole extent (version 1 exactly 52 bytes), all
required capability bits and all entries before calling. The controller
must refuse a present but unknown table before writing anything;
the PDR treats a missing or incompatible optional link as no boot route.
Record 0075 sections 1 through 4 and questions 1835 through 1839 govern.

Status words are ACCEPTED 0, ACCEPTED_UNPROVEN_HALT 1 (Takeover only),
REFUSED 2, NOT_OURS 3. Other values are failures. Except for the work
request's core status and the two void notices, link calls use these
status words. REFUSED keeps the previous owner; NOT_OURS establishes no
claim. Capability bits are pre-write transfer 01h, publication/work/
withdrawal 02h, PDO identity 04h, storage reservation 08h, IOS adoption
10h, reverse handover 20h, and late polling/final stop 40h; require 7Fh.
The complete table is as follows, with the capability word after Version
and Size, then these entries in order.

- Takeover(Id, Firmware, FirmwareBytes, CarriesDisk): Id packs PCI bus,
  device, function, reserved-zero, vendor and device ID in eight bytes
  (the last two each a little-endian USHORT). Work context, before any
  write to PCI configuration or the controller. Caller owns the outputs;
  exact RDCU_BIOS_RECORD and 0/1 disk flag written on either acceptance.
  The new owner checks its identity, supplies the record as
  RDCU_START.Firmware and starts; no intermediate firmware return.
  REFUSED is before the destructive boundary. With unproven halt, the
  VxD retains its DMA resources for the session and ceases all access.
- Publish(Device) and EnumerationEnd(Controller): controller work
  sequence. Publish every addressed device of a controller that carries
  a disk, without class selection. The 28-byte Device contains Version,
  Size, core controller, core device, publication serial, Ops and host
  context. Nonzero publication serial is unique among this controller's
  publications for the session. The caller owns the Device argument and
  the VxD copies it; the core handles and Ops are borrowed until
  withdrawal. ACCEPTED means the VxD recorded the publication. NOT_OURS
  means no claim is needed for it. REFUSED means the VxD did not accept
  the publication and starts no access using that tuple. An unknown
  answer, including ACCEPTED_UNPROVEN_HALT, is a failure and cannot
  establish the boot path. The 36-byte Ops prefix has Size, CoreVersion
  and entries DevInfo, Pipe0, Submit, CancelRequest, CancelOne, QueueWork
  and Acknowledge. Size 44 adds Resident and Poll as described below.
  Direct core entries use their rdcuhost.h signatures and contexts. They
  use x86 cdecl, with wrappers where the core uses another convention.
  QueueWork(Host, Device, Request) accepts one request (core status 0) or fails without
  callback. Request fields are Size, Operation (1 Open, 2 Close,
  3 SelectConfig, 4 SelectAlt, 5 ResetPipe, 6 ResetDevice), Pipe, Bytes,
  Select, Length, Count, Interface, Alternate, ResetKind, Complete and
  Context. Bytes is endpoint or configuration descriptor. On open,
  completion gets the opened pipe; other completions get NULL. The VxD
  owns the request and input buffers until Complete(Context, Status,
  Pipe) exactly once. Work runs on the driver's serialized work thread;
  the completion may wake the VxD but cannot wait on that thread.
- Withdraw(Controller, Device, Serial, Ticket): nonblocking notice from
  the controller work sequence; stop admission and mark the publication
  gone. Queued work completes with RDCU_E_GONE; executing work completes
  with RDCU_E_GONE after it returns. Drain transfer callbacks and close
  the unit locally without controller calls before
  Acknowledge(Host, Ticket); the driver then reports absence done. No
  waiting on the work sequence. A republished device has a new serial.
- Internal PDO control 00222B40h (FILE_DEVICE_UNKNOWN, function AD0h,
  METHOD_BUFFERED, FILE_ANY_ACCESS), IRP_MJ_INTERNAL_DEVICE_CONTROL,
  zero input, exact output RDCU_MSBV_PDO (Version, Size, Controller,
  Device, Serial). Success returns 20 bytes. The returned tuple names
  the current live publication and does not extend its lifetime; the
  VxD rechecks it on reservation. The USB bus PDO is the producer (rdc-usb-windows
  record 0075, section 2). The storage FDO may relay this exact kernel
  query down its attached stack, with the request hold retained through
  completion. Invalid device request, not supported, not implemented,
  invalid parameter, or success with zero output bytes means there is
  no producer for this PDO. Other failures, a nonzero short reply and
  an invalid tuple refuse binding. The relay reports a malformed reply
  as a protocol error. A valid tuple differing from the route already
  being reserved or held permits ordinary binding, including UAS. There
  is no cache or user-mode entry.
- Reserve(Pdo, Match): before the WDM host selects configuration; an
  exact match drains and closes the VxD's storage pipes and holds its
  callers. Match is 36 bytes (PCI Id, Session, Serial, LbaLow, LbaHigh,
  Bios, Lun, Letter), with Session and Serial nonzero, BIOS 80h through
  FFh, LUN 0 through 15, uppercase ASCII system letter. Lba is the
  partition start in 512-byte sectors. REFUSED prevents a destructive
  bind of a known matched device; NOT_OURS permits ordinary binding.
  Refusal leaves any existing owner running. Only no link or no claim
  permits a new ordinary bind, since a refused reservation can name
  a disk whose pipes the previous owner still holds. An accepted but
  malformed match faults without calling Resume on an untrusted tuple.
- Resume(Match, Bound, Service, Context): work context. Bound 0 asks the
  VxD to reopen its own path after bind failure or a matched DCB whose
  PDR cannot install the boot extension. Bound 1 supplies the
  resident WDM unit's service. Service(Context, Request) is synchronous
  and takes an immutable 24-byte request with Operation (1 read, 2 write,
  3 flush), LbaLow, LbaHigh, Blocks, Buffer, Bytes. Buffers are borrowed
  for the duration of the call; only success means the whole request
  completed. The VxD holds its caller until a service is committed;
  it never opens pipes while the WDM bind still has them. The WDM service
  refuses data requests above 64 KiB before allocating the bounce
  buffer. The VxD splits larger requests at this service limit. The unit
  core splits each accepted request as needed at its transport command
  limit.
- IosActive(Match): FD notifies the VxD only after the matched LUN has a
  protected-mode DCB with DCB_DEV_INT13_DRIVE in its device and BDD
  flags, BddInt13 and UnitNumber equal to Bios, physical/protected DMD
  flags, non-removable, and successful IOS I/O on the independently
  identified system volume through this calldown. The event includes
  exact physical/logical DCB correlation, partition offset and letter;
  an inquiry or real-mode handoff AEP alone is insufficient.
- Shutdown(Controller, Stop, Context): once polling and retained D0
  and routing are established, register the locked Stop(Context) with
  the VxD. A refusal leaves the running controller with its current
  owner. Stop returns ACCEPTED only after the firmware hand-back; it is
  run once with no further I/O admitted.
- Reverse(Match, ServiceOut, ContextOut): serialized after the WDM-side
  drain and flush. The VxD prepares the resident polled service on the
  same controller and publication, and returns it only on commit; a
  refusal leaves the current WDM owner. Preparation must leave the old
  path usable or restore it before returning REFUSED. Hold callers during
  rollback; failure to restore faults the route and fails I/O without a
  success signal. FD commits the service and context together only when
  Reverse returns ACCEPTED with a non-null service. An acceptance with no
  service faults the route because the ownership change may have occurred.
  No restart of the Own controller
  after WDM took it. For an Own-only route, use its existing polled core.
- CriticalExit(Match): VxD acknowledgment that admission is closed, all
  resident requests (including IOS write-back) ended and the final flush
  succeeded. The VxD then calls Stop and reports success only when it
  returns ACCEPTED. FD sends this acknowledgment once for a route after
  its own final flush. The VxD owns the Stop invocation, including on an
  acknowledgment that returns a failure after Stop has begun. On any error
  keep the current owner and report the
  failure without a success event. No waiting at an interrupts-off AEP
  while a kernel DPC, worker or IRQ would have to run.

#### Resident controller operations (proposed, question 1349)

The link remains version 1, size 52. A VxD that supports the resident
operations advertises RDCU_MSBV_CAP_RESIDENT (80h), making Capabilities
FFh. A VxD without that support advertises 7Fh. The controller still
requires the 7Fh bits and ignores unknown higher bits. It publishes the
44-byte Ops table only if bit 80h is set and it implements both entries.
Otherwise it publishes Size 36, the original table. The two entries are
appended after Acknowledge and use x86 cdecl:

- Resident(Host, Enter) returns ACCEPTED or REFUSED. Enter 1 switches
  this controller's host services to the resident set. The VxD calls it
  only during Reverse preparation after the WDM drain and flush. A
  refusal leaves the WDM owner and its services in place. Enter 0
  restores normal services on rollback and is legal only before
  System_Exit. Repeating either request in its resulting state is
  accepted without another switch.
- Poll(Host) runs one pass of the controller in the caller's context,
  delivering completions inline. It returns ACCEPTED in resident mode
  and REFUSED otherwise. It may be called with interrupts disabled.
  Hardware waits in Poll and the registered Stop use bounded polled
  spins, up to two seconds per hardware wait and ten seconds for Stop
  as a whole (record 0075, section 10.2).

QueueWork opens, closes, selections and resets run in normal mode.
Reverse prepares its pipes before Resident(Host, 1). In resident mode
QueueWork refuses without a callback and both cancel entries refuse.
The resident path uses Submit on the prepared pipes, Poll and the
registered Stop. Request buffers are linearly contiguous. The host must
handle their physical mappings.

The VxD checks the published size before accessing either appended entry.
For a WDM-owned boot controller with Size 36, the VxD returns REFUSED
from Reverse. The WDM owner stays in place and the route publishes no
handoff proof. An Own-only route still uses its own polled core.

### 14.3 IOS and shutdown implementation boundary (question 1338)

The side in rdcumsis tracks reservation, bound WDM, active IOS, draining,
resident polling and finished. The PDR in rdcumsio locates the VxD by
name and validates its resident table. rdcumsiv supplies the DCB and
volume evidence and translates the resident block requests; rdcumswd
reserves before binding the URB adapter. Ordinary hot-plug uses the
existing IOS bridge and its BIOS guard. The side in rdcumsip's request
planner maps flush to SYNCHRONIZE CACHE through the existing core.
The boot route in rdcumsbr needs a data pointer for each scatter piece.
RdcuMsIpNextDirect supplies the address at the current offset in the
scatter entry and caps the piece at the end of that entry and at the
transfer limit. The ordinary IOS planner can gather across entries.

Before changing the unit's delivery owner, stop new WDM submissions,
finish every admitted request through its callback (including ingress,
split requests, timed-out requests still held by hardware and any
periodic work), and issue a real successful cache synchronization.
Queue or keep later requests with the current owner until the resident
service accepts the switch. Thereafter late IOS and V86 writes share the
same resident polled service and order. At Sys_Critical_Exit close its
admission, drain again, issue a second cache synchronization, acknowledge
and stop/return once. Intermediate shutdown AEPs and System_Exit do not
prove cache quiescence. Keep the matched disk and its DCB alive and
exclude it from the generic PnP stop/unconfigure and power-down path
while it is serving. Never free a callback's buffer while it is owned by
the old route.

The post-NTKERN path on both systems needs locked resident code, queues,
DMA memory, request/IOS buffer mappings, clock and polling, resident
core work/completion services, and a D0 controller whose routing and
PCI access remain valid. It must not call NTKERN, use WDM IRPs, depend on
IRQ/DPC delivery or wait on its workers after System_Exit. U7 must check
these services and shutdown ordering separately on 98 SE and ME.

Under the proposed resident extension (question 1349), the WDM
controller driver reserves locked memory at start. The resident host
uses pushfd/cli locks, a clock that makes no NTKERN call and inline
completion delivery from Poll. It uses no DPC, IRQ, work thread or IRP.
FD drains and flushes with its bulk pipes open, then closes admission at
the URB adapter before calling Reverse. The adapter checks that no lower
requests or pipe callbacks are owed at the switch. QueueWork Open during
Reverse preparation borrows the core handles for those same endpoints.
A link Close releases the borrow. Reverse enters resident mode after
preparing the service. If acceptance is lost after entry, Reverse
restores the normal services with Resident(Host, 0) before
System_Exit, subject to the same fault rule for failed restoration in
section 14.2. A REFUSED Reverse leaves the WDM pipes usable, so FD
reopens adapter and service admission. On commit or unknown ownership,
the adapter gate stays closed.

The host checks cover both table sizes, both capability settings
and unknown higher bits. The FD host checks exercise Reverse refusal
and acceptance and count lower stack requests with the adapter gate
closed and after rollback. The VxD checks the published Ops size. The
guest readings still need the Windows controller and VxD implementations
together to check polling and late writes.

The x86 storage front end looks up the link and asks the attached bus for
the live PDO tuple before it binds. The bind transaction delays IOS child
publication until a fixed 512-byte Bulk-Only disk with the matched LUN and
a live IOS child can serve Resume. The version 1 IOS route serves one unit
of that function and uses the 32-bit start sector in the logical DCB.
On rollback, detach the unit core, close the local URB pipes, and select
the null configuration on the lower stack before Resume(0). If the lower
stack cannot prove that it released the configuration, fault the route
without opening the earlier owner's pipes over a live WDM transfer.
A bind reporting E_FAILED or E_KEPT leaves release unconfirmed. An
interface mismatch still runs null select. The WDM host can discover
the mismatch after its URB adapter selected a configuration.

At configuration, the matched physical DCB uses the PDR's locked
calldown. The private SYS/PDR exchange opts in with room for one extra
word in the existing side-table query. The reply keeps its existing
length. Its optional table extension gives the SYS the calldown entry and
the PDR the early forwarding routine. The ordinary side table still
serves the other callers. If the matched DCB reaches configuration
without the extension, the SYS refuses that DCB and queues rollback at
work context. It closes WDM admission, drains service calls, detaches
and null-selects before asking Resume(0) to restore the previous owner.
The route is terminal, with no IOS activation or shutdown handoff. A successful nonempty IOS read or write on the
matched calldown supplies the original logical DCB. Its physical pointer
must agree with the calldown's DCB, its letter with the IOR volume
designator, and its letter and partition start with the reserved match.
Only then can IosActive complete and the FD emit ios-active. The SYS
commits the activation only while the same route is still bound.

The SYS handles the matched function's S5 request after lower power
completion, on a worker while the WDM path can still finish. The PDR
holds new IOS requests in their own IOP expansions. The WDM service
gate closes and the SYS counts ingress, IOP callbacks, submitting calls,
and detached transport blocks that may outlive an IOS timeout. After
Hold, sample the PDR forwarding count before the IOS side counters,
since a forwarding call can become an outstanding IOS-side request.
A kept
buffer prevents proof of a drain. The worker sends an ordered, strict
SYNCHRONIZE CACHE through the unit's executor before Reverse. An abandoned
handoff completes S5 with the successful lower status, faults the route,
and emits no success event. If WDM still owns the disk, the SYS keeps its
serving exclusion when it reopens admission or leaves a bound route open.
This excludes device power-down, normal STOP and REMOVE, and IOS
UNCONFIG_DCB, and refuses QUERY_STOP and QUERY_REMOVE. Unknown ownership
clears the exclusion and fails queued IOPs locally. Detach also clears
the exclusion. Surprise removal closes boot admission and prevents a
worker that observes detachment at its last live check from reversing.
A reversal already past that check may finish and publish while removal
waits. The worker checks for detachment again when deciding whether to
resume WDM forwarding. Removal waits until the worker finishes using
the route and until service calls leave it. The worker can still be
completing the power IRP or releasing its device hold after signalling
route idle. Deletion waits for that hold. Detach clears the boot device
and unit identities. A STOP that reaches detach leaves the publication
terminal for this session. A subsequent START with that same PDO tuple
is refused, since the reservation and ownership cannot be re-established
by PnP START alone.
A successful Reverse gives the PDR the match and resident service
together. Its matched I/O leaves the SYS path at publication. After a
committed Reverse, the WDM adapter refuses new transfers and blocks
synchronous requests to the lower stack. Surprise removal can retire
the local adapter state without issuing pipe requests. The
ordinary IOS AER table remains in use until the critical-shutdown AEP
so other IOS devices can complete their lifecycle. It may still enter
the SYS after System_Exit and use its kernel locks or queue a DPC.
Matched resident IOPs and the final drain do not depend on those AERs
or on delivery of that work. Read the AER order on both systems at U7.

AEP_SYSTEM_CRIT_SHUTDOWN is the IOS notification at Sys_Critical_Exit
(Windows 98 DDK AEP.H). The PDR closes admission, finishes the IOPs
already admitted, flushes the resident service again, emits late-drained
and calls CriticalExit once. Its queue and synchronous service calls
need only locked PDR state, IOS requests and the resident link. The
VxD owns Stop and handed-back.

### 14.4 Preflight and readings (questions 1339 and 1340)

One const descriptor per x86 file, located by its eight ASCII bytes
RDCU9XFD. Offsets in bytes: Magic 0, Size 8 (28), Version 12 (1),
Role 16 (1 SYS, 2 PDR), Bridge 20 and Handoff 24. All words little
endian. A zero value claims no capability. A consumer requires bridge
and handoff values of at least 1 on both files. Missing, truncated, duplicate, inconsistent or unknown
descriptors fail closed. The same applies to the manifest and its hashes.
The version 1 FD manifest is RDCUMSBT.TXT, ASCII CRLF, one space between
tokens, with exact ordered records and a final CRLF:

    RDCU9XFD 1
    FD <40 lowercase hex git revision>
    BRIDGE <decimal version>
    HANDOFF <decimal version>
    RDCUMSC.SYS <64 lowercase hex SHA-256>
    RDCUMSIO.PDR <64 lowercase hex SHA-256>
    RDCUMSC.INF <64 lowercase hex SHA-256>
    RDCUMSIO.INF <64 lowercase hex SHA-256>

Use a clean tracked source tree for the recorded FD revision. The receipt writer hashes the two built x86 binaries and the exact
applied INF bytes. Stamp every DriverVer present with the release's
RDCU_DRIVERVER_DATE before hashing. An INF with no DriverVer is copied
as it is. The Windows
packager must preserve the receipt and bind it into the selected package's
verified inventory. The converter independently checks installed bytes
against it and the selected package and checks bindings in section 14.1.
Set RDCUB_BRIDGE only if both descriptors and the installed binding meet
the bridge requirement. Set RDCUB_HANDOFF only with the corresponding
FD handoff claim and the Windows controller and Own VxD receipts proving
the matching handoff version, exact binaries, FD pin, core ABI, chosen
controller or complete EHCI routing group, and static load prerequisites.
A registry value, arbitrary matching checksum or probe VxD is no proof.
No new registry receipt is used. For the release 2 boot handoff on
98 SE and ME, both x86 descriptors and the receipt publish Bridge 1
and Handoff 1. Version 1 declares an implemented and host-checked
FD capability.
The Windows capability proofs and the guest readings in section 14.5
are still required.

For reads, emit one ASCII LF-terminated line per successful state
transition to debug port E9h in the reading build:

    rdcuboot 1 <event> <session> <bb>:<dd>.<f> <vvvv>:<iiii> <bios> <lun> <letter> <partition> <serial>

The event is accepted, accepted-unproven-halt, matched, ios-active,
late-drained or handed-back. Session, BIOS, LUN, partition and serial
are respectively 8, 2, 2, 16 and 8 lowercase hex digits; BDF and IDs use
the widths shown. Letter is one uppercase character. The test operator
binds a log to one boot and to the package digests and the intended
controller and system partition. The VxD records takeover acceptance
and emits the first two applicable records once it can bind them to
the final matched route; FD emits ios-active only on positive IOS volume
evidence; the resident owner emits late-drained after the final cache
sync and the VxD emits handed-back only after Stop succeeds. Do not join
lines from different sessions, publications or disks, or treat refusal,
a missing line or timeout as success. Read write-back contents on the
host as section 10 requires; the lines do not substitute for that check.
The reading build may write this fixed grammar from locked code using
the existing byte output to E9h.

### 14.5 Status

The x86 images implement the matched bind, IOS activation and both drains,
and publish Bridge 1 and Handoff 1. Host tests cover the shared route
logic, the WDM boot front end and IOS transport accounting. The actual
PDR queue and DCB glue remain build-only, as detailed in the FD host and
build record (docs/testing/storage-boot-link.md). The Own VxD, controller-side record 0075 entries, controller and
Own receipts, and the converter's reader belong to rdc-usb-windows.
The resident Ops extension is proposed in question 1349. The FD header
declares it and the host checks read its layout and capability rules.
FD closes WDM pipe admission at Reverse and reopens it on safe refusal.
The controller's resident host services and the VxD's use of the
extension belong to rdc-usb-windows. The RDCU9XFD descriptor fields
remain Bridge 1 and Handoff 1.
Release 2 tasks 5.6 and 5.6-R cover that integration and the 98 SE and ME readings:
U7, matched IOS adoption, late writes, both drains, and firmware
hand-back with a host comparison of the final write-back, all with the
record 0075 producer.
