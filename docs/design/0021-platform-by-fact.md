# 0021 - The platform asked by fact, not by the WDM version

**Status: Agreed under the maintainers' decision on design records used by shipped code (roadmap, "Decided"). The platform choices in roadmap questions 420 to 424 have recorded independent agreement.** Built for the class uses on this branch's base (section 6); no guest was run. Five questions, roadmap 420 to 424, each decided under the maintainers' standing instruction by its recommended option, recorded as delegated and not as the maintainers' pick; an independent review agreeing.

**Roadmap:** task 0.13. Its twin is rdc-usb-windows record 0025, with the same rule and the same helper.

## 1. What was asked

(maintainers: "Can we fix the arrived drivers to not tell 9x and NT apart by the 1.10 vs 1.0 method?") And, on what Windows 95 reports: (maintainers: "I think Windows 95 should still report WDM 1.0 because there are other drivers that we do not control. For our own class drivers, we can control those.")

So Windows 95 goes on reporting WDM 1.0 under rdc-winwdm, and the reason for this work is not a 1.10 there. It is that a driver of this project must not take the number for a kernel:

- `IoIsWdmVersionAvailable(1, 0x10)` is TRUE on NT 3.1 to 4.0 under `WDMHOST.SYS`, which are not Windows 2000 (rdc-winwdm record 0003, section 3.7; its target is 1.20);
- the answer can be lowered, for one driver or on a whole host, by the troubleshooting override rdc-winwdm's record 0006 proposes, and a driver told 1.0 on NT must not go to its Windows 98 paths for it;
- a host has services above the level it reports, so the number does not say what is there either way.

**The rule.** One rule for both repositories (rdc-usb-class-drivers record 0021 and rdc-usb-windows record 0025), applied to each use in this order:

1. **The fact itself, where there is one.** Is a service there: look it up, or make the call and read its answer. Does the stack below or above do something: ask it (an interface queried, a property asked, a driver object's name read). Is a resource of a kind: look at the resource. The WDM version is none of these.
2. **The platform, where the use is about the kernel as a whole** (a wait on a thread object, the Plug and Play manager's order, the class stack above, a VxD): `RdcuPlatIsVmm` or `RdcuPlatIsNt` (section 3).
3. **Which Windows, only where the kernel is NT already and no fact of 1 is there** (section 5).
4. **The WDM version decides nothing by itself.** It may stand as the second half of a test whose first half is 2 (section 5), and it may be logged.

## 2. The uses

Read at `a142be6`, `src` (the unadapted copies in `candidate` have the same lines and are not edited): six uses in five places, all of them in the test set's `uac1`, with three mentions in its comments.

| Use | Kind | What is asked | 98, 98 SE, ME | 2000 and later | Windows 95, WINWDM.386 (1.0) | NT 3.1 to 4.0, WDMHOST.SYS (1.10) | Asked now |
|---|---|---|---|---|---|---|---|
| `uacusb.c` 2167, (1, 0x10) and not (1, 0x20); not compiled in `uac1` | (a) and (b) | Windows 2000, whose USB 1.1 hub driver is `usbhub` | no | 2000 | no | taken for 2000; harmless, the PDO's driver name then decides, and no `usbhub` is there | `RdcuPlatIsNt`, then not (1, 0x20); the fact, the driver object's name, as before |
| `uacusb.c` 2181, not (1, 0x10) | (a) | Windows' own 9x USB stack, which answers no speed, is below | Full Speed | refused | right today | right today | `RdcuPlatIsVmm`; unsure: refused, the speed not guessed |
| `uacusb.c` 2278, (1, 0x10) | (a) | a wait on a thread object is safe | event and 10 ms | thread object | right today | right today; lowered to 1.0 the weaker join | `RdcuPlatIsNt`; unsure: event and 10 ms, which is safe on both |
| `uacwdm.cpp` 2661, (1, 0x10) | (a) | the failed state's IRPs are NT's | off | the setting | right today | right today | `RdcuPlatIsNt`; unsure: off |
| `uacwdm.cpp` 2743, not (1, 0x10) | (a) | the Plug and Play manager sends no surprise removal | hold | no hold | right today | right today; lowered to 1.0 the hold made on NT | `RdcuPlatIsVmm`; unsure: no hold |
| `uacwdm.cpp` 2280, (6, 0) | (b) | Vista's way of naming an audio device | no | Vista | no | no: no host answers above 1.20, its target | stays (question 424) |

None is wrong on a winwdm host today. `uac1` is installed on Windows 98 SE alone, so there too only the answer's source changes.

**In branches not merged, for their own commits:**

- **The game pads** (record 0018, `src/manufacturer/gamepad/rdcupad/rdcupdmd.c`, 134): `dev->Options.Win9x = IoIsWdmVersionAvailable(1, 0x10) ? 0 : 1;` asks whether 9x's joystick driver reads the report descriptor, kind (a). It becomes `dev->Options.Win9x = RdcuPlatIsVmm() ? 1 : 0;`, with `RdcuPlatInit` first in `DriverEntry`, `src/common/rdcuplat.c` in the build and `IoIsWdmVersionAvailable` out of its import list if nothing else asks; the comment above it goes. Right today on both hosts (none has a HID class yet); unsure gives NT's usages.
- **Serial** (record 0013, question 180): the front end's platform check is this helper; `RdcuPlatIsVmm` with the value `RdcUsbSerialVcomm` is its decision, and a disagreement leaves the VCOMM side off as decided. The arrived part has no use.
- **The audio core** (record 0017): no use in it. The WDM front end, when written, takes the five above as they are here.
- **The UAS driver's candidate** (`candidate/xhci98/uas`): `uas_entry.c` 229 (kind a, `RdcuPlatIsNt`) and `uas_mem.c` 33, NT 6.2 by the kernel's shared page after WDM 1.10: that one is kind (b) and reads the page only after (6, 0) (section 5), when the file is adapted (task 4.2).

## 3. The helper

`rdcuplat.h` and `rdcuplat.c`, the same bytes in both repositories (SHA-256 with CRLF endings in section 8), one object in each image. `DriverEntry` calls `RdcuPlatInit` first, with the registry path it was given; the answer is kept and every later question reads it, at any IRQL. (`IoIsWdmVersionAvailable` is for PASSIVE_LEVEL; two drivers keep copies of its answer for that alone.)

| Fact | VMM | NT |
|---|---|---|
| The registry path given to `DriverEntry` | does not begin with `\REGISTRY\` | begins with it, in any case |
| The code selector (x86) | not 0x0008 | 0x0008 |

Both facts must say the same. It is the platform check of rdc-usb-class-drivers record 0013, question 180, read there on 98 first edition, 98 SE and ME (`System\CurrentControlSet\Services\Class\...`, selector 0x0028) and on 2000 and XP (`\REGISTRY\MACHINE\...`, 0x0008), emulator readings (rdc-usb-class-drivers `docs/testing/serial-vcomm-probe.md`). Nothing else is needed of a system: no import, no call, no memory read but the string `DriverEntry` was given.

- **No path, or the facts disagree: neither question is TRUE.** So each use says, by which of the two it asks, what it does when unsure; a path that only one kernel survives is taken only when that kernel is sure (question 421).
- **x64.** An image of 64 bits runs under NT alone; VMM never loads one. The answer is NT at compile time and the selector is not read: the 64-bit kernel's is 0x0010, and the x86 rule would call it VMM's. So the code selector idea does not carry to x64, and needs no carrying.
- **Under rdc-winwdm on Windows 95** (`WINWDM.386`): the path is in NTKERN's form (its record 0004, sections 3.8 and 3.15, R1; `rdcuxhci.sys` was given `System\CurrentControlSet\Services\Class\USB\0000`, its `docs/testing/evidence/vmm-stage-2-osr2-xhci-interrupt-claimed.txt`), and an image of its runs under VMM's flat selector (R1). The path read; the selector in an image there not read.
- **Under rdc-winwdm on NT 3.1 to 4.0** (`WDMHOST.SYS`): the host makes the path from the one NT gave it, with `\Drivers\<name>` behind it (its `src/host/hmain.c`), so it begins with `\REGISTRY\` in whatever case NT used; the image runs in NT's kernel under its selector. From its source; the two facts not read in a guest there.
- **Vista to 11, x86 and x64:** x86 not read; the selector is the kernel's since NT 3.1 and the path the I/O manager's. x64 needs neither.
- **A loader that gives no path, or another form,** makes the answer unsure and leaves the driver on what it does then; it never makes VMM out of NT or the reverse by one fact.
- **Assembly.** `mov s, cs` is one instruction of new assembly, which `AGENTS.md` asks a record for: no intrinsic of MSVC 6.0 reads the selector. It executes in every mode with no fault and no side effect.

Where it is: `src/common`, beside what the cores share, though no core may include it: it is for WDM images (question 422).

## 4. The version answer as a diagnostic

Kept where a driver already writes what it read of its system into a log, beside the platform facts (`RdcuPlatFacts` is one word for that): it tells a reader of a report which host answered and whether an override was on. It is not added to a driver that asks it for nothing else, so that the import goes with the last use (question 423). `uac1` writes no such line and gets none.

## 5. Which Windows

- **Vista and later, (6, 0):** stays, as it is. On VMM and on the hosts' NT it is FALSE (no host reports above its target, 1.20), on real Windows it is right, and the override is on no system that has Vista. Where the use is really a service, the service is asked instead.
- **2000 told from XP, (1, 0x20):** only behind `RdcuPlatIsNt` and beside a fact. Alone it takes NT 3.1 to 4.0 under 1.10 for 2000.
- **8 and later:** the shared page (`NtMajorVersion`), read only once (6, 0) is TRUE. On VMM there is no such page and the read faults; on NT 3.x whether the field is there is not read (rdc-winwdm roadmap question 20).
- `PsGetVersion` and `RtlGetVersion` are not on 98, and `MmGetSystemRoutineAddress`, by which one might look for them, is not either, so an image that loads on 98 imports none of the three.

## 6. What is built

- `src/common/rdcuplat.h` and `rdcuplat.c`.
- `src/test/audio/common/uacusb.c` and `uacwdm.cpp`: the five uses, the read in `DriverEntry`, and three comments, as edits of `scripts/arrival-test-uac1/uac1-ranges.json`, each pinned and with its reason (53 edits before, 65 now). Nothing else of them changes; the other twelve objects of the driver are compiled from the same text.
- `scripts/build-test.ps1` compiles and links the helper. `rdcuuac1.sys`'s imports are the same list (`IoIsWdmVersionAvailable` stays for 2280 alone).
- `scripts/test-plat.ps1`, a step of `scripts/build.ps1`.

## 7. What stays

Behaviour on 98 SE, and by the same truth on 98 first edition, ME, 2000 and XP: on those five systems the platform answer equals the test it replaces, by the readings of section 3. The files of the candidate, the INF, the settings and the names.

## 8. How it is tested

`docs/testing/platform-answer.md` has the readings. SHA-256, with CRLF endings: `rdcuplat.h` `78686e76ea99644dcfe0d7abb585ae738d79046c7d93446591668911b954abb7`, `rdcuplat.c` `89a974e0a5001c7ec3fe02e4d406fb95969cefcfac7ab31d9e11fd365f327e36`.

- **Host:** `tests/host/rdcuplt.c` with MSVC 6.0 (C at `/Za`, optimised and not; C++) and WDK 7.1 for amd64: the forms, the decision whole, what is kept, unread and unsure; twenty-five altered copies, each to be caught; the uses in `uacusb.c` and `uacwdm.cpp` read from their text, with nine altered uses.
- **Objects:** `uacusb.obj` and `uacwdm.obj` compared before and after by their instructions; the other common objects compared byte for byte.
- **Not read, for the branch's successor:** `rdcuuac1.sys` so built on 98 SE, its facts' word there; the same on 98 first edition and ME; the helper under `WINWDM.386` and `WDMHOST.SYS`; Vista and later on x86.

## 9. Questions

- **420. What replaces the WDM version in a driver.** (a) The rule of section 1: the fact itself, then the platform by two facts, then which Windows; (b) the platform alone, for every use; (c) the version with the winwdm host's name looked for beside it. Recommended: (a): (b) makes a platform out of what is a service, and is wrong again on the next host; (c) names a loader in every driver.
- **421. When the two facts disagree, or there is no path.** (a) Neither question is TRUE; (b) NT; (c) the path alone. Recommended: (a), as question 180 has it for serial: (b) sends a 9x system to NT's paths on one bad reading.
- **422. Where the helper is.** (a) One file of the same bytes in each repository, `src/common` here and `src/wdm` in rdc-usb-windows, its SHA-256 in both records; (b) in one repository, taken from the other's checkout by the build; (c) written again in each image. Recommended: (a): neither repository builds from the other's sources today, and two hundred lines do not earn a first case.
- **423. The version answer as a diagnostic line.** (a) Kept in a log a driver already writes, beside the platform facts, and never added for itself; (b) dropped everywhere; (c) in every driver. Recommended: (a).
- **424. (6, 0) and the other version tests that are left.** (a) As section 5: (6, 0) stays, (1, 0x20) only behind the platform and a fact, the shared page only after (6, 0); (b) replaced by the shared page everywhere on NT; (c) by a registry value (`CurrentVersion`). Recommended: (a): (b) reads the page on NT 3.x, where its field is not known, and (c) is not there when a boot driver starts and answers 6.3 on 10.
