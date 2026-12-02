# 0011 - The layout split: basic device kinds, other device classes, and manufacturer-specific drivers

**Status: Agreed under the maintainers' decision on design records used by shipped code (roadmap, "Decided"). Section 2.1 records the maintainers' layout choices and the return of UAS to the basic set. The original record was agreed as it stood under the maintainers' blanket decision (maintainers: "Existing and future"). The move is made by roadmap task 0.11.** It proposes how `src` and the INF-only packages are split into sets that the installer of rdc-usb-windows treats differently, how every path that names this repository's folders follows, and what a later rename of the repository touches. Its questions are roadmap questions 78 to 87; questions 78, 79, 81 and 84 carry the maintainers' answers, and 80, 82, 83 and 85 to 87 are decided under the maintainers' standing instruction; its move is roadmap task 0.11. Nothing in this record is a maintainers' decision unless it is quoted as one.

## Decided

The maintainers' statements this record answers, verbatim:

- (maintainers: "usb class drivers will always be brought along when installing usb windows drivers"), on bundling. With it the maintainers chose that rdc-usb-windows bundles this repository's class drivers into every package and that its installer always installs them; that choice is recorded in rdc-usb-windows (its roadmap task 13.5, which it supersedes for the download with the class drivers, and its record 0012), and this record follows it.
- (maintainers: "Rdc class drivers repo may need 2 subfolders one for class installed but default and another for manufacturer specific. That repo may need to be renamed later"). "Installed but default" is read here as "installed by default".
- (maintainers: "Class are meant to be copied by default no? Only manufacturer ones not?").
- (maintainers: "Or should that repo seperate into 3 folders, basic like HID, storage and UAS, class and manufacturer?").
- (maintainers: "Realtek network drivers should not be copied inside once a separate WINLAN package becomes available.").
- (maintainers: "(c) Both (Recommended)"), the maintainers' answer on how the Windows installer offers manufacturer drivers: the manufacturer drivers for the devices present are listed by name, unticked, with one unticked box for the rest (question 84).
- (maintainers: "Basic drivers will only be staged by installer if the existing system does not have it."): the basic set is copied by default, and staged and bound only where the system has no driver of its own for that device kind (section 5).

The second to fourth are put as questions: two folders or three is question 78, answered by the maintainers with three sets (with question 79, the names, and 81, the CD and DVD command set in basic); how the manufacturer set is offered is question 84, answered; the rename is section 6, with no name proposed. The fifth bears on a driver no plan here carries today (section 1, question 87).

Decided elsewhere and followed:

- **What this repository holds:** everything that knows a device kind (`README.md`); the cores, their WDM front ends beside them, the upper sides, the stand-ins, the code the drivers share; no framework file of Windows copied.
- **Names** (`README.md`, "Names"): the provider `Retro Driver Consortium`; the suffix ` (RDC)` in the name Device Manager shows, "except manufacturers' drivers"; files `rdcu` within 8.3; settings `RdcUsb` and the kind.
- **usb-wdm-free as a source** (maintainers: "agree as proposed. Also consider taking winusb or usbnt camera features as well."; roadmap question 3), per kind as record 0003, section 5.1; its network drivers not carried (maintainers: "network drivers in wdm free are not copied over."); the INF-only packages (maintainers: "INFs come; check 98 first edition too"; question 26), with `rdcurnds.inf` as an exception (maintainers: "Carry it as an exception (Recommended)"; question 77).
- **WINUSB 1.4's Realtek card readers** kept in view, not scheduled (maintainers: "Accept all three"; question 13).
- **The relation to usb-wdm-free** (maintainers: "rdc driver should not care about usb-wdm-free. Imagine it's not there."; questions 20 and 21).

The layout by kind is decided at question 15, read within the sets decided at questions 78 and 79. Automatic offering is decided at question 27 as (a). The ids of absolute pointers in an installation file remain question 64's (record 0010; decided with the installation file of the HID binary).

## What this record is

Roadmap task 0.2 asks for the layout of `AGENTS.md`, "Repository layout", to be decided (question 15) and made as code arrives. That layout is one folder per device kind. The maintainers' statements above ask whether the kinds should also be grouped by how they are installed: the device-class drivers that every package carries and installs, and the drivers for one manufacturer's devices, which are not copied by default; and whether the kinds a machine needs for its keyboard, mouse and disks form a third group. This record:

1. inventories what the repository holds and plans, and classifies each item (section 1);
2. proposes the folders for `src` and the INF-only packages, three sets as the lead proposal and two as the alternative (section 2);
3. lists every path in the other RDC repositories that names a folder here, and how the arrival scripts, range maps, pins, builds and tests follow a move (sections 3 and 4);
4. says how the installer would treat each set (section 5);
5. lists what a rename of the repository touches (section 6);
6. puts the questions (section 8) and the move as roadmap task 0.11.

### What was read

- This repository at `01f9079`: `AGENTS.md`, `README.md`, `docs/roadmap.md`, records 0001 (sections 3 and 5), 0003 (sections 2, 3, 4 and 5), 0004 (section on the virtual block targets), `src/` and `src/inf/` with their READMEs and the six INFs, `scripts/` and `tests/` by the path search of the last section, `candidate/xhci98/uas/uas_fdo.c` 280-290. Record 0010 and roadmap question 64 at `036b3a8`, the commit that proposes them.
- rdc-usb-windows at `6a0592f`: `docs/roadmap.md`, Phase 11 (tasks 11.1 to 11.29) and task 13.5; `scripts/build-nt.ps1`; `src/nt/class.commit`, `src/nt/ntdrv.h`, `src/nt/README.md`, `src/nt/SOURCES`; `scripts/arrival-nt/permitted-differences.json` where it holds `ntdrv.h`'s comment.
- rdc-usb-dos at `d6fbc81`: `scripts/build.ps1`, `scripts/build.sh`, `src/dos/class.commit`, `scripts/arrival/dos-ranges.json` where it names that file.
- rdc-usb-core at `a277948` and rdc-usb-external-drivers at `828eb10`: searched for this repository's name and paths only.
- WINUSB 1.4 (its NT line, as it stood at 1.3) at `bf571d2`, in rdc-usb-core's mirror: `src/rtsxusb.c` 1-2 and 727.

No code of another project is copied here; file names, line numbers and ids are given as facts.

## 1. What the repository holds and plans, classified

Three properties decide where an item goes:

- **How a device reaches the driver.** By USB class codes (an interface's class, subclass and protocol), or by its vendor and product ids.
- **Who builds it.** A core that rdc-usb-dos builds into its driver and that rdc-usb-windows's NT image builds today (`src/storage`, `src/hid`, and in rdc-usb-dos `src/cdrom`) has more than one host and a pin in each; a WDM driver for Windows 98 SE and later that arrives from usb-wdm-free has one.
- **What a machine needs.** A keyboard, a mouse and a disk are what a machine needs to be used and installed on; a printer, a modem or a camera are not.

The sets used below: **basic**, the device kinds a machine needs for its keyboard, mouse and disks, which are also the cores rdc-usb-dos builds into its driver; **class**, the other device-class drivers, bound by class code; **manufacturer**, drivers and lists bound by vendor and product ids; **shared**, code built into the drivers of every set, installed with none of its own.

| Item | Now or planned | Bound by | Built by | Set | Notes |
|---|---|---|---|---|---|
| Storage core, Bulk-Only and CBI (with UFI floppy drives over both) | `src/storage` (record 0004); Phases 3 and 5 | Interface class 08 | rdc-usb-dos, the NT image, the WDM storage driver | basic | Disks; the maintainers' "HID, storage and UAS" |
| CD and DVD command set | `src/cdrom` (record 0007) | Reached through a CD logical unit of the storage core (question 42) | rdc-usb-dos | basic | Section 2.2 |
| UAS core and driver | `src/uas`, `candidate/xhci98/uas` (record 0006); Phase 4 | Interface class 08, subclass 06, protocol 62 | The WDM UAS driver; rdc-usb-dos (Phase 4's aim) | basic | Its per-device transfer limit, read by vendor and product from the key `usbstor\VVVVPPPP` (`uas_fdo.c` 280-290), is a setting of a class-reached device and stays with it |
| HID core | `src/hid` (records 0005, 0010) | Interface class 03 | rdc-usb-dos, the NT image | basic | Keyboards, mice, absolute pointers, precision touchpads |
| The Wacom PenPartner in the HID core | Record 0010, change A8 (`rdcuhdco.c`: taken by vendor 0x056A and product 0x0000 of the device descriptor) | Reaches the core by interface class 03; recognised inside it by ids | as the HID core | basic, kept in the core | Both: section 1.1 |
| The HID class stand-in | Task 6.3 | No device: loaded where the framework is missing | rdc-usb-windows's systems without `hidclass.sys` | basic | Keyboards and mice on Windows 95 and NT 3.1 to 4.0 depend on it (section 2.2) |
| Serial, CDC-ACM | usb-wdm-free's `usbcom`: `acmcore`, VCOMM port driver (task 9.1) | Interface class 02, subclass 02 | The WDM serial driver | class | |
| Serial, FTDI, PL2303 and CP210x bridges | usb-wdm-free's `usbcom`: the chip modules in `chipcore.c`, `ftdibaud.c` (record 0003, section 4.5) | Vendor and product ids | The WDM serial driver | manufacturer | Both: section 1.1 |
| Printers | usb-wdm-free's `usbprn` (task 11.1) | Interface class 07 | WDM | class | `prncore.c`'s quirk rows (from Linux's `usblp.c`) are for class-reached printers and stay with the core |
| Game pads | usb-wdm-free's `xpad98` (task 11.1) | The ids its INFs list and its device table (`devtab.c`, `xp2k.inf`, `xp98me.inf`, `xpxpv.inf`; record 0003, section 3) | WDM, a HID minidriver | manufacturer | On 95 and NT it would sit on the HID class stand-in |
| Audio and MIDI | usb-wdm-free's `uac2`, `uac1`, `usbmidi`; WINUSB's for rdc-usb-dos (Phase 7) | Interface class 01 | WDM; later rdc-usb-dos | class | `usbmidi`'s INF lists devices by id on ME and XP onward, where Windows' `usbaudio.sys` serves the class (record 0003, section 2.1): that list is a manufacturer list beside a class driver, as below. usb-wdm-free's `umroland` (a Roland vendor protocol) waits (record 0003, section 3.1); if it comes, manufacturer |
| Video | usb-wdm-free's `uvc98`; WINUSB's for rdc-usb-dos (Phase 8) | Interface class 0E | WDM; later rdc-usb-dos | class | |
| Still image | usb-wdm-free's `usbmtp`, kept in view (record 0003, section 5.1: (c)) | Interface class 06 | | class | Not scheduled |
| The NDIS stand-in; later the kernel streaming, audio port and stream class stand-ins | Tasks 10.3; Phase 13 | No device | rdc-usb-windows's older systems | class | |
| INF-only packages: `rdcuflp9.inf`, `rdcuflpm.inf`, `rdcuflpn.inf` | `src/inf` (task 11.2) | Class 08, subclass 04, protocols 00 and 01 | none (INF only) | class | Floppy drives on Windows' own `usbstor.sys`; the INF-only packages are class, as stated in section 2.2 |
| `rdcuprnm.inf` | `src/inf` | Class 07, subclass 01, protocols 01 and 02 | none | class | |
| `rdcurnds.inf` | `src/inf` | Classes 02/02/FF, E0/01/03, EF/01/01, EF/04/01 | none | class | |
| `rdcucdc.inf` | `src/inf` | Class 02, subclass 02, and 174 distinct vendor and product ids (Arduino, Raspberry Pi, STM32, SparkFun boards and others) | none | class, less its Windows 2000 whole-device ids of composite boards (manufacturer) | Both: section 1.1 |
| The ids of absolute pointers: the PenPartner and 87 touch screens | usb-wdm-free's `absptr` INFs (record 0010, section 4; question 64) | Vendor and product ids, for devices that are HID class | none (a list naming the HID binary) | manufacturer | They exist so that a driver outranks Windows' own class match: section 1.1 |
| `noaud` (`NOAUD98.INF`) | Not carried (roadmap question 26; record 0003, section 3.1) | Ids of listed webcams' microphones | none | - | Keeps `usbaudio.sys` off a listed device |
| WINUSB 1.4's Realtek card readers | `rtsxusb.c`, `sdcard.c`; kept in view (question 13) | Vendor 0x0BDA, products 0x0129, 0x0139, 0x0140 (`rtsxusb.c` 727), "the vendor specific protocol" (its line 2) | NT 3.1 to 4.0 in WINUSB 1.4 | manufacturer | Both: section 1.1 |
| usb-wdm-free's network drivers, among them the vendor chips `rtl815x`, `ax88179`, `ax88772`, `sr9700` | Not carried (maintainers: "network drivers in wdm free are not copied over.") | Vendor and product ids (the chip drivers); classes for `cdcnet` | | none | Not part of this repository |
| A Realtek USB network driver (usb-wdm-free's `rtl815x`, RTL8152 to RTL8159, or one from elsewhere) | Neither arrived nor planned: the network answer above leaves `rtl815x` out | Vendor and product ids | | manufacturer, if one is ever carried; then only until WINLAN exists | (maintainers: "Realtek network drivers should not be copied inside once a separate WINLAN package becomes available."): carried, if at all, only until a separate WINLAN package exists; from then left out of this repository's packaging, and possibly removed from the repository. WINLAN is an external package; when it becomes available is not known, and whether it is the "universal network driver pack" of the network answer is not stated. Question 87 |
| The class-driver contract | `src/include` | | every host | shared | |
| The adapters of the lower edge | `src/adapt` (record 0008) | | every core's host | shared | |
| The code the cores share | `src/common`, planned (task 2.2) | | every core | shared | |
| WDM front ends and upper sides | Beside each core (`AGENTS.md`, "Repository layout") | | | with their kind | |

### 1.1 Items that are both, and how each is split

The rule (question 83, (a)): **an item goes by how the device reaches the driver.** What only tells apart devices that a class driver already reaches stays with that class driver, in its core or its INF; what needs a binding by vendor and product ids for the device to reach any driver of this repository, or what takes a device away from a driver that already serves it, is manufacturer-specific, and where it extends a core it does so through a hook of that core, in a module of its own.

| Item | Why both | Split |
|---|---|---|
| The PenPartner in the HID core (record 0010, change A8) | A HID device, reached by class 03; recognised by ids to set its tablet mode and read its two reports | **Kept in the core.** It changes no binding: every PenPartner reaches the HID core by class with or without it, and rdc-usb-dos's hosts and the NT image, which have no installer that binds by ids, get it by building the core. A hook (a per-device table the core consults at attach, by vendor and product: a mode set and a report reader) with the PenPartner as a module in the manufacturer set is the alternative, worth its cost when a second device of the same shape arrives; question 83, (b) |
| `rdcucdc.inf`'s board ids beside its class line | Boards named by id as well as CDC-ACM functions by class 02/02; and, by its own head (lines 7-10), "Windows 2000 lists whole devices (a composite board loses its other functions)" in its undecorated `[Models]` section (173 id lines), while its XP and later sections (`[Models.NTx86]`, `[Models.NTamd64]`, 15 id lines each) list single-function devices whole and a composite board's CDC function by its interface (`&MI_xx`) | **Split.** Its class line, the manual `USBCOM` id, the XP and later sections and the Windows 2000 ids of single-function boards stay in the class INF: they bind `usbser.sys` to a CDC-ACM function and take nothing else from another driver. The Windows 2000 ids that bind a **composite** board whole are manufacturer-specific, by the rule's second limb: bound whole, the board's other functions (a second interface that another driver would serve) are taken from it. They go to an INF of the manufacturer set for Windows 2000, offered by device name as question 84 says, not staged by default. Which of the 173 ids name a composite board is read from each board's descriptors by the change that makes the split (task 0.11), not here; no id is an exception to the rule |
| The serial bridges in `usbcom` | The serial core serves CDC-ACM by class; the bridges are vendor protocols bound by ids, and `chipcore.c` holds "chip modules and CDC-ACM's control requests as one step generator" (record 0003, section 4.5) | **A hook and modules.** The serial core in the class set keeps CDC-ACM's requests; each bridge (FTDI with `ftdibaud.c`, PL2303, CP210x) a module in the manufacturer set behind the chip interface the step generator already has, split by the change that brings serial in (task 9.1) |
| The Realtek card readers | A vendor protocol bound by ids, whose cards become block devices of the storage core's disk slots | **A hook and a module.** The hook is the storage core's block-target seam, which record 0004 left out with WINUSB 1.4's virtual targets (`usbblk.h`, `MscVirtAttach`) and keeps in `candidate/usbnt/storage`; the reader a module in the manufacturer set, when question 13 schedules it |
| `absptr`'s id lists (question 64) | HID devices the HID core reaches by class; the lists exist so that a driver outranks Windows' own class match on named devices | **A manufacturer INF naming the class binary**, whichever list question 64 settles, so that taking a named device from Windows' own HID driver is not done by default (section 5) |
| `usbmidi`'s listed devices on ME and XP onward | As `absptr`'s lists, against Windows' `usbaudio.sys` | As `absptr`'s lists |

## 2. The folders

### 2.1 Three sets (question 78, (a), answered by the maintainers: "Three sets (Recommended)")

UAS moves back to the basic set at `src/basic/uas` (maintainers). This supersedes roadmap question 1331, which kept UAS in the class set and tied its default to the initial xHCI choice (maintainers: "The UAS box is ticked by default when the user picked the USB 3.0 (xHCI) option at the start of the installer. Otherwise it starts unticked.").

The installer copies UAS by default and stages the RDC driver only where Windows has no UAS driver of its own. It stages RDC UAS on Windows 98, ME, 2000, XP, Vista and 7. Windows 8 to 11 keep Windows' UASPStor driver.

The earlier move from `src/basic/uas` to `src/class/uas` under task 0.11 and its before and after readings are recorded in `docs/testing/layout-move.md`. The tree shows the current UAS placement.

```
src/
  include/              the contract (as now)
  adapt/                the adapters of the lower edge (as now)
  common/               the code the cores share (planned, as now)
  basic/
    storage/            now src/storage
    cdrom/              now src/cdrom
    uas/                UAS core, WDM front end and I/O Supervisor bridge
    hid/                now src/hid; the PenPartner kept in it
    standin/            the HID class stand-in (task 6.3)
  class/
    serial/             CDC-ACM core, its front end and VCOMM upper side
    print/              printers
    audio/              audio and MIDI (later)
    video/              video (later)
    standin/            NDIS; later kernel streaming, audio port, stream class
    inf/                now src/inf: the six INF-only packages
  manufacturer/
    serial/<bridge>/    FTDI, PL2303, CP210x modules on the serial core's hook
    gamepad/<driver>/   game pads (xpad98)
    storage/<reader>/   the Realtek card readers, when scheduled
    net/<driver>/       none; a Realtek network driver only if question 87
                        brings one, and only until WINLAN exists
    inf/                id-list INFs (absptr's, as question 64 settles; rdcucdc.inf's
                        Windows 2000 ids of composite boards)
```

Within each set the layout of question 15, (a), holds: one folder per device kind, its core with its front end and upper sides beside it. Under `manufacturer`, a module that extends a core sits under that core's kind (`manufacturer/serial/...`), so the hook it plugs into is named by its path. A driver's own INF (the UAS driver's, task 4.3) sits in its kind's folder beside its front end; `inf/` in a set holds the INF-only packages of that set (question 80).

Why three sets and not two, from the inventory:

1. **The basic set is what the other repositories build.** rdc-usb-dos builds `src/storage`, `src/hid` and `src/cdrom` and pins them; the NT image builds `src/storage` and `src/hid` and pins them; rdc-usb-dos's UAS is to come from `src/uas` (Phase 4's aim). Every folder a consumer pins today is in the basic set, and no class or manufacturer folder is; a change there never needs a consumer's pin to move.
2. **Its rules are stricter.** The basic cores are C only, follow the rule of no operating system call (question 2, adopted for the work), and build with MSVC 6.0, Open Watcom 2 and the NT 4.0 DDK (question 17); the class set's drivers arrive from usb-wdm-free as WDM binaries for Windows 98 SE and later, with C++ allowed as it stands in the PortCls front ends (question 24) and isochronous transfers that rdc-usb-core's foundation does not yet carry. Kept apart, a build and a check can hold each set to its own rule.
3. **It is what a machine cannot do without.** A keyboard, a mouse and the disk a system starts from or is installed onto: a USB keyboard during NT's text-mode Setup has been read through the NT image, on an emulator (rdc-usb-windows `docs/testing/rdcu-nt-text-setup-keyboard.md`), and the storage rule on Windows 98 SE (rdc-usb-windows task 11.21) is about the disks. An installer, a minimal or unattended install, or a rescue package can name the basic set alone.
4. **It matches the maintainers' words** ("basic like HID, storage and UAS").

Costs: one more level in every path; a reader must know which set a kind is in; the CD and DVD command set and the HID class stand-in have to be placed by a rule (section 2.2).

### 2.2 The edge cases of the basic set

- **The CD and DVD command set** (question 81). Its only host is rdc-usb-dos, which builds it in with storage and HID and pins it beside them (`src/dos/class.commit`); Windows reaches CD drives through its own `cdrom.sys` above a SCSI upper side (record 0001, section 5), so no Windows package needs it. It is reached only through a CD logical unit of the storage core (question 42). **Basic**, beside storage, because it is part of the storage path of the host that uses it and keeps every folder rdc-usb-dos pins in one set; the alternative, class, would put a pinned core of rdc-usb-dos in a set no consumer otherwise pins.
- **The HID class stand-in** (question 82). Keyboards and mice on Windows 95 and NT 3.1 to 4.0 go through it (task 6.3; rdc-usb-windows Phases 15 and 16), so the basic set's HID is not usable there without it. **Basic**, `src/basic/standin`; the other stand-ins (NDIS, and later kernel streaming, the audio port layers and the stream class) serve class kinds and go to `src/class/standin`. The alternative keeps every stand-in in the class set, as one kind of thing.
- **The floppy INFs** bind Windows' own `usbstor.sys` to floppy drives and carry no code; they are INF-only class packages and go to `src/class/inf` with the other five. Floppy drives on the systems without `usbstor.sys` are the storage core's CBI and UFI path, in the basic set.

### 2.3 Two sets (alternative; question 78, (b))

As the maintainers' first statement has it: `src/class/<kind>` for every kind bound by class code (the basic kinds included: `src/class/storage`, `src/class/cdrom`, `src/class/uas`, `src/class/hid`, with `src/class/standin` holding every stand-in, and `src/class/inf`), and `src/manufacturer/...` as above; `src/include`, `src/adapt` and `src/common` at `src/` as in 2.1. It has one level fewer to choose and the same install rule for everything in `class`; it loses reasons 1 to 3 of section 2.1 as folders, though a list in the build could still name the basic kinds.

### 2.4 By kind with a manufacturer folder inside (question 78, (c))

`src/<kind>` as now, with `src/<kind>/manufacturer/<module>` for id-bound modules and `src/inf` with `src/inf/manufacturer`. No existing path moves and no consumer's pin changes; but no folder is a set, so packaging and the installer need a list kept by hand, and the maintainers' statements ask for subfolders by set.

### 2.5 The shared pieces

`src/include` (the contract), `src/adapt` (the adapters, which know no device kind, record 0008, section 9) and `src/common` (planned) stay at `src/`, outside every set, in every option. They are built into the drivers of every set and are installed with none of their own. A consumer that pins them once it builds against the contract pins them there; today neither rdc-usb-dos nor the NT image does (both build the cores on rdc-usb-core's interim seam, record 0008, section 1).

### 2.6 What does not move

`tests/` stays flat (`tests/host`, `tests/harness-hid`, `tests/storage`): its files are named by the `rdcu` prefix and the part they test, and a manufacturer module's tests join them. `scripts/` keeps one folder per arrival (`scripts/arrival`, `scripts/arrival-hid`, `scripts/arrival-cdrom`, `scripts/arrival-uas`); a manufacturer module that arrives by a range map gets its own. `candidate/<source>/<kind>` stays as it is: a candidate is a parent's files as they arrived, not a set.

## 3. What follows a move inside this repository

Counted at `01f9079` by the search of the last section, for the folders that move under 2.1 or 2.3 (`src/storage`, `src/hid`, `src/cdrom`, `src/uas`, `src/inf`); some of the hits name xHCI98's own `src/uas`, which does not change.

- **The range maps:** every `"dest"` of `scripts/arrival/storage-ranges.json` (39), `scripts/arrival-hid/hid-ranges.json` (77) and `ptp-ranges.json` (61), `scripts/arrival-cdrom/cdrom-ranges.json` (67) and `scripts/arrival-uas/uas-ranges.json` (8 under `src/uas`; its 9 under `tests/host` stay), 252 in all. Their source pins (the SHA-1 of each source line) do not change; an inserted text that names a moved path is a pinned edit, and changes as one with the reason "moved by task 0.11".
- **The arrival scripts and their rename maps at the time of the move** (record 0073 later retired the storage, HID and CD/DVD source comparisons): `storage_arrival.py`, `hidranges.py`, `cdranges.py`, `uas_arrival.py`, `renames-storage.json`, `renames-storage-candidate.json`, `renames-hid.json`, `renames-cdrom.json`, `renames-uas.json`, `candidate-usbnt-storage.json`, `candidate-xhci98-uas.json`, where they name a destination folder.
- **The arrival records:** `src/hid/ARRIVAL-hid.tsv` (4 rows), `src/cdrom/ARRIVAL-cdrom.tsv` (2), `candidate/xhci98/uas/ARRIVAL.tsv` (its `src/uas` destinations); the column `file_here` takes the new path, the source and its commit unchanged.
- **The host tests and their scripts:** `scripts/test-storage.ps1`, `test-hid.ps1`, `test-cdrom.ps1`, `test-uas.ps1` (source and include paths); the relative includes of `tests/host/rdcumstr.c`, `rdcumstw.c`, `rdcuhdts.c`, `rdcuhdtw.c`, `rdcuhdtg.c`, `rdcuasti.c` (the last a destination of `uas-ranges.json`, so a pinned edit); the harnesses `tests/harness-hid/run_hid.py` and `tests/storage/run_storage.py`.
- **The READMEs** of every moved folder, `scripts/arrival-*/README.md`, `candidate/usbnt/storage/README.md`, `candidate/xhci98/uas/README.md`.
- **The documents:** 22 files name a moved path (182 lines). The documents that say how things stand (`README.md`, `AGENTS.md`, `docs/roadmap.md`, `docs/legal-provenance.md`, the READMEs) take the new paths; the design records and test records keep the paths they read, as a record of what was read at its commit, and `docs/design/README.md` and `docs/testing/README.md` say once where each old path went.
- **`scripts/build.ps1`, `check-core.ps1`, `check-text.ps1`, `check-imports.ps1`** name no moved folder; `check-core.ps1` compares rdc-usb-core's folders and is untouched.

The move is made as one commit with no change of content but paths (`git mv` and the path edits above), the arrival checks of each map and every host test run before and after with the same results, and the test record saying so.

The return of UAS to `src/basic/uas` moves the entire folder and updates the build, INF checks, import list, host and guest test paths, arrival maps and evidence, and current documentation. The `scripts/build.ps1` image table and manifest self-test classify `rdcuas.sys`, `rdcuas.inf`, `rdcuasio.pdr` and `rdcuasio.inf` as basic. The driver sources and INFs keep their contents. The C and header edits are limited to paths in test includes and comments. The UAS and storage host suites, arrival check, INF self-test, build self-test, and text and lists checks verify the move.

## 4. What names a path here from the other repositories

Every reference found at the commits of "What was read", outside documents first.

**rdc-usb-dos** (it builds storage, HID and the CD and DVD command set):

- `src/dos/class.commit`: the pin, `a5592e746c0df2c2f4a9fc32241936e695b29d18` at `d6fbc81`, and its comment naming `src/storage`, `src/hid` and `src/cdrom` (lines 1 and 8).
- `scripts/build.ps1`: the folder list of the pin check, `$classFolders = @('src/storage', 'src/hid', 'src/cdrom')` (line 211); the checkout's test for `src\storage\rdcumsco.c` (207-208); the include paths (283-284, 308) and source paths (297, 305, 309); the comment at line 59. The checkout is `-ClassDir` or `RDCU_CLASS`.
- `scripts/build.sh`: the same, lines 145, 147 (`check_commit ... src/storage src/hid src/cdrom`), 186-187, 196, 201, 203; `--class-dir` or `RDCU_CLASS`.
- `scripts/arrival/dos-ranges.json` line 9865: the reason of `src/dos/class.commit`, naming `src/storage`.
- `src/dos/rdcuhid.c` line 4, a comment naming the HID core's `src/hid`; and, found at rdc-usb-dos `3e2e631` when the move was made, `src/common/rdcucdl.c` line 2, a comment naming the CD and DVD command set's `src/cdrom`. `src/dos/rdcustor.c` and `rdcuapid.c` include the cores' headers by name (`rdcumssc.h`, `rdcuhdin.h`), found by the include paths above: no change.
- Documents: 10 files (`docs/build-and-test.md`, design records 0002, 0003, 0011 and 0012 and their README, `docs/legal-provenance.md`, `docs/roadmap.md`, two test records), `scripts/README.md`, `src/dos/README.md`.

**rdc-usb-windows** (its NT image builds storage and HID):

- `src/nt/class.commit`: the pin, `a5592e746c0df2c2f4a9fc32241936e695b29d18` at `6a0592f`, and its comment naming `src/storage` and `src/hid` (line 1).
- `scripts/build-nt.ps1`: `$classFolders = @("src/storage", "src/hid")` (line 101), which it copies into the build tree and compares with the pin; comments at lines 7 and 64. The checkout is `-ClassDir`, else `RDCU_CLASS_DIR`, else `..\rdc-usb-class-drivers` beside the repository (line 99).
- `src/nt/ntdrv.h` lines 8-13, a comment naming `src/storage` and `src/hid`, held as the `"arrived"` text of a region in `scripts/arrival-nt/permitted-differences.json`, which the NT arrival check compares with the file by C tokens: a change of the comment's words is a change of that region's text, made with it. `src/nt/ARRIVAL.tsv` (its row for `src/nt/ntdrv.h`, line 4) records the file's SHA-256, which `scripts/arrival-nt/arrival.py` checks (line 385), so the same commit refreshes that row; without both, the NT arrival check fails.
- `src/nt/SOURCES` lists the core files by name only (`rdcumsco.c`, `rdcuhdco.c`, `rdcuhdrp.c`, `rdcuhdtp.c`), which the build has copied flat: no change.
- Documents: `src/nt/README.md` (line 17), `scripts/README.md`, design records 0006, 0007 and 0010, issue 0015, `docs/legal-provenance.md`, `docs/roadmap.md`, `docs/testing/README.md` and two test records.

**rdc-usb-core:** no path here in code or scripts; three design records (0016, 0026, 0036) and `src/include/README.md` name this repository's files as they were when read (among them `src/storage/usbmsc.c` and `src/uas/rdcuasty.h`, both since renamed or removed); records, left as they are.

**rdc-usb-external-drivers:** none.

**How a consumer follows a move.** Both consumers' pin checks compare the pinned commit with the checkout's head over a list of folders (`git diff --quiet <pin> HEAD -- <folders>`). Across a move those folders do not exist on one side, so a consumer cannot keep its old folder list against a checkout that has moved. Each consumer takes the move in one commit of its own that changes, together, its pin to a commit at or after the move, its folder list (`src/basic/storage`, `src/basic/hid`, `src/basic/cdrom` for rdc-usb-dos; `src/basic/storage`, `src/basic/hid` for the NT image, under 2.1), its include and source paths, and the comments above (and in rdc-usb-windows the region's text in `permitted-differences.json` and the `ntdrv.h` row of `src/nt/ARRIVAL.tsv` with them). Until it does, its build runs against a checkout at its old pin. The folder lists stay per kind, not `src/basic` whole, so that a change to a kind a consumer does not build (UAS for the NT image today) does not stop its build.

## 5. How the installer treats each set

The installer is rdc-usb-windows's (its tasks 11.9 and 13.5, and the bundling choice above); this is what this repository asks of it.

- **Basic and class:** copied by default, in every package, as the maintainers' bundling choice and their question ("Class are meant to be copied by default no?") have it. **Staged and bound only where the system has no driver of its own** for the kind, for the basic set as the maintainers state it (maintainers: "Basic drivers will only be staged by installer if the existing system does not have it."), and for the class set alike, by the three ways of rdc-usb-windows's record 0012, section 11.5: a driver not for the system (its family, version or architecture, or a file or binding it needs absent) is left out and not copied; where Windows' own driver, or the user's NUSB on 98 SE as its task 11.21 finds it, serves the device, shown by an INF on the system whose models bind the device's ids (a driver file alone is no evidence), this project's driver is copied only, neither staged nor bound, for the user to choose by hand; where nothing serves the kind, it is staged and bound, so that a device plugged in later finds it. For the basic set this means, for example, `usbstor.sys` with `usbstor.inf` on ME and 2000 and later keeps Bulk-Only disks, and Windows' UASPStor driver keeps UAS on Windows 8 to 11 (section 2.1). Which INF Windows is offered automatically on which system, and which waits for a reading, is decided by question 27 as (a), and the system and dependency gate of the INF-only packages is question 76's; both apply inside "always installed", per INF and system. How the bundling choice and question 27 meet is for rdc-usb-windows's record of the bundling.
- **Manufacturer:** not copied by default, as the maintainers' question has it ("Only manufacturer ones not?"), and offered as their answer to question 84 has it (maintainers: "(c) Both (Recommended)"): the manufacturer drivers whose ids match a device present are listed by name, unticked, and one unticked box takes the rest, for devices to be plugged in later. Nothing of the set is installed unless the user ticks it. What this repository adds for the installer: each manufacturer driver's or list's ids and the name to show, in its folder; a list that takes a device from a driver already serving it (`absptr`'s, `usbmidi`'s) says so beside its name, so the page can say it too (the wording is the maintainers'). A Realtek network driver, if one is ever carried, leaves the packages once WINLAN exists (question 87).

## 6. A later rename of the repository

The maintainers' statement: (maintainers: "That repo may need to be renamed later"). No name is proposed here; the name is the maintainers'. What a rename touches, counted at the commits of "What was read" (files naming `rdc-usb-class-drivers`, by `git grep -l`):

- **The remote:** the repository's name and URL at its host, and the remote setting of every clone and work tree.
- **The pins:** `src/nt/class.commit` in rdc-usb-windows and `src/dos/class.commit` in rdc-usb-dos name the repository in their comments. A rename keeps the history, so the pinned commits stay valid; only the text changes.
- **The consumers' builds:** rdc-usb-windows's `scripts/build-nt.ps1` (the default sibling folder `..\rdc-usb-class-drivers`, `RDCU_CLASS_DIR`, its messages); rdc-usb-dos's `scripts/build.ps1` and `scripts/build.sh` (`RDCU_CLASS`, their messages). Whether the variables keep their names is a choice of the rename.
- **Pinned texts that name the repository,** each changed by an edit of its map: in rdc-usb-windows `scripts/arrival-nt/nt-usbnt.json`, `permitted-differences.json`, `renames-nt.json` and `scripts/arrival-vxd/vxd-ranges.json`, with the files they hold (`src/nt/ntdrv.h`, `ntinput.c`, `ntkeys.c`, `ntmain.c`, `ntscsi.c`, `rdcuusb.reg`, `ARRIVAL.tsv`; `src/vxd/rdcustk.c`); in rdc-usb-dos `scripts/arrival/dos-ranges.json` and `candidate-winusb.json`, with `src/common/rdcukey.c`, `rdcukey.h`, `src/dos/rdcuhid.c`, `rdcustor.c` and `candidate/winusb/ARRIVAL.tsv`; in rdc-usb-core `scripts/arrival-usbnt/ranges.json` and `permitted-harness.json`, and `tests/harness/tclass.c`; here the storage, HID and touchpad range maps and their scripts, with `src/hid/rdcuhdco.c`, `rdcuhdin.h`, `rdcuhdtp.c`, `src/storage/rdcumsco.c` and `rdcumssc.h`. rdc-usb-windows's `src/installer/rdcu_inst_parts.c` names it in a comment.
- **Documents:** here 18 files (23 lines), the title of `README.md` among them; rdc-usb-windows 59 (309 lines); rdc-usb-dos 77 (299); rdc-usb-core 19 (40); rdc-usb-external-drivers none. As in section 3, the documents that say how things stand take the new name, and records keep the name they were written under, with one note where the name changed.
- **What users see:** rdc-usb-windows's installer pages and downloads that carry the class drivers (its tasks 11.9 and 13.5) where they name the repository.
- **The submodule plan** (task 0.5; rdc-usb-dos D26): before the repositories embed this one as a submodule a rename touches no `.gitmodules`; after, every consumer's `.gitmodules` URL and path.
- **Not touched:** file names (`rdcu`), registry settings (`RdcUsb...`), the provider and the ` (RDC)` suffix, and the commits themselves.

A rename and the move of section 3 touch the same consumer lines (the builds and the pin comments); made together, each consumer changes once. Question 86 asks when the move is made; the rename's timing is the maintainers'.

## 7. What changes, what stays, and how it will be tested

Nothing changes until this record is agreed. Then, as roadmap task 0.11: the move of section 3 as one commit with no content change; each consumer's commit of section 4; `AGENTS.md`, "Repository layout", and `README.md` brought in line. What stays: every file's content, the range maps' source pins, the candidates, the tests' names, rdc-usb-core. Tested by: every arrival check (`storage_arrival.py`, `hidranges.py` for both maps, `cdranges.py`, `uas_arrival.py`) and every host test script, with MSVC 6.0 and Open Watcom 2, giving the same results before and after the move; the text check; and in each consumer, its build with its pin check against the moved checkout, recorded in that repository.

## 8. Questions for the maintainers

Each is also a numbered question of `docs/roadmap.md`, "Open questions".

- **78. Two folders or three.** (a) Three sets: `src/basic` (storage, the CD and DVD command set, UAS, HID, the HID class stand-in), `src/class` (the other kinds bound by class code, the other stand-ins, the INF-only packages) and `src/manufacturer` (drivers, modules and lists bound by vendor and product ids), with `src/include`, `src/adapt` and `src/common` at `src/` (section 2.1); (b) two sets, `src/class` with the basic kinds in it and `src/manufacturer` (section 2.3); (c) the layout by kind as now, with a manufacturer folder inside each kind and no folder per set (section 2.4). **Recommended: (a)**: every folder rdc-usb-dos and the NT image pin is a basic kind and none of the others is, so the consumers' pins never meet a class or manufacturer change; the basic cores are held to stricter rules (C only, no operating system call, the DOS and NT compilers) than the class set's WDM drivers from usb-wdm-free; the basic set is what a machine cannot do without and what a minimal install can name; and it is the maintainers' own division. **Answered** (maintainers: "Three sets (Recommended)"), put to them as: "Class repo layout (record 0011, Q78): how should rdc-usb-class-drivers be split? Note: every folder that rdc-usb-dos and the NT image pin today is a 'basic' kind."; the other options were "Two sets" and "By kind, vendor inside": (a), three sets.
- **79. The folder names.** (a) `basic`, `class`, `manufacturer`, the maintainers' words; (b) `basic`, `class`, `vendor`, the USB specification's word and shorter; (c) other names the maintainers give. **Recommended: (a)**: the folders then say what the maintainers said; the names are theirs. **Answered** (maintainers: "basic/class/manufacturer, CD in basic (Recommended)"), put to them with question 81 as: "Folder names for the sets (Q79), and CD/DVD's place (Q81)?"; the other option was "Same names, CD in class": (a).
- **80. Where the INF-only packages go.** (a) Inside each set: `src/class/inf` (the six now) and `src/manufacturer/inf` (id lists), `src/basic/inf` only when one comes; (b) `src/inf/<set>`; (c) `src/inf` as now, its README marking each file's set. **Recommended: (a)**: each set is then one folder, which is what packaging and the installer take as a unit. **Decided under the maintainers' standing instruction** (maintainers: "If agent raises a question or you need to make a decision, you may take the recommended option and consult [an independent review] with it."; the words in brackets stand for the reviewing tool the instruction names, which this repository does not name): the recommended option taken, an independent review checking it and agreeing, not a pick of the maintainers: (a).
- **81. The CD and DVD command set.** (a) Basic, beside storage; (b) class. **Recommended: (a)**: its only host is rdc-usb-dos, which builds and pins it beside storage and HID; it is reached only through the storage core's CD logical unit; Windows needs it in no package. **Answered** (maintainers: "basic/class/manufacturer, CD in basic (Recommended)"), put to them with question 79 as: "Folder names for the sets (Q79), and CD/DVD's place (Q81)?"; the other option was "Same names, CD in class": (a).
- **82. The HID class stand-in.** (a) Basic, `src/basic/standin`, the other stand-ins in `src/class/standin`; (b) every stand-in in the class set. **Recommended: (a)**: keyboards and mice on Windows 95 and NT 3.1 to 4.0 go through it, so the basic HID is not usable there without it. **Decided under the maintainers' standing instruction** (maintainers: "If agent raises a question or you need to make a decision, you may take the recommended option and consult [an independent review] with it."; the words in brackets stand for the reviewing tool the instruction names, which this repository does not name): the recommended option taken, an independent review checking it and agreeing, not a pick of the maintainers: (a).
- **83. What makes an item manufacturer-specific, and items that are both.** (a) How the device reaches the driver: what only tells apart devices a class driver already reaches stays with it (the PenPartner in the HID core, `rdcucdc.inf`'s class line and its ids of single-function boards, the UAS per-device limit, the printer quirk rows); what needs an id binding to reach any driver here, or takes a device from a driver already serving it, is manufacturer-specific (`rdcucdc.inf`'s Windows 2000 ids that bind a composite board whole, the Realtek readers, the serial bridges, `xpad98`, `absptr`'s and `usbmidi`'s lists), extending a core through a hook of that core added by the change that brings the first module (section 1.1); (b) every item keyed by ids goes to the manufacturer set, the PenPartner included, behind a per-device hook of the HID core; (c) case by case, each by its own record. **Recommended: (a)**: it follows what the installer must do, which is why the sets exist; a quirk that changes no binding has nothing for the installer to decide, and rdc-usb-dos and the NT image, which install by no id, keep it by building the core. **Decided under the maintainers' standing instruction** (maintainers: "If agent raises a question or you need to make a decision, you may take the recommended option and consult [an independent review] with it."; the words in brackets stand for the reviewing tool the instruction names, which this repository does not name): the recommended option taken, an independent review checking it and agreeing, not a pick of the maintainers: (a).
- **84. How the installer offers the manufacturer set.** **Answered** (maintainers: "(c) Both (Recommended)"): the manufacturer drivers for the devices present are listed by name, unticked, with one unticked box for the rest; nothing of the set is installed unless ticked (section 5). The basic and class sets are copied by default, as the bundling choice has them.
- **85. The ` (RDC)` suffix on the manufacturer set.** The decided rule exempts "manufacturers' drivers". (a) The manufacturer set here carries the suffix: it is written here for a manufacturer's devices, and the exemption is for drivers the manufacturers themselves wrote (such as rdc-usb-external-drivers carries); (b) the manufacturer set does not carry it. **Recommended: (a)**: the suffix tells the user the driver is this project's, which these are. **Decided under the maintainers' standing instruction** (maintainers: "If agent raises a question or you need to make a decision, you may take the recommended option and consult [an independent review] with it."; the words in brackets stand for the reviewing tool the instruction names, which this repository does not name): the recommended option taken, an independent review checking it and agreeing, not a pick of the maintainers: (a).
- **86. When the move is made.** (a) Once the open branches that edit `src/` have merged and before the next core or package arrives, as one commit with no content change, each consumer following with its own commit (sections 3 and 4): its pin, folder list, include and source paths and comments, and the manifests that hash a changed file (in rdc-usb-windows the `ntdrv.h` region of `permitted-differences.json` and its row of `src/nt/ARRIVAL.tsv`), refreshed in that commit; (b) when the first manufacturer-specific item arrives; (c) together with the rename. **Recommended: (a)**: every later arrival is then made in its final place, the 252 map destinations do not grow first, and the consumers' pins move once for the move; (c) waits on a rename with no time set. **Decided under the maintainers' standing instruction** (maintainers: "If agent raises a question or you need to make a decision, you may take the recommended option and consult [an independent review] with it."; the words in brackets stand for the reviewing tool the instruction names, which this repository does not name): the recommended option taken, an independent review checking it and agreeing, not a pick of the maintainers: (a).
- **87. A Realtek USB network driver, and WINLAN.** The network answer leaves every network driver of usb-wdm-free out, `rtl815x` among them (maintainers: "network drivers in wdm free are not copied over."); the later statement (maintainers: "Realtek network drivers should not be copied inside once a separate WINLAN package becomes available.") reads as allowing one until WINLAN exists. (a) None comes: the network answer stands, and the WINLAN statement governs a Realtek network driver only if one is ever carried, in `src/manufacturer`, marked as carried until WINLAN exists, then left out of the packages and possibly removed; (b) `rtl815x` comes now into `src/manufacturer`, as a manufacturer driver offered as question 84 says, until WINLAN exists, then left out of the packages; (c) as (b), and removed from the repository too once WINLAN exists. **Recommended: (a)**: it is the decided answer, and WINLAN's availability is unknown, so a driver carried for an unknown time would add arrival, review and test work that the separate network pack is meant to take; (b) or (c) if the maintainers meant the later statement to make an exception for Realtek. **Decided under the maintainers' standing instruction** (maintainers: "If agent raises a question or you need to make a decision, you may take the recommended option and consult [an independent review] with it."; the words in brackets stand for the reviewing tool the instruction names, which this repository does not name): the recommended option taken, an independent review checking it and agreeing, not a pick of the maintainers: (a).

## How its counts were taken

At `01f9079` in this repository, `git grep -c -E "src[/\\](storage|hid|cdrom|uas|inf)\b"`, outside the documents and in them; the map destinations, `"dest"` keys counted per value in each map. The INFs' ids: the distinct strings `USB\VID_xxxx&PID_xxxx` (with an `&MI_xx` where present) and `USB\Class_...` outside comment lines, per file. The other repositories' references: `git grep -n` for this repository's folder paths and for its name, at the commits of "What was read"; the file and line counts of section 6 are `git grep -l` and `git grep -c` for `rdc-usb-class-drivers`. Line numbers are those files' at those commits.
